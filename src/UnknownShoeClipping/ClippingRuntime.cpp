#include "pch.h"

#include "UnknownShoeClipping/ClippingRuntime.h"
#include "UnknownShoeClipping/ClipMaskStore.h"
#include "UnknownShoeClipping/ClipPlanner.h"
#include "UnknownShoeClipping/MaskPainterMath.h"
#include "UnknownShoeClipping/MeshSubdivision.h"
#include "UnknownShoeClipping/TuningCurve.h"
#include "UnknownShoeClipping/VertexCodec.h"
#include "UnknownShoeShapeFit/ShapeFitPlanner.h"
#include "UnknownShoeShapeFit/ShapeFitTrust.h"
#include "CosAdaptive.h"
#include "JsonSupport.h"

#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
#include "AutoFitDiagnostics.h"
#include "SKEEIntegration.h"
#endif

#include <d3d11.h>

#include <array>
#include <bit>
#include <cctype>
#include <condition_variable>
#include <memory>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace CosAdaptive::Clipping
{
	namespace
	{
		constexpr std::uint32_t kMaxRuntimeVertices = 500'000;
		constexpr std::uint32_t kMaxRuntimeTriangles = 500'000;
		constexpr std::uint32_t kAlphaBlend = 0x0001;
		constexpr std::uint32_t kAlphaTest = 0x0200;
		constexpr auto kRetainedPartitionLifetime = std::chrono::seconds{ 10 };
		constexpr std::size_t kSurfaceOverflowMaxVerticesPerSeed = 12;
		constexpr std::size_t kSurfaceOverflowMaxVerticesPerSeedMultiplier = 2;
		constexpr std::size_t kSurfaceOverflowMaxVerticesTotal = 64;
		constexpr float kIslandCleanupDistance = 2.5F;
		constexpr std::uint32_t kMaxIslandCleanupTriangles = 512;
		constexpr int kShapeFitStrengthDefault = 100;
		constexpr auto kEvaluationDebounce = std::chrono::milliseconds{ 180 };
		constexpr auto kSceneVerificationWindow = std::chrono::seconds{ 30 };
		constexpr auto kSceneVerificationInterval = std::chrono::milliseconds{ 2000 };
		constexpr std::string_view kPackagedFootReferenceCacheFile =
			"foot-reference-cache.json";
		constexpr std::string_view kShapeFitResultCacheFile =
			"shape-fit-results.json";
		constexpr int kShapeFitResultAlgorithmVersion =
			static_cast<int>(
				ShapeFit::kProductionAlgorithmVersion);
		constexpr int kLegacyShapeFitResultAlgorithmVersion = 3;

		[[nodiscard]] auto MakeRuntimeShapeFitConfig(
			const int a_strength)
			-> ShapeFit::ShapeFitConfig
		{
			ShapeFit::ShapeFitConfig config;
			config.strength =
				static_cast<float>(a_strength) / 100.0F;
			config.maxBindDistance = 6.0F;
			config.gridCellSize = 2.0F;
			config.targetClearance = 0.10F;
			config.maxPush = 12.0F;
			config.maxPull = 12.0F;
			config.ankleFadeStart = 0.0F;
			config.ankleFadeEnd = 4.0F;
			config.minimumNormalDot = 0.0F;
			config.maximumEdgeStretch = 4.0F;
			config.smoothingIterations = 1;
			return config;
		}

		[[nodiscard]] bool WriteTextAtomic(
			const fs::path& a_path,
			const std::string_view a_content,
			std::string& a_error)
		{
			std::error_code ec;
			fs::create_directories(a_path.parent_path(), ec);
			if (ec)
			{
				a_error = std::format(
					"could not create directory: {}",
					ec.message());
				return false;
			}
			const auto temporary =
				fs::path{ a_path.string() + ".tmp" };
			{
				std::ofstream output{
					temporary,
					std::ios::binary | std::ios::trunc
				};
				if (!output)
				{
					a_error =
						"could not open temporary shape-fit result cache";
					return false;
				}
				output.write(
					a_content.data(),
					static_cast<std::streamsize>(a_content.size()));
				output.flush();
				if (!output)
				{
					a_error =
						"could not fully write shape-fit result cache";
					fs::remove(temporary, ec);
					return false;
				}
			}
#ifdef _WIN32
			if (fs::exists(a_path, ec) && !ec)
			{
				const auto backup =
					fs::path{ a_path.string() + ".bak" };
				if (!::CopyFileW(
						a_path.c_str(),
						backup.c_str(),
						FALSE) &&
				    ::GetLastError() != ERROR_FILE_NOT_FOUND)
				{
					a_error =
						"could not back up shape-fit result cache";
					fs::remove(temporary, ec);
					return false;
				}
			}
			if (!::MoveFileExW(
					temporary.c_str(),
					a_path.c_str(),
					MOVEFILE_REPLACE_EXISTING |
						MOVEFILE_WRITE_THROUGH))
			{
				a_error = std::format(
					"atomic shape-fit result cache replace failed (Win32={})",
					::GetLastError());
				fs::remove(temporary, ec);
				return false;
			}
#else
			fs::rename(temporary, a_path, ec);
			if (ec)
			{
				a_error = ec.message();
				return false;
			}
#endif
			return true;
		}

		[[nodiscard]] bool RemoveRecoveryCopies(
			const fs::path& a_path,
			std::string& a_error)
		{
			for (const auto suffix :
			     { std::string{ ".bak" }, std::string{ ".tmp" } })
			{
				std::error_code ec;
				fs::remove(
					fs::path{ a_path.string() + suffix },
					ec);
				if (ec)
				{
					a_error = std::format(
						"could not remove '{}': {}",
						suffix,
						ec.message());
					return false;
				}
			}
			return true;
		}

		[[nodiscard]] auto ClampClippingStrength(const int a_strength) -> int
		{
			return std::clamp(
				a_strength,
				kUnknownShoeClippingStrengthMin,
				kUnknownShoeClippingStrengthMax);
		}

		struct CapturedGeometry
		{
			std::vector<Vec3> vertices;
			std::vector<std::array<std::uint32_t, 3>> triangles;
			std::vector<float> footWeights;
			std::vector<float> toeWeights;
			RE::NiPointer<RE::BSGeometry> geometry;
			RE::NiPointer<RE::NiSkinInstance> skin;
			RE::NiPointer<RE::NiSkinPartition> partition;
			std::string shapeName;
			std::uint32_t vertexStride{};
			std::uint32_t vertexCount{};
			std::uint32_t partitionCount{};
			bool positionsFullPrecision{ true };
			ShapeFit::GeometrySource inputStatus{
				ShapeFit::GeometrySource::firstTakeover
			};
		};

		struct CapturedFeetGeometry
		{
			std::vector<Vec3> vertices;
			std::vector<std::array<std::uint32_t, 3>> triangles;
			std::vector<float> footWeights;
			std::vector<float> toeWeights;
			std::string shapeName;
			std::uint32_t partitionCount{};
			bool available{};
		};

		struct OptionalGeometryCapture
		{
			CapturedGeometry geometry;
			bool available{};
			std::string reason;
		};

		enum class GeometryRole
		{
			stocking,
			shoeShell,
			targetFeet
		};

		struct ActivePartition
		{
			RE::NiPointer<RE::BSGeometry> geometry;
			RE::NiPointer<RE::NiSkinInstance> skin;
			RE::NiPointer<RE::NiSkinPartition> original;
			RE::NiPointer<RE::NiSkinPartition> ours;
			std::string shapeName;
			std::size_t hiddenTriangles{};
			bool positionsFullPrecision{ true };
			bool subdivided{ false };
		};

		struct DeferredStockingMeshBaseShape
		{
			RE::NiPointer<RE::BSGeometry> geometry;
			RE::NiPointer<RE::NiSkinInstance> skin;
			RE::NiPointer<RE::NiSkinPartition> rollbackOriginal;
			RE::NiPointer<RE::NiSkinPartition> refreshedBase;
			RE::NiPointer<RE::NiSkinPartition> staged;
			std::string shapeName;
			DeferredStockingMeshBasePhase phase{
				DeferredStockingMeshBasePhase::staged
			};
			bool knownMorphRebuildPending{};
		};

		struct DeferredStockingMeshBaseTransaction
		{
			std::uint64_t transactionId{};
			std::vector<DeferredStockingMeshBaseShape> shapes;
		};

		struct SavedShapeFitMorphReapply
		{
			std::string profileId;
			std::string stockingKey;
			std::string shoeKey;
			std::vector<std::string> shapeNames;
			bool finalGeometryReady{};
		};

		struct PristinePartition
		{
			RE::NiPointer<RE::BSGeometry> geometry;
			RE::NiPointer<RE::NiSkinInstance> skin;
			RE::NiPointer<RE::NiSkinPartition> partition;
			std::string shapeName;
		};

#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
		struct DiagnosticShapeBaseline
		{
			AutoFitDiagnostics::ShapeObservation baseline;
			std::vector<std::uint32_t> affectedIndices;
			std::vector<Vec3> inputPositions;
			std::vector<Vec3> fittedPositions;
			std::vector<std::array<std::uint32_t, 3>>
				baseTriangles;
			std::vector<std::uint32_t> refinedParents;
			MaskIdentity appearanceMaskIdentity;
			MaskIdentity shoeMaskIdentity;
			std::uint64_t inputPositionFingerprint{};
			std::uint64_t fittedPositionFingerprint{};
			std::uint64_t appliedTopologyFingerprint{};
			std::uint32_t baseVertexCount{};
			bool appearanceMaskPresent{};
			bool shoeMaskPresent{};
			bool subdivisionPresent{};
		};

		struct DiagnosticSessionBaseline
		{
			std::string equipmentKey;
			std::string profileId;
			std::string stockingKey;
			std::string shoeKey;
			std::vector<std::string> channels;
			std::vector<DiagnosticShapeBaseline> shapes;
		};
#endif

		class RendererLock final
		{
		public:
			RendererLock()
				: m_renderer(RE::BSGraphics::Renderer::GetSingleton())
			{
				if (m_renderer != nullptr)
				{
					m_renderer->Lock();
				}
			}

			~RendererLock()
			{
				if (m_renderer != nullptr)
				{
					m_renderer->Unlock();
				}
			}

			RendererLock(const RendererLock&) = delete;
			RendererLock& operator=(const RendererLock&) = delete;

			[[nodiscard]] explicit operator bool() const noexcept
			{
				return m_renderer != nullptr;
			}

		private:
			RE::BSGraphics::Renderer* m_renderer{};
		};

		[[nodiscard]] std::uintptr_t PartitionIdentity(
			const RE::NiSkinPartition* a_partition) noexcept
		{
			return reinterpret_cast<std::uintptr_t>(
				a_partition);
		}

		bool IsFinite(const Vec3& a_value) noexcept
		{
			return std::isfinite(a_value.x) &&
			       std::isfinite(a_value.y) &&
			       std::isfinite(a_value.z);
		}

		float VecLength(const Vec3& a_value) noexcept
		{
			return std::sqrt(
				a_value.x * a_value.x +
				a_value.y * a_value.y +
				a_value.z * a_value.z);
		}

		[[nodiscard]] std::string NowUtcString()
		{
			const auto now =
				std::chrono::system_clock::now();
			const auto time =
				std::chrono::system_clock::to_time_t(now);
			std::tm utc{};
			gmtime_s(&utc, &time);
			std::array<char, 32> buffer{};
			std::strftime(
				buffer.data(),
				buffer.size(),
				"%Y-%m-%dT%H:%M:%SZ",
				&utc);
			return buffer.data();
		}

		[[nodiscard]] std::string FoldAscii(
			const std::string_view a_value)
		{
			std::string result{ a_value };
			std::ranges::transform(
				result,
				result.begin(),
				[](const unsigned char a_character) {
					return static_cast<char>(
						std::tolower(
							a_character));
				});
			return result;
		}

		float HalfToFloat(const std::uint16_t a_value) noexcept
		{
			const auto sign = (static_cast<std::uint32_t>(a_value) & 0x8000U) << 16U;
			auto exponent = (a_value >> 10U) & 0x1FU;
			auto mantissa = static_cast<std::uint32_t>(a_value & 0x03FFU);
			std::uint32_t bits{};
			if (exponent == 0)
			{
				if (mantissa == 0)
				{
					bits = sign;
				}
				else
				{
					exponent = 1;
					while ((mantissa & 0x0400U) == 0)
					{
						mantissa <<= 1U;
						--exponent;
					}
					mantissa &= 0x03FFU;
					bits = sign |
					       ((static_cast<std::uint32_t>(exponent) + 112U) << 23U) |
					       (mantissa << 13U);
				}
			}
			else if (exponent == 0x1FU)
			{
				bits = sign | 0x7F800000U | (mantissa << 13U);
			}
			else
			{
				bits = sign |
				       ((static_cast<std::uint32_t>(exponent) + 112U) << 23U) |
				       (mantissa << 13U);
			}
			float result{};
			std::memcpy(&result, &bits, sizeof(result));
			return result;
		}

		std::uint16_t FloatToHalf(const float a_value) noexcept
		{
			std::uint32_t bits{};
			std::memcpy(&bits, &a_value, sizeof(bits));
			const std::uint16_t sign =
				static_cast<std::uint16_t>((bits >> 16U) & 0x8000U);
			const std::uint32_t exponent = (bits >> 23U) & 0xFFU;
			std::uint32_t mantissa = bits & 0x007FFFFFU;
			if (exponent == 0xFFU)
			{
				const std::uint16_t payload =
					mantissa == 0 ? 0 : 0x0200U;
				return static_cast<std::uint16_t>(
					sign | 0x7C00U | payload);
			}
			const int halfExponent =
				static_cast<int>(exponent) - 127 + 15;
			if (halfExponent >= 0x1F)
			{
				return static_cast<std::uint16_t>(sign | 0x7C00U);
			}
			if (halfExponent <= 0)
			{
				if (halfExponent < -10)
				{
					return sign;
				}
				mantissa |= 0x00800000U;
				const std::uint32_t shift =
					static_cast<std::uint32_t>(14 - halfExponent);
				std::uint32_t result = mantissa >> shift;
				const std::uint32_t remainder =
					mantissa & ((1U << shift) - 1U);
				const std::uint32_t halfway = 1U << (shift - 1U);
				if (remainder > halfway ||
				    (remainder == halfway && (result & 1U) != 0))
				{
					++result;
				}
				return static_cast<std::uint16_t>(sign | result);
			}
			std::uint32_t result = mantissa >> 13U;
			const std::uint32_t remainder = mantissa & 0x1FFFU;
			if (remainder > 0x1000U ||
			    (remainder == 0x1000U && (result & 1U) != 0))
			{
				++result;
				if (result == 0x0400U)
				{
					result = 0;
					if (halfExponent + 1 >= 0x1F)
					{
						return static_cast<std::uint16_t>(sign | 0x7C00U);
					}
					return static_cast<std::uint16_t>(
						sign |
						(static_cast<std::uint32_t>(halfExponent + 1) << 10U));
				}
			}
			return static_cast<std::uint16_t>(
				sign |
				(static_cast<std::uint32_t>(halfExponent) << 10U) |
				result);
		}

		Vec3 Subtract(const Vec3& a_lhs, const Vec3& a_rhs) noexcept
		{
			return {
				a_lhs.x - a_rhs.x,
				a_lhs.y - a_rhs.y,
				a_lhs.z - a_rhs.z
			};
		}

		Vec3 Cross(const Vec3& a_lhs, const Vec3& a_rhs) noexcept
		{
			return {
				a_lhs.y * a_rhs.z - a_lhs.z * a_rhs.y,
				a_lhs.z * a_rhs.x - a_lhs.x * a_rhs.z,
				a_lhs.x * a_rhs.y - a_lhs.y * a_rhs.x
			};
		}

		float Extent(const std::vector<Vec3>& a_vertices) noexcept
		{
			if (a_vertices.empty())
			{
				return -1.0F;
			}
			Vec3 minimum = a_vertices.front();
			Vec3 maximum = a_vertices.front();
			for (const auto& vertex : a_vertices)
			{
				if (!IsFinite(vertex))
				{
					return -1.0F;
				}
				minimum.x = std::min(minimum.x, vertex.x);
				minimum.y = std::min(minimum.y, vertex.y);
				minimum.z = std::min(minimum.z, vertex.z);
				maximum.x = std::max(maximum.x, vertex.x);
				maximum.y = std::max(maximum.y, vertex.y);
				maximum.z = std::max(maximum.z, vertex.z);
			}
			return std::max({
				maximum.x - minimum.x,
				maximum.y - minimum.y,
				maximum.z - minimum.z
			});
		}

		bool IsPlausibleExtent(const float a_extent) noexcept
		{
			return a_extent > 0.05F && a_extent < 1000.0F;
		}

		std::vector<Vec3> DecodePositions(
			const std::uint8_t* a_raw,
			const std::uint32_t a_vertexCount,
			const std::uint32_t a_stride,
			const bool a_fullPrecision)
		{
			std::vector<Vec3> result;
			result.reserve(a_vertexCount);
			for (std::uint32_t index = 0; index < a_vertexCount; ++index)
			{
				const auto* source =
					a_raw + static_cast<std::size_t>(index) * a_stride;
				if (a_fullPrecision)
				{
					float values[3]{};
					std::memcpy(values, source, sizeof(values));
					result.push_back({ values[0], values[1], values[2] });
				}
				else
				{
					std::uint16_t values[3]{};
					std::memcpy(values, source, sizeof(values));
					result.push_back({
						HalfToFloat(values[0]),
						HalfToFloat(values[1]),
						HalfToFloat(values[2])
					});
				}
			}
			return result;
		}

		bool EncodeAndVerifyPositions(
			std::uint8_t* a_raw,
			const std::vector<Vec3>& a_vertices,
			const std::uint32_t a_vertexCount,
			const std::uint32_t a_stride,
			const bool a_fullPrecision)
		{
			if (a_raw == nullptr ||
			    a_vertexCount != a_vertices.size() ||
			    a_stride < (a_fullPrecision ? 12U : 6U))
			{
				return false;
			}
			for (std::uint32_t index = 0; index < a_vertexCount; ++index)
			{
				auto* destination =
					a_raw + static_cast<std::size_t>(index) * a_stride;
				const auto& vertex = a_vertices[index];
				if (!std::isfinite(vertex.x) ||
				    !std::isfinite(vertex.y) ||
				    !std::isfinite(vertex.z))
				{
					return false;
				}
				if (a_fullPrecision)
				{
					const float values[3]{
						vertex.x,
						vertex.y,
						vertex.z
					};
					std::memcpy(destination, values, sizeof(values));
				}
				else
				{
					const std::uint16_t values[3]{
						FloatToHalf(vertex.x),
						FloatToHalf(vertex.y),
						FloatToHalf(vertex.z)
					};
					std::memcpy(destination, values, sizeof(values));
				}
			}
			const auto decoded = DecodePositions(
				a_raw,
				a_vertexCount,
				a_stride,
				a_fullPrecision);
			const float tolerance = a_fullPrecision ? 1.0e-4F : 0.02F;
			for (std::size_t index = 0; index < decoded.size(); ++index)
			{
				const float dx = decoded[index].x - a_vertices[index].x;
				const float dy = decoded[index].y - a_vertices[index].y;
				const float dz = decoded[index].z - a_vertices[index].z;
				if (std::abs(dx) > tolerance ||
				    std::abs(dy) > tolerance ||
				    std::abs(dz) > tolerance)
				{
					return false;
				}
			}
			return true;
		}

		bool HasLightingShader(RE::BSGeometry* a_geometry)
		{
			if (a_geometry == nullptr)
			{
				return false;
			}
			auto* property =
				a_geometry->GetGeometryRuntimeData().shaderProperty.get();
			return property != nullptr &&
			       netimmerse_cast<RE::BSLightingShaderProperty*>(property) != nullptr;
		}

		bool IsOpaqueLightingShape(
			RE::BSGeometry* a_geometry,
			std::string_view& a_reason)
		{
			if (!HasLightingShader(a_geometry))
			{
				a_reason = "missing_lighting_shader";
				return false;
			}
			const auto& runtime = a_geometry->GetGeometryRuntimeData();
			if (auto* alpha = runtime.alphaProperty.get(); alpha != nullptr)
			{
				const auto flags = static_cast<std::uint32_t>(alpha->alphaFlags);
				if ((flags & kAlphaBlend) != 0 || (flags & kAlphaTest) != 0)
				{
					a_reason = "alpha_blend_or_test";
					return false;
				}
			}
			auto* shader = netimmerse_cast<RE::BSLightingShaderProperty*>(
				runtime.shaderProperty.get());
			if (shader == nullptr || shader->QMaterialAlpha() < 0.999F)
			{
				a_reason = "material_not_opaque";
				return false;
			}
			if (auto* material = shader->GetBaseMaterial();
			    material != nullptr &&
			    material->GetFeature() ==
				    RE::BSShaderMaterial::Feature::kFaceGenRGBTint)
			{
				a_reason = "skin_tint_surface";
				return false;
			}
			return true;
		}

		bool EqualsAsciiInsensitive(
			const std::string_view a_lhs,
			const std::string_view a_rhs) noexcept
		{
			if (a_lhs.size() != a_rhs.size())
			{
				return false;
			}
			for (std::size_t index = 0; index < a_lhs.size(); ++index)
			{
				const auto left = std::tolower(
					static_cast<unsigned char>(a_lhs[index]));
				const auto right = std::tolower(
					static_cast<unsigned char>(a_rhs[index]));
				if (left != right)
				{
					return false;
				}
			}
			return true;
		}

		bool ContainsAsciiInsensitive(
			const std::string_view a_value,
			const std::string_view a_needle) noexcept
		{
			if (a_needle.empty() || a_needle.size() > a_value.size())
			{
				return false;
			}
			for (std::size_t offset = 0;
			     offset + a_needle.size() <= a_value.size();
			     ++offset)
			{
				if (EqualsAsciiInsensitive(
						a_value.substr(offset, a_needle.size()),
						a_needle))
				{
					return true;
				}
			}
			return false;
		}

		enum class FootBoneKind : std::uint8_t
		{
			none,
			foot,
			toe
		};

		[[nodiscard]] FootBoneKind ClassifyFootBone(
			const std::string_view a_name) noexcept
		{
			if (ContainsAsciiInsensitive(a_name, "toe"))
			{
				return FootBoneKind::toe;
			}
			// Foot IK controls are not an anatomical foot-weight baseline.
			if (ContainsAsciiInsensitive(a_name, "footik") ||
			    ContainsAsciiInsensitive(a_name, "ikfoot"))
			{
				return FootBoneKind::none;
			}
			if (ContainsAsciiInsensitive(a_name, "foot"))
			{
				return FootBoneKind::foot;
			}
			return FootBoneKind::none;
		}

		bool CaptureFootWeights(
			const RE::NiSkinInstance* a_skin,
			const RE::NiSkinPartition::Partition& a_partition,
			const std::uint32_t a_vertexCount,
			const std::uint32_t a_totalVertexCount,
			std::vector<float>& a_footWeights,
			std::vector<float>& a_toeWeights)
		{
			a_footWeights.assign(a_vertexCount, 0.0F);
			a_toeWeights.assign(a_vertexCount, 0.0F);
			if (a_skin == nullptr ||
			    a_skin->skinData == nullptr ||
			    a_skin->bones == nullptr)
			{
				return false;
			}
			const auto* skinData = a_skin->skinData.get();
			const auto boneCount = skinData->GetBoneCount();
			const auto partitionVertexCount =
				std::max(a_vertexCount, a_totalVertexCount);
			std::vector<float> globalFoot(partitionVertexCount, 0.0F);
			std::vector<float> globalToe(partitionVertexCount, 0.0F);
			for (std::uint32_t boneIndex = 0;
			     boneIndex < boneCount;
			     ++boneIndex)
			{
				const auto* bone = a_skin->bones[boneIndex];
				const auto kind =
					bone != nullptr ?
					ClassifyFootBone(bone->name.c_str()) :
					FootBoneKind::none;
				if (kind == FootBoneKind::none)
				{
					continue;
				}
				const auto* entries =
					skinData->GetBoneDataBoneVertData(boneIndex);
				const auto entryCount =
					skinData->GetBoneDataVerts(boneIndex);
				if (entries == nullptr || entryCount == 0)
				{
					continue;
				}
				for (std::uint32_t entryIndex = 0;
				     entryIndex < entryCount;
				     ++entryIndex)
				{
					const auto& entry = entries[entryIndex];
					const auto vertex =
						static_cast<std::size_t>(entry.vert);
					if (vertex >= partitionVertexCount ||
					    !std::isfinite(entry.weight) ||
					    entry.weight <= 0.0F)
					{
						continue;
					}
					auto& destination =
						kind == FootBoneKind::toe ?
						globalToe :
						globalFoot;
					destination[vertex] += entry.weight;
				}
			}
			for (std::uint32_t local = 0;
			     local < a_vertexCount;
			     ++local)
			{
				const auto global =
					a_partition.vertexMap != nullptr ?
					static_cast<std::size_t>(
						a_partition.vertexMap[local]) :
					static_cast<std::size_t>(local);
				if (global < partitionVertexCount)
				{
					a_footWeights[local] = globalFoot[global];
					a_toeWeights[local] = globalToe[global];
				}
			}
			return true;
		}

		RE::BSGeometry* FindGeometry(
			RE::NiAVObject* a_root,
			const std::string_view a_shapeName)
		{
			if (a_root == nullptr)
			{
				return nullptr;
			}
			RE::BSGeometry* found = nullptr;
			RE::BSVisit::TraverseScenegraphGeometries(
				a_root,
				[&](RE::BSGeometry* a_geometry) {
					if (a_geometry == nullptr ||
					    a_geometry->GetFlags().any(RE::NiAVObject::Flag::kHidden))
					{
						return RE::BSVisit::BSVisitControl::kContinue;
					}
					if (std::string_view{ a_geometry->name.c_str() } == a_shapeName)
					{
						found = a_geometry;
						return RE::BSVisit::BSVisitControl::kStop;
					}
					return RE::BSVisit::BSVisitControl::kContinue;
				});
			return found;
		}

		const RE::BIPOBJECT* FindCurrentStockingObject(
			RE::BipedAnim& a_biped,
			const Snapshot& a_snapshot)
		{
			constexpr std::array slots{
				RE::BIPED_OBJECTS::kCalves,
				RE::BIPED_OBJECTS::kModMisc1
			};
			const RE::BIPOBJECT* fallback = nullptr;
			for (const auto slot : slots)
			{
				const auto& object = a_biped.objects[slot];
				if (object.item == nullptr || object.partClone == nullptr)
				{
					continue;
				}
				if (fallback != nullptr && object.item == fallback->item)
				{
					continue;
				}
				if (!a_snapshot.stockingEditorId.empty())
				{
					const char* editorId = object.item->GetFormEditorID();
					if (editorId != nullptr &&
					    a_snapshot.stockingEditorId == editorId)
					{
						return &object;
					}
				}
				if (fallback != nullptr)
				{
					fallback = nullptr;
					break;
				}
				fallback = &object;
			}
			return fallback;
		}

		bool CaptureGeometryFromPointer(
			RE::BSGeometry* a_geometry,
			const GeometryRole a_role,
			CapturedGeometry& a_out,
			std::string& a_reason,
			RE::NiSkinPartition* a_partitionOverride = nullptr)
		{
			if (a_geometry == nullptr)
			{
				a_reason = "shape_null";
				return false;
			}
			if (a_role == GeometryRole::shoeShell)
			{
				std::string_view materialReason;
				if (!IsOpaqueLightingShape(a_geometry, materialReason))
				{
					a_reason = std::string{ materialReason };
					return false;
				}
			}
			else if (a_role == GeometryRole::stocking &&
			         !HasLightingShader(a_geometry))
			{
				a_reason = "stocking_missing_lighting_shader";
				return false;
			}

			auto& runtime = a_geometry->GetGeometryRuntimeData();
			auto* skin = runtime.skinInstance.get();
			auto* partition =
				a_partitionOverride != nullptr ?
					a_partitionOverride :
					(skin != nullptr ? skin->skinPartition.get() : nullptr);
			if (skin == nullptr || partition == nullptr)
			{
				a_reason = "shape_not_skinned";
				return false;
			}
			if (partition->numPartitions != 1)
			{
				a_reason = "requires_single_skin_partition";
				return false;
			}
			auto& part = partition->partitions[0];
			auto* buffers = part.buffData;
			if (buffers == nullptr ||
			    buffers->rawVertexData == nullptr ||
			    buffers->rawIndexData == nullptr)
			{
				a_reason = "missing_cpu_mesh_data";
				return false;
			}
			if (part.strips != 0)
			{
				a_reason = "indexed_strips_not_supported";
				return false;
			}
			if (part.triangles == 0 ||
			    part.triangles > kMaxRuntimeTriangles)
			{
				a_reason = "unsafe_triangle_count";
				return false;
			}

			const std::uint32_t stride = buffers->vertexDesc.GetSize();
			if (stride < 6U || stride > 256U)
			{
				a_reason = "unsafe_vertex_stride";
				return false;
			}
			std::uint32_t maxIndex = 0;
			for (std::uint32_t index = 0;
			     index < static_cast<std::uint32_t>(part.triangles) * 3U;
			     ++index)
			{
				maxIndex = std::max<std::uint32_t>(
					maxIndex,
					buffers->rawIndexData[index]);
			}
			std::uint32_t vertexCount = partition->vertexCount;
			if (part.vertices > 0 &&
			    maxIndex < part.vertices &&
			    part.vertices < vertexCount)
			{
				vertexCount = part.vertices;
			}
			if (vertexCount == 0 ||
			    vertexCount > kMaxRuntimeVertices ||
			    maxIndex >= vertexCount)
			{
				a_reason = "unsafe_vertex_count_or_index";
				return false;
			}

			const bool flagFullPrecision =
				buffers->vertexDesc.HasFlag(RE::BSGraphics::Vertex::VF_FULLPREC);
			bool positionsFullPrecision = flagFullPrecision;
			auto vertices = VertexCodec::DecodePositions(
				buffers->rawVertexData,
				vertexCount,
				stride,
				flagFullPrecision);
			if (!IsPlausibleExtent(Extent(vertices)))
			{
				vertices = VertexCodec::DecodePositions(
					buffers->rawVertexData,
					vertexCount,
					stride,
					!flagFullPrecision);
				positionsFullPrecision = !flagFullPrecision;
				if (!IsPlausibleExtent(Extent(vertices)))
				{
					a_reason = "vertex_positions_unreadable";
					return false;
				}
			}

			std::vector<std::array<std::uint32_t, 3>> triangles;
			triangles.reserve(part.triangles);
			for (std::uint32_t triangle = 0; triangle < part.triangles; ++triangle)
			{
				const auto offset = triangle * 3U;
				triangles.push_back({
					buffers->rawIndexData[offset],
					buffers->rawIndexData[offset + 1U],
					buffers->rawIndexData[offset + 2U]
				});
			}
			std::vector<float> footWeights;
			std::vector<float> toeWeights;
			CaptureFootWeights(
				skin,
				part,
				vertexCount,
				partition->vertexCount,
				footWeights,
				toeWeights);

			a_out.vertices = std::move(vertices);
			a_out.triangles = std::move(triangles);
			a_out.footWeights = std::move(footWeights);
			a_out.toeWeights = std::move(toeWeights);
			a_out.geometry.reset(a_geometry);
			a_out.skin.reset(skin);
			a_out.partition.reset(partition);
			a_out.shapeName = a_geometry->name.c_str();
			a_out.vertexStride = stride;
			a_out.vertexCount = vertexCount;
			a_out.partitionCount = partition->numPartitions;
			a_out.positionsFullPrecision = positionsFullPrecision;
			return true;
		}

		bool CaptureGeometry(
			RE::NiAVObject* a_root,
			const std::string_view a_shapeName,
			const bool a_isShoe,
			CapturedGeometry& a_out,
			std::string& a_reason)
		{
			auto* geometry = FindGeometry(a_root, a_shapeName);
			if (geometry == nullptr)
			{
				a_reason = "shape_not_found";
				return false;
			}
			return CaptureGeometryFromPointer(
				geometry,
				a_isShoe ? GeometryRole::shoeShell : GeometryRole::stocking,
				a_out,
				a_reason);
		}

		std::vector<CapturedGeometry> CaptureAllStockingGeometries(
			RE::NiAVObject* a_root,
			const std::span<
				const std::pair<
					RE::BSGeometry*,
					RE::NiSkinPartition*>> a_partitionOverrides = {},
			const std::unordered_map<
				RE::BSGeometry*,
				ShapeFit::GeometrySource>* a_inputStatuses = nullptr)
		{
			std::vector<CapturedGeometry> result;
			if (a_root == nullptr)
			{
				return result;
			}
			std::unordered_set<RE::BSGeometry*> seen;
			RE::BSVisit::TraverseScenegraphGeometries(
				a_root,
				[&](RE::BSGeometry* a_geometry) {
					if (a_geometry == nullptr ||
					    !seen.insert(a_geometry).second ||
					    a_geometry->GetFlags().any(RE::NiAVObject::Flag::kHidden))
					{
						return RE::BSVisit::BSVisitControl::kContinue;
					}
					CapturedGeometry captured;
					std::string reason;
					RE::NiSkinPartition* partitionOverride = nullptr;
					for (const auto& [geometry, partition] :
					     a_partitionOverrides)
					{
						if (geometry == a_geometry)
						{
							partitionOverride = partition;
							break;
						}
					}
					if (CaptureGeometryFromPointer(
							a_geometry,
							GeometryRole::stocking,
							captured,
							reason,
							partitionOverride))
					{
						result.push_back(std::move(captured));
						if (a_inputStatuses != nullptr)
						{
							if (const auto status =
									a_inputStatuses->find(
										a_geometry);
								status != a_inputStatuses->end())
							{
								result.back().inputStatus =
									status->second;
							}
						}
					}
					else
					{
						logger::debug(
							"[UnknownShoeClipping] stocking shape '{}' skipped: {}",
							a_geometry->name.c_str(),
							reason);
					}
					return RE::BSVisit::BSVisitControl::kContinue;
				});
			return result;
		}

		OptionalGeometryCapture CaptureAllShoeGeometries(
			RE::NiAVObject* a_root)
		{
			OptionalGeometryCapture result;
			if (a_root == nullptr)
			{
				result.reason = "shoe_root_missing";
				return result;
			}
			std::vector<std::string> shapeNames;
			std::unordered_set<RE::BSGeometry*> seen;
			RE::BSVisit::TraverseScenegraphGeometries(
				a_root,
				[&](RE::BSGeometry* a_geometry) {
					if (a_geometry == nullptr ||
					    !seen.insert(a_geometry).second ||
					    a_geometry->GetFlags().any(RE::NiAVObject::Flag::kHidden))
					{
						return RE::BSVisit::BSVisitControl::kContinue;
					}
					CapturedGeometry shape;
					std::string reason;
					if (!CaptureGeometryFromPointer(
							a_geometry,
							GeometryRole::shoeShell,
							shape,
							reason))
					{
						logger::debug(
							"[UnknownShoeClipping] shoe shape '{}' skipped: {}",
							a_geometry->name.c_str(),
							reason);
						return RE::BSVisit::BSVisitControl::kContinue;
					}
					const auto offset =
						static_cast<std::uint32_t>(
							result.geometry.vertices.size());
					result.geometry.vertices.insert(
						result.geometry.vertices.end(),
						shape.vertices.begin(),
						shape.vertices.end());
					for (auto triangle : shape.triangles)
					{
						triangle[0] += offset;
						triangle[1] += offset;
						triangle[2] += offset;
						result.geometry.triangles.push_back(triangle);
					}
					shapeNames.push_back(std::move(shape.shapeName));
					return RE::BSVisit::BSVisitControl::kContinue;
				});
			if (result.geometry.vertices.empty() || shapeNames.empty())
			{
				result.geometry = {};
				result.reason =
					"no_opaque_single_partition_lighting_shapes";
				return result;
			}
			result.geometry.shapeName.clear();
			for (std::size_t index = 0; index < shapeNames.size(); ++index)
			{
				if (index != 0)
				{
					result.geometry.shapeName += "+";
				}
				result.geometry.shapeName += shapeNames[index];
			}
			result.available = true;
			return result;
		}

		bool CaptureFootGeometryFromPointer(
			RE::BSGeometry* a_geometry,
			CapturedFeetGeometry& a_out,
			std::string& a_reason)
		{
			if (a_geometry == nullptr)
			{
				a_reason = "feet_shape_null";
				return false;
			}
			auto* skin =
				a_geometry->GetGeometryRuntimeData().skinInstance.get();
			auto* partitions =
				skin != nullptr ? skin->skinPartition.get() : nullptr;
			if (skin == nullptr || partitions == nullptr ||
			    partitions->numPartitions == 0 ||
			    partitions->numPartitions > 32)
			{
				a_reason = "feet_skin_partition_unavailable";
				return false;
			}
			CapturedFeetGeometry result;
			std::string lastPartitionReason;
			for (std::uint32_t partitionIndex = 0;
			     partitionIndex < partitions->numPartitions;
			     ++partitionIndex)
			{
				auto& part = partitions->partitions[partitionIndex];
				auto* buffers = part.buffData;
				if (buffers == nullptr ||
				    buffers->rawVertexData == nullptr ||
				    buffers->rawIndexData == nullptr)
				{
					lastPartitionReason = "feet_missing_cpu_mesh_data";
					continue;
				}
				if (part.strips != 0)
				{
					lastPartitionReason = "feet_indexed_strips_not_supported";
					continue;
				}
				if (part.triangles == 0 ||
				    part.triangles > kMaxRuntimeTriangles)
				{
					lastPartitionReason = "feet_unsafe_triangle_count";
					continue;
				}
				const auto stride = buffers->vertexDesc.GetSize();
				if (stride < 6U || stride > 256U)
				{
					lastPartitionReason = "feet_unsafe_vertex_stride";
					continue;
				}
				std::uint32_t maxIndex = 0;
				for (std::uint32_t index = 0;
				     index <
				     static_cast<std::uint32_t>(part.triangles) *
				         3U;
				     ++index)
				{
					maxIndex = std::max<std::uint32_t>(
						maxIndex,
						buffers->rawIndexData[index]);
				}
				std::uint32_t vertexCount =
					partitions->vertexCount;
				if (part.vertices > 0 &&
				    maxIndex < part.vertices &&
				    part.vertices < vertexCount)
				{
					vertexCount = part.vertices;
				}
				if (vertexCount == 0 ||
				    vertexCount > kMaxRuntimeVertices ||
				    maxIndex >= vertexCount)
				{
					lastPartitionReason =
						"feet_unsafe_vertex_count_or_index";
					continue;
				}

				const bool flagFullPrecision =
					buffers->vertexDesc.HasFlag(
						RE::BSGraphics::Vertex::VF_FULLPREC);
				bool positionsFullPrecision = flagFullPrecision;
				auto vertices = DecodePositions(
					buffers->rawVertexData,
					vertexCount,
					stride,
					flagFullPrecision);
				if (!IsPlausibleExtent(Extent(vertices)))
				{
					vertices = DecodePositions(
						buffers->rawVertexData,
						vertexCount,
						stride,
						!flagFullPrecision);
					positionsFullPrecision = !flagFullPrecision;
					if (!IsPlausibleExtent(Extent(vertices)))
					{
						lastPartitionReason =
							"feet_vertex_positions_unreadable";
						continue;
					}
				}
				(void)positionsFullPrecision;
				std::vector<float> footWeights;
				std::vector<float> toeWeights;
				CaptureFootWeights(
					skin,
					part,
					vertexCount,
					partitions->vertexCount,
					footWeights,
					toeWeights);

				const auto vertexOffset =
					static_cast<std::uint32_t>(
						result.vertices.size());
				result.vertices.insert(
					result.vertices.end(),
					vertices.begin(),
					vertices.end());
				result.footWeights.insert(
					result.footWeights.end(),
					footWeights.begin(),
					footWeights.end());
				result.toeWeights.insert(
					result.toeWeights.end(),
					toeWeights.begin(),
					toeWeights.end());
				for (std::uint32_t triangle = 0;
				     triangle < part.triangles;
				     ++triangle)
				{
					const auto offset = triangle * 3U;
					result.triangles.push_back({
						buffers->rawIndexData[offset] +
							vertexOffset,
						buffers->rawIndexData[offset + 1U] +
							vertexOffset,
						buffers->rawIndexData[offset + 2U] +
							vertexOffset
					});
				}
				++result.partitionCount;
			}
			if (result.vertices.empty() || result.triangles.empty())
			{
				a_reason =
					lastPartitionReason.empty() ?
					"feet_shape_not_capturable" :
					lastPartitionReason;
				return false;
			}
			result.shapeName = a_geometry->name.c_str();
			result.available = true;
			a_out = std::move(result);
			return true;
		}

		bool CaptureTargetFeetGeometries(
			RE::NiAVObject* a_root,
			CapturedFeetGeometry& a_combined,
			std::string& a_reason)
		{
			if (a_root == nullptr)
			{
				a_reason = "shoe_root_missing";
				return false;
			}
			struct Candidate
			{
				CapturedFeetGeometry geometry;
				float minimumX{};
				float maximumX{};
				std::size_t weightedVertices{};
				bool bilateral{};
			};
			std::vector<Candidate> candidates;
			std::unordered_set<RE::BSGeometry*> seen;
			RE::BSVisit::TraverseScenegraphGeometries(
				a_root,
				[&](RE::BSGeometry* a_geometry) {
					if (a_geometry == nullptr ||
					    !seen.insert(a_geometry).second ||
					    a_geometry->GetFlags().any(
							RE::NiAVObject::Flag::kHidden) ||
					    !EqualsAsciiInsensitive(
							a_geometry->name.c_str(),
							"Feet"))
					{
						return RE::BSVisit::BSVisitControl::kContinue;
					}
					Candidate candidate;
					if (!CaptureFootGeometryFromPointer(
							a_geometry,
							candidate.geometry,
							a_reason))
					{
						logger::debug(
							"[UnknownShoeShapeFit] Feet '{}' skipped: {}",
							a_geometry->name.c_str(),
							a_reason);
						return RE::BSVisit::BSVisitControl::kContinue;
					}
					candidate.minimumX =
						candidate.geometry.vertices.front().x;
					candidate.maximumX = candidate.minimumX;
					for (std::size_t index = 0;
					     index <
					     candidate.geometry.vertices.size();
					     ++index)
					{
						const auto& vertex =
							candidate.geometry.vertices[index];
						candidate.minimumX =
							std::min(candidate.minimumX, vertex.x);
						candidate.maximumX =
							std::max(candidate.maximumX, vertex.x);
						if (candidate.geometry.footWeights[index] +
							    candidate.geometry.toeWeights[index] >
							1.0e-4F)
						{
							++candidate.weightedVertices;
						}
					}
					candidate.bilateral =
						candidate.minimumX < -0.25F &&
						candidate.maximumX > 0.25F;
					candidates.push_back(std::move(candidate));
					return RE::BSVisit::BSVisitControl::kContinue;
				});
			if (candidates.empty())
			{
				a_reason =
					a_reason.empty() ?
					"feet_shape_not_available" :
					a_reason;
				return false;
			}

			std::vector<const Candidate*> selected;
			std::vector<const Candidate*> bilateral;
			const Candidate* negative{};
			const Candidate* positive{};
			const Candidate* centered{};
			for (const auto& candidate : candidates)
			{
				if (candidate.bilateral)
				{
					bilateral.push_back(&candidate);
				}
				else if (candidate.maximumX < 0.0F)
				{
					if (negative != nullptr)
					{
						a_reason = "feet_ambiguous_variants";
						return false;
					}
					negative = &candidate;
				}
				else if (candidate.minimumX > 0.0F)
				{
					if (positive != nullptr)
					{
						a_reason = "feet_ambiguous_variants";
						return false;
					}
					positive = &candidate;
				}
				else
				{
					if (centered != nullptr)
					{
						a_reason = "feet_ambiguous_variants";
						return false;
					}
					centered = &candidate;
				}
			}
			if (bilateral.size() > 1)
			{
				a_reason = "feet_ambiguous_variants";
				return false;
			}
			if (bilateral.size() == 1)
			{
				selected.push_back(bilateral.front());
			}
			else if (negative != nullptr || positive != nullptr)
			{
				if (negative != nullptr)
				{
					selected.push_back(negative);
				}
				if (positive != nullptr)
				{
					selected.push_back(positive);
				}
			}
			else if (centered != nullptr)
			{
				selected.push_back(centered);
			}
			if (selected.empty())
			{
				a_reason = "feet_variant_selection_unavailable";
				return false;
			}

			CapturedFeetGeometry combined;
			for (const auto* candidate : selected)
			{
				const auto vertexOffset =
					static_cast<std::uint32_t>(
						combined.vertices.size());
				combined.vertices.insert(
					combined.vertices.end(),
					candidate->geometry.vertices.begin(),
					candidate->geometry.vertices.end());
				combined.footWeights.insert(
					combined.footWeights.end(),
					candidate->geometry.footWeights.begin(),
					candidate->geometry.footWeights.end());
				combined.toeWeights.insert(
					combined.toeWeights.end(),
					candidate->geometry.toeWeights.begin(),
					candidate->geometry.toeWeights.end());
				for (auto triangle :
				     candidate->geometry.triangles)
				{
					triangle[0] += vertexOffset;
					triangle[1] += vertexOffset;
					triangle[2] += vertexOffset;
					combined.triangles.push_back(triangle);
				}
				combined.partitionCount +=
					candidate->geometry.partitionCount;
			}
			combined.shapeName = "Feet";
			combined.available = true;
			a_combined = std::move(combined);
			return true;
		}

		bool CapturePlayerReferenceFeet(
			CapturedFeetGeometry& a_out,
			std::string& a_reason)
		{
			static constexpr std::array<
				std::string_view,
				4>
				kReferenceModels{
					"actors\\character\\character assets\\femalefeet_1.nif",
					"actors\\character\\character assets\\femalefeet_0.nif",
					"meshes\\actors\\character\\character assets\\femalefeet_1.nif",
					"meshes\\actors\\character\\character assets\\femalefeet_0.nif"
				};

			RE::BSModelDB::DBTraits::ArgsType args;
			for (const auto path : kReferenceModels)
			{
				RE::NiPointer<RE::NiNode> root;
				const auto error = RE::BSModelDB::Demand(
					std::string{ path }.c_str(),
					root,
					args);
				if (!root)
				{
					a_reason = std::format(
						"reference_model_unavailable({})",
						static_cast<int>(error));
					continue;
				}
				if (CaptureTargetFeetGeometries(
						root.get(),
						a_out,
						a_reason))
				{
					logger::debug(
						"[UnknownShoeShapeFit] loaded player reference Feet C path='{}' vertices={} triangles={}",
						path,
						a_out.vertices.size(),
						a_out.triangles.size());
					return true;
				}
			}
			if (a_reason.empty())
			{
				a_reason = "reference_feet_not_captured";
			}
			return false;
		}

		struct FootReferenceSlice
		{
			std::vector<std::uint32_t> vertexIndices;
			std::vector<std::array<std::uint32_t, 3>> triangles;
			std::uint64_t topology{};
		};

		FootReferenceSlice BuildFootReferenceSlice(
			const std::span<const std::array<std::uint32_t, 3>>
				a_triangles,
			const std::span<const float> a_footWeights,
			const std::span<const float> a_toeWeights)
		{
			FootReferenceSlice result;
			if (a_footWeights.size() != a_toeWeights.size())
			{
				return result;
			}
			std::vector<std::int32_t> localIndex(
				a_footWeights.size(),
				-1);
			for (std::size_t index = 0;
			     index < a_footWeights.size();
			     ++index)
			{
				const float foot = a_footWeights[index];
				const float toe = a_toeWeights[index];
				if (!std::isfinite(foot) ||
				    !std::isfinite(toe) ||
				    foot + toe <= 1.0e-4F)
				{
					continue;
				}
				localIndex[index] =
					static_cast<std::int32_t>(
						result.vertexIndices.size());
				result.vertexIndices.push_back(
					static_cast<std::uint32_t>(index));
			}
			for (const auto& triangle : a_triangles)
			{
				if (triangle[0] >= localIndex.size() ||
				    triangle[1] >= localIndex.size() ||
				    triangle[2] >= localIndex.size())
				{
					continue;
				}
				const auto localA = localIndex[triangle[0]];
				const auto localB = localIndex[triangle[1]];
				const auto localC = localIndex[triangle[2]];
				if (localA < 0 || localB < 0 || localC < 0)
				{
					continue;
				}
				result.triangles.push_back({
					static_cast<std::uint32_t>(localA),
					static_cast<std::uint32_t>(localB),
					static_cast<std::uint32_t>(localC)
				});
			}
			if (!result.vertexIndices.empty() &&
			    !result.triangles.empty())
			{
				result.topology = TopologySignature(
					result.vertexIndices.size(),
					result.triangles);
			}
			return result;
		}

		struct CachedFlatFootReference
		{
			std::vector<std::array<std::uint32_t, 3>> triangles;
			std::vector<Vec3> flatVertices;
			std::vector<float> footWeights;
			std::vector<float> toeWeights;
			std::string sourceStockingKey;
			std::string sourceShapeName;
		};

		[[nodiscard]] bool FootReferenceMatches(
			const CachedFlatFootReference& a_cached,
			const FootReferenceSlice& a_slice,
			const std::span<const float> a_footWeights,
			const std::span<const float> a_toeWeights)
		{
			constexpr float kMaximumWeightDifference = 0.001F;
			if (a_cached.flatVertices.size() !=
			        a_slice.vertexIndices.size() ||
			    a_cached.footWeights.size() !=
			        a_slice.vertexIndices.size() ||
			    a_cached.toeWeights.size() !=
			        a_slice.vertexIndices.size() ||
			    !std::ranges::equal(
					a_cached.triangles,
					a_slice.triangles))
			{
				return false;
			}
			for (std::size_t local = 0;
			     local < a_slice.vertexIndices.size();
			     ++local)
			{
				const auto global = a_slice.vertexIndices[local];
				if (std::abs(
						a_cached.footWeights[local] -
						a_footWeights[global]) >
						kMaximumWeightDifference ||
				    std::abs(
						a_cached.toeWeights[local] -
						a_toeWeights[global]) >
						kMaximumWeightDifference)
				{
					return false;
				}
			}
			return true;
		}

		static std::vector<Vec3> BuildSmoothNormals(
			const std::span<const Vec3> a_vertices,
			const std::span<
				const std::array<std::uint32_t, 3>> a_triangles)
		{
			std::vector<Vec3> result(a_vertices.size(), Vec3{});
			for (const auto& triangle : a_triangles)
			{
				const auto& v0 = a_vertices[triangle[0]];
				const auto& v1 = a_vertices[triangle[1]];
				const auto& v2 = a_vertices[triangle[2]];
				const auto normal = Cross(
					Subtract(v1, v0),
					Subtract(v2, v0));
				for (const auto index : triangle)
				{
					result[index].x += normal.x;
					result[index].y += normal.y;
					result[index].z += normal.z;
				}
			}
			for (auto& normal : result)
			{
				const float length = std::sqrt(
					normal.x * normal.x +
					normal.y * normal.y +
					normal.z * normal.z);
				if (length > 1.0e-12F)
				{
					normal.x /= length;
					normal.y /= length;
					normal.z /= length;
				}
			}
			return result;
		}

		static void ApplyLocalShapeFitClearance(
			const MeshView& a_stocking,
			const MeshView& a_shoeSurface,
			const PlannerConfig& a_plannerConfig,
			const ShapeFit::ShapeFitConfig& a_fitConfig,
			ShapeFit::ShapeFitResult& a_fit)
		{
			if (a_fit.status != ShapeFit::ShapeFitStatus::planned ||
			    a_fit.vertices.size() !=
			        a_stocking.vertices.size() ||
			    a_shoeSurface.vertices.empty() ||
			    a_shoeSurface.triangles.empty())
			{
				return;
			}
			const auto plannedFit = a_fit;
			const auto originalNormals = BuildSmoothNormals(
				a_stocking.vertices,
				a_stocking.triangles);
			std::vector<Vec3> resolved(
				a_stocking.vertices.begin(),
				a_stocking.vertices.end());
			std::vector<std::uint8_t> pending(
				a_stocking.vertices.size(),
				0);
			std::size_t pendingCount = 0;
			for (std::size_t index = 0;
			     index < a_fit.vertices.size();
			     ++index)
			{
				const auto& original = a_stocking.vertices[index];
				const auto& fitted = a_fit.vertices[index];
				if (original.x != fitted.x ||
				    original.y != fitted.y ||
				    original.z != fitted.z)
				{
					pending[index] = 1;
					++pendingCount;
				}
			}
			if (pendingCount == 0)
			{
				return;
			}

			std::size_t clearanceFixes = 0;
			constexpr std::array scales{ 1.0F, 0.5F, 0.25F };
			for (const auto scale : scales)
			{
				std::vector<Vec3> trial = resolved;
				for (std::size_t index = 0;
				     index < trial.size();
				     ++index)
				{
					if (!pending[index])
					{
						continue;
					}
					const auto& original =
						a_stocking.vertices[index];
					const auto& fitted =
						a_fit.vertices[index];
					trial[index] = {
						original.x +
							(fitted.x - original.x) * scale,
						original.y +
							(fitted.y - original.y) * scale,
						original.z +
							(fitted.z - original.z) * scale
					};
				}
				const auto trialNormals = BuildSmoothNormals(
					trial,
					a_stocking.triangles);
				const MeshView originalView{
					.vertices = a_stocking.vertices,
					.normals = originalNormals,
					.triangles = a_stocking.triangles,
					.eligibleVertices = {}
				};
				const MeshView trialView{
					.vertices = trial,
					.normals = trialNormals,
					.triangles = a_stocking.triangles,
					.eligibleVertices = pending
				};
				const auto penetrations =
					FindShapeFitShoePenetrations(
						originalView,
						trialView,
						a_shoeSurface,
						a_plannerConfig);
				std::vector<std::uint8_t> blocked(
					a_stocking.vertices.size(),
					0);
				for (const auto vertex :
				     penetrations.vertices)
				{
					if (vertex < blocked.size())
					{
						blocked[vertex] = 1;
					}
				}
				for (const auto triangleIndex :
				     penetrations.triangles)
				{
					if (triangleIndex >=
					    a_stocking.triangles.size())
					{
						continue;
					}
					for (const auto vertex :
					     a_stocking.triangles[triangleIndex])
					{
						blocked[vertex] = 1;
					}
				}
				for (std::size_t index = 0;
				     index < pending.size();
				     ++index)
				{
					if (!pending[index] ||
					    blocked[index])
					{
						continue;
					}
					resolved[index] = trial[index];
					pending[index] = 0;
					if (scale < 1.0F)
					{
						++clearanceFixes;
					}
				}
			}

			const auto constraints =
				ShapeFit::ApplyLocalShapeFitConstraints(
					a_stocking,
					a_fitConfig,
					resolved);
			a_fit.stats.flippedTriangles =
				constraints.flippedTriangles;
			a_fit.stats.minimumEdgeRatio =
				constraints.minimumEdgeRatio;
			a_fit.stats.maximumEdgeRatio =
				constraints.maximumEdgeRatio;
			a_fit.stats.localFallbackVertices +=
				constraints.localFallbackVertices;
			if (!constraints.valid)
			{
				a_fit = plannedFit;
				a_fit.reason =
					"local_clearance_skipped_constraints";
				return;
			}

			a_fit.vertices = std::move(resolved);
			a_fit.normals = BuildSmoothNormals(
				a_fit.vertices,
				a_stocking.triangles);
			a_fit.stats.movedVertices = 0;
			a_fit.stats.pushedVertices = 0;
			a_fit.stats.pulledVertices = 0;
			a_fit.stats.maxPushObserved = 0.0F;
			a_fit.stats.maxPullObserved = 0.0F;
			a_fit.stats.clearanceFixes = clearanceFixes;
			for (std::size_t index = 0;
			     index < a_fit.vertices.size();
			     ++index)
			{
				const float dx =
					a_fit.vertices[index].x -
					a_stocking.vertices[index].x;
				const float dy =
					a_fit.vertices[index].y -
					a_stocking.vertices[index].y;
				const float dz =
					a_fit.vertices[index].z -
					a_stocking.vertices[index].z;
				const float magnitude =
					std::sqrt(dx * dx + dy * dy + dz * dz);
				if (magnitude <= 1.0e-8F)
				{
					continue;
				}
				++a_fit.stats.movedVertices;
				const auto& normal = originalNormals[index];
				if (dx * normal.x + dy * normal.y +
					    dz * normal.z >=
				    0.0F)
				{
					++a_fit.stats.pushedVertices;
					a_fit.stats.maxPushObserved = std::max(
						a_fit.stats.maxPushObserved,
						magnitude);
				}
				else
				{
					++a_fit.stats.pulledVertices;
					a_fit.stats.maxPullObserved = std::max(
						a_fit.stats.maxPullObserved,
						magnitude);
				}
			}
			if (a_fit.stats.movedVertices == 0)
			{
				a_fit = plannedFit;
				a_fit.reason =
					"local_clearance_skipped_zero_displacement";
			}
		}

		bool UploadBufferLocked(
			REX::W32::ID3D11Buffer* a_buffer,
			const void* a_data,
			const std::uint32_t a_size)
		{
			auto* buffer = reinterpret_cast<::ID3D11Buffer*>(a_buffer);
			auto* device = reinterpret_cast<::ID3D11Device*>(
				RE::BSGraphics::Renderer::GetDevice());
			if (buffer == nullptr || device == nullptr)
			{
				return false;
			}
			D3D11_BUFFER_DESC description{};
			buffer->GetDesc(&description);
			if (description.ByteWidth < a_size)
			{
				return false;
			}

			::ID3D11DeviceContext* context = nullptr;
			device->GetImmediateContext(&context);
			if (context == nullptr)
			{
				return false;
			}

			bool uploaded = false;
			if (description.Usage == D3D11_USAGE_DEFAULT)
			{
				const D3D11_BOX box{ 0, 0, 0, a_size, 1, 1 };
				context->UpdateSubresource(buffer, 0, &box, a_data, 0, 0);
				uploaded = true;
			}
			else if (description.Usage == D3D11_USAGE_DYNAMIC &&
			         description.ByteWidth == a_size)
			{
				D3D11_MAPPED_SUBRESOURCE mapped{};
				if (SUCCEEDED(context->Map(
						buffer,
						0,
						D3D11_MAP_WRITE_DISCARD,
						0,
						&mapped)))
				{
					std::memcpy(mapped.pData, a_data, a_size);
					context->Unmap(buffer, 0);
					uploaded = true;
				}
			}
			context->Release();
			return uploaded;
		}

		REX::W32::ID3D11Buffer* CreateRuntimeSubdivisionBuffer(
			REX::W32::ID3D11Buffer* a_like,
			const void* a_data,
			const std::uint32_t a_size)
		{
			auto* like = reinterpret_cast<::ID3D11Buffer*>(a_like);
			auto* device = reinterpret_cast<::ID3D11Device*>(
				RE::BSGraphics::Renderer::GetDevice());
			if (like == nullptr ||
			    device == nullptr ||
			    a_data == nullptr ||
			    a_size == 0)
			{
				return nullptr;
			}
			D3D11_BUFFER_DESC description{};
			like->GetDesc(&description);
			description.ByteWidth = a_size;
			description.Usage = D3D11_USAGE_DEFAULT;
			description.CPUAccessFlags = 0;
			description.MiscFlags = 0;
			description.StructureByteStride = 0;
			const D3D11_SUBRESOURCE_DATA initial{ a_data, 0, 0 };
			::ID3D11Buffer* created = nullptr;
			if (FAILED(device->CreateBuffer(
					&description,
					&initial,
					&created)) ||
			    created == nullptr)
			{
				return nullptr;
			}
			return reinterpret_cast<REX::W32::ID3D11Buffer*>(
				created);
		}

		bool SamePartitionLayout(
			RE::NiSkinPartition* a_lhs,
			RE::NiSkinPartition* a_rhs)
		{
			if (a_lhs == nullptr ||
			    a_rhs == nullptr ||
			    a_lhs->numPartitions != a_rhs->numPartitions ||
			    a_lhs->vertexCount != a_rhs->vertexCount)
			{
				return false;
			}
			for (std::uint32_t index = 0;
			     index < a_lhs->numPartitions;
			     ++index)
			{
				auto& lhs = a_lhs->partitions[index];
				auto& rhs = a_rhs->partitions[index];
				if (lhs.triangles != rhs.triangles ||
				    lhs.vertices != rhs.vertices ||
				    lhs.vertexDesc.GetSize() != rhs.vertexDesc.GetSize() ||
				    lhs.vertexDesc.GetFlags() != rhs.vertexDesc.GetFlags() ||
				    lhs.buffData == nullptr ||
				    rhs.buffData == nullptr ||
				    lhs.buffData->rawIndexData == nullptr ||
				    rhs.buffData->rawIndexData == nullptr ||
				    lhs.buffData->rawVertexData == nullptr ||
				    rhs.buffData->rawVertexData == nullptr)
				{
					return false;
				}
			}
			return true;
		}

		bool PartitionsMatch(
			RE::NiSkinPartition* a_actual,
			RE::NiSkinPartition* a_expected)
		{
			if (!SamePartitionLayout(a_actual, a_expected))
			{
				return false;
			}
			for (std::uint32_t index = 0;
			     index < a_actual->numPartitions;
			     ++index)
			{
				auto& actual = a_actual->partitions[index];
				auto& expected = a_expected->partitions[index];
				const auto bytes = static_cast<std::size_t>(actual.triangles) *
				                   3U * sizeof(std::uint16_t);
				if (std::memcmp(
						actual.buffData->rawIndexData,
						expected.buffData->rawIndexData,
						bytes) != 0)
				{
					return false;
				}
				const auto vertexBytes =
					static_cast<std::size_t>(a_actual->vertexCount) *
					actual.buffData->vertexDesc.GetSize();
				if (std::memcmp(
						actual.buffData->rawVertexData,
						expected.buffData->rawVertexData,
						vertexBytes) != 0)
				{
					return false;
				}
			}
			return true;
		}

		class EventSink final :
			public RE::BSTEventSink<RE::TESEquipEvent>,
			public RE::BSTEventSink<SKSE::NiNodeUpdateEvent>,
			public RE::BSTEventSink<RE::TESCellFullyLoadedEvent>,
			public RE::BSTEventSink<RE::TESFastTravelEndEvent>
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
			, public RE::BSTEventSink<RE::TESCellAttachDetachEvent>
			, public RE::BSTEventSink<RE::TESObjectLoadedEvent>
			, public RE::BSTEventSink<RE::TESWaitStopEvent>
#endif
		{
		public:
			static EventSink* GetSingleton()
			{
				static EventSink singleton;
				return &singleton;
			}

			void Register()
			{
				if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton();
					holder != nullptr)
				{
					holder->AddEventSink<RE::TESEquipEvent>(this);
					holder->AddEventSink<RE::TESCellFullyLoadedEvent>(this);
					holder->AddEventSink<RE::TESFastTravelEndEvent>(this);
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
					holder->AddEventSink<RE::TESCellAttachDetachEvent>(this);
					holder->AddEventSink<RE::TESObjectLoadedEvent>(this);
					holder->AddEventSink<RE::TESWaitStopEvent>(this);
#endif
				}
				if (auto* source =
						SKSE::GetNiNodeUpdateEventSource();
				    source != nullptr)
				{
					source->AddEventSink<SKSE::NiNodeUpdateEvent>(
						this);
				}
			}

			RE::BSEventNotifyControl ProcessEvent(
				const RE::TESEquipEvent* a_event,
				RE::BSTEventSource<RE::TESEquipEvent>*) override
			{
				if (a_event == nullptr)
				{
					return RE::BSEventNotifyControl::kContinue;
				}
				if (a_event->actor != nullptr &&
				    a_event->actor->IsPlayerRef())
				{
					auto* armor =
						a_event->baseObject != 0 ?
						RE::TESForm::LookupByID<
							RE::TESObjectARMO>(
							a_event->baseObject) :
						nullptr;
					if (armor == nullptr ||
					    (!armor->HasPartOf(
							    RE::BGSBipedObjectForm::
								    BipedObjectSlot::kFeet) &&
					     !armor->HasPartOf(
							    RE::BGSBipedObjectForm::
								    BipedObjectSlot::kCalves)))
					{
						return RE::BSEventNotifyControl::kContinue;
					}
					Runtime::GetSingleton().RequestEvaluation("equip");
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(
				const SKSE::NiNodeUpdateEvent* a_event,
				RE::BSTEventSource<SKSE::NiNodeUpdateEvent>*) override
			{
				if (a_event == nullptr ||
				    a_event->reference == nullptr)
				{
					return RE::BSEventNotifyControl::kContinue;
				}
				if (a_event->reference ==
					    RE::PlayerCharacter::GetSingleton() ||
				    a_event->reference->IsPlayerRef())
				{
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
					Runtime::GetSingleton()
						.LogSceneReconstructionEvent(
							"player_node_update",
							{});
#endif
					Runtime::GetSingleton().RequestEvaluation(
						"player_node_update");
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(
				const RE::TESCellFullyLoadedEvent*,
				RE::BSTEventSource<RE::TESCellFullyLoadedEvent>*) override
			{
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
				Runtime::GetSingleton()
					.LogSceneReconstructionEvent(
						"cell_fully_loaded",
						{});
#endif
				Runtime::GetSingleton().RequestSceneChangeRecovery();
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(
				const RE::TESFastTravelEndEvent*,
				RE::BSTEventSource<RE::TESFastTravelEndEvent>*) override
			{
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
				Runtime::GetSingleton()
					.LogSceneReconstructionEvent(
						"fast_travel_end",
						{});
#endif
				Runtime::GetSingleton().RequestSceneChangeRecovery();
				return RE::BSEventNotifyControl::kContinue;
			}

#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
			RE::BSEventNotifyControl ProcessEvent(
				const RE::TESCellAttachDetachEvent* a_event,
				RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override
			{
				if (a_event != nullptr &&
				    a_event->reference != nullptr)
				{
					auto* player =
						RE::PlayerCharacter::GetSingleton();
					if (player != nullptr &&
					    (a_event->reference.get() == player ||
					     a_event->reference->IsPlayerRef()))
					{
						Runtime::GetSingleton()
							.LogSceneReconstructionEvent(
								"cell_attach_detach",
								a_event->attached ?
									"attached" :
									"detached");
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(
				const RE::TESObjectLoadedEvent* a_event,
				RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
			{
				if (a_event != nullptr && a_event->loaded)
				{
					auto* player =
						RE::PlayerCharacter::GetSingleton();
					if (player != nullptr &&
					    a_event->formID == player->GetFormID())
					{
						Runtime::GetSingleton()
							.LogSceneReconstructionEvent(
								"player_object_loaded",
								{});
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(
				const RE::TESWaitStopEvent* a_event,
				RE::BSTEventSource<RE::TESWaitStopEvent>*) override
			{
				Runtime::GetSingleton()
					.LogSceneReconstructionEvent(
						"wait_stop",
						a_event != nullptr &&
								a_event->interrupted ?
							"interrupted" :
							"completed");
				return RE::BSEventNotifyControl::kContinue;
			}
#endif

		};
	}

	struct Runtime::Impl
	{
		std::atomic_bool ready{ false };
		std::atomic_bool taskQueued{ false };
		std::atomic<int> surfaceStrength{
			kUnknownShoeClippingSurfaceStrengthDefault
		};
		std::atomic<int> toeStrength{
			kUnknownShoeClippingToeStrengthDefault
		};
		std::atomic_bool islandCleanup{ false };
		std::atomic<std::uint32_t> surfaceCurveVersion{
			static_cast<std::uint32_t>(SurfaceCurveVersion::bounded)
		};
		std::atomic_bool shapeFit{ false };
		std::atomic<int> shapeFitStrength{ kShapeFitStrengthDefault };
		std::atomic_bool shapeFitCalibrationRequested{ false };
		std::atomic<std::uint64_t>
			autoCalibrationTransaction{ 0 };
		std::atomic_bool hasNoHeelState{ false };
		std::atomic<float> noheelState{ 1.0F };
		std::atomic_bool morphPreviewActive{ false };
		std::atomic_bool morphPreviewDeferredRuntime{ false };
		std::atomic_bool geometryCacheRefresh{ true };
		std::atomic_bool geometryIdentityChanged{ false };
		std::atomic<std::uint32_t> restoreRetryAttempts{ 0 };
		std::mutex requestMutex;
		std::condition_variable dispatchCv;
		std::string requestReason;
		std::uint64_t dispatchGeneration{};
		bool dispatchStop{ false };
		std::thread dispatchThread;
		std::mutex postLoadRecoveryMutex;
		std::condition_variable postLoadRecoveryCv;
		std::uint64_t postLoadRecoverySequence{};
		std::string postLoadRecoveryFinalReason{ "post_load_final" };
		std::chrono::milliseconds postLoadRecoveryDelay{ 1500 };
		std::atomic<std::int64_t> sceneVerificationDeadlineNs{ 0 };
		bool postLoadRecoveryArmed{ false };
		bool postLoadRecoveryStop{ false };
		std::thread postLoadRecoveryThread;
		const void* cachedShoeRoot{};
		CapturedGeometry cachedShoe;
		CapturedFeetGeometry cachedReferenceFeet;
		std::string cachedReferenceFeetReason;
		std::unordered_map<
			std::string,
			std::vector<CachedFlatFootReference>>
			flatFootReferenceCache;
		bool packagedFootReferencesLoaded{ false };
		const void* cachedTargetRoot{};
		CapturedFeetGeometry cachedTarget;
		std::vector<ActivePartition> active;
		std::optional<DeferredStockingMeshBaseTransaction>
			deferredStockingMeshBases;
		std::unordered_map<
			RE::BSGeometry*,
			ShapeFit::GeometrySource>
			persistentShapeInputTrust;
		std::unordered_map<
			RE::BSGeometry*,
			ShapeFit::GeometrySource>
			currentShapeInputTrust;
		std::unordered_map<
			RE::BSGeometry*,
			PristinePartition>
			pristinePartitions;
		std::vector<
			std::pair<
				std::chrono::steady_clock::time_point,
				RE::NiPointer<RE::NiSkinPartition>>>
			retiredPartitions;
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
		std::optional<DiagnosticSessionBaseline>
			diagnosticBaseline;
		std::string diagnosticLastStartedKey;
		bool diagnosticManualFitArmed{};
#endif
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
		struct SceneReconstructionShapeState
		{
			std::string name;
			std::uintptr_t appliedGeometry{};
			std::uintptr_t appliedSkin{};
			std::uintptr_t appliedPartition{};
			std::uintptr_t previousGeometry{};
			std::uintptr_t previousSkin{};
			std::uintptr_t previousPartition{};
			bool hasPrevious{};
		};
		bool sceneReconstructionWatching{};
		std::chrono::steady_clock::time_point
			sceneReconstructionWindowEnd{};
		bool sceneReconstructionCacheHit{};
		std::vector<SceneReconstructionShapeState>
			sceneReconstructionShapes;
#endif
		std::string lastStatus;
		mutable std::mutex statusMutex;
		RuntimeStatus publishedStatus;
		ClipMaskStore maskStore;
		bool maskStoreLoaded{ false };
		mutable std::mutex painterMutex;
		std::uint64_t painterRequestSequence{};
		std::uint64_t painterLoadRequest{};
		std::uint64_t painterLoadCompleted{};
		bool painterLoadSucceeded{ false };
		std::string painterLoadMessage;
		bool painterGeometryRefreshStale{ false };
		std::string painterGeometryRefreshMessage;
		std::shared_ptr<const MaskPainterSession> painterSession;
		std::atomic_bool painterGeometryRefreshQueued{ false };
		std::atomic<std::uint64_t>
			painterGeometryRefreshPendingRequest{ 0 };
		std::uint64_t painterHintRequestSequence{};
		std::uint64_t painterHintRequest{};
		std::uint64_t painterHintCompleted{};
		bool painterHintSucceeded{ false };
		std::string painterHintMessage;
		std::vector<std::vector<std::uint32_t>>
			painterHintSuggestedHidden;
		std::uint64_t painterSaveRequestSequence{};
		std::uint64_t painterSaveRequest{};
		std::uint64_t painterSaveCompleted{};
		bool painterSaveSucceeded{ false };
		std::string painterSaveMessage;

		std::size_t CacheFlatFootReferences(
			const Snapshot& a_snapshot,
			const std::span<const CapturedGeometry> a_stockings)
		{
			if (!ShouldCaptureFlatFootReference(
				    this->hasNoHeelState.load(),
				    this->noheelState.load()))
			{
				return 0;
			}

			std::size_t cachedFlatShapes = 0;
			for (const auto& stocking : a_stockings)
			{
				if (!ShapeFit::AllowsShapeFitInput(
					    stocking.inputStatus) ||
				    !HasUsableWeightVectors(
					    stocking.footWeights,
					    stocking.toeWeights,
					    stocking.vertices.size()))
				{
					continue;
				}
				const auto slice =
					BuildFootReferenceSlice(
						stocking.triangles,
						stocking.footWeights,
						stocking.toeWeights);
				if (slice.topology == 0)
				{
					continue;
				}
				CachedFlatFootReference reference;
				reference.triangles = slice.triangles;
				reference.flatVertices.reserve(
					slice.vertexIndices.size());
				reference.footWeights.reserve(
					slice.vertexIndices.size());
				reference.toeWeights.reserve(
					slice.vertexIndices.size());
				for (const auto global :
				     slice.vertexIndices)
				{
					reference.flatVertices.push_back(
						stocking.vertices[global]);
					reference.footWeights.push_back(
						stocking.footWeights[global]);
					reference.toeWeights.push_back(
						stocking.toeWeights[global]);
				}
				reference.sourceStockingKey =
					a_snapshot.stockingKey;
				reference.sourceShapeName =
					stocking.shapeName;
				const auto key =
					BuildFlatFootReferenceBucketKey(
						a_snapshot.profileId,
						slice.topology);
				auto& bucket =
					this->flatFootReferenceCache[key];
				const auto existing =
					std::ranges::find_if(
						bucket,
						[&](const auto& a_cached) {
							return FootReferenceMatches(
								a_cached,
								slice,
								stocking.footWeights,
								stocking.toeWeights);
						});
				if (existing == bucket.end())
				{
					bucket.push_back(std::move(reference));
				}
				else
				{
					*existing = std::move(reference);
				}
				++cachedFlatShapes;
			}
			if (cachedFlatShapes != 0)
			{
				logger::debug(
					"[UnknownShoeShapeFit] cached flat foot references shapes={} profile='{}' stocking='{}' noheel={:.2f}",
					cachedFlatShapes,
					a_snapshot.profileId,
					a_snapshot.stockingKey,
					this->noheelState.load());
			}
			return cachedFlatShapes;
		}

		void LoadPackagedFlatFootReferences()
		{
			if (packagedFootReferencesLoaded)
			{
				return;
			}
			packagedFootReferencesLoaded = true;
			const auto path =
				Manager::GetSingleton().ConfigDirectory() /
				kPackagedFootReferenceCacheFile;
			std::ifstream stream(path, std::ios::binary);
			if (!stream.is_open())
			{
				logger::debug(
					"[UnknownShoeShapeFit] packaged flat foot reference cache is unavailable path='{}'",
					path.string());
				return;
			}

			try
			{
				json root;
				stream >> root;
				if (!root.is_object() ||
				    root.value("schemaVersion", 0) != 1 ||
				    root.value("kind", std::string{}) !=
					    "footReferenceCache")
				{
					throw std::runtime_error(
						"unsupported cache schema or kind");
				}

				const auto& references = root.at("references");
				if (!references.is_array() || references.empty())
				{
					throw std::runtime_error(
						"cache has no references");
				}

				std::unordered_set<std::string> loadedProfiles;
				std::size_t loadedShapes = 0;
				for (const auto& item : references)
				{
					if (!item.is_object())
					{
						throw std::runtime_error(
							"reference entry is not an object");
					}
					const auto& profiles = item.at("profileIds");
					const auto& triangles = item.at("triangles");
					const auto& flatVertices =
						item.at("flatVertices");
					const auto& footWeights =
						item.at("footWeights");
					const auto& toeWeights =
						item.at("toeWeights");
					if (!profiles.is_array() ||
					    profiles.empty() ||
					    !triangles.is_array() ||
					    !flatVertices.is_array() ||
					    !footWeights.is_array() ||
					    !toeWeights.is_array() ||
					    triangles.empty() ||
					    triangles.size() % 3 != 0 ||
					    flatVertices.size() % 3 != 0 ||
					    flatVertices.empty())
					{
						throw std::runtime_error(
							"reference arrays have an invalid shape");
					}

					const auto vertexCount =
						flatVertices.size() / 3;
					if (vertexCount > kMaxRuntimeVertices ||
					    footWeights.size() != vertexCount ||
					    toeWeights.size() != vertexCount ||
					    triangles.size() / 3 >
						    kMaxRuntimeTriangles)
					{
						throw std::runtime_error(
							"reference array dimensions are unsafe");
					}

					CachedFlatFootReference reference;
					reference.sourceStockingKey =
						item.value(
							"sourceStockingKey",
							std::string{});
					reference.sourceShapeName =
						item.value(
							"sourceShapeName",
							std::string{});
					reference.triangles.reserve(
						triangles.size() / 3);
					for (std::size_t offset = 0;
					     offset < triangles.size();
					     offset += 3)
					{
						std::array<std::uint32_t, 3>
							triangle{};
						for (std::size_t corner = 0;
						     corner < 3;
						     ++corner)
						{
							const auto value =
								triangles[offset + corner]
									.get<std::uint32_t>();
							if (value >= vertexCount)
							{
								throw std::runtime_error(
									"reference triangle index is out of range");
							}
							triangle[corner] = value;
						}
						reference.triangles.push_back(
							triangle);
					}

					reference.flatVertices.reserve(
						vertexCount);
					for (std::size_t index = 0;
					     index < vertexCount;
					     ++index)
					{
						const auto offset = index * 3;
						const Vec3 vertex{
							static_cast<float>(
								flatVertices[offset]
									.get<double>()),
							static_cast<float>(
								flatVertices[offset + 1]
									.get<double>()),
							static_cast<float>(
								flatVertices[offset + 2]
									.get<double>())
						};
						if (!IsFinite(vertex))
						{
							throw std::runtime_error(
								"reference has a non-finite vertex");
						}
						reference.flatVertices.push_back(
							vertex);
					}

					reference.footWeights.reserve(
						vertexCount);
					reference.toeWeights.reserve(
						vertexCount);
					for (std::size_t index = 0;
					     index < vertexCount;
					     ++index)
					{
						const auto footWeight =
							static_cast<float>(
								footWeights[index]
									.get<double>());
						const auto toeWeight =
							static_cast<float>(
								toeWeights[index]
									.get<double>());
						if (!std::isfinite(footWeight) ||
						    !std::isfinite(toeWeight))
						{
							throw std::runtime_error(
								"reference has a non-finite weight");
						}
						reference.footWeights.push_back(
							footWeight);
						reference.toeWeights.push_back(
							toeWeight);
					}

					const auto topology =
						TopologySignature(
							vertexCount,
							reference.triangles);
					if (topology == 0)
					{
						throw std::runtime_error(
							"reference topology is invalid");
					}
					for (const auto& profile :
					     profiles)
					{
						const auto profileId =
							profile.get<std::string>();
						if (profileId.empty())
						{
							throw std::runtime_error(
								"reference profile id is empty");
						}
						const auto key =
							BuildFlatFootReferenceBucketKey(
								profileId,
								topology);
						this->flatFootReferenceCache[key]
							.push_back(reference);
						loadedProfiles.insert(profileId);
					}
					++loadedShapes;
				}

				logger::debug(
					"[UnknownShoeShapeFit] packaged flat foot references loaded shapes={} profiles={} path='{}'",
					loadedShapes,
					loadedProfiles.size(),
					path.string());
			}
			catch (const std::exception& a_error)
			{
				this->flatFootReferenceCache.clear();
				logger::warn(
					"[UnknownShoeShapeFit] packaged flat foot reference cache rejected path='{}' reason='{}'",
					path.string(),
					a_error.what());
			}
		}

		struct HintJob
		{
			std::uint64_t request{};
			std::uint64_t sessionRequest{};
			std::shared_ptr<const MaskPainterSession> session;
		};
		std::mutex hintMutex;
		std::condition_variable hintCv;
		bool hintStop{ false };
		std::optional<HintJob> hintJob;
		std::thread hintThread;
		struct ShapeFitJobPart
		{
			std::size_t sourceIndex{};
			std::string shapeName;
			std::uint64_t topology{};
			std::size_t inputVertices{};
			std::size_t inputTriangles{};
			bool weightsUsable{};
			ShapeFit::InputProof inputProof;
			std::vector<Vec3> vertices;
			std::vector<Vec3> flatVertices;
			std::vector<std::array<std::uint32_t, 3>> triangles;
			std::vector<float> footWeights;
			std::vector<float> toeWeights;
		};
		struct ShapeFitJobWeightedMesh
		{
			std::vector<Vec3> vertices;
			std::vector<std::array<std::uint32_t, 3>> triangles;
			std::vector<float> footWeights;
			std::vector<float> toeWeights;
		};
		struct ShapeFitJob
		{
			std::uint64_t generation{};
			std::string contextKey;
			std::string profileId;
			std::string stockingKey;
			std::string shoeKey;
			int strength{};
			std::uint32_t algorithmVersion{
				ShapeFit::kProductionAlgorithmVersion
			};
			std::string coordinateSpace{
				ShapeFit::kProductionCoordinateSpace
			};
			bool sourceFeetUsed{};
			std::uint32_t targetPartitions{};
			std::size_t targetVertices{};
			PlannerConfig plannerConfig;
			ShapeFitJobWeightedMesh sourceFeet;
			ShapeFitJobWeightedMesh targetFeet;
			std::vector<Vec3> shoeVertices;
			std::vector<std::array<std::uint32_t, 3>> shoeTriangles;
			std::vector<ShapeFitJobPart> parts;
		};
		struct ShapeFitPartResult
		{
			std::string shapeName;
			std::uint64_t topology{};
			ShapeFit::InputProof inputProof;
			std::uint64_t outputVertexFingerprint{};
			ShapeFit::ShapeFitResult result;
			float strengthApplied{};
			bool reduced{};
			bool topologyFallback{};
			bool persistedSparseFinalVertices{};
		};
		struct ShapeFitWorkerResult
		{
			std::uint64_t generation{};
			std::string contextKey;
			std::string profileId;
			std::string stockingKey;
			std::string shoeKey;
			int strength{};
			std::uint32_t algorithmVersion{
				ShapeFit::kProductionAlgorithmVersion
			};
			std::string coordinateSpace{
				ShapeFit::kProductionCoordinateSpace
			};
			bool sourceFeetUsed{};
			bool flatReferenceUsed{};
			std::uint32_t targetPartitions{};
			std::size_t targetVertices{};
			std::uint64_t planMs{};
			std::vector<ShapeFitPartResult> parts;
		};
		struct CachedShapeFitVertex
		{
			std::uint32_t index{};
			Vec3 position;
		};
		struct CachedShapeFitPart
		{
			ShapeFit::InputProof inputProof;
			std::string shapeName;
			std::uint64_t topology{};
			std::size_t boundVertices{};
			std::size_t clearanceFixes{};
			std::size_t movedVertices{};
			std::size_t localFallbackVertices{};
			float maxPushObserved{};
			float maxPullObserved{};
			std::size_t flippedTriangles{};
			float minimumEdgeRatio{ 1.0F };
			float maximumEdgeRatio{ 1.0F };
			std::uint64_t outputVertexFingerprint{};
			std::vector<CachedShapeFitVertex> finalVertices;
			std::vector<CachedShapeFitVertex> displacements;
			bool sparseFinalVertices{};
			bool sparseDisplacements{};
			std::uint64_t sparseFinalVerticesFingerprint{};
			bool topologyFallback{};
		};
		struct CachedShapeFitResult
		{
			int cacheFormatVersion{ 4 };
			std::string persistentKey;
			std::string productionContextKey;
			std::string profileId;
			std::string stockingKey;
			std::string shoeKey;
			std::string shoeName;
			std::string updatedAt;
			int strength{};
			int algorithmVersion{ 1 };
			std::string coordinateSpace;
			bool sourceFeetUsed{};
			std::uint32_t targetPartitions{};
			std::size_t targetVertices{};
			std::vector<CachedShapeFitPart> parts;
		};
		struct ShapeFitJobLookup
		{
			bool contextMatched{};
			bool pending{};
			bool cacheHit{};
			std::shared_ptr<const ShapeFitWorkerResult> result;
		};
		enum class ShapeFitSessionMode : std::uint8_t
		{
			none,
			completed
		};
		std::mutex shapeFitMutex;
		std::condition_variable shapeFitCv;
		bool shapeFitStop{ false };
		std::uint64_t shapeFitRequestSequence{};
		std::uint64_t shapeFitRequestGeneration{};
		std::string shapeFitRequestedContext;
		std::optional<ShapeFitJob> shapeFitJob;
		std::shared_ptr<const ShapeFitWorkerResult> shapeFitReady;
		std::string shapeFitSessionKey;
		ShapeFitSessionMode shapeFitSessionMode{
			ShapeFitSessionMode::none
		};
		std::thread shapeFitThread;
		bool shapeFitResultCacheLoaded{ false };
		std::unordered_map<std::string, CachedShapeFitResult>
			shapeFitResultCache;
		std::optional<CachedShapeFitResult>
			pendingShapeFitResult;
		std::optional<SavedShapeFitMorphReapply>
			savedShapeFitMorphReapply;
		std::unordered_set<std::uint64_t>
			savedShapeFitResultGenerations;

		[[nodiscard]] static bool HasUsableWeightVectors(
			const std::span<const float> a_footWeights,
			const std::span<const float> a_toeWeights,
			const std::size_t a_expectedVertices) noexcept
		{
			if (a_footWeights.size() != a_expectedVertices ||
			    a_toeWeights.size() != a_expectedVertices)
			{
				return false;
			}
			for (std::size_t index = 0;
			     index < a_expectedVertices;
			     ++index)
			{
				const float foot = a_footWeights[index];
				const float toe = a_toeWeights[index];
				if (std::isfinite(foot) &&
				    std::isfinite(toe) &&
				    foot + toe > 1.0e-8F)
				{
					return true;
				}
			}
			return false;
		}

		[[nodiscard]] static std::uint64_t HashValue(
			std::uint64_t a_hash,
			const std::uint64_t a_value) noexcept
		{
			a_hash ^= a_value;
			a_hash *= 1099511628211ULL;
			return a_hash;
		}

		[[nodiscard]] static std::uint64_t HashString(
			std::uint64_t a_hash,
			const std::string_view a_value) noexcept
		{
			for (const unsigned char value : a_value)
			{
				a_hash = HashValue(a_hash, value);
			}
			return HashValue(a_hash, a_value.size());
		}

		[[nodiscard]] static std::optional<std::uint64_t> ParseHex64(
			const std::string_view a_value) noexcept
		{
			std::uint64_t result{};
			const auto parsed = std::from_chars(
				a_value.data(),
				a_value.data() + a_value.size(),
				result,
				16);
			if (parsed.ec != std::errc{} ||
			    parsed.ptr != a_value.data() + a_value.size())
			{
				return std::nullopt;
			}
			return result;
		}

		[[nodiscard]] static std::uint64_t HashFloat(
			std::uint64_t a_hash,
			const float a_value) noexcept
		{
			std::uint32_t bits{};
			if (std::isfinite(a_value))
			{
				bits = std::bit_cast<std::uint32_t>(a_value);
			}
			return HashValue(a_hash, bits);
		}

		[[nodiscard]] static std::uint64_t HashVertices(
			std::uint64_t a_hash,
			const std::span<const Vec3> a_vertices) noexcept
		{
			a_hash = HashValue(a_hash, a_vertices.size());
			for (const auto& vertex : a_vertices)
			{
				a_hash = HashFloat(a_hash, vertex.x);
				a_hash = HashFloat(a_hash, vertex.y);
				a_hash = HashFloat(a_hash, vertex.z);
			}
			return a_hash;
		}

		[[nodiscard]] static std::uint64_t
			FingerprintSparseFinalVertices(
				const std::span<
					const CachedShapeFitVertex>
					a_vertices) noexcept
		{
			auto hash = HashValue(
				1469598103934665603ULL,
				a_vertices.size());
			for (const auto& vertex : a_vertices)
			{
				hash = HashValue(hash, vertex.index);
				hash = HashFloat(hash, vertex.position.x);
				hash = HashFloat(hash, vertex.position.y);
				hash = HashFloat(hash, vertex.position.z);
			}
			return hash;
		}

		[[nodiscard]] static std::uint64_t HashTriangles(
			std::uint64_t a_hash,
			const std::span<
				const std::array<std::uint32_t, 3>> a_triangles) noexcept
		{
			a_hash = HashValue(a_hash, a_triangles.size());
			for (const auto& triangle : a_triangles)
			{
				a_hash =
					HashValue(a_hash, triangle[0]);
				a_hash =
					HashValue(a_hash, triangle[1]);
				a_hash =
					HashValue(a_hash, triangle[2]);
			}
			return a_hash;
		}

		[[nodiscard]] static std::uint64_t HashWeights(
			std::uint64_t a_hash,
			const std::span<const float> a_values) noexcept
		{
			a_hash = HashValue(a_hash, a_values.size());
			for (const float value : a_values)
			{
				a_hash = HashFloat(a_hash, value);
			}
			return a_hash;
		}

		[[nodiscard]] static std::string BuildFlatFootReferenceBucketKey(
			const std::string_view a_profileId,
			const std::uint64_t a_topology)
		{
			return std::format(
				"{}|{:016X}",
				a_profileId,
				a_topology);
		}

		[[nodiscard]] static std::string BuildShapeFitContextKey(
			const Snapshot& a_snapshot,
			const std::vector<CapturedGeometry>& a_stockings,
			const std::span<const std::vector<Vec3>> a_flatStockings,
			const CapturedFeetGeometry& a_sourceFeet,
			const CapturedFeetGeometry& a_targetFeet,
			const CapturedGeometry* a_shoe,
			const int a_strength,
			const bool a_includeCurrentStockingVertices = true,
			const bool a_includeFlatStockingVertices = true,
			const bool a_includeShoeVertices = true)
		{
			auto hash = 1469598103934665603ULL;
			hash = HashString(hash, a_snapshot.profileId);
			hash = HashString(hash, a_snapshot.stockingKey);
			hash = HashString(hash, a_snapshot.shoeKey);
			hash = HashValue(
				hash,
				static_cast<std::uint64_t>(a_strength));
			if (a_includeCurrentStockingVertices)
			{
				hash = HashVertices(
					hash,
					a_sourceFeet.vertices);
			}
			hash = HashTriangles(hash, a_sourceFeet.triangles);
			hash = HashWeights(hash, a_sourceFeet.footWeights);
			hash = HashWeights(hash, a_sourceFeet.toeWeights);
			if (a_includeCurrentStockingVertices)
			{
				hash = HashVertices(
					hash,
					a_targetFeet.vertices);
			}
			hash = HashTriangles(hash, a_targetFeet.triangles);
			hash = HashWeights(hash, a_targetFeet.footWeights);
			hash = HashWeights(hash, a_targetFeet.toeWeights);
			hash = HashValue(
				hash,
				a_shoe != nullptr ? 1U : 0U);
			if (a_shoe != nullptr)
			{
				if (a_includeShoeVertices)
				{
					hash = HashVertices(
						hash,
						a_shoe->vertices);
				}
				hash = HashTriangles(hash, a_shoe->triangles);
			}
			for (std::size_t stockingIndex = 0;
			     stockingIndex < a_stockings.size();
			     ++stockingIndex)
			{
				const auto& stocking = a_stockings[stockingIndex];
				hash = HashString(hash, stocking.shapeName);
				hash = HashValue(
					hash,
					TopologySignature(
						stocking.vertices.size(),
						stocking.triangles));
				const bool weightsUsable =
					HasUsableWeightVectors(
						stocking.footWeights,
						stocking.toeWeights,
						stocking.vertices.size());
				hash = HashValue(
					hash,
					weightsUsable ? 1U : 0U);
				if (!weightsUsable)
				{
					// A shape that cannot pass the cheap preflight
					// never enters the spatial solver. Hash only its
					// identity so large non-foot shapes stay cheap.
					continue;
				}
				if (a_includeCurrentStockingVertices)
				{
					hash = HashVertices(
						hash,
						stocking.vertices);
				}
				hash = HashTriangles(hash, stocking.triangles);
				hash = HashWeights(hash, stocking.footWeights);
				hash = HashWeights(hash, stocking.toeWeights);
				if (stockingIndex < a_flatStockings.size() &&
				    a_flatStockings[stockingIndex].size() ==
					    stocking.vertices.size())
				{
					hash = HashValue(hash, 1U);
					if (a_includeFlatStockingVertices)
					{
						hash = HashVertices(
							hash,
							a_flatStockings[
								stockingIndex]);
					}
				}
				else
				{
					hash = HashValue(hash, 0U);
				}
			}
			hash = HashString(
				hash,
				ShapeFit::kProductionCoordinateSpace);
			hash = HashValue(
				hash,
				ShapeFit::kProductionAlgorithmVersion);
			return std::format(
				"{}|{}|{}|{}|{}|{}|{:016X}",
				ShapeFit::kProductionCoordinateSpace,
				ShapeFit::kProductionAlgorithmVersion,
				a_snapshot.profileId,
				a_snapshot.stockingKey,
				a_snapshot.shoeKey,
				a_strength,
				hash);
		}

		void LoadShapeFitResultCache()
		{
			if (shapeFitResultCacheLoaded)
			{
				return;
			}
			shapeFitResultCacheLoaded = true;
			const auto path =
				Manager::GetSingleton().ConfigDirectory() /
				kShapeFitResultCacheFile;
			const auto backup =
				fs::path{ path.string() + ".bak" };
			const auto loaded =
				JsonSupport::LoadFileWithBackup(path, backup);
			if (loaded.status ==
			    JsonSupport::FileLoadResult::Status::kFailed)
			{
				// A missing cache is expected on first use.
				logger::debug(
					"[UnknownShoeShapeFit] result cache unavailable path='{}' primary='{}' backup='{}'",
					path.string(),
					loaded.primaryError,
					loaded.backupError);
				return;
			}
			if (loaded.status ==
			    JsonSupport::FileLoadResult::Status::kBackupLoaded)
			{
				logger::warn(
					"[UnknownShoeShapeFit] result cache primary was invalid; loaded backup path='{}'",
					backup.string());
			}

			try
			{
				const auto& root = loaded.value;
				const auto schemaVersion =
					root.value("schemaVersion", 0);
				if (!root.is_object() ||
				    (schemaVersion != 3 &&
				     schemaVersion != 4) ||
				    root.value("kind", std::string{}) !=
					    "shapeFitResults")
				{
					throw std::runtime_error(
						"unsupported result cache schema or kind");
				}
				const auto resultsIter = root.find("results");
				if (resultsIter == root.end() ||
				    !resultsIter->is_array() ||
				    resultsIter->size() > 512)
				{
					throw std::runtime_error(
						"result cache entries are missing or unsafe");
				}

				std::unordered_map<
					std::string,
					CachedShapeFitResult>
					parsed;
				for (const auto& item : *resultsIter)
				{
					if (!item.is_object())
					{
						continue;
					}
					CachedShapeFitResult record;
					record.cacheFormatVersion =
						schemaVersion == 3 ?
							3 :
							item.value(
								"formatVersion",
								4);
					record.persistentKey =
						item.value(
							"persistentKey",
							std::string{});
					record.productionContextKey =
						item.value(
							"productionContextKey",
							std::string{});
					record.profileId =
						item.value(
							"profileId",
							std::string{});
					record.stockingKey =
						item.value(
							"stockingKey",
							std::string{});
					record.shoeKey =
						item.value(
							"shoeKey",
							std::string{});
					record.shoeName =
						item.value(
							"shoeName",
							std::string{});
					record.updatedAt =
						item.value(
							"updatedAt",
							std::string{});
					record.strength =
						item.value("strength", 0);
					record.algorithmVersion =
						item.value(
							"algorithmVersion",
							0);
					record.coordinateSpace =
						item.value(
							"coordinateSpace",
							std::string{});
					const bool displacementRecord =
						record.cacheFormatVersion == 4;
					if (displacementRecord &&
					    record.coordinateSpace.empty())
					{
						record.coordinateSpace =
							std::string{
								ShapeFit::
									kProductionCoordinateSpace
							};
					}
					record.sourceFeetUsed =
						item.value(
							"sourceFeetUsed",
							false);
					record.targetPartitions =
						item.value(
							"targetPartitions",
							0U);
					record.targetVertices =
						item.value(
							"targetVertices",
							std::size_t{});
					const bool productionRecord =
						displacementRecord ?
							record.algorithmVersion ==
								kShapeFitResultAlgorithmVersion :
							ShapeFit::
								HasCurrentProductionIdentity(
									static_cast<
										std::uint32_t>(
										record
											.algorithmVersion),
									record.coordinateSpace,
									record
										.productionContextKey);
					const bool legacyRecord =
						record.algorithmVersion ==
						kLegacyShapeFitResultAlgorithmVersion;
					if (record.persistentKey.empty() ||
					    (record.cacheFormatVersion != 3 &&
					     record.cacheFormatVersion != 4) ||
					    record.profileId.empty() ||
					    record.stockingKey.empty() ||
					    record.shoeKey.empty() ||
					    record.strength <= 0 ||
					    record.strength > 100 ||
					    (!ShapeFit::
						     IsSupportedCacheAlgorithm(
							     static_cast<
								     std::uint32_t>(
								     record
									     .algorithmVersion)) ||
					     (!legacyRecord &&
					      !productionRecord)) ||
					    record.targetPartitions > 32U ||
					    record.targetVertices >
						    kMaxRuntimeVertices ||
					    ((!displacementRecord &&
					      productionRecord &&
					     (record.productionContextKey
						      .empty() ||
					      record.coordinateSpace !=
						      ShapeFit::
							      kProductionCoordinateSpace)) ||
					     (displacementRecord &&
					      record.coordinateSpace !=
						      ShapeFit::
							      kProductionCoordinateSpace)))
					{
						continue;
					}
					const auto partsIter =
						item.find("parts");
					if (partsIter == item.end() ||
					    !partsIter->is_array() ||
					    partsIter->size() > 64)
					{
						continue;
					}
					for (const auto& partItem :
					     *partsIter)
					{
						if (!partItem.is_object())
						{
							continue;
						}
						CachedShapeFitPart part;
						part.shapeName =
							partItem.value(
								"shapeName",
								std::string{});
						const auto topology =
							partItem.value(
								"topology",
								std::string{});
						const auto parsedTopology =
							std::from_chars(
								topology.data(),
								topology.data() +
									topology.size(),
								part.topology,
								16);
						part.boundVertices =
							partItem.value(
								"boundVertices",
								std::size_t{});
						part.clearanceFixes =
							partItem.value(
								"clearanceFixes",
								std::size_t{});
						part.movedVertices =
							partItem.value(
								"movedVertices",
								std::size_t{});
						part.topologyFallback =
							partItem.value(
								"topologyFallback",
								false);
						bool productionFieldsValid =
							true;
						std::optional<std::uint64_t>
							parsedSparseFinalFingerprint;
						const auto inputVertices =
							partItem.value(
								"inputVertices",
								std::size_t{});
						const auto inputTriangles =
							partItem.value(
								"inputTriangles",
								std::size_t{});
						if (displacementRecord)
						{
							part.sparseDisplacements = true;
							part.localFallbackVertices =
								partItem.value(
									"localFallbackVertices",
									std::size_t{});
							part.maxPushObserved =
								static_cast<float>(
									partItem.value(
										"maxPushObserved",
										0.0));
							part.maxPullObserved =
								static_cast<float>(
									partItem.value(
										"maxPullObserved",
										0.0));
							part.flippedTriangles =
								partItem.value(
									"flippedTriangles",
									std::size_t{});
							part.minimumEdgeRatio =
								static_cast<float>(
									partItem.value(
										"minimumEdgeRatio",
										0.0));
							part.maximumEdgeRatio =
								static_cast<float>(
									partItem.value(
										"maximumEdgeRatio",
										0.0));
							productionFieldsValid =
								inputVertices != 0 &&
								inputVertices <=
									kMaxRuntimeVertices &&
								inputTriangles != 0 &&
								inputTriangles <=
									kMaxRuntimeTriangles &&
								std::isfinite(
									part
										.maxPushObserved) &&
								part.maxPushObserved >=
									0.0F &&
								std::isfinite(
									part
										.maxPullObserved) &&
								part.maxPullObserved >=
									0.0F &&
								part.flippedTriangles <=
									inputTriangles &&
								std::isfinite(
									part
										.minimumEdgeRatio) &&
								part.minimumEdgeRatio >
									0.0F &&
								std::isfinite(
									part
										.maximumEdgeRatio) &&
								part.maximumEdgeRatio >=
									part.minimumEdgeRatio &&
								part.flippedTriangles == 0 &&
								part.movedVertices != 0 &&
								part.minimumEdgeRatio >=
									0.25F &&
								part.maximumEdgeRatio <=
									4.0001F;
							if (productionFieldsValid)
							{
								part.inputProof.contextKey =
									record.persistentKey;
								part.inputProof.profileId =
									record.profileId;
								part.inputProof.stockingKey =
									record.stockingKey;
								part.inputProof.shoeKey =
									record.shoeKey;
								part.inputProof.shapeName =
									part.shapeName;
								part.inputProof.topology =
									part.topology;
								part.inputProof.inputVertices =
									inputVertices;
								part.inputProof.inputTriangles =
									inputTriangles;
								part.inputProof.strength =
									record.strength;
								part.inputProof
									.algorithmVersion =
									static_cast<
										std::uint32_t>(
										record
											.algorithmVersion);
								part.inputProof
									.coordinateSpace =
									record
										.coordinateSpace;
								part.inputProof.source =
									ShapeFit::GeometrySource::
										firstTakeover;
							}
						}
						else if (productionRecord)
						{
							part.sparseFinalVertices =
								partItem.value(
									"sparseFinalVertices",
									false);
							const auto inputSourceName =
								partItem.value(
									"inputSource",
									std::string{});
							const auto parsedSource =
								ShapeFit::
									ParseGeometrySource(
										inputSourceName);
							const auto parsedInputFingerprint =
								ParseHex64(
									partItem.value(
										"inputVertexFingerprint",
										std::string{}));
							const auto parsedFlatFingerprint =
								ParseHex64(
									partItem.value(
										"flatReferenceFingerprint",
										std::string{}));
							const auto parsedOutputFingerprint =
								ParseHex64(
									partItem.value(
										"outputVertexFingerprint",
										std::string{}));
							if (part.sparseFinalVertices)
							{
								parsedSparseFinalFingerprint =
									ParseHex64(
										partItem.value(
											"sparseFinalVerticesFingerprint",
											std::string{}));
							}
							part.localFallbackVertices =
								partItem.value(
									"localFallbackVertices",
									std::size_t{});
							part.maxPushObserved =
								static_cast<float>(
									partItem.value(
										"maxPushObserved",
										0.0));
							part.maxPullObserved =
								static_cast<float>(
									partItem.value(
										"maxPullObserved",
										0.0));
							part.flippedTriangles =
								partItem.value(
									"flippedTriangles",
									std::size_t{});
							part.minimumEdgeRatio =
								static_cast<float>(
									partItem.value(
										"minimumEdgeRatio",
										0.0));
							part.maximumEdgeRatio =
								static_cast<float>(
									partItem.value(
										"maximumEdgeRatio",
										0.0));
							productionFieldsValid =
								parsedSource.has_value() &&
								inputVertices != 0 &&
								inputVertices <=
									kMaxRuntimeVertices &&
								inputTriangles != 0 &&
								inputTriangles <=
									kMaxRuntimeTriangles &&
								parsedInputFingerprint
									.has_value() &&
								parsedFlatFingerprint
									.has_value() &&
								parsedOutputFingerprint
									.has_value() &&
								(!part.sparseFinalVertices ||
								 (parsedSparseFinalFingerprint
									  .has_value() &&
								  *parsedSparseFinalFingerprint !=
									  0)) &&
								std::isfinite(
									part
										.maxPushObserved) &&
								part.maxPushObserved >=
									0.0F &&
								std::isfinite(
									part
										.maxPullObserved) &&
								part.maxPullObserved >=
									0.0F &&
								part.flippedTriangles <=
									inputTriangles &&
								std::isfinite(
									part
										.minimumEdgeRatio) &&
								part.minimumEdgeRatio >
									0.0F &&
								std::isfinite(
									part
										.maximumEdgeRatio) &&
								part.maximumEdgeRatio >=
									part.minimumEdgeRatio &&
								(!part.sparseFinalVertices ||
								 (part.flippedTriangles == 0 &&
								  part.movedVertices != 0 &&
								  part.minimumEdgeRatio >=
									  0.25F &&
								  part.maximumEdgeRatio <=
									  4.0001F));
							if (productionFieldsValid)
							{
								part.inputProof.contextKey =
									record
										.productionContextKey;
								part.inputProof.profileId =
									record.profileId;
								part.inputProof.stockingKey =
									record.stockingKey;
								part.inputProof.shoeKey =
									record.shoeKey;
								part.inputProof.shapeName =
									part.shapeName;
								part.inputProof.topology =
									part.topology;
								part.inputProof.inputVertices =
									inputVertices;
								part.inputProof.inputTriangles =
									inputTriangles;
								part.inputProof
									.inputVertexFingerprint =
									*parsedInputFingerprint;
								part.inputProof
									.flatReferenceFingerprint =
									*parsedFlatFingerprint;
								part.inputProof.strength =
									record.strength;
								part.inputProof
									.algorithmVersion =
									static_cast<
										std::uint32_t>(
										record
											.algorithmVersion);
								part.inputProof
									.coordinateSpace =
									record
										.coordinateSpace;
								part.inputProof.source =
									*parsedSource;
								part.outputVertexFingerprint =
									*parsedOutputFingerprint;
							}
						}
						const auto valuesIter =
							partItem.find(
								displacementRecord ?
									"vertexDisplacements" :
									"finalVertices");
						if (part.shapeName.empty() ||
						    !productionFieldsValid ||
						    parsedTopology.ec !=
							    std::errc{} ||
						    parsedTopology.ptr !=
							    topology.data() +
								    topology.size() ||
						    part.boundVertices >
							    kMaxRuntimeVertices ||
						    part.clearanceFixes >
							    kMaxRuntimeVertices ||
						    part.movedVertices >
							    kMaxRuntimeVertices ||
						    valuesIter == partItem.end() ||
						    !valuesIter->is_array() ||
						    valuesIter->size() >
							    kMaxRuntimeVertices)
						{
							continue;
						}
						auto& cachedValues =
							displacementRecord ?
								part.displacements :
								part.finalVertices;
						cachedValues.reserve(valuesIter->size());
						bool validPart = true;
						std::uint32_t previousIndex = 0;
						bool hasPreviousIndex = false;
						for (const auto& value :
						     *valuesIter)
						{
							if (!value.is_array() ||
							    value.size() != 4)
							{
								validPart = false;
								break;
							}
							const auto index =
								value[0].get<
									std::uint32_t>();
							Vec3 position{
								static_cast<float>(
									value[1]
										.get<double>()),
								static_cast<float>(
									value[2]
										.get<double>()),
								static_cast<float>(
									value[3]
										.get<double>())
							};
							if (index >=
								    kMaxRuntimeVertices ||
							    ((part.sparseFinalVertices ||
							      part.sparseDisplacements) &&
								 index >=
									 part.inputProof
										 .inputVertices) ||
							    !IsFinite(position))
							{
								validPart = false;
								break;
							}
							if ((part.sparseFinalVertices ||
							     part.sparseDisplacements) &&
							    hasPreviousIndex &&
							    index <= previousIndex)
							{
								validPart = false;
								break;
							}
							cachedValues.push_back(
								CachedShapeFitVertex{
									index,
									position
								});
							previousIndex = index;
							hasPreviousIndex = true;
						}
						if (validPart &&
						    part.sparseFinalVertices)
						{
							validPart =
								!part.finalVertices.empty() &&
								part.finalVertices.size() <=
									part.inputProof
										.inputVertices &&
								parsedSparseFinalFingerprint
									.has_value() &&
								*parsedSparseFinalFingerprint ==
									FingerprintSparseFinalVertices(
										part
											.finalVertices);
							if (validPart)
							{
								part.sparseFinalVerticesFingerprint =
									*parsedSparseFinalFingerprint;
							}
						}
						if (validPart &&
						    part.sparseDisplacements)
						{
							validPart =
								!part.displacements
									 .empty() &&
								part.displacements.size() <=
									part.inputProof
										.inputVertices;
						}
						if (validPart)
						{
							record.parts.push_back(
								std::move(part));
						}
					}
					if (!record.parts.empty())
					{
						parsed[record.persistentKey] =
							std::move(record);
					}
				}
				shapeFitResultCache = std::move(parsed);
				logger::debug(
					"[UnknownShoeShapeFit] persisted result cache loaded records={} path='{}'",
					shapeFitResultCache.size(),
					path.string());
			}
			catch (const std::exception& e)
			{
				shapeFitResultCache.clear();
				logger::warn(
					"[UnknownShoeShapeFit] persisted result cache ignored: {} path='{}'",
					e.what(),
					path.string());
			}
		}

		[[nodiscard]] bool SaveShapeFitResultCache(
			const std::unordered_map<
				std::string,
				CachedShapeFitResult>& a_cache,
			const fs::path& a_path,
			std::string& a_error) const
		{
			std::vector<const CachedShapeFitResult*> ordered;
			ordered.reserve(a_cache.size());
			for (const auto& [_, record] : a_cache)
			{
				ordered.push_back(&record);
			}
			std::ranges::sort(
				ordered,
				[](const auto* a_left,
				   const auto* a_right) {
					return a_left->persistentKey <
					       a_right->persistentKey;
				});

			json results = json::array();
			for (const auto* record : ordered)
			{
				json parts = json::array();
				for (const auto& part : record->parts)
				{
					json partJson{
						{ "shapeName", part.shapeName },
						{
							"topology",
							std::format(
								"{:016X}",
								part.topology)
						},
						{
							"boundVertices",
							part.boundVertices
						},
						{
							"clearanceFixes",
							part.clearanceFixes
						},
						{
							"movedVertices",
							part.movedVertices
						}
					};
					if (record->cacheFormatVersion != 3)
					{
						json displacements = json::array();
						for (const auto& vertex :
						     part.displacements)
						{
							displacements.push_back({
								vertex.index,
								vertex.position.x,
								vertex.position.y,
								vertex.position.z
							});
						}
						partJson["inputVertices"] =
							part.inputProof.inputVertices;
						partJson["inputTriangles"] =
							part.inputProof.inputTriangles;
						partJson["localFallbackVertices"] =
							part.localFallbackVertices;
						partJson["maxPushObserved"] =
							part.maxPushObserved;
						partJson["maxPullObserved"] =
							part.maxPullObserved;
						partJson["flippedTriangles"] =
							part.flippedTriangles;
						partJson["minimumEdgeRatio"] =
							part.minimumEdgeRatio;
						partJson["maximumEdgeRatio"] =
							part.maximumEdgeRatio;
						partJson["topologyFallback"] =
							part.topologyFallback;
						partJson["vertexDisplacements"] =
							std::move(displacements);
					}
					else
					{
						json final = json::array();
						for (const auto& vertex :
						     part.finalVertices)
						{
							final.push_back({
								vertex.index,
								vertex.position.x,
								vertex.position.y,
								vertex.position.z
							});
						}
						partJson["finalVertices"] =
							std::move(final);
						if (record->algorithmVersion ==
						    kShapeFitResultAlgorithmVersion)
						{
							partJson["inputSource"] =
								ShapeFit::GeometrySourceName(
									part.inputProof.source);
							partJson["inputVertices"] =
								part.inputProof.inputVertices;
							partJson["inputTriangles"] =
								part.inputProof.inputTriangles;
							partJson["inputVertexFingerprint"] =
								std::format(
									"{:016X}",
									part.inputProof
										.inputVertexFingerprint);
							partJson["flatReferenceFingerprint"] =
								std::format(
									"{:016X}",
									part.inputProof
										.flatReferenceFingerprint);
							partJson["outputVertexFingerprint"] =
								std::format(
									"{:016X}",
									part
										.outputVertexFingerprint);
							partJson["localFallbackVertices"] =
								part.localFallbackVertices;
							partJson["maxPushObserved"] =
								part.maxPushObserved;
							partJson["maxPullObserved"] =
								part.maxPullObserved;
							partJson["flippedTriangles"] =
								part.flippedTriangles;
							partJson["minimumEdgeRatio"] =
								part.minimumEdgeRatio;
							partJson["maximumEdgeRatio"] =
								part.maximumEdgeRatio;
							partJson["topologyFallback"] =
								part.topologyFallback;
							partJson["sparseFinalVertices"] =
								part.sparseFinalVertices;
							if (part.sparseFinalVertices)
							{
								partJson["sparseFinalVerticesFingerprint"] =
									std::format(
										"{:016X}",
										part
											.sparseFinalVerticesFingerprint);
							}
						}
					}
					parts.push_back(std::move(partJson));
				}
				json recordJson{
					{
						"persistentKey",
						record->persistentKey
					},
					{ "profileId", record->profileId },
					{
						"stockingKey",
						record->stockingKey
					},
					{ "shoeKey", record->shoeKey },
						{ "shoeName", record->shoeName },
						{
							"updatedAt",
							record->updatedAt
						},
					{ "strength", record->strength },
					{
						"algorithmVersion",
						record->algorithmVersion
					},
					{
						"sourceFeetUsed",
						record->sourceFeetUsed
					},
					{
						"targetPartitions",
						record->targetPartitions
					},
					{
						"targetVertices",
						record->targetVertices
					},
					{
						"formatVersion",
						record->cacheFormatVersion
					},
					{ "parts", std::move(parts) }
				};
				if (record->cacheFormatVersion == 3 &&
				    record->algorithmVersion ==
					    kShapeFitResultAlgorithmVersion)
				{
					recordJson["productionContextKey"] =
						record->productionContextKey;
					recordJson["coordinateSpace"] =
						record->coordinateSpace;
				}
				results.push_back(
					std::move(recordJson));
			}
			const json root{
				{ "schemaVersion", 4 },
				{ "kind", "shapeFitResults" },
				{ "results", std::move(results) }
			};
			if (!WriteTextAtomic(a_path, root.dump(1), a_error))
			{
				logger::warn(
					"[UnknownShoeShapeFit] persisted result cache could not be written: {}",
					a_error);
				return false;
			}
			return true;
		}

		[[nodiscard]] static ShapeFit::InputProof
			BuildShapeFitInputProof(
				const Snapshot& a_snapshot,
				const CapturedGeometry& a_stocking,
				const std::span<const Vec3> a_flatVertices,
				const std::string_view a_contextKey,
				const int a_strength,
				const std::optional<ShapeFit::GeometrySource>
					a_sourceOverride = std::nullopt)
		{
			ShapeFit::InputProof proof;
			proof.contextKey = std::string{ a_contextKey };
			proof.profileId = a_snapshot.profileId;
			proof.stockingKey = a_snapshot.stockingKey;
			proof.shoeKey = a_snapshot.shoeKey;
			proof.shapeName = a_stocking.shapeName;
			proof.topology = TopologySignature(
				a_stocking.vertices.size(),
				a_stocking.triangles);
			proof.inputVertices =
				a_stocking.vertices.size();
			proof.inputTriangles =
				a_stocking.triangles.size();
			proof.inputVertexFingerprint =
				ShapeFit::FingerprintVertices(
					a_stocking.vertices);
			if (a_flatVertices.size() ==
			    a_stocking.vertices.size())
			{
				proof.flatReferenceFingerprint =
					ShapeFit::FingerprintVertices(
						a_flatVertices);
			}
			proof.strength = a_strength;
			proof.algorithmVersion =
				ShapeFit::kProductionAlgorithmVersion;
			proof.coordinateSpace =
				std::string{
					ShapeFit::kProductionCoordinateSpace
				};
			proof.source =
				a_sourceOverride.value_or(
					a_stocking.inputStatus);
			return proof;
		}

		[[nodiscard]] std::shared_ptr<
			const ShapeFitWorkerResult>
			BuildPersistedShapeFitResult(
				const std::string_view a_persistentKey,
				const std::string_view a_legacyPersistentKey,
				const std::string_view a_productionContextKey,
				const Snapshot& a_snapshot,
				const std::vector<CapturedGeometry>& a_stockings,
				const std::span<const std::vector<Vec3>>
					a_flatStockings,
				const CapturedFeetGeometry& a_targetFeet,
				const CapturedGeometry* a_shoe,
				const int a_strength,
				const bool a_allowReplayScan = false)
		{
			LoadShapeFitResultCache();
			const CachedShapeFitResult* cachedPtr = nullptr;
			auto found =
				shapeFitResultCache.find(
					std::string{ a_persistentKey });
			if (found != shapeFitResultCache.end())
			{
				cachedPtr = &found->second;
			}
			else if (!a_legacyPersistentKey.empty())
			{
				const auto legacy =
					shapeFitResultCache.find(
						std::string{
							a_legacyPersistentKey
						});
				if (legacy !=
					    shapeFitResultCache.end() &&
				    legacy->second.cacheFormatVersion == 3)
				{
					cachedPtr = &legacy->second;
				}
			}
			if (cachedPtr == nullptr && a_allowReplayScan)
			{
				const CachedShapeFitResult* candidate = nullptr;
				bool metadataMatched = false;
				bool topologyMatched = false;
				bool ambiguous = false;
				for (const auto& [key, record] :
				     shapeFitResultCache)
				{
					if (record.cacheFormatVersion != 4 ||
					    record.algorithmVersion !=
						    kShapeFitResultAlgorithmVersion ||
					    (!record.coordinateSpace.empty() &&
					     record.coordinateSpace !=
						     ShapeFit::
							     kProductionCoordinateSpace) ||
					    record.strength != a_strength ||
					    FoldAscii(record.profileId) !=
						    FoldAscii(
							    a_snapshot.profileId) ||
					    FoldAscii(record.stockingKey) !=
						    FoldAscii(
							    a_snapshot.stockingKey) ||
					    FoldAscii(record.shoeKey) !=
						    FoldAscii(
							    a_snapshot.shoeKey))
					{
						continue;
					}
					if (a_targetFeet.available &&
					    (record.targetPartitions !=
						     a_targetFeet
							     .partitionCount ||
					     record.targetVertices !=
						     a_targetFeet.vertices
							     .size()))
					{
						continue;
					}
					metadataMatched = true;
					const auto stockedTopologyMatches =
						[&](const CachedShapeFitResult& a_record) {
							for (const auto& stocking :
							     a_stockings)
							{
								const auto topology =
									TopologySignature(
										stocking
											.vertices
											.size(),
										stocking
											.triangles);
								for (const auto& part :
								     a_record.parts)
								{
									if (part.shapeName ==
										    stocking
											    .shapeName &&
									    part.topology ==
										    topology &&
									    part.inputProof
											    .inputVertices ==
										    stocking
											    .vertices
											    .size() &&
									    part.inputProof
											    .inputTriangles ==
										    stocking
											    .triangles
											    .size())
									{
										return true;
									}
								}
							}
							return false;
						};
					if (!stockedTopologyMatches(record))
					{
						continue;
					}
					topologyMatched = true;
					if (candidate != nullptr)
					{
						ambiguous = true;
						break;
					}
					candidate = &record;
				}
				if (candidate != nullptr && !ambiguous)
				{
					cachedPtr = candidate;
					logger::debug(
						"[UnknownShoeShapeFit] persisted displacement replay matched without reference inputs profile='{}' stocking='{}' shoe='{}' strength={}",
						a_snapshot.profileId,
						a_snapshot.stockingKey,
						a_snapshot.shoeKey,
						a_strength);
				}
				else
				{
					logger::debug(
						"[UnknownShoeShapeFit] persisted displacement replay unavailable reason={} profile='{}' stocking='{}' shoe='{}' strength={}",
						ambiguous ?
							"ambiguous_metadata" :
							(metadataMatched &&
									 !topologyMatched ?
								 "topology_mismatch" :
								 "metadata_mismatch"),
						a_snapshot.profileId,
						a_snapshot.stockingKey,
						a_snapshot.shoeKey,
						a_strength);
				}
			}
			if (cachedPtr == nullptr)
			{
				logger::debug(
					"[UnknownShoeShapeFit] persisted result cache miss reason=key_not_found profile='{}' stocking='{}' shoe='{}' strength={}",
					a_snapshot.profileId,
					a_snapshot.stockingKey,
					a_snapshot.shoeKey,
					a_strength);
				return nullptr;
			}
			const auto& cached = *cachedPtr;
			const bool displacementRecord =
				cached.cacheFormatVersion == 4;
			if ((displacementRecord ?
				     cached.algorithmVersion !=
					     kShapeFitResultAlgorithmVersion :
				     !ShapeFit::HasCurrentProductionIdentity(
					     static_cast<std::uint32_t>(
						     cached.algorithmVersion),
					     cached.coordinateSpace,
					     cached.productionContextKey)) ||
			    cached.strength != a_strength ||
			    FoldAscii(cached.profileId) !=
				    FoldAscii(a_snapshot.profileId) ||
			    FoldAscii(cached.stockingKey) !=
				    FoldAscii(a_snapshot.stockingKey) ||
			    FoldAscii(cached.shoeKey) !=
				    FoldAscii(a_snapshot.shoeKey))
			{
				logger::debug(
					"[UnknownShoeShapeFit] persisted result cache miss reason=metadata_mismatch profile='{}' stocking='{}' shoe='{}'",
					a_snapshot.profileId,
					a_snapshot.stockingKey,
					a_snapshot.shoeKey);
				return nullptr;
			}

			auto result = std::make_shared<
				ShapeFitWorkerResult>();
			result->contextKey = std::string{
				a_productionContextKey
			};
			result->profileId = cached.profileId;
			result->stockingKey = cached.stockingKey;
			result->shoeKey = cached.shoeKey;
			result->strength = a_strength;
			result->algorithmVersion =
				ShapeFit::kProductionAlgorithmVersion;
			result->coordinateSpace =
				std::string{
					ShapeFit::kProductionCoordinateSpace
				};
			result->sourceFeetUsed = cached.sourceFeetUsed;
			result->flatReferenceUsed = true;
			result->targetPartitions =
				a_targetFeet.partitionCount;
			result->targetVertices =
				a_targetFeet.vertices.size();
			result->parts.reserve(a_stockings.size());

			std::size_t planned = 0;
			const auto config =
				MakeRuntimeShapeFitConfig(a_strength);
			for (std::size_t stockingIndex = 0;
			     stockingIndex < a_stockings.size();
			     ++stockingIndex)
			{
				const auto& stocking =
					a_stockings[stockingIndex];
				const bool useDisplacementOnRefresh =
					displacementRecord &&
					stocking.inputStatus ==
						ShapeFit::GeometrySource::
							replacedUnverified;
				if (!ShapeFit::AllowsShapeFitInput(
					    stocking.inputStatus) &&
				    !useDisplacementOnRefresh)
				{
					continue;
				}
				const auto flatVertices =
					stockingIndex <
							a_flatStockings.size() ?
						std::span<const Vec3>{
							a_flatStockings[
								stockingIndex]
						} :
						std::span<const Vec3>{};
				const bool hasFlatForShape =
					flatVertices.size() ==
					stocking.vertices.size();
				if (!hasFlatForShape && !displacementRecord)
				{
					continue;
				}
				if (displacementRecord && !hasFlatForShape)
				{
					logger::debug(
						"[UnknownShoeShapeFit] replaying saved displacement without flat reference shape='{}' vertices={}",
						stocking.shapeName,
						stocking.vertices.size());
				}
				ShapeFitPartResult part;
				part.shapeName = stocking.shapeName;
				part.topology = TopologySignature(
					stocking.vertices.size(),
					stocking.triangles);
				part.inputProof =
					BuildShapeFitInputProof(
						a_snapshot,
						stocking,
						flatVertices,
						a_productionContextKey,
						a_strength,
						useDisplacementOnRefresh ?
							std::optional<
								ShapeFit::GeometrySource>{
								ShapeFit::GeometrySource::
									firstTakeover
							} :
							std::nullopt);
				part.strengthApplied =
					static_cast<float>(a_strength);
				const auto cachedPart =
					std::ranges::find_if(
						cached.parts,
						[&](const auto& a_part) {
							return a_part.shapeName ==
								       part.shapeName &&
							       a_part.topology ==
								       part.topology;
						});
				if (cachedPart == cached.parts.end())
				{
					part.result.status =
						ShapeFit::ShapeFitStatus::
							noCandidate;
					part.result.reason =
						"persisted_shape_fit_part_missing";
					result->parts.push_back(
						std::move(part));
					continue;
				}
				if (!ShapeFit::AllowsShapeFitInput(
					    cachedPart->inputProof.source))
				{
					part.result.status =
						ShapeFit::ShapeFitStatus::
							noCandidate;
					part.result.reason =
						"persisted_shape_fit_input_untrusted";
					result->parts.push_back(
						std::move(part));
					continue;
				}

				std::vector<Vec3> candidate =
					stocking.vertices;
				bool valid = true;
				std::vector<std::uint8_t> seen(
					candidate.size(),
					0);
				if (displacementRecord)
				{
					valid =
						cachedPart->sparseDisplacements &&
						!cachedPart->displacements.empty();
					for (const auto& displacement :
					     cachedPart->displacements)
					{
						if (displacement.index >=
							    candidate.size() ||
						    !IsFinite(
							    displacement.position) ||
						    seen[displacement.index] != 0)
						{
							valid = false;
							break;
						}
						seen[displacement.index] = 1;
						const auto& input =
							stocking.vertices
								[displacement
									 .index];
						candidate[displacement.index] =
							Vec3{
								input.x +
									displacement
										.position.x,
								input.y +
									displacement
										.position.y,
								input.z +
									displacement
										.position.z
							};
					}
				}
				else
				{
					if (cachedPart->sparseFinalVertices &&
					    (part.inputProof.inputVertexFingerprint !=
						     cachedPart->inputProof
							     .inputVertexFingerprint ||
					     part.inputProof.flatReferenceFingerprint !=
						     cachedPart->inputProof
							     .flatReferenceFingerprint))
					{
						valid = false;
					}
					for (const auto& final :
					     cachedPart->finalVertices)
					{
						if (!valid ||
						    final.index >=
							    candidate.size() ||
						    !IsFinite(
							    final.position) ||
						    seen[final.index] != 0)
						{
							valid = false;
							break;
						}
						seen[final.index] = 1;
						candidate[final.index] =
							final.position;
					}
					if (!cachedPart->sparseFinalVertices &&
					    std::ranges::any_of(
						    seen,
						    [](const auto value) {
							    return value == 0;
						    }))
					{
						valid = false;
					}
				}
				if (!valid)
				{
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
					if (displacementRecord)
					{
						AutoFitDiagnostics::Event(
							AutoFitDiagnostics::
								PluginEvent::
									cacheDisplacementRejected,
							std::format(
								"shape={} cache_format={} stored_displacements={} reason=invalid_displacement_or_topology",
								part.shapeName,
								cached.cacheFormatVersion,
								cachedPart
									->displacements
									.size()));
					}
#endif
					part.result.status =
						ShapeFit::ShapeFitStatus::
							noCandidate;
					part.result.reason =
						"persisted_shape_fit_constraints_rejected";
					result->parts.push_back(
						std::move(part));
					continue;
				}
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
				if (displacementRecord)
				{
					AutoFitDiagnostics::Event(
						AutoFitDiagnostics::
							PluginEvent::
								cacheDisplacementApplied,
						std::format(
							"shape={} cache_format={} stored_displacements={} result=candidate_ready",
							part.shapeName,
							cached.cacheFormatVersion,
							cachedPart
								->displacements
								.size()));
				}
#endif
				part.result.status =
					ShapeFit::ShapeFitStatus::planned;
				part.result.reason =
					"persisted_shape_fit_result";
				part.result.vertices =
					std::move(candidate);
				part.result.stats.inputVertices =
					stocking.vertices.size();
				part.result.stats.inputTriangles =
					stocking.triangles.size();
				part.result.stats.targetVertices =
					a_targetFeet.vertices.size();
				part.result.stats.targetTriangles =
					a_targetFeet.triangles.size();
				part.result.stats.boundVertices =
					cachedPart->boundVertices;
				part.result.stats.clearanceFixes =
					cachedPart->clearanceFixes;
				part.result.stats.localFallbackVertices =
					cachedPart->localFallbackVertices;
				part.result.stats.maxPushObserved =
					cachedPart->maxPushObserved;
				part.result.stats.maxPullObserved =
					cachedPart->maxPullObserved;
				part.result.stats.flippedTriangles =
					cachedPart->flippedTriangles;
				part.result.stats.minimumEdgeRatio =
					cachedPart->minimumEdgeRatio;
				part.result.stats.maximumEdgeRatio =
					cachedPart->maximumEdgeRatio;
				part.outputVertexFingerprint =
					(displacementRecord ||
					 cachedPart->sparseFinalVertices) ?
						ShapeFit::FingerprintVertices(
							part.result.vertices) :
						cachedPart->outputVertexFingerprint;
				part.topologyFallback =
					cachedPart->topologyFallback;
				part.persistedSparseFinalVertices =
					cachedPart->sparseFinalVertices;
				const bool revalidateGeometry =
					displacementRecord ||
					!part.persistedSparseFinalVertices;

				// Saved final vertices are absolute positions. Validate
				// them against the current baseline instead of requiring
				// the live vertex fingerprint from the producing session.
				auto recordedProof =
					part.inputProof;
				recordedProof.source =
					part.inputProof.source;
				const MeshView shoeView{
					.vertices =
						a_shoe != nullptr ?
							std::span<const Vec3>{
								a_shoe->vertices
							} :
							std::span<const Vec3>{},
					.normals = {},
					.triangles =
						a_shoe != nullptr ?
							std::span<
								const std::array<
									std::uint32_t,
									3>>{
								a_shoe->triangles
							} :
							std::span<
								const std::array<
									std::uint32_t,
									3>>{},
					.eligibleVertices = {}
				};
				const auto shoeConfig =
					MakeHintPlannerConfig();
				auto validation =
					ShapeFit::ValidateOutput(
						part.inputProof,
						recordedProof,
						part
							.outputVertexFingerprint,
						part.result,
						stocking.vertices,
						stocking.triangles,
						flatVertices,
						config,
						a_shoe != nullptr ?
							&shoeView :
							nullptr,
						a_shoe != nullptr ?
							&shoeConfig :
							nullptr,
						!part.topologyFallback &&
							hasFlatForShape,
						revalidateGeometry,
						displacementRecord &&
							!hasFlatForShape);
				if (!validation.valid)
				{
					part.result.status =
						ShapeFit::ShapeFitStatus::
							noCandidate;
					part.result.reason =
						"persisted_shape_fit_output_rejected";
					part.result.vertices.clear();
					logger::debug(
						"[UnknownShoeShapeFit] persisted result rejected shape='{}' reason='{}'",
						stocking.shapeName,
						validation.reason);
					result->parts.push_back(
						std::move(part));
					continue;
				}
				part.result.vertices =
					std::move(validation.finalVertices);
				part.result.normals =
					std::move(validation.finalNormals);
				part.result.stats = validation.stats;
				part.outputVertexFingerprint =
					validation.outputVertexFingerprint;
				part.reduced =
					part.topologyFallback ||
					part.result.stats.localFallbackVertices !=
						0;
				if (validation.repairedGeometry)
				{
					logger::debug(
						"[UnknownShoeShapeFit] persisted result constraints repaired shape='{}' vertices={} fallbacks={}",
						stocking.shapeName,
						part.result.stats.movedVertices,
						part.result.stats.localFallbackVertices);
				}
				if (!validation.reason.empty())
				{
					part.result.reason =
						validation.reason;
				}
				if (validation
						.residualShoePenetrationVertices !=
					    0 ||
				    validation
							.residualShoePenetrationTriangles !=
					    0)
				{
					logger::debug(
						"[UnknownShoeShapeFit] persisted result kept with residual shoe clearance shape='{}' vertices={} triangles={}",
						stocking.shapeName,
						validation
							.residualShoePenetrationVertices,
						validation
							.residualShoePenetrationTriangles);
				}
				result->flatReferenceUsed = true;
				++planned;
				result->parts.push_back(std::move(part));
			}
			if (planned == 0)
			{
				std::string rejectedDetail{"unknown"};
				std::string rejectedShape;
				for (const auto& part :
				     result->parts)
				{
					if (part.result.status ==
					    ShapeFit::ShapeFitStatus::planned)
					{
						continue;
					}
					rejectedShape = part.shapeName;
					if (!part.result.reason.empty())
					{
						rejectedDetail =
							part.result.reason;
					}
					break;
				}
				logger::debug(
					"[UnknownShoeShapeFit] persisted result cache miss reason=constraints_rejected detail='{}' shape='{}' profile='{}' stocking='{}' shoe='{}'",
					rejectedDetail,
					rejectedShape,
					a_snapshot.profileId,
					a_snapshot.stockingKey,
					a_snapshot.shoeKey);
				return nullptr;
			}
			return std::shared_ptr<
				const ShapeFitWorkerResult>(
				std::move(result));
		}

		[[nodiscard]] bool StoreShapeFitResult(
			const CachedShapeFitResult& a_record,
			std::string& a_error)
		{
			LoadShapeFitResultCache();
			auto next = shapeFitResultCache;
			std::erase_if(
				next,
				[&](const auto& a_entry) {
					const auto& existing = a_entry.second;
					return FoldAscii(existing.profileId) ==
						       FoldAscii(a_record.profileId) &&
					       FoldAscii(existing.stockingKey) ==
						       FoldAscii(
							       a_record.stockingKey) &&
					       FoldAscii(existing.shoeKey) ==
						       FoldAscii(a_record.shoeKey);
				});
			next[a_record.persistentKey] = a_record;
			const auto path =
				Manager::GetSingleton().ConfigDirectory() /
				kShapeFitResultCacheFile;
			if (!SaveShapeFitResultCache(
				    next,
				    path,
				    a_error))
			{
				return false;
			}
			shapeFitResultCache = std::move(next);
			return true;
		}

		void PersistShapeFitResult(
			const std::string_view a_persistentKey,
			const std::string_view a_productionContextKey,
			const Snapshot& a_snapshot,
			const int a_strength,
			const std::vector<CapturedGeometry>& a_stockings,
			const std::shared_ptr<
				const ShapeFitWorkerResult>&
				a_workerResult)
		{
			if (a_workerResult == nullptr ||
			    a_workerResult->contextKey !=
				    a_productionContextKey ||
			    a_workerResult->strength != a_strength ||
			    a_workerResult->algorithmVersion !=
				    ShapeFit::kProductionAlgorithmVersion ||
			    a_workerResult->coordinateSpace !=
				    ShapeFit::kProductionCoordinateSpace)
			{
				return;
			}
			if (a_workerResult->generation != 0 &&
			    !savedShapeFitResultGenerations
				     .insert(
					     a_workerResult->generation)
				     .second)
			{
				return;
			}
			CachedShapeFitResult record;
			record.cacheFormatVersion = 4;
			record.persistentKey =
				std::string{ a_persistentKey };
			record.productionContextKey =
				std::string{
					a_productionContextKey
				};
			record.profileId = a_snapshot.profileId;
			record.stockingKey =
				a_snapshot.stockingKey;
			record.shoeKey = a_snapshot.shoeKey;
			record.shoeName = a_snapshot.shoeName;
			record.updatedAt = NowUtcString();
			record.strength = a_strength;
			record.algorithmVersion =
				kShapeFitResultAlgorithmVersion;
			record.coordinateSpace =
				std::string{
					ShapeFit::kProductionCoordinateSpace
				};
			record.sourceFeetUsed =
				a_workerResult->sourceFeetUsed;
			record.targetPartitions =
				a_workerResult->targetPartitions;
			record.targetVertices =
				a_workerResult->targetVertices;

			std::size_t savedParts = 0;
			for (const auto& result :
			     a_workerResult->parts)
			{
				if (result.result.status !=
					    ShapeFit::ShapeFitStatus::planned ||
				    result.outputVertexFingerprint ==
					    0)
				{
					continue;
				}
				const auto stocking =
					std::ranges::find_if(
						a_stockings,
						[&](const auto& a_item) {
							return a_item
									   .shapeName ==
								       result
									       .shapeName &&
							       TopologySignature(
								       a_item
									       .vertices
									       .size(),
								       a_item
									       .triangles) ==
								       result
									       .topology;
						});
				if (stocking == a_stockings.end() ||
				    result.result.vertices.size() !=
					    stocking->vertices.size())
				{
					continue;
				}
				CachedShapeFitPart part;
				part.shapeName = stocking->shapeName;
				part.topology = result.topology;
				part.inputProof = result.inputProof;
				part.boundVertices =
					result.result.stats.boundVertices;
				part.clearanceFixes =
					result.result.stats.clearanceFixes;
				part.movedVertices =
					result.result.stats.movedVertices;
				part.localFallbackVertices =
					result.result.stats
						.localFallbackVertices;
				part.maxPushObserved =
					result.result.stats.maxPushObserved;
				part.maxPullObserved =
					result.result.stats.maxPullObserved;
				part.flippedTriangles =
					result.result.stats.flippedTriangles;
				part.minimumEdgeRatio =
					result.result.stats.minimumEdgeRatio;
				part.maximumEdgeRatio =
					result.result.stats.maximumEdgeRatio;
				part.outputVertexFingerprint =
					result.outputVertexFingerprint;
				part.topologyFallback =
					result.topologyFallback;
				part.sparseDisplacements = true;
				part.displacements.reserve(
					part.movedVertices);
				for (std::size_t vertex = 0;
				     vertex <
				     stocking->vertices.size();
				     ++vertex)
				{
					const Vec3 movement = Subtract(
						result.result.vertices[vertex],
						stocking->vertices[vertex]);
					const float movementSquared =
						movement.x * movement.x +
						movement.y * movement.y +
						movement.z * movement.z;
					if (movementSquared <= 1.0e-10F)
					{
						continue;
					}
					part.displacements.push_back(
						CachedShapeFitVertex{
							static_cast<
								std::uint32_t>(
								vertex),
							movement
						});
				}
				if (part.displacements.empty())
				{
					continue;
				}
				record.parts.push_back(std::move(part));
				++savedParts;
			}
			if (savedParts == 0)
			{
				return;
			}
			pendingShapeFitResult = std::move(record);
			{
				std::scoped_lock lock{ statusMutex };
				publishedStatus.shapeFitSavePending =
					true;
				publishedStatus.shapeFitSavePendingStrength =
					a_strength;
			}
			logger::debug(
				"[UnknownShoeShapeFit] result staged profile='{}' stocking='{}' shoe='{}' strength={} parts={}",
				a_snapshot.profileId,
				a_snapshot.stockingKey,
				a_snapshot.shoeKey,
				a_strength,
				savedParts);
			if (autoCalibrationTransaction.load() == 0)
			{
				std::string error;
				if (StoreShapeFitResult(
					    *pendingShapeFitResult,
					    error))
				{
					pendingShapeFitResult.reset();
					{
						std::scoped_lock lock{
							statusMutex
						};
						publishedStatus
							.shapeFitSavePending =
							false;
						publishedStatus
							.shapeFitSavePendingStrength =
							0;
					}
					logger::debug(
						"[UnknownShoeShapeFit] result persisted automatically profile='{}' stocking='{}' shoe='{}' strength={} parts={}",
						a_snapshot.profileId,
						a_snapshot.stockingKey,
						a_snapshot.shoeKey,
						a_strength,
						savedParts);
				}
				else
				{
					logger::warn(
						"[UnknownShoeShapeFit] automatic cache save failed; manual save remains available: {}",
						error);
				}
			}
		}

		[[nodiscard]] static std::string BuildShapeFitSessionKey(
			const std::string_view a_profileId,
			const std::string_view a_stockingKey,
			const std::string_view a_shoeKey,
			const int a_strength)
		{
			return std::format(
				"{}|{}|{}|{}",
				a_profileId,
				a_stockingKey,
				a_shoeKey,
				std::clamp(a_strength, 0, 100));
		}

		[[nodiscard]] static ShapeFitJob BuildShapeFitJob(
			const Snapshot& a_snapshot,
			const std::vector<CapturedGeometry>& a_stockings,
			const std::span<const std::vector<Vec3>> a_flatStockings,
			const CapturedFeetGeometry& a_sourceFeet,
			const CapturedFeetGeometry& a_targetFeet,
			const CapturedGeometry* a_shoe,
			const std::string& a_contextKey,
			const int a_strength)
		{
			ShapeFitJob job;
			job.contextKey = a_contextKey;
			job.profileId = a_snapshot.profileId;
			job.stockingKey = a_snapshot.stockingKey;
			job.shoeKey = a_snapshot.shoeKey;
			job.strength = a_strength;
			job.algorithmVersion =
				ShapeFit::kProductionAlgorithmVersion;
			job.coordinateSpace =
				std::string{
					ShapeFit::kProductionCoordinateSpace
				};
			job.sourceFeetUsed = a_sourceFeet.available;
			job.targetPartitions = a_targetFeet.partitionCount;
			job.targetVertices = a_targetFeet.vertices.size();
			job.plannerConfig = MakeHintPlannerConfig();
			job.sourceFeet.vertices = a_sourceFeet.vertices;
			job.sourceFeet.triangles = a_sourceFeet.triangles;
			job.sourceFeet.footWeights = a_sourceFeet.footWeights;
			job.sourceFeet.toeWeights = a_sourceFeet.toeWeights;
			job.targetFeet.vertices = a_targetFeet.vertices;
			job.targetFeet.triangles = a_targetFeet.triangles;
			job.targetFeet.footWeights = a_targetFeet.footWeights;
			job.targetFeet.toeWeights = a_targetFeet.toeWeights;
			if (a_shoe != nullptr)
			{
				job.shoeVertices = a_shoe->vertices;
				job.shoeTriangles = a_shoe->triangles;
			}
			job.parts.reserve(a_stockings.size());
			for (std::size_t stockingIndex = 0;
			     stockingIndex < a_stockings.size();
			     ++stockingIndex)
			{
				const auto& stocking = a_stockings[stockingIndex];
				if (!ShapeFit::AllowsShapeFitInput(
					    stocking.inputStatus))
				{
					continue;
				}
				const auto flatVertices =
					stockingIndex <
							a_flatStockings.size() ?
						std::span<const Vec3>{
							a_flatStockings[
								stockingIndex]
						} :
						std::span<const Vec3>{};
				ShapeFitJobPart part;
				part.sourceIndex = stockingIndex;
				part.shapeName = stocking.shapeName;
				part.topology = TopologySignature(
					stocking.vertices.size(),
					stocking.triangles);
				part.inputVertices =
					stocking.vertices.size();
				part.inputTriangles =
					stocking.triangles.size();
				part.inputProof =
					BuildShapeFitInputProof(
						a_snapshot,
						stocking,
						flatVertices,
						a_contextKey,
						a_strength);
				part.weightsUsable =
					HasUsableWeightVectors(
						stocking.footWeights,
						stocking.toeWeights,
						stocking.vertices.size());
				if (part.weightsUsable)
				{
					part.vertices = stocking.vertices;
					if (flatVertices.size() ==
						    stocking.vertices.size())
					{
						part.flatVertices.assign(
							flatVertices.begin(),
							flatVertices.end());
					}
					part.triangles = stocking.triangles;
					part.footWeights =
						stocking.footWeights;
					part.toeWeights =
						stocking.toeWeights;
				}
				job.parts.push_back(std::move(part));
			}
			return job;
		}

		[[nodiscard]] static ShapeFitWorkerResult RunShapeFitJob(
			const ShapeFitJob& a_job)
		{
			const auto started =
				std::chrono::steady_clock::now();
			ShapeFitWorkerResult result;
			result.generation = a_job.generation;
			result.contextKey = a_job.contextKey;
			result.profileId = a_job.profileId;
			result.stockingKey = a_job.stockingKey;
			result.shoeKey = a_job.shoeKey;
			result.strength = a_job.strength;
			result.algorithmVersion =
				a_job.algorithmVersion;
			result.coordinateSpace =
				a_job.coordinateSpace;
			result.sourceFeetUsed = a_job.sourceFeetUsed;
			result.targetPartitions = a_job.targetPartitions;
			result.targetVertices = a_job.targetVertices;
			result.parts.reserve(a_job.parts.size());
			const auto expectedShapeFitResultAbi =
				(static_cast<std::uint64_t>(
					 ShapeFit::kShapeFitResultAbiVersion) <<
				 32U) |
				sizeof(ShapeFit::ShapeFitResult);
			const bool shapeFitResultAbiMatches =
				ShapeFit::ProductionShapeFitResultAbiIdentity() ==
				expectedShapeFitResultAbi;
			if (!shapeFitResultAbiMatches)
			{
				logger::error(
					"[UnknownShoeShapeFit] production ABI mismatch expected={:016X} planner={:016X}; clean rebuild required",
					expectedShapeFitResultAbi,
					ShapeFit::ProductionShapeFitResultAbiIdentity());
			}
			const ShapeFit::WeightedFootView sourceFeetView{
				.vertices = a_job.sourceFeet.vertices,
				.triangles = a_job.sourceFeet.triangles,
				.footWeights = a_job.sourceFeet.footWeights,
				.toeWeights = a_job.sourceFeet.toeWeights
			};
			const ShapeFit::WeightedFootView targetFeetView{
				.vertices = a_job.targetFeet.vertices,
				.triangles = a_job.targetFeet.triangles,
				.footWeights = a_job.targetFeet.footWeights,
				.toeWeights = a_job.targetFeet.toeWeights
			};
			for (const auto& part : a_job.parts)
			{
				ShapeFitPartResult partResult;
				partResult.shapeName = part.shapeName;
				partResult.topology = part.topology;
				partResult.inputProof =
					part.inputProof;
				partResult.result.stats.inputVertices =
					part.inputVertices;
				partResult.result.stats.inputTriangles =
					part.inputTriangles;
				partResult.result.stats.targetVertices =
					a_job.targetVertices;
				partResult.result.stats.targetTriangles =
					a_job.targetFeet.triangles.size();
				if (!shapeFitResultAbiMatches)
				{
					partResult.result.status =
						ShapeFit::ShapeFitStatus::invalidInput;
					partResult.result.reason =
						"shape_fit_result_abi_mismatch";
					result.parts.push_back(
						std::move(partResult));
					continue;
				}
				if (!part.weightsUsable)
				{
					partResult.result.status =
						ShapeFit::ShapeFitStatus::
							missingSourceWeights;
					partResult.result.reason =
						"stocking_foot_toe_weights_unavailable";
					result.parts.push_back(
						std::move(partResult));
					continue;
				}
				if (part.flatVertices.size() !=
				    part.vertices.size())
				{
					partResult.result.status =
						ShapeFit::ShapeFitStatus::
							noCandidate;
					partResult.result.reason =
						"flat_stocking_reference_unavailable";
					result.parts.push_back(
						std::move(partResult));
					continue;
				}
				const MeshView stockingView{
					.vertices = part.vertices,
					.normals = {},
					.triangles = part.triangles,
					.eligibleVertices = {}
				};
				const MeshView flatStockingView{
					.vertices = part.flatVertices,
					.normals = {},
					.triangles = part.triangles,
					.eligibleVertices = {}
				};
				const auto config =
					MakeRuntimeShapeFitConfig(
						a_job.strength);
				partResult.result =
					ShapeFit::PlanReferenceShapeTransfer(
						stockingView,
						flatStockingView,
						part.footWeights,
						part.toeWeights,
						sourceFeetView,
						targetFeetView,
						config);
				if (partResult.result.status ==
					    ShapeFit::ShapeFitStatus::noCandidate &&
				    partResult.result.reason ==
					    "reference_foot_topology_mismatch")
				{
					logger::debug(
						"[UnknownShoeShapeFit] topology fallback selected shape='{}' exact_reason={}",
						partResult.shapeName,
						partResult.result.reason);
					partResult.topologyFallback = true;
					partResult.result =
						ShapeFit::PlanBoundShapeFit(
							stockingView,
							part.footWeights,
							part.toeWeights,
							sourceFeetView,
							targetFeetView,
							config);
					logger::debug(
						"[UnknownShoeShapeFit] topology fallback result shape='{}' status={} reason={} bound={} moved={}",
						partResult.shapeName,
						ShapeFit::StatusName(
							partResult.result.status),
						partResult.result.reason,
						partResult.result.stats
							.boundVertices,
						partResult.result.stats
							.movedVertices);
				}
				if (partResult.result.status ==
				    ShapeFit::ShapeFitStatus::planned)
				{
					std::size_t movedBeforeClearance = 0;
					std::size_t penetrationVertices = 0;
					std::size_t penetrationTriangles = 0;
					if (!a_job.shoeVertices.empty() &&
					    !a_job.shoeTriangles.empty() &&
					    partResult.result.vertices.size() ==
						    part.vertices.size())
					{
						std::vector<std::uint8_t>
							movedMask(
								part.vertices.size(),
								0);
						for (std::size_t vertex = 0;
						     vertex <
						     part.vertices.size();
						     ++vertex)
						{
							const auto& original =
								part
									.vertices
									[vertex];
							const auto& fitted =
								partResult
									.result
									.vertices
									[vertex];
							if (original.x ==
								    fitted.x &&
							    original.y ==
								    fitted.y &&
							    original.z ==
								    fitted.z)
							{
								continue;
							}
							movedMask[vertex] = 1;
							++movedBeforeClearance;
						}
						if (movedBeforeClearance != 0)
						{
							const auto originalNormals =
								BuildSmoothNormals(
									part
										.vertices,
									part
										.triangles);
							const auto fittedNormals =
								BuildSmoothNormals(
									partResult
										.result
										.vertices,
									part
										.triangles);
							const MeshView originalView{
								.vertices =
									part.vertices,
								.normals =
									originalNormals,
								.triangles =
									part.triangles,
								.eligibleVertices =
									{}
							};
							const MeshView fittedView{
								.vertices =
									partResult
										.result
										.vertices,
								.normals =
									fittedNormals,
								.triangles =
									part.triangles,
								.eligibleVertices =
									movedMask
							};
							const MeshView shoeView{
								.vertices =
									a_job
										.shoeVertices,
								.normals = {},
								.triangles =
									a_job
										.shoeTriangles,
								.eligibleVertices =
									{}
							};
							const auto penetrations =
								FindShapeFitShoePenetrations(
									originalView,
									fittedView,
									shoeView,
									MakeHintPlannerConfig());
							penetrationVertices =
								penetrations
									.vertices
									.size();
							penetrationTriangles =
								penetrations
									.triangles
									.size();
						}
					}
					const auto plannedMoved =
						movedBeforeClearance;
					if (!a_job.shoeVertices.empty() &&
					    !a_job.shoeTriangles.empty())
					{
						const MeshView shoeView{
							.vertices =
								a_job
									.shoeVertices,
							.normals = {},
							.triangles =
								a_job
									.shoeTriangles,
							.eligibleVertices = {}
						};
						ApplyLocalShapeFitClearance(
							stockingView,
							shoeView,
							MakeHintPlannerConfig(),
							config,
							partResult.result);
					}
					if (partResult.result.status ==
					    ShapeFit::ShapeFitStatus::planned)
					{
						std::size_t movedAfterClearance = 0;
						for (std::size_t vertex = 0;
						     vertex < part.vertices.size() &&
						     vertex <
							     partResult
								     .result
								     .vertices
								     .size();
						     ++vertex)
						{
							const auto& original =
								part
									.vertices
									[vertex];
							const auto& fitted =
								partResult
									.result
									.vertices
									[vertex];
							if (original.x !=
								    fitted.x ||
							    original.y !=
								    fitted.y ||
							    original.z !=
								    fitted.z)
							{
								++movedAfterClearance;
							}
						}
						logger::debug(
							"[UnknownShoeShapeFit] local shoe clearance shape='{}' vertex_penetrations={} triangle_penetrations={} moved_before={} moved_after={} clearance_fixes={}",
							partResult.shapeName,
							penetrationVertices,
							penetrationTriangles,
							plannedMoved,
							movedAfterClearance,
							partResult.result
								.stats
								.clearanceFixes);
					}
				}
				if (partResult.result.status ==
				    ShapeFit::ShapeFitStatus::planned)
				{
					partResult.outputVertexFingerprint =
						ShapeFit::FingerprintVertices(
							partResult.result
								.vertices);
					result.flatReferenceUsed = true;
					partResult.strengthApplied =
						static_cast<float>(a_job.strength);
					partResult.reduced =
						partResult.topologyFallback ||
						partResult.result.stats
								.localFallbackVertices !=
							0;
				}
				result.parts.push_back(std::move(partResult));
			}
			result.planMs =
				static_cast<std::uint64_t>(
					std::chrono::duration_cast<
						std::chrono::milliseconds>(
						std::chrono::steady_clock::now() -
						started)
						.count());
			return result;
		}

		[[nodiscard]] static std::shared_ptr<
			const ShapeFitWorkerResult>
			ValidateShapeFitWorkerResult(
				const std::shared_ptr<
					const ShapeFitWorkerResult>& a_result,
				const std::string_view a_contextKey,
				const Snapshot& a_snapshot,
				const std::vector<CapturedGeometry>& a_stockings,
				const std::span<const std::vector<Vec3>>
					a_flatStockings,
				const CapturedFeetGeometry& a_targetFeet,
				const CapturedGeometry* a_shoe,
				const int a_strength)
		{
			if (a_result == nullptr)
			{
				return nullptr;
			}
			if (a_result->contextKey != a_contextKey ||
			    a_result->profileId != a_snapshot.profileId ||
			    a_result->stockingKey !=
				    a_snapshot.stockingKey ||
			    a_result->shoeKey != a_snapshot.shoeKey ||
			    a_result->strength != a_strength ||
			    a_result->algorithmVersion !=
				    ShapeFit::kProductionAlgorithmVersion ||
			    a_result->coordinateSpace !=
				    ShapeFit::kProductionCoordinateSpace)
			{
				logger::warn(
					"[UnknownShoeShapeFit] result rejected before output gate reason=request_identity_mismatch profile='{}' stocking='{}' shoe='{}'",
					a_snapshot.profileId,
					a_snapshot.stockingKey,
					a_snapshot.shoeKey);
				return nullptr;
			}

			auto validated = std::make_shared<
				ShapeFitWorkerResult>(*a_result);
			validated->parts.clear();
			validated->parts.reserve(a_stockings.size());
			const auto config =
				MakeRuntimeShapeFitConfig(a_strength);
			const auto shoeConfig =
				MakeHintPlannerConfig();
			const MeshView shoeView{
				.vertices =
					a_shoe != nullptr ?
						std::span<const Vec3>{
							a_shoe->vertices
						} :
						std::span<const Vec3>{},
				.normals = {},
				.triangles =
					a_shoe != nullptr ?
						std::span<
							const std::array<
								std::uint32_t,
								3>>{
							a_shoe->triangles
						} :
						std::span<
							const std::array<
								std::uint32_t,
								3>>{},
				.eligibleVertices = {}
			};

			for (std::size_t stockingIndex = 0;
			     stockingIndex < a_stockings.size();
			     ++stockingIndex)
			{
				const auto& stocking =
					a_stockings[stockingIndex];
				if (!ShapeFit::AllowsShapeFitInput(
					    stocking.inputStatus))
				{
					continue;
				}
				const auto flatVertices =
					stockingIndex <
							a_flatStockings.size() ?
						std::span<const Vec3>{
							a_flatStockings[
								stockingIndex]
						} :
						std::span<const Vec3>{};
				ShapeFitPartResult normalized;
				normalized.shapeName =
					stocking.shapeName;
				normalized.topology =
					TopologySignature(
						stocking.vertices.size(),
						stocking.triangles);
				normalized.inputProof =
					BuildShapeFitInputProof(
						a_snapshot,
						stocking,
						flatVertices,
						a_contextKey,
						a_strength);
				const auto found =
					std::ranges::find_if(
						a_result->parts,
						[&](const auto& a_part) {
							return a_part.shapeName ==
									       normalized
										       .shapeName &&
							       a_part.topology ==
									       normalized
										       .topology;
						});
				if (found == a_result->parts.end())
				{
					normalized.result.status =
						ShapeFit::ShapeFitStatus::
							noCandidate;
					normalized.result.reason =
						"shape_fit_result_missing_for_input";
					validated->parts.push_back(
						std::move(normalized));
					continue;
				}
				normalized =
					*found;
				normalized.inputProof =
					BuildShapeFitInputProof(
						a_snapshot,
						stocking,
						flatVertices,
						a_contextKey,
						a_strength);
				if (normalized.result.status !=
				    ShapeFit::ShapeFitStatus::planned)
				{
					validated->parts.push_back(
						std::move(normalized));
					continue;
				}
				auto resultProof =
					found->inputProof;
				if (normalized.inputProof.source !=
					    resultProof.source &&
				    ShapeFit::AllowsShapeFitInput(
					    normalized.inputProof.source) &&
				    ShapeFit::AllowsShapeFitInput(
					    resultProof.source))
				{
					logger::debug(
						"[UnknownShoeShapeFit] accepted trusted source transition shape='{}' result_source='{}' current_source='{}'",
						stocking.shapeName,
						ShapeFit::GeometrySourceName(
							resultProof.source),
						ShapeFit::GeometrySourceName(
							normalized
								.inputProof
								.source));
					resultProof.source =
						normalized
							.inputProof
							.source;
				}
				auto validation =
					ShapeFit::ValidateOutput(
						normalized.inputProof,
						resultProof,
						found
							->outputVertexFingerprint,
						normalized.result,
						stocking.vertices,
						stocking.triangles,
						flatVertices,
						config,
						a_shoe != nullptr ?
							&shoeView :
							nullptr,
						a_shoe != nullptr ?
							&shoeConfig :
							nullptr,
						!normalized.topologyFallback,
						!normalized.persistedSparseFinalVertices);
				if (!validation.valid)
				{
					logger::warn(
						"[UnknownShoeShapeFit] output rejected shape='{}' reason='{}'",
						stocking.shapeName,
						validation.reason);
					normalized.result.status =
						ShapeFit::ShapeFitStatus::
							invalidInput;
					normalized.result.reason =
						"shape_fit_output_validation_rejected";
					normalized.result.vertices.clear();
					normalized.outputVertexFingerprint =
						0;
				}
				else
				{
					normalized.result.vertices =
						std::move(
							validation
								.finalVertices);
					normalized.result.normals =
						std::move(
							validation
								.finalNormals);
					normalized.result.stats =
						validation.stats;
					normalized.outputVertexFingerprint =
						validation
							.outputVertexFingerprint;
					normalized.reduced =
						normalized.topologyFallback ||
						normalized.result.stats
								.localFallbackVertices !=
						0;
					if (validation.repairedGeometry)
					{
						logger::debug(
							"[UnknownShoeShapeFit] worker result constraints repaired shape='{}' vertices={} fallbacks={}",
							stocking.shapeName,
							normalized.result.stats
								.movedVertices,
							normalized.result.stats
								.localFallbackVertices);
					}
					if (!validation.reason.empty())
					{
						normalized.result.reason =
							validation.reason;
					}
					if (validation
							.residualShoePenetrationVertices !=
						    0 ||
					    validation
								.residualShoePenetrationTriangles !=
						    0)
					{
						normalized.result.reason =
							validation.reason;
						logger::debug(
							"[UnknownShoeShapeFit] planned result kept with residual shoe clearance shape='{}' vertices={} triangles={}",
							stocking.shapeName,
							validation
								.residualShoePenetrationVertices,
							validation
								.residualShoePenetrationTriangles);
					}
				}
				validated->parts.push_back(
					std::move(normalized));
			}
			validated->flatReferenceUsed =
				std::ranges::any_of(
					validated->parts,
					[](const auto& a_part) {
						return a_part.result.status ==
						       ShapeFit::
							       ShapeFitStatus::
								       planned;
					});
			return std::shared_ptr<
				const ShapeFitWorkerResult>(
				std::move(validated));
		}

		void InvalidateShapeFit()
		{
			{
				std::scoped_lock lock{ shapeFitMutex };
				if (shapeFitRequestedContext.empty() &&
				    !shapeFitJob.has_value() &&
				    shapeFitReady == nullptr)
				{
					return;
				}
				++shapeFitRequestSequence;
				shapeFitRequestGeneration = 0;
				shapeFitRequestedContext.clear();
				shapeFitJob.reset();
				shapeFitReady.reset();
			}
			shapeFitCv.notify_all();
		}

		[[nodiscard]] ShapeFitSessionMode ObserveShapeFitSession(
			const std::string_view a_sessionKey)
		{
			bool invalidate = false;
			ShapeFitSessionMode mode = ShapeFitSessionMode::none;
			{
				std::scoped_lock lock{ shapeFitMutex };
				if (shapeFitSessionMode !=
					    ShapeFitSessionMode::none &&
				    shapeFitSessionKey != a_sessionKey)
				{
					shapeFitSessionMode =
						ShapeFitSessionMode::none;
					shapeFitSessionKey.clear();
					invalidate = true;
				}
				mode = shapeFitSessionMode;
			}
			if (invalidate)
			{
				shapeFitCalibrationRequested.store(false);
				autoCalibrationTransaction.store(0);
				InvalidateShapeFit();
			}
			return mode;
		}

		void CompleteShapeFitSession(
			const std::string_view a_sessionKey)
		{
			std::scoped_lock lock{ shapeFitMutex };
			shapeFitSessionKey = std::string{a_sessionKey};
			shapeFitSessionMode =
				ShapeFitSessionMode::completed;
		}

		void ClearShapeFitSession()
		{
			shapeFitCalibrationRequested.store(false);
			autoCalibrationTransaction.store(0);
			pendingShapeFitResult.reset();
			savedShapeFitMorphReapply.reset();
			{
				std::scoped_lock lock{ statusMutex };
				publishedStatus.shapeFitSavePending =
					false;
				publishedStatus.shapeFitSavePendingStrength =
					0;
				publishedStatus.lastAutoCalibrationFailure =
					ShapeFitState::disabled;
			}
			{
				std::scoped_lock lock{ shapeFitMutex };
				shapeFitSessionMode =
					ShapeFitSessionMode::none;
				shapeFitSessionKey.clear();
			}
			InvalidateShapeFit();
		}

		void ResolveAutoCalibration(
			const std::uint64_t a_transaction,
			const bool a_succeeded,
			const ShapeFitState a_failureState,
			const std::string_view a_reason)
		{
			if (a_transaction == 0)
			{
				return;
			}
			auto expected = a_transaction;
			if (!autoCalibrationTransaction.compare_exchange_strong(
					expected,
					0))
			{
				return;
			}
			shapeFitCalibrationRequested.store(false);
			if (!a_succeeded)
			{
				std::scoped_lock lock{ statusMutex };
				publishedStatus.lastAutoCalibrationFailure =
					a_failureState;
			}
			Manager::GetSingleton()
				.OnAutoCalibrationResolved(
					a_transaction,
					a_succeeded,
					a_reason);
		}

		[[nodiscard]] ShapeFitJobLookup LookupShapeFitContext(
			const std::string_view a_contextKey)
		{
			ShapeFitJobLookup lookup;
			{
				std::scoped_lock lock{ shapeFitMutex };
				if (shapeFitRequestGeneration == 0 ||
				    shapeFitRequestedContext != a_contextKey)
				{
					return lookup;
				}
				lookup.contextMatched = true;
				if (shapeFitReady != nullptr &&
				    shapeFitReady->generation ==
					    shapeFitRequestGeneration)
				{
					lookup.cacheHit = true;
					lookup.result = shapeFitReady;
				}
				else
				{
					lookup.pending = true;
				}
			}
			return lookup;
		}

		[[nodiscard]] ShapeFitJobLookup ResolveShapeFitJob(
			ShapeFitJob a_job)
		{
			ShapeFitJobLookup lookup;
			{
				std::scoped_lock lock{ shapeFitMutex };
				if (shapeFitRequestGeneration != 0 &&
				    shapeFitRequestedContext ==
					    a_job.contextKey)
				{
					lookup.contextMatched = true;
					if (shapeFitReady != nullptr &&
					    shapeFitReady->generation ==
						    shapeFitRequestGeneration)
					{
						lookup.cacheHit = true;
						lookup.result = shapeFitReady;
					}
					else
					{
						lookup.pending = true;
					}
					return lookup;
				}
				a_job.generation =
					++shapeFitRequestSequence;
				shapeFitRequestGeneration =
					a_job.generation;
				shapeFitRequestedContext =
					a_job.contextKey;
				shapeFitReady.reset();
				shapeFitJob = std::move(a_job);
				lookup.pending = true;
			}
			shapeFitCv.notify_one();
			return lookup;
		}

		void ShapeFitLoop()
		{
			while (true)
			{
				ShapeFitJob job;
				{
					std::unique_lock lock{ shapeFitMutex };
					shapeFitCv.wait(lock, [&]() {
						return shapeFitStop ||
						       shapeFitJob.has_value();
					});
					if (shapeFitStop)
					{
						return;
					}
					job = std::move(*shapeFitJob);
					shapeFitJob.reset();
				}
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
				AutoFitDiagnostics::Event(
					AutoFitDiagnostics::PluginEvent::
						shapeFitWorkerStarted,
					std::format(
						"generation={} profiles={} shapes={}",
						job.generation,
						job.profileId,
						job.parts.size()));
#endif

				ShapeFitWorkerResult result;
				try
				{
					result = RunShapeFitJob(job);
				}
				catch (...)
				{
					result.generation = job.generation;
					result.contextKey = job.contextKey;
					result.profileId = job.profileId;
					result.stockingKey = job.stockingKey;
					result.shoeKey = job.shoeKey;
					result.strength = job.strength;
					result.algorithmVersion =
						job.algorithmVersion;
					result.coordinateSpace =
						job.coordinateSpace;
					result.parts.reserve(job.parts.size());
					for (const auto& part : job.parts)
					{
						ShapeFitPartResult failed;
						failed.shapeName = part.shapeName;
						failed.topology = part.topology;
						failed.inputProof =
							part.inputProof;
						failed.result.status =
							ShapeFit::ShapeFitStatus::
								invalidInput;
						failed.result.reason =
							"shape_fit_worker_exception";
						result.parts.push_back(
							std::move(failed));
					}
				}

				bool current = false;
				std::uint64_t readyPlanMs = 0;
				{
					std::scoped_lock lock{ shapeFitMutex };
					current =
						!shapeFitStop &&
						shapeFitRequestGeneration ==
							job.generation &&
						shapeFitRequestedContext ==
							job.contextKey;
					if (current)
					{
						readyPlanMs = result.planMs;
						shapeFitReady =
							std::make_shared<
								const ShapeFitWorkerResult>(
								std::move(result));
					}
				}
				if (current)
				{
					logger::debug(
						"[UnknownShoeShapeFit] worker_ready generation={} profile='{}' stocking='{}' shoe='{}' worker_plan_ms={}",
						job.generation,
						job.profileId,
						job.stockingKey,
						job.shoeKey,
						readyPlanMs);
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
					AutoFitDiagnostics::Event(
						AutoFitDiagnostics::PluginEvent::shapeFitWorkerReady,
						std::format(
							"generation={} plan_ms={}",
							job.generation,
							readyPlanMs));
#endif
					Runtime::GetSingleton().RequestEvaluation(
						"shape_fit_worker_ready");
				}
				else
				{
					logger::debug(
						"[UnknownShoeShapeFit] cancelled generation={} reason=superseded",
						job.generation);
				}
			}
		}

		~Impl()
		{
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
			AutoFitDiagnostics::Stop(
				"runtime_shutdown");
#endif
			StopWorker();
		}

		void StartWorker()
		{
			if (dispatchThread.joinable())
			{
				return;
			}
			{
				std::scoped_lock lock{ requestMutex };
				dispatchStop = false;
			}
			{
				std::scoped_lock lock{ shapeFitMutex };
				shapeFitStop = false;
			}
			dispatchThread = std::thread(
				[this]() {
					DispatchLoop();
				});
			hintThread = std::thread(
				[this]() {
					HintLoop();
				});
			shapeFitThread = std::thread(
				[this]() {
					ShapeFitLoop();
				});
			postLoadRecoveryThread = std::thread(
				[this]() {
					PostLoadRecoveryLoop();
				});
		}

		void StopWorker()
		{
			{
				std::scoped_lock lock{ requestMutex };
				dispatchStop = true;
			}
			{
				std::scoped_lock lock{ hintMutex };
				hintStop = true;
			}
			{
				std::scoped_lock lock{ shapeFitMutex };
				shapeFitStop = true;
				shapeFitJob.reset();
			}
			{
				std::scoped_lock lock{
					postLoadRecoveryMutex
				};
				postLoadRecoveryStop = true;
			}
			dispatchCv.notify_all();
			postLoadRecoveryCv.notify_all();
			hintCv.notify_all();
			shapeFitCv.notify_all();
			if (dispatchThread.joinable())
			{
				dispatchThread.join();
			}
			if (hintThread.joinable())
			{
				hintThread.join();
			}
			if (shapeFitThread.joinable())
			{
				shapeFitThread.join();
			}
			if (postLoadRecoveryThread.joinable())
			{
				postLoadRecoveryThread.join();
			}
		}

		void CancelPostLoadRecovery()
		{
			{
				std::scoped_lock lock{
					postLoadRecoveryMutex
				};
				postLoadRecoveryArmed = false;
				++postLoadRecoverySequence;
			}
			postLoadRecoveryCv.notify_all();
		}

		void ArmPostLoadRecovery(
			const std::string_view a_finalReason,
			const std::chrono::milliseconds aDelay =
				std::chrono::milliseconds{ 1500 })
		{
			{
				std::scoped_lock lock{
					postLoadRecoveryMutex
				};
				postLoadRecoveryFinalReason = std::string{ a_finalReason };
				postLoadRecoveryDelay = aDelay;
				postLoadRecoveryArmed = true;
				++postLoadRecoverySequence;
			}
			postLoadRecoveryCv.notify_all();
		}

		void ArmPostLoadRecoveryIfIdle(
			const std::string_view a_finalReason,
			const std::chrono::milliseconds aDelay =
				std::chrono::milliseconds{ 1500 })
		{
			bool armed = false;
			{
				std::scoped_lock lock{
					postLoadRecoveryMutex
				};
				if (!postLoadRecoveryStop &&
				    !postLoadRecoveryArmed)
				{
					postLoadRecoveryFinalReason =
						std::string{ a_finalReason };
					postLoadRecoveryDelay = aDelay;
					postLoadRecoveryArmed = true;
					++postLoadRecoverySequence;
					armed = true;
				}
			}
			if (armed)
			{
				postLoadRecoveryCv.notify_all();
			}
		}

		[[nodiscard]] bool SceneVerificationActive() const noexcept
		{
			const auto deadlineNs =
				sceneVerificationDeadlineNs.load(
					std::memory_order_acquire);
			if (deadlineNs <= 0)
			{
				return false;
			}
			const auto nowNs =
				std::chrono::duration_cast<
					std::chrono::nanoseconds>(
					std::chrono::steady_clock::now()
						.time_since_epoch())
					.count();
			return nowNs < deadlineNs;
		}

		void BeginSceneVerification() noexcept
		{
			const auto deadline =
				std::chrono::steady_clock::now() +
				kSceneVerificationWindow;
			sceneVerificationDeadlineNs.store(
				std::chrono::duration_cast<
					std::chrono::nanoseconds>(
					deadline.time_since_epoch())
					.count(),
				std::memory_order_release);
		}

		void CancelSceneVerification() noexcept
		{
			sceneVerificationDeadlineNs.store(
				0,
				std::memory_order_release);
		}

		void ArmNextSceneVerificationIfNeeded(
			const std::string_view a_reason)
		{
			if (a_reason != "player_scene_change_final" &&
			    a_reason != "player_scene_verify")
			{
				return;
			}
			if (!SceneVerificationActive())
			{
				return;
			}
			ArmPostLoadRecoveryIfIdle(
				"player_scene_verify",
				kSceneVerificationInterval);
		}

		void PostLoadRecoveryLoop()
		{
			std::uint64_t handledSequence = 0;
			while (true)
			{
				std::uint64_t generation = 0;
				{
					std::unique_lock lock{
						postLoadRecoveryMutex
					};
					postLoadRecoveryCv.wait(
						lock,
						[&]() {
							return postLoadRecoveryStop ||
							       (postLoadRecoveryArmed &&
							        postLoadRecoverySequence !=
								        handledSequence);
						});
					if (postLoadRecoveryStop)
					{
						return;
					}
					if (!postLoadRecoveryArmed)
					{
						handledSequence =
							postLoadRecoverySequence;
						continue;
					}
					generation =
						postLoadRecoverySequence;
				}

				bool apply = false;
				std::string finalReason;
				{
					std::unique_lock lock{
						postLoadRecoveryMutex
					};
					postLoadRecoveryCv.wait_for(
						lock,
						postLoadRecoveryDelay,
						[&]() {
							return postLoadRecoveryStop ||
							       !postLoadRecoveryArmed ||
							       postLoadRecoverySequence !=
								       generation;
						});
					if (postLoadRecoveryStop)
					{
						return;
					}
					if (postLoadRecoveryArmed &&
					    postLoadRecoverySequence ==
						    generation)
					{
						postLoadRecoveryArmed = false;
						handledSequence =
							generation;
						finalReason =
							postLoadRecoveryFinalReason;
						apply = true;
					}
				}
				if (apply &&
				    autoCalibrationTransaction.load() ==
					    0)
				{
					Runtime::GetSingleton()
						.RequestEvaluation(finalReason);
				}
			}
		}

		void DispatchLoop()
		{
			std::uint64_t handledGeneration = 0;
			while (true)
			{
				std::unique_lock lock{ requestMutex };
				dispatchCv.wait(lock, [&]() {
					return dispatchStop ||
					       dispatchGeneration != handledGeneration;
				});
				if (dispatchStop)
				{
					return;
				}

				auto targetGeneration = dispatchGeneration;
				for (;;)
				{
					dispatchCv.wait_for(lock, kEvaluationDebounce);
					if (dispatchStop)
					{
						return;
					}
					if (dispatchGeneration != targetGeneration)
					{
						targetGeneration = dispatchGeneration;
						continue;
					}
					if (taskQueued.load())
					{
						continue;
					}
					break;
				}

				const auto reason = requestReason;
				handledGeneration = targetGeneration;
				lock.unlock();
				if (taskQueued.exchange(true))
				{
					continue;
				}
				auto* tasks = SKSE::GetTaskInterface();
				if (tasks == nullptr)
				{
					taskQueued.store(false);
					continue;
				}
				tasks->AddTask(
					[this, reason]() {
						logger::debug(
							"[UnknownShoeClipping] evaluation reason={}",
							reason);
						EvaluateMain(reason);
						taskQueued.store(false);
						dispatchCv.notify_one();
					});
			}
		}

		void HintLoop()
		{
			while (true)
			{
				HintJob job;
				{
					std::unique_lock lock{ hintMutex };
					hintCv.wait(lock, [&]() {
						return hintStop || hintJob.has_value();
					});
					if (hintStop)
					{
						return;
					}
					job = std::move(*hintJob);
					hintJob.reset();
				}
				try
				{
					BuildMaskPainterHint(job);
				}
				catch (...)
				{
					// A hint failure is optional UI state and must never
					// terminate the game thread or discard the open canvas.
					std::scoped_lock lock{ painterMutex };
					if (painterLoadCompleted == job.sessionRequest &&
					    painterHintRequest == job.request)
					{
						painterHintCompleted = job.request;
						painterHintSucceeded = false;
						painterHintMessage =
							"clipping hint worker failed";
						painterHintSuggestedHidden.clear();
					}
				}
			}
		}

		void Register()
		{
			if (ready.exchange(true))
			{
				return;
			}
			StartWorker();
			EventSink::GetSingleton()->Register();
			const auto* runtimeName =
				REL::Module::IsAE() ? "AE" : "SE";
			logger::info(
				"[UnknownShoeClipping] experiment runtime registered; runtime={} stockings=verified-cos shoes=auto-opaque",
				runtimeName);
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
			logger::info(
				"[SceneReconstructionDiag] temporary diagnostic build active; event-driven only; observation window=60s after a candidate event while a fit is applied");
#endif
		}

		void Retire(const RE::NiPointer<RE::NiSkinPartition>& a_partition)
		{
			if (a_partition)
			{
				retiredPartitions.emplace_back(
					std::chrono::steady_clock::now() + kRetainedPartitionLifetime,
					a_partition);
			}
		}

		void PurgeRetired()
		{
			const auto now = std::chrono::steady_clock::now();
			std::erase_if(
				retiredPartitions,
				[&](const auto& entry) { return entry.first <= now; });
		}

		struct RestoreShapeResult
		{
			RE::BSGeometry* geometry{};
			std::string shapeName;
			ShapeFit::GeometrySource status{
				ShapeFit::GeometrySource::abandoned
			};
		};

		struct RestoreAppliedReport
		{
			std::vector<RestoreShapeResult> shapes;
			std::size_t replacedCount{};
			std::size_t retryCount{};
			std::size_t abandonedCount{};

			[[nodiscard]] bool AllRestored() const noexcept
			{
				return replacedCount == 0 &&
				       retryCount == 0 &&
				       abandonedCount == 0;
			}
		};

		RestoreAppliedReport RestoreAppliedDetailed(
			const std::string_view a_reason)
		{
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
			AutoFitDiagnostics::Event(
				AutoFitDiagnostics::PluginEvent::restoreApplied,
				a_reason);
#endif
			RestoreAppliedReport report;
			currentShapeInputTrust =
				persistentShapeInputTrust;
			if (active.empty())
			{
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
				AutoFitDiagnostics::Event(
					AutoFitDiagnostics::PluginEvent::
						restoreCompleted,
					std::format(
						"reason={} path=active_geometry shapes=0 restored=0 replaced=0 retry=0 abandoned=0 complete=yes",
						a_reason));
#endif
				return report;
			}
			std::size_t restoredCount = 0;
			std::vector<ActivePartition> remaining;
			remaining.reserve(active.size());
			for (auto& entry : active)
			{
				const auto recordStatus =
					[&](const ShapeFit::GeometrySource a_status) {
						report.shapes.push_back(
							RestoreShapeResult{
								entry.geometry.get(),
								entry.shapeName,
								a_status
							});
						if (entry.geometry != nullptr)
						{
							currentShapeInputTrust[
								entry.geometry.get()] =
								a_status;
							if (ShapeFit::AllowsShapeFitInput(
									a_status))
							{
								persistentShapeInputTrust
									.erase(
										entry.geometry
											.get());
							}
							else
							{
								persistentShapeInputTrust[
									entry.geometry.get()] =
									a_status;
							}
						}
					};
				auto* current =
					entry.skin != nullptr ?
					entry.skin->skinPartition.get() :
					nullptr;
				if (current == nullptr)
				{
					Retire(entry.ours);
					++report.abandonedCount;
					recordStatus(
						ShapeFit::GeometrySource::abandoned);
					continue;
				}
				if (current == entry.ours.get())
				{
					RendererLock lock;
					if (lock &&
					    entry.original != nullptr &&
					    entry.skin->skinPartition.get() == entry.ours.get())
					{
						entry.skin->skinPartition = entry.original;
						++restoredCount;
						recordStatus(
							ShapeFit::GeometrySource::
								restoredExact);
						Retire(entry.ours);
						continue;
					}
					logger::warn(
						"[UnknownShoeClipping] direct restore deferred shape='{}'",
						entry.shapeName);
					++report.retryCount;
					recordStatus(
						ShapeFit::GeometrySource::retry);
					remaining.push_back(std::move(entry));
					continue;
				}
				// A replacement whose bytes exactly match the pre-fit base is
				// a known clean base again. Do not overwrite the pristine
				// baseline and let the normal cache replay path handle it.
				if (entry.original != nullptr &&
				    (current == entry.original.get() ||
				     PartitionsMatch(
					     current,
					     entry.original.get())))
				{
					Retire(entry.ours);
					++restoredCount;
					recordStatus(
						ShapeFit::GeometrySource::
							restoredExact);
					continue;
				}
				// A new pointer whose bytes already equal our fitted result
				// must not receive the same Delta a second time. Swap back to
				// the pre-fit base once, then let cache replay rebuild it.
				if (entry.ours != nullptr &&
				    current != entry.ours.get() &&
				    PartitionsMatch(current, entry.ours.get()))
				{
					RE::NiPointer<RE::NiSkinPartition>
						alreadyFitted;
					alreadyFitted.reset(current);
					RendererLock lock;
					if (lock &&
					    entry.original != nullptr &&
					    entry.skin->skinPartition.get() ==
						    current)
					{
						entry.skin->skinPartition =
							entry.original;
						Retire(alreadyFitted);
						Retire(entry.ours);
						++restoredCount;
						recordStatus(
							ShapeFit::GeometrySource::
								restoredExact);
						continue;
					}
					logger::warn(
						"[UnknownShoeClipping] fitted-copy restore deferred shape='{}'",
						entry.shapeName);
					++report.retryCount;
					recordStatus(
						ShapeFit::GeometrySource::retry);
					remaining.push_back(std::move(entry));
					continue;
				}
				// Any partition that is not our owned staging object is the
				// authoritative replacement installed by the engine or
				// another plugin. Never derive vertices by subtracting our old
				// delta from it: a refreshed partition may retain our indices
				// while containing different or unfitted positions.
				RE::NiPointer<RE::NiSkinPartition> currentPointer;
				currentPointer.reset(current);
				pristinePartitions[entry.geometry.get()] =
					PristinePartition{
						entry.geometry,
						entry.skin,
						std::move(currentPointer),
						entry.shapeName
					};
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
				AutoFitDiagnostics::Event(
					AutoFitDiagnostics::PluginEvent::
						pristineBaselineEstablished,
					std::format(
						"source=restore_external_replacement shape={} partition={}",
						entry.shapeName,
						reinterpret_cast<std::uintptr_t>(
							current)));
#endif
				Retire(entry.ours);
				++report.replacedCount;
				recordStatus(
					ShapeFit::GeometrySource::replacedUnverified);
				continue;
			}
			logger::info(
				"[UnknownShoeClipping] restore reason={} shapes={} restored={} replaced={} retry={} abandoned={}",
				a_reason,
				active.size(),
				restoredCount,
				report.replacedCount,
				report.retryCount,
				report.abandonedCount);
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
			AutoFitDiagnostics::Event(
				AutoFitDiagnostics::PluginEvent::
					restoreCompleted,
				std::format(
					"reason={} path=active_geometry shapes={} restored={} replaced={} retry={} abandoned={} complete={}",
					a_reason,
					active.size(),
					restoredCount,
					report.replacedCount,
					report.retryCount,
					report.abandonedCount,
					report.AllRestored() ? "yes" : "no"));
#endif
			active = std::move(remaining);
			return report;
		}

		bool RestoreApplied(const std::string_view a_reason)
		{
			return RestoreAppliedDetailed(a_reason).AllRestored() &&
			       persistentShapeInputTrust.empty();
		}

		bool RestorePristineApplied(
			const std::string_view a_reason)
		{
			if (pristinePartitions.empty())
			{
				return RestoreApplied(a_reason);
			}
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
			AutoFitDiagnostics::Event(
				AutoFitDiagnostics::PluginEvent::restoreApplied,
				std::format(
					"reason={} path=pristine_partition",
					a_reason));
#endif
			RendererLock lock;
			if (!lock)
			{
				logger::warn(
					"[UnknownShoeClipping] pristine restore deferred reason={} detail=renderer_lock_unavailable",
					a_reason);
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
				AutoFitDiagnostics::Event(
					AutoFitDiagnostics::PluginEvent::
						restoreCompleted,
					std::format(
						"reason={} path=pristine_partition shapes={} restored=0 complete=no detail=renderer_lock_unavailable",
						a_reason,
						pristinePartitions.size()));
#endif
				return false;
			}

			std::size_t restored = 0;
			bool complete = true;
			std::unordered_map<
				RE::BSGeometry*,
				PristinePartition>
				remaining;
			for (auto& [geometry, pristine] :
			     pristinePartitions)
			{
				if (pristine.skin == nullptr ||
				    pristine.partition == nullptr)
				{
					complete = false;
					remaining.emplace(
						geometry,
						std::move(pristine));
					continue;
				}
				auto* current =
					pristine.skin->skinPartition.get();
				if (current != pristine.partition.get())
				{
					RE::NiPointer<RE::NiSkinPartition>
						currentPointer;
					if (current != nullptr)
					{
						currentPointer.reset(current);
					}
					pristine.skin->skinPartition =
						pristine.partition;
					Retire(currentPointer);
					++restored;
				}

				for (auto iter = active.begin();
				     iter != active.end();)
				{
					if (iter->geometry.get() != geometry)
					{
						++iter;
						continue;
					}
					if (iter->ours != pristine.partition)
					{
						Retire(iter->ours);
					}
					if (iter->original != pristine.partition)
					{
						Retire(iter->original);
					}
					iter = active.erase(iter);
				}
				persistentShapeInputTrust.erase(
					geometry);
				currentShapeInputTrust.erase(
					geometry);
			}
			pristinePartitions =
				std::move(remaining);
			if (complete)
			{
				deferredStockingMeshBases.reset();
			}
			logger::info(
				"[UnknownShoeClipping] pristine restore reason={} shapes={} complete={}",
				a_reason,
				restored,
				complete ? "yes" : "no");
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
			AutoFitDiagnostics::Event(
				AutoFitDiagnostics::PluginEvent::
					restoreCompleted,
				std::format(
					"reason={} path=pristine_partition restored={} complete={}",
					a_reason,
					restored,
					complete ? "yes" : "no"));
#endif
			return complete;
		}

		void RequestPainterRefreshAfterApply()
		{
			std::uint64_t request = 0;
			{
				std::scoped_lock lock{ painterMutex };
				if (painterLoadCompleted != 0 &&
				    painterLoadSucceeded &&
				    painterSession != nullptr)
				{
					request = painterLoadCompleted;
				}
			}
			if (request != 0)
			{
				Runtime::GetSingleton().RequestMaskPainterGeometryRefresh(
					request);
			}
		}

		void EnsureMaskStoreLoaded()
		{
			if (maskStoreLoaded)
			{
				return;
			}
			maskStoreLoaded = true;
			const auto path =
				Manager::GetSingleton().ConfigDirectory() /
				"clipping-masks.json";
			const auto loaded = maskStore.Load(path);
			if (!loaded.ok)
			{
				logger::warn(
					"[UnknownShoeClipping] manual mask store unavailable: {}",
					loaded.message);
			}
			else
			{
				if (!loaded.message.empty())
				{
					logger::warn(
						"[UnknownShoeClipping] manual mask store: {}",
						loaded.message);
				}
				if (loaded.sourceSchemaVersion != 0)
				{
					logger::info(
						"[UnknownShoeClipping] manual mask store loaded schema={} appearance={} shoe={} migrated_legacy_to_shoe={}",
						loaded.sourceSchemaVersion,
						loaded.appearanceRecords,
						loaded.shoeRecords,
						loaded.legacyShoeRecords);
				}
			}
		}

		[[nodiscard]] static PlannerConfig MakeHintPlannerConfig()
		{
			// The hint is an opt-in helper, not a runtime policy. Keep one
			// fixed, inspectable diagnostic configuration so old per-shoe
			// automatic strengths can never silently change what is shown.
			constexpr auto strength = 50;
			constexpr auto curve = SurfaceCurveVersion::bounded;
			PlannerConfig config;
			config.surfaceEnabled = true;
			config.toeEnabled = true;
			config.toeRegionDepth = 3.5F;
			config.toeCoverDistance = 1.5F;
			config.toeMinimumNormalAlignment = 0.35F;
			config.relaxToeBoundary = true;
			config.toeOverflowDistance =
				ToeOverflowDistance(strength);
			config.toeOverflowMargin =
				ToeOverflowDistance(strength);
			config.toeOverflowRings =
				ToeOverflowRings(strength);
			config.surfaceOverflowDistance =
				SurfaceOverflowDistance(strength, curve);
			config.surfaceOverflowRings =
				SurfaceOverflowRings(strength, curve);
			config.surfaceOverflowMinimumNormalAlignment = 0.75F;
			config.surfaceOverflowMaxVerticesPerSeed =
				kSurfaceOverflowMaxVerticesPerSeed;
			config.surfaceOverflowMaxVerticesPerSeedMultiplier =
				kSurfaceOverflowMaxVerticesPerSeedMultiplier;
			config.surfaceOverflowMaxVerticesTotal =
				kSurfaceOverflowMaxVerticesTotal;
			config.islandCleanupDistance = 0.0F;
			config.maxIslandCleanupTriangles = 0;
			config.bridgeCleanupErosionRings = 2;
			return config;
		}

		void BuildMaskPainterHint(const HintJob& a_job)
		{
			std::string failure;
			std::vector<std::vector<std::uint32_t>> suggested;
			if (a_job.session == nullptr)
			{
				failure = "the mesh painter session is no longer current";
			}
			else if (a_job.session->shoeTriangles.empty())
			{
				failure =
					a_job.session->barefoot ?
						"barefoot has no shoe shell for clipping hints" :
						"the current shoe has no supported opaque shell";
			}
			else
			{
				const auto config = MakeHintPlannerConfig();
				const MeshView shoeView{
					.vertices = a_job.session->shoeVertices,
					.normals = {},
					.triangles = a_job.session->shoeTriangles,
					.eligibleVertices = {}
				};
				suggested.resize(a_job.session->parts.size());
				for (std::size_t index = 0;
				     index < a_job.session->parts.size();
				     ++index)
				{
					const auto& part =
						a_job.session->parts[index];
					const auto normals = BuildSmoothNormals(
						part.vertices,
						part.triangles);
					const MeshView stockingView{
						.vertices = part.vertices,
						.normals = normals,
						.triangles = part.triangles,
						.eligibleVertices = {}
					};
					const auto plan = PlanClipping(
						stockingView,
						shoeView,
						config);
					if (plan.status == PlanStatus::planned)
					{
						suggested[index] = plan.hiddenTriangles;
					}
				}
			}

			std::scoped_lock lock{ painterMutex };
			if (painterLoadCompleted == a_job.sessionRequest &&
			    painterHintRequest == a_job.request)
			{
				painterHintCompleted = a_job.request;
				painterHintSucceeded = failure.empty();
				painterHintMessage = std::move(failure);
				painterHintSuggestedHidden =
					failure.empty() ?
					std::move(suggested) :
					std::vector<
						std::vector<std::uint32_t>>{};
			}
		}

		[[nodiscard]] static std::uint32_t AdaptiveRefinedParentLimit(
			const std::size_t a_vertexCount,
			const std::size_t a_triangleCount) noexcept
		{
			if (a_vertexCount > 65535U ||
			    a_triangleCount > 65535U)
			{
				return 0;
			}
			const auto vertexBudget =
				static_cast<std::uint32_t>(
					(65535U - a_vertexCount) / 3U);
			const auto triangleBudget =
				static_cast<std::uint32_t>(
					(65535U - a_triangleCount) / 3U);
			return std::min({
				static_cast<std::uint32_t>(a_triangleCount),
				vertexBudget,
				triangleBudget
			});
		}

		[[nodiscard]] static std::vector<std::uint32_t>
		SelectAdaptiveRefinedParents(
			const std::vector<Vec3>& a_vertices,
			const std::vector<std::array<std::uint32_t, 3>>& a_triangles,
			const std::vector<Vec3>& a_shoeVertices,
			const std::span<const std::uint32_t> a_existing,
			const std::span<const std::uint32_t> a_priority)
		{
			const auto limit = AdaptiveRefinedParentLimit(
				a_vertices.size(),
				a_triangles.size());
			if (limit == 0)
			{
				return {};
			}
			std::vector<std::uint8_t> selected(
				a_triangles.size(),
				0);
			auto choose = [&](const std::uint32_t a_parent) {
				if (a_parent < selected.size())
				{
					selected[a_parent] = 1;
				}
			};
			for (const auto parent : a_existing)
			{
				choose(parent);
			}
			if (!a_existing.empty())
			{
				std::vector<std::uint32_t> result;
				for (std::size_t parent = 0;
				     parent < selected.size();
				     ++parent)
				{
					if (selected[parent])
					{
						result.push_back(
							static_cast<std::uint32_t>(parent));
					}
				}
				return result;
			}
			if (a_triangles.size() <= limit)
			{
				std::vector<std::uint32_t> result(
					a_triangles.size());
				std::ranges::iota(result, 0U);
				return result;
			}

			float lowX = std::numeric_limits<float>::max();
			float highX = std::numeric_limits<float>::lowest();
			for (const auto& vertex : a_vertices)
			{
				lowX = std::min(lowX, vertex.x);
				highX = std::max(highX, vertex.x);
			}
			float shoeLowX = std::numeric_limits<float>::max();
			float shoeHighX = std::numeric_limits<float>::lowest();
			for (const auto& vertex : a_shoeVertices)
			{
				shoeLowX = std::min(shoeLowX, vertex.x);
				shoeHighX = std::max(shoeHighX, vertex.x);
			}
			const auto symmetryPlaneX =
				a_shoeVertices.empty() ?
					(lowX + highX) * 0.5F :
					(shoeLowX + shoeHighX) * 0.5F;
			const auto mirrorTolerance =
				std::max(0.05F, (highX - lowX) * 0.001F);
			const auto mirrorTriangles =
				BuildMirrorTriangleMap(
					a_vertices,
					a_triangles,
					symmetryPlaneX,
					mirrorTolerance);
			std::size_t chosen = 0;
			const auto chooseWithMirror =
				[&](const std::uint32_t a_parent) {
					if (a_parent >= selected.size() ||
					    selected[a_parent])
					{
						return true;
					}
					auto mirror = a_parent;
					if (a_parent < mirrorTriangles.size() &&
					    mirrorTriangles[a_parent] >= 0)
					{
						mirror = static_cast<std::uint32_t>(
							mirrorTriangles[a_parent]);
					}
					const auto paired =
						mirror < selected.size() &&
						mirror != a_parent &&
						!selected[mirror];
					const auto needed =
						static_cast<std::size_t>(
							paired ? 2U : 1U);
					if (chosen + needed > limit)
					{
						return false;
					}
					selected[a_parent] = 1;
					if (paired)
					{
						selected[mirror] = 1;
					}
					chosen += needed;
					return true;
				};
			for (const auto parent : a_priority)
			{
				if (chosen >= limit)
				{
					break;
				}
				(void)chooseWithMirror(parent);
			}
			if (chosen >= limit)
			{
				std::vector<std::uint32_t> result;
				for (std::size_t parent = 0;
				     parent < selected.size();
				     ++parent)
				{
					if (selected[parent])
					{
						result.push_back(
							static_cast<std::uint32_t>(parent));
					}
				}
				return result;
			}

			constexpr auto kLarge = std::numeric_limits<float>::max();
			Vec3 shoeLow{ kLarge, kLarge, kLarge };
			Vec3 shoeHigh{ -kLarge, -kLarge, -kLarge };
			for (const auto& vertex : a_shoeVertices)
			{
				shoeLow.x = std::min(shoeLow.x, vertex.x);
				shoeLow.y = std::min(shoeLow.y, vertex.y);
				shoeLow.z = std::min(shoeLow.z, vertex.z);
				shoeHigh.x = std::max(shoeHigh.x, vertex.x);
				shoeHigh.y = std::max(shoeHigh.y, vertex.y);
				shoeHigh.z = std::max(shoeHigh.z, vertex.z);
			}
			struct Candidate
			{
				std::uint32_t parent{};
				float distanceSquared{};
			};
			std::vector<Candidate> candidates;
			candidates.reserve(a_triangles.size());
			for (std::size_t parent = 0;
			     parent < a_triangles.size();
			     ++parent)
			{
				if (selected[parent])
				{
					continue;
				}
				const auto& triangle = a_triangles[parent];
				const auto& first = a_vertices[triangle[0]];
				const auto& second = a_vertices[triangle[1]];
				const auto& third = a_vertices[triangle[2]];
				const Vec3 centroid{
					(first.x + second.x + third.x) / 3.0F,
					(first.y + second.y + third.y) / 3.0F,
					(first.z + second.z + third.z) / 3.0F
				};
				float distanceSquared = 0.0F;
				if (!a_shoeVertices.empty())
				{
					const auto clampedX =
						std::clamp(centroid.x, shoeLow.x, shoeHigh.x);
					const auto clampedY =
						std::clamp(centroid.y, shoeLow.y, shoeHigh.y);
					const auto clampedZ =
						std::clamp(centroid.z, shoeLow.z, shoeHigh.z);
					const float dx = centroid.x - clampedX;
					const float dy = centroid.y - clampedY;
					const float dz = centroid.z - clampedZ;
					distanceSquared =
						dx * dx + dy * dy + dz * dz;
				}
				else
				{
					distanceSquared = centroid.z * centroid.z;
				}
				candidates.push_back({
					static_cast<std::uint32_t>(parent),
					distanceSquared
				});
			}
			std::ranges::sort(
				candidates,
				[](const Candidate& a_left,
				   const Candidate& a_right) {
					if (a_left.distanceSquared !=
					    a_right.distanceSquared)
					{
						return a_left.distanceSquared <
						       a_right.distanceSquared;
					}
					return a_left.parent < a_right.parent;
				});
			for (const auto& candidate : candidates)
			{
				if (chosen >= limit)
				{
					break;
				}
				(void)chooseWithMirror(candidate.parent);
			}
			std::vector<std::uint32_t> result;
			for (std::size_t parent = 0;
			     parent < selected.size();
			     ++parent)
			{
				if (selected[parent])
				{
					result.push_back(
						static_cast<std::uint32_t>(parent));
				}
			}
			return result;
		}

		static void RebuildCulledIndices(
			PlanResult& a_plan,
			const std::span<const std::array<std::uint32_t, 3>> a_triangles)
		{
			std::vector<std::uint8_t> hidden(a_triangles.size(), 0);
			for (const auto triangle : a_plan.hiddenTriangles)
			{
				if (triangle < hidden.size())
				{
					hidden[triangle] = 1;
				}
			}
			a_plan.culledIndices.clear();
			a_plan.culledIndices.reserve(a_triangles.size() * 3U);
			for (std::size_t triangle = 0;
			     triangle < a_triangles.size();
			     ++triangle)
			{
				const auto& indices = a_triangles[triangle];
				if (hidden[triangle])
				{
					a_plan.culledIndices.push_back(indices[0]);
					a_plan.culledIndices.push_back(indices[0]);
					a_plan.culledIndices.push_back(indices[0]);
				}
				else
				{
					a_plan.culledIndices.push_back(indices[0]);
					a_plan.culledIndices.push_back(indices[1]);
					a_plan.culledIndices.push_back(indices[2]);
				}
			}
		}

		struct ResolvedMaskLayer
		{
			const ClipMaskRecord* record{};
			std::vector<std::uint32_t> hidden;
			std::vector<std::uint32_t> keepVisible;
			MeshSubdivision::TopologyResult topology;
			bool present{};
			bool stale{};
			bool subdivided{};
		};

		ResolvedMaskLayer ResolveMaskLayer(
			const ClipMaskLookup& a_lookup,
			const std::uint32_t a_originalVertexCount,
			const std::span<const std::array<std::uint32_t, 3>> a_triangles,
			const std::string_view a_shapeName,
			const std::string_view a_scopeName)
		{
			ResolvedMaskLayer result;
			if (a_lookup.record == nullptr)
			{
				return result;
			}
			if (a_lookup.topologyMismatch)
			{
				result.stale = true;
				return result;
			}
			const auto& record = *a_lookup.record;
			result.record = &record;
			result.present = true;
			if (record.identity.subdivision == 1)
			{
				result.hidden = record.hidden;
				result.keepVisible = record.keepVisible;
			}
			else if (record.identity.subdivision == 2)
			{
				if (record.refinedParents.empty())
				{
					result.hidden =
						MeshSubdivision::CollapseChildRangesToParents(
							record.hidden,
							a_triangles.size(),
							false);
					result.keepVisible =
						MeshSubdivision::CollapseChildRangesToParents(
							record.keepVisible,
							a_triangles.size(),
							false);
					result.subdivided = true;
				}
				else
				{
					std::string reason;
					if (MeshSubdivision::BuildAdaptiveMidpointTopology(
							a_originalVertexCount,
							a_triangles,
							record.refinedParents,
							result.topology,
							reason))
					{
						result.hidden =
							MeshSubdivision::CollapseMappedChildRangesToParents(
								record.hidden,
								result.topology.parentTriangle,
								a_triangles.size(),
								false);
						result.keepVisible =
							MeshSubdivision::CollapseMappedChildRangesToParents(
								record.keepVisible,
								result.topology.parentTriangle,
								a_triangles.size(),
								false);
						result.subdivided = true;
					}
					else
					{
						result.stale = true;
						logger::warn(
							"[UnknownShoeClipping] {} mask subdivision fallback shape='{}' scope={} reason={}",
							a_scopeName == "appearance" ?
								"appearance" :
								"shoe",
							a_shapeName,
							a_scopeName,
							reason);
					}
				}
			}
			NormalizeTriangleRanges(
				result.hidden,
				a_triangles.size());
			NormalizeTriangleRanges(
				result.keepVisible,
				a_triangles.size());
			return result;
		}

		struct MappedTopologyMask
		{
			std::vector<std::uint32_t> hidden;
			std::vector<std::uint32_t> keepVisible;
		};

		std::vector<std::uint32_t> MapTopologyRanges(
			const std::span<const std::uint32_t> a_parentHidden,
			const std::span<const std::uint32_t> a_parentKeepVisible,
			const ResolvedMaskLayer& a_layer,
			const std::size_t a_parentTriangleCount,
			const MeshSubdivision::TopologyResult* a_targetTopology,
			const bool a_targetSubdivided,
			const bool a_keepVisible)
		{
			if (!a_targetSubdivided)
			{
				const auto source = a_keepVisible ?
					std::span<const std::uint32_t>{ a_parentKeepVisible } :
					std::span<const std::uint32_t>{ a_parentHidden };
				return std::vector<std::uint32_t>{
					source.begin(),
					source.end()
				};
			}
			std::vector<std::uint8_t> wholeParent(
				a_parentTriangleCount,
				0);
			std::vector<std::uint8_t> parentSlots(
				a_parentTriangleCount * 4U,
				0);
			if (a_layer.record == nullptr ||
			    a_layer.stale)
			{
				return {};
			}
			const auto source =
				a_keepVisible ?
					std::span<const std::uint32_t>{
						a_layer.record->keepVisible
					} :
					std::span<const std::uint32_t>{
						a_layer.record->hidden
					};
			if (a_layer.record->identity.subdivision == 1)
			{
				for (const auto parent : source)
				{
					if (parent < wholeParent.size())
					{
						wholeParent[parent] = 1;
					}
				}
			}
			else if (a_layer.record->refinedParents.empty())
			{
				for (const auto child : source)
				{
					const auto parent = child / 4U;
					const auto slot = child % 4U;
					if (parent < a_parentTriangleCount)
					{
						parentSlots[parent * 4U + slot] = 1;
					}
				}
			}
			else
			{
				std::vector<std::uint8_t> sourceRefined(
					a_parentTriangleCount,
					0);
				for (const auto parent :
				     a_layer.topology.refinedParents)
				{
					if (parent < sourceRefined.size())
					{
						sourceRefined[parent] = 1;
					}
				}
				for (const auto child : source)
				{
					if (child >= a_layer.topology.parentTriangle.size())
					{
						continue;
					}
					const auto parent =
						a_layer.topology.parentTriangle[child];
					const auto slot =
						a_layer.topology.childSlot[child];
					if (parent < a_parentTriangleCount && slot < 4U)
					{
						if (sourceRefined[parent])
						{
							parentSlots[parent * 4U + slot] = 1;
						}
						else
						{
							wholeParent[parent] = 1;
						}
					}
				}
			}

			std::vector<std::uint32_t> result;
			if (a_targetTopology == nullptr)
			{
				// Legacy full subdivision: four fixed children per parent.
				for (std::size_t parent = 0;
				     parent < a_parentTriangleCount;
				     ++parent)
				{
					for (std::uint32_t slot = 0; slot < 4U; ++slot)
					{
						if (wholeParent[parent] ||
						    parentSlots[parent * 4U + slot])
						{
							result.push_back(
								static_cast<std::uint32_t>(
									parent * 4U + slot));
						}
					}
				}
				return result;
			}

			std::vector<std::uint8_t> targetRefined(
				a_parentTriangleCount,
				0);
			for (const auto parent :
			     a_targetTopology->refinedParents)
			{
				if (parent < targetRefined.size())
				{
					targetRefined[parent] = 1;
				}
			}
			for (std::size_t child = 0;
			     child < a_targetTopology->triangles.size();
			     ++child)
			{
				const auto parent =
					a_targetTopology->parentTriangle[child];
				if (parent >= a_parentTriangleCount)
				{
					continue;
				}
				const auto slot =
					a_targetTopology->childSlot[child];
				const bool selected =
					wholeParent[parent] ||
					(targetRefined[parent] &&
					 slot < 4U &&
					 parentSlots[parent * 4U + slot]) ||
					(!targetRefined[parent] &&
					 std::ranges::any_of(
						 parentSlots.begin() +
							 static_cast<
								 std::ptrdiff_t>(
								 parent * 4U),
						 parentSlots.begin() +
							 static_cast<
								 std::ptrdiff_t>(
								 parent * 4U + 4U),
						 [](const std::uint8_t a_value) {
							 return a_value != 0;
						 }));
				if (selected)
				{
					result.push_back(
						static_cast<std::uint32_t>(child));
				}
			}
			return result;
		}

		MappedTopologyMask MapLayerMaskToTopology(
			const ResolvedMaskLayer& a_layer,
			const std::size_t a_parentTriangleCount,
			const MeshSubdivision::TopologyResult* a_targetTopology,
			const bool a_targetSubdivided)
		{
			return {
				.hidden = MapTopologyRanges(
					a_layer.hidden,
					a_layer.keepVisible,
					a_layer,
					a_parentTriangleCount,
					a_targetTopology,
					a_targetSubdivided,
					false),
				.keepVisible = MapTopologyRanges(
					a_layer.hidden,
					a_layer.keepVisible,
					a_layer,
					a_parentTriangleCount,
					a_targetTopology,
					a_targetSubdivided,
					true)
			};
		}

		MaskIdentity MakeMaskIdentity(
			const Snapshot& a_snapshot,
			const std::string_view a_shapeName,
			const std::uint64_t a_topology,
			const MaskScope a_scope)
		{
			return {
				.profileId = a_snapshot.profileId,
				.stockingKey = a_snapshot.stockingKey,
				.shoeKey =
					a_scope == MaskScope::shoe ?
						a_snapshot.shoeKey :
						std::string{},
				.shapeName = std::string{a_shapeName},
				.topology = a_topology,
				.subdivision = 1,
				.scope = a_scope
			};
		}

		void BuildMaskPainterSession(const std::uint64_t a_requestId)
		{
			std::string failure;
			std::shared_ptr<MaskPainterSession> session;
			const auto settings = Manager::GetSingleton().GetSettings();
			if (settings.safeUninstallMode ||
			    !settings.clippingExperiment)
			{
				failure = "3D adjustment is disabled in the current safety state";
			}

			auto* player = RE::PlayerCharacter::GetSingleton();
			if (failure.empty() && player == nullptr)
			{
				failure = "player is unavailable";
			}
			const auto biped =
				failure.empty() ? player->GetBiped(false) : nullptr;
			if (failure.empty() && !biped)
			{
				failure = "player biped is unavailable";
			}
			const auto snapshot = Manager::GetSingleton().GetSnapshot();
			if (failure.empty() &&
			    (!snapshot.stockingApplicable ||
			     !snapshot.profileVerified))
			{
				failure = "current stocking profile is unsupported";
			}
			auto* stockingObject = failure.empty() ?
				FindCurrentStockingObject(*biped, snapshot) :
				nullptr;
			if (failure.empty() && stockingObject == nullptr)
			{
				failure = "current verified stocking object is unavailable";
			}
			std::vector<CapturedGeometry> stockings;
			std::vector<CapturedGeometry> activeStockings;
			OptionalGeometryCapture shoeCapture;
			if (failure.empty())
			{
				std::vector<std::pair<
					RE::BSGeometry*,
					RE::NiSkinPartition*>>
					partitionOverrides;
				partitionOverrides.reserve(active.size());
				for (const auto& entry : active)
				{
					if (entry.geometry != nullptr &&
					    entry.skin != nullptr &&
					    entry.original != nullptr &&
					    entry.skin->skinPartition.get() ==
						    entry.ours.get())
					{
						partitionOverrides.emplace_back(
							entry.geometry.get(),
							entry.original.get());
					}
				}
				stockings = CaptureAllStockingGeometries(
					stockingObject->partClone.get(),
					partitionOverrides);
				if (stockings.empty())
				{
					failure = "no capturable stocking shapes";
				}
				else
				{
					// Keep the base capture for mask identity and subdivision
					// reconstruction, then read the currently active
					// partitions so the opened 3D session shows the same
					// fitted vertices as the rendered world.
					activeStockings =
						CaptureAllStockingGeometries(
							stockingObject->partClone.get());
				}
			}
			if (failure.empty())
			{
				const auto& feet =
					biped->objects[RE::BIPED_OBJECTS::kFeet];
				if (snapshot.shoeKey.empty())
				{
					shoeCapture.reason = "barefoot";
				}
				else
				{
					shoeCapture = CaptureAllShoeGeometries(
						feet.partClone.get());
				}
			}

			if (failure.empty())
			{
				EnsureMaskStoreLoaded();
				session = std::make_shared<MaskPainterSession>();
				session->profileId = snapshot.profileId;
				session->stockingKey = snapshot.stockingKey;
				session->shoeKey = snapshot.shoeKey;
				session->shoeName = snapshot.shoeName;
				session->barefoot = snapshot.shoeKey.empty();
				session->scope =
					session->barefoot ?
						MaskScope::appearance :
						MaskScope::shoe;
				session->shoeGeometryAvailable =
					shoeCapture.available;
				session->shoeGeometryReason =
					std::move(shoeCapture.reason);
				session->heelElevation = snapshot.heelElevation;
				session->channels.reserve(snapshot.channels.size());
				for (const auto& channel : snapshot.channels)
				{
					session->channels.emplace_back(
						channel.name,
						channel.value);
				}
				session->shoeVertices =
					std::move(shoeCapture.geometry.vertices);
				session->shoeNormals = BuildSmoothNormals(
					session->shoeVertices,
					shoeCapture.geometry.triangles);
				session->shoeTriangles =
					std::move(shoeCapture.geometry.triangles);
				std::size_t activeCanvasShapes = 0;
				for (const auto& stocking : stockings)
				{
					MaskPainterPart part;
					part.shapeName = stocking.shapeName;
					part.topology = TopologySignature(
						stocking.vertices.size(),
						stocking.triangles);
					part.runtimeTopology = part.topology;
					part.vertices = stocking.vertices;
					part.triangles = stocking.triangles;
					const auto baseIdentity = MakeMaskIdentity(
						snapshot,
						stocking.shapeName,
						part.topology,
						session->scope);
					const auto lookup = maskStore.Find(
						baseIdentity,
						stocking.triangles.size());
					const auto appearanceLookup =
						session->scope == MaskScope::shoe ?
							maskStore.Find(
								MakeMaskIdentity(
									snapshot,
									stocking.shapeName,
									part.topology,
									MaskScope::appearance),
								stocking.triangles.size()) :
							ClipMaskLookup{};
					const auto* refinementRecord =
						lookup.record != nullptr &&
								!lookup.topologyMismatch &&
								lookup.record->identity.subdivision == 2 ?
							lookup.record :
							(appearanceLookup.record != nullptr &&
									 !appearanceLookup.topologyMismatch &&
									 appearanceLookup.record->identity
											 .subdivision == 2 ?
									appearanceLookup.record :
									nullptr);
					const auto active = std::ranges::find_if(
						activeStockings,
						[&](const CapturedGeometry& a_capture) {
							return a_capture.geometry.get() ==
								       stocking.geometry.get() &&
							       a_capture.shapeName ==
								       stocking.shapeName;
						});
					const auto matchesRuntimeTopology =
						[](const CapturedGeometry& a_capture,
						   const auto& a_targetTriangles) {
							if (a_capture.triangles.size() !=
							    a_targetTriangles.size())
							{
								return false;
							}
							return std::ranges::all_of(
								std::views::iota(
									std::size_t{ 0 },
									a_targetTriangles.size()),
								[&](const std::size_t a_index) {
									const auto& live =
										a_capture.triangles[
											a_index];
									const bool hidden =
										live[0] == live[1] &&
										live[1] == live[2];
									return hidden ||
									       live ==
										       a_targetTriangles[
											       a_index];
								});
						};
					const bool activeUsesBaseTopology =
						active != activeStockings.end() &&
						matchesRuntimeTopology(
							*active,
							stocking.triangles);
					// uint16 indices cannot expand every parent on dense
					// stockings. Refine the nearest shoe-area parents and
					// persist that exact parent set for runtime replay.
					std::vector<std::uint32_t> priorityParents;
					if (refinementRecord != nullptr &&
					    refinementRecord->refinedParents.empty())
					{
						priorityParents.reserve(
							refinementRecord->hidden.size() +
							refinementRecord->keepVisible.size());
						for (const auto child :
						     refinementRecord->hidden)
						{
							priorityParents.push_back(child / 4U);
						}
						for (const auto child :
						     refinementRecord->keepVisible)
						{
							priorityParents.push_back(child / 4U);
						}
						NormalizeTriangleRanges(
							priorityParents,
							stocking.triangles.size());
					}
					const auto requestedParents =
						SelectAdaptiveRefinedParents(
							stocking.vertices,
							stocking.triangles,
							session->shoeVertices,
							refinementRecord != nullptr ?
								refinementRecord->refinedParents :
								std::vector<std::uint32_t>{},
							priorityParents);
					MeshSubdivision::TopologyResult subdivision;
					std::string subdivisionReason;
					if (!requestedParents.empty() &&
					    MeshSubdivision::BuildAdaptiveMidpointTopology(
							static_cast<std::uint32_t>(
								stocking.vertices.size()),
							stocking.triangles,
							requestedParents,
							subdivision,
							subdivisionReason))
					{
						if (activeUsesBaseTopology)
						{
							// The runtime already fell back to the base
							// topology. Keep the canvas on that same
							// topology, but retain the child-to-parent map
							// below so an adaptive mask can be displayed
							// and edited with the same coarse result.
							logger::info(
								"[UnknownShoeClipping] canvas follows runtime base topology shape='{}' refined_children={}",
								stocking.shapeName,
								subdivision.triangles.size());
							part.refinedParents =
								subdivision.refinedParents;
							part.parentTriangle =
								subdivision.parentTriangle;
							part.refinedRuntimeTopology =
								TopologySignature(
									subdivision.VertexCount(),
									subdivision.triangles);
						}
						else
						{
							part.subdivision = 2;
							part.refinedParents =
								subdivision.refinedParents;
							part.parentTriangle =
								subdivision.parentTriangle;
							part.vertices.resize(
								subdivision.VertexCount());
							for (std::size_t edge = 0;
							     edge <
							     subdivision.midpointEdges.size();
							     ++edge)
							{
								const auto& endpoints =
									subdivision.midpointEdges[edge];
								const auto& first =
									stocking.vertices[endpoints[0]];
								const auto& second =
									stocking.vertices[endpoints[1]];
								part.vertices[
									subdivision.originalVertexCount +
									static_cast<std::uint32_t>(edge)] = {
									(first.x + second.x) * 0.5F,
									(first.y + second.y) * 0.5F,
									(first.z + second.z) * 0.5F
								};
							}
							part.triangles.clear();
							part.triangles.reserve(
								subdivision.triangles.size());
							for (const auto& child :
							     subdivision.triangles)
							{
								part.triangles.push_back({
									child[0],
									child[1],
									child[2]
								});
							}
							logger::info(
								"[UnknownShoeClipping] subdivision canvas applied shape='{}' original_vertices={} refined_vertices={} original_triangles={} refined_triangles={} refined_parents={}",
								stocking.shapeName,
								stocking.vertices.size(),
								subdivision.VertexCount(),
								stocking.triangles.size(),
								subdivision.triangles.size(),
								subdivision.refinedParents.size());
							part.runtimeTopology =
								TopologySignature(
									part.vertices.size(),
									part.triangles);
						}
					}
					else
					{
						if (subdivisionReason.empty())
						{
							subdivisionReason =
								"subdivision_no_budget";
						}
						part.vertices = stocking.vertices;
						part.triangles = stocking.triangles;
						logger::warn(
							"[UnknownShoeClipping] subdivision fallback shape='{}' reason={}",
							stocking.shapeName,
							subdivisionReason);
					}
					const bool activeTopologyCompatible =
						active != activeStockings.end() &&
						matchesRuntimeTopology(
							*active,
							part.triangles);
					if (activeTopologyCompatible)
					{
						const auto copyVertices = std::min(
							active->vertices.size(),
							part.vertices.size());
						std::copy_n(
							active->vertices.begin(),
							copyVertices,
							part.vertices.begin());
						++activeCanvasShapes;
					}
					part.normals = BuildSmoothNormals(
						part.vertices,
						part.triangles);
					part.autoHidden.assign(
						part.triangles.size(),
						0);
					part.savedStale =
						lookup.topologyMismatch &&
						lookup.record != nullptr;
					if (lookup.record != nullptr &&
					    !lookup.topologyMismatch)
					{
						if (lookup.record->identity.subdivision ==
						    part.subdivision)
						{
							if (part.subdivision == 2 &&
							    lookup.record->refinedParents.empty())
							{
								part.savedHidden =
									MeshSubdivision::
										RemapFullSubdivisionRangesToAdaptive(
											lookup.record->hidden,
											part.parentTriangle,
											subdivision.childSlot);
								part.savedKeepVisible =
									MeshSubdivision::
										RemapFullSubdivisionRangesToAdaptive(
											lookup.record->keepVisible,
											part.parentTriangle,
											subdivision.childSlot);
							}
							else
							{
								part.savedHidden =
									lookup.record->hidden;
								part.savedKeepVisible =
									lookup.record->keepVisible;
							}
						}
						else if (part.subdivision == 2 &&
						         lookup.record->identity.subdivision == 1)
						{
							part.savedHidden =
								MeshSubdivision::
									ExpandParentRangesToChildren(
										lookup.record->hidden,
										part.parentTriangle,
										part.triangles.size());
							part.savedKeepVisible =
								MeshSubdivision::
									ExpandParentRangesToChildren(
										lookup.record->keepVisible,
										part.parentTriangle,
										part.triangles.size());
						}
						else if (part.subdivision == 1 &&
						         lookup.record->identity.subdivision == 2)
						{
							if (lookup.record->refinedParents.empty())
							{
								const auto parentCount =
									part.triangles.size();
								part.savedHidden =
									MeshSubdivision::
										CollapseChildRangesToParents(
											lookup.record->hidden,
											parentCount,
											true);
								part.savedKeepVisible =
									MeshSubdivision::
										CollapseChildRangesToParents(
											lookup.record->keepVisible,
											parentCount,
											false);
							}
							else if (!subdivision.parentTriangle.empty())
							{
								part.savedHidden =
									MeshSubdivision::
										CollapseMappedChildRangesToParents(
											lookup.record->hidden,
											subdivision
												.parentTriangle,
											part.triangles.size(),
											false);
								part.savedKeepVisible =
									MeshSubdivision::
										CollapseMappedChildRangesToParents(
											lookup.record->keepVisible,
											subdivision
												.parentTriangle,
											part.triangles.size(),
											false);
							}
							else
							{
								part.savedStale = true;
							}
						}
						NormalizeTriangleRanges(
							part.savedHidden,
							part.triangles.size());
						NormalizeTriangleRanges(
							part.savedKeepVisible,
							part.triangles.size());
					}
					if (appearanceLookup.record != nullptr)
					{
						const auto context = ResolveMaskLayer(
							appearanceLookup,
							static_cast<std::uint32_t>(
								stocking.vertices.size()),
							stocking.triangles,
							stocking.shapeName,
							"appearance");
						if (context.present && !context.stale)
						{
							if (part.subdivision == 2 &&
							    !part.parentTriangle.empty())
							{
								auto mapped =
									MapLayerMaskToTopology(
										context,
										stocking.triangles.size(),
										&subdivision,
										true);
								part.contextHidden =
									std::move(mapped.hidden);
								part.contextKeepVisible =
									std::move(mapped.keepVisible);
							}
							else
							{
								part.contextHidden =
									std::move(context.hidden);
								part.contextKeepVisible =
									std::move(context.keepVisible);
							}
							NormalizeTriangleRanges(
								part.contextHidden,
								part.triangles.size());
							NormalizeTriangleRanges(
								part.contextKeepVisible,
								part.triangles.size());
						}
					}
					session->parts.push_back(std::move(part));
				}
				logger::info(
					"[UnknownShoeClipping] canvas session ready scope={} barefoot={} shoe_geometry={} reason={} parts={} active_geometry={}/{}",
					MaskScopeName(session->scope),
					session->barefoot ? "on" : "off",
					session->shoeGeometryAvailable ? "available" : "unavailable",
					session->shoeGeometryReason.empty() ?
						"none" :
						session->shoeGeometryReason,
					session->parts.size(),
					activeCanvasShapes,
					session->parts.size());
			}

			std::uint64_t refreshPendingRequest = 0;
			{
				std::scoped_lock lock{ painterMutex };
				if (painterLoadRequest == a_requestId)
				{
					painterLoadCompleted = a_requestId;
					painterLoadSucceeded = failure.empty();
					painterLoadMessage = std::move(failure);
					painterSession =
						failure.empty() ?
						std::move(session) :
						nullptr;
					painterGeometryRefreshStale = false;
					painterGeometryRefreshMessage.clear();
					if (painterLoadSucceeded)
					{
						refreshPendingRequest =
							painterGeometryRefreshPendingRequest
								.exchange(0);
					}
				}
			}
			if (refreshPendingRequest != 0)
			{
				Runtime::GetSingleton()
					.RequestMaskPainterGeometryRefresh(
						a_requestId);
			}
		}

		void RefreshMaskPainterGeometryMain(
			const std::uint64_t a_sessionRequestId)
		{
			std::shared_ptr<const MaskPainterSession> current;
			{
				std::scoped_lock lock{ painterMutex };
				if (painterLoadCompleted != a_sessionRequestId ||
				    !painterLoadSucceeded ||
				    painterSession == nullptr)
				{
					return;
				}
				current = painterSession;
			}
			const auto markGeometryStale =
				[this, a_sessionRequestId, &current](
					const std::string_view a_message) {
					std::scoped_lock lock{ painterMutex };
					if (painterLoadCompleted ==
						    a_sessionRequestId &&
					    painterSession.get() ==
						    current.get())
					{
						painterGeometryRefreshStale =
							true;
						painterGeometryRefreshMessage =
							std::string{
								a_message
							};
					}
				};

			const auto snapshot =
				Manager::GetSingleton().GetSnapshot();
			const auto expectedScope =
				snapshot.shoeKey.empty() ?
					MaskScope::appearance :
					MaskScope::shoe;
			if (FoldAscii(current->profileId) !=
				    FoldAscii(snapshot.profileId) ||
			    FoldAscii(current->stockingKey) !=
				    FoldAscii(snapshot.stockingKey) ||
			    FoldAscii(current->shoeKey) !=
				    FoldAscii(snapshot.shoeKey) ||
			    current->scope != expectedScope)
			{
				logger::debug(
					"[UnknownShoeClipping] canvas geometry refresh kept the original draft session because equipment changed owner='{}|{}|{}' current='{}|{}|{}' request={}",
					current->profileId,
					current->stockingKey,
					current->shoeKey,
					snapshot.profileId,
					snapshot.stockingKey,
					snapshot.shoeKey,
					a_sessionRequestId);
				return;
			}

			const auto settings = Manager::GetSingleton().GetSettings();
			if (settings.safeUninstallMode ||
			    !settings.clippingExperiment)
			{
				return;
			}
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (player == nullptr)
			{
				markGeometryStale(
					"player is unavailable");
				return;
			}
			const auto biped = player->GetBiped(false);
			if (!biped)
			{
				markGeometryStale(
					"player biped is unavailable");
				return;
			}
			const auto* stockingObject =
				FindCurrentStockingObject(*biped, snapshot);
			if (stockingObject == nullptr ||
			    stockingObject->partClone == nullptr)
			{
				markGeometryStale(
					"current verified hosiery geometry is unavailable");
				return;
			}

			const auto stockings = CaptureAllStockingGeometries(
				stockingObject->partClone.get());
			if (stockings.empty())
			{
				markGeometryStale(
					"no hosiery Shape could be captured");
				return;
			}

			// 只在运行时副本中替换顶点位置与法线；三角形拓扑、手动遮罩、
			// 撤销历史和相机参数保持不变，避免重建整个画布会话。
			auto refreshed =
				std::make_shared<MaskPainterSession>(*current);
			bool matched = false;
			for (auto& part : refreshed->parts)
			{
				const auto captureTopology =
					[](const CapturedGeometry& a_capture) {
						return TopologySignature(
							a_capture.vertices.size(),
							a_capture.triangles);
					};
				auto found = std::ranges::find_if(
					stockings,
					[&](const CapturedGeometry& a_capture) {
						return a_capture.shapeName == part.shapeName &&
						       captureTopology(a_capture) ==
							   part.runtimeTopology;
					});
				const bool alreadyRefined =
					found != stockings.end();
				bool baseProjectionFromRefinedRuntime = false;
				if (!alreadyRefined)
				{
					found = std::ranges::find_if(
						stockings,
						[&](const CapturedGeometry& a_capture) {
							return a_capture.shapeName ==
								       part.shapeName &&
							       captureTopology(a_capture) ==
								       part.topology;
						});
				}
				if (found == stockings.end() &&
				    part.refinedRuntimeTopology != 0)
				{
					found = std::ranges::find_if(
						stockings,
						[&](const CapturedGeometry& a_capture) {
							return a_capture.shapeName ==
								       part.shapeName &&
							       captureTopology(a_capture) ==
								       part
									       .refinedRuntimeTopology;
						});
					baseProjectionFromRefinedRuntime =
						found != stockings.end();
				}
				if (found == stockings.end())
				{
					continue;
				}
				if (alreadyRefined)
				{
					part.vertices = found->vertices;
				}
				else if (baseProjectionFromRefinedRuntime)
				{
					if (found->vertices.size() <
					    part.vertices.size())
					{
						continue;
					}
					part.vertices.assign(
						found->vertices.begin(),
						found->vertices.begin() +
							static_cast<std::ptrdiff_t>(
								part.vertices.size()));
				}
				else if (part.subdivision == 2 &&
				    !part.parentTriangle.empty())
				{
					MeshSubdivision::TopologyResult topology;
					std::string reason;
					if (!MeshSubdivision::BuildAdaptiveMidpointTopology(
							static_cast<std::uint32_t>(
								found->vertices.size()),
							found->triangles,
							part.refinedParents,
							topology,
							reason) ||
					    topology.VertexCount() !=
						    part.vertices.size() ||
					    topology.triangles.size() !=
						    part.triangles.size())
					{
						continue;
					}
					std::vector<Vec3> expanded =
						found->vertices;
					expanded.resize(topology.VertexCount());
					for (std::size_t edge = 0;
					     edge < topology.midpointEdges.size();
					     ++edge)
					{
						const auto& endpoints =
							topology.midpointEdges[edge];
						const auto& first =
							found->vertices[endpoints[0]];
						const auto& second =
							found->vertices[endpoints[1]];
						expanded[
							topology.originalVertexCount +
							static_cast<std::uint32_t>(edge)] = {
							(first.x + second.x) * 0.5F,
							(first.y + second.y) * 0.5F,
							(first.z + second.z) * 0.5F
						};
					}
					part.vertices = std::move(expanded);
				}
				else
				{
					if (found->vertices.size() !=
					    part.vertices.size())
					{
						continue;
					}
					part.vertices = found->vertices;
				}
				part.normals = BuildSmoothNormals(
					part.vertices,
					part.triangles);
				matched = true;
			}
			if (!matched)
			{
				markGeometryStale(
					"Shape topology changed; rebuild the 3D session");
				logger::debug(
					"[UnknownShoeClipping] canvas geometry refresh found no matching runtime topology request={}",
					a_sessionRequestId);
				return;
			}

			refreshed->heelElevation = snapshot.heelElevation;
			refreshed->channels.clear();
			refreshed->channels.reserve(snapshot.channels.size());
			for (const auto& channel : snapshot.channels)
			{
				refreshed->channels.emplace_back(
					channel.name,
					channel.value);
			}

			bool updated = false;
			{
				std::scoped_lock lock{ painterMutex };
				if (painterLoadCompleted == a_sessionRequestId &&
				    painterSession.get() == current.get())
				{
					painterSession = std::move(refreshed);
					painterGeometryRefreshStale =
						false;
					painterGeometryRefreshMessage.clear();
					updated = true;
				}
			}
			if (updated)
			{
				logger::debug(
					"[UnknownShoeClipping] canvas geometry refreshed request={}",
					a_sessionRequestId);
			}
			else
			{
				logger::debug(
					"[UnknownShoeClipping] canvas geometry refresh discarded because the session changed request={}",
					a_sessionRequestId);
			}
		}

		void SaveMaskPainterSession(
			const std::uint64_t a_sessionRequestId,
			const std::uint64_t a_saveRequestId,
			std::vector<MaskPainterPartSave> a_parts)
		{
			std::string failure;
			std::shared_ptr<const MaskPainterSession> session;
			{
				std::scoped_lock lock{ painterMutex };
				if (painterLoadCompleted != a_sessionRequestId ||
				    !painterLoadSucceeded ||
				    painterSession == nullptr)
				{
					failure =
						"the mesh painter session is no longer current";
				}
				else
				{
					session = painterSession;
				}
			}

			if (failure.empty())
			{
				EnsureMaskStoreLoaded();
				auto next = maskStore;
				for (auto& part : a_parts)
				{
					const auto found = std::ranges::find_if(
						session->parts,
						[&part](const MaskPainterPart& a_part) {
							return a_part.shapeName == part.shapeName &&
							       a_part.topology == part.topology &&
							       a_part.subdivision ==
								       part.subdivision &&
							       a_part.refinedParents ==
								       part.refinedParents;
						});
					if (found == session->parts.end())
					{
						failure = std::format(
							"mask shape/topology mismatch for '{}'",
							part.shapeName);
						break;
					}
					ClipMaskRecord record;
					record.identity = {
						.profileId = session->profileId,
						.stockingKey = session->stockingKey,
						.shoeKey =
							session->scope == MaskScope::shoe ?
								session->shoeKey :
								std::string{},
						.shapeName = found->shapeName,
						.topology = found->topology,
						.subdivision = found->subdivision,
						.scope = session->scope
					};
					record.hidden = std::move(part.hidden);
					record.keepVisible =
						std::move(part.keepVisible);
					record.refinedParents =
						found->refinedParents;
					next.Upsert(
						std::move(record),
						found->triangles.size());
				}
				if (failure.empty())
				{
					const auto path =
						Manager::GetSingleton().ConfigDirectory() /
						"clipping-masks.json";
					if (!next.Save(path, failure))
					{
						failure = std::format(
							"could not save clipping-masks.json: {}",
							failure);
					}
					else
					{
						maskStore = std::move(next);
					}
				}
			}

			bool saved = false;
			{
				std::scoped_lock lock{ painterMutex };
				if (painterSaveRequest == a_saveRequestId)
				{
					painterSaveCompleted = a_saveRequestId;
					painterSaveSucceeded = failure.empty();
					painterSaveMessage = std::move(failure);
					saved = painterSaveSucceeded;
				}
			}
			if (saved)
			{
				Runtime::GetSingleton().RequestEvaluation(
					"manual_mask_saved");
			}
		}

		void SetStatus(
			std::string a_status,
			const ShapeFitState a_shapeFitState = ShapeFitState::disabled,
			const ClippingState a_clippingState = ClippingState::disabled)
		{
			const auto changed = a_status != lastStatus;
			lastStatus = a_status;
			{
				std::scoped_lock lock{ statusMutex };
				publishedStatus.text = std::move(a_status);
				publishedStatus.shapeFitState = a_shapeFitState;
				publishedStatus.clippingState = a_clippingState;
				publishedStatus.shapeFitApplied = false;
				publishedStatus.clippingApplied = false;
				publishedStatus.shapeFitReduced = false;
				publishedStatus.shapeFitSkippedForPenetration = false;
				publishedStatus.movedVertices = 0;
				publishedStatus.fittedBoundVertices = 0;
				publishedStatus.fitClearanceFixes = 0;
				publishedStatus.fitLocalFallbacks = 0;
				publishedStatus.shapeFitStrengthApplied = 0.0F;
				publishedStatus.fitTargetPartitions = 0;
				publishedStatus.fitTargetVertices = 0;
				publishedStatus.fitUsedSourceFeet = false;
				publishedStatus.hiddenTriangles = 0;
				publishedStatus.surfaceDirectTriangles = 0;
				publishedStatus.surfaceEdgeTriangles = 0;
				publishedStatus.toeDirectTriangles = 0;
				publishedStatus.toeEdgeTriangles = 0;
				publishedStatus.footSoleIslandTriangles = 0;
				publishedStatus.footSoleBridgeTriangles = 0;
				publishedStatus.manualHiddenTriangles = 0;
				publishedStatus.manualKeptTriangles = 0;
				publishedStatus.shapeFitSavePending =
					pendingShapeFitResult.has_value();
				publishedStatus.shapeFitSavePendingStrength =
					pendingShapeFitResult.has_value() ?
						pendingShapeFitResult->strength :
						0;
			}
			if (changed)
			{
				logger::info("[UnknownShoeClipping] {}", lastStatus);
			}
		}

		void SetAppliedStatus(std::string a_status,
		                      const ShapeFitState a_shapeFitState,
		                      const ClippingState a_clippingState,
		                      const bool a_shapeFitApplied,
		                      const bool a_clippingApplied,
		                      const bool a_shapeFitReduced,
		                      const bool a_shapeFitSkippedForPenetration,
		                      const std::size_t a_movedVertices,
		                      const std::size_t a_fittedBoundVertices,
		                      const std::size_t a_fitClearanceFixes,
		                      const std::size_t a_fitLocalFallbacks,
		                      const float a_shapeFitStrengthApplied,
		                      const std::uint32_t a_fitTargetPartitions,
		                      const std::size_t a_fitTargetVertices,
		                      const bool a_fitUsedSourceFeet,
		                      const std::size_t a_hiddenTriangles,
		                      const std::size_t a_surfaceDirectTriangles,
		                      const std::size_t a_surfaceEdgeTriangles,
		                      const std::size_t a_toeDirectTriangles,
		                      const std::size_t a_toeEdgeTriangles,
		                      const std::size_t a_footSoleIslandTriangles,
		                      const std::size_t a_footSoleBridgeTriangles,
		                      const std::size_t a_manualHiddenTriangles,
		                      const std::size_t a_manualKeptTriangles)
		{
			const auto changed = a_status != lastStatus;
			lastStatus = std::move(a_status);
			{
				std::scoped_lock lock{ statusMutex };
				publishedStatus = {
					lastStatus,
					a_shapeFitState,
					a_clippingState,
					a_shapeFitApplied,
					a_clippingApplied,
					a_shapeFitReduced,
					a_shapeFitSkippedForPenetration,
					a_movedVertices,
					a_fittedBoundVertices,
					a_fitClearanceFixes,
					a_fitLocalFallbacks,
					a_shapeFitStrengthApplied,
					a_fitTargetPartitions,
					a_fitTargetVertices,
					a_fitUsedSourceFeet,
					a_hiddenTriangles,
					a_surfaceDirectTriangles,
					a_surfaceEdgeTriangles,
					a_toeDirectTriangles,
					a_toeEdgeTriangles,
					a_footSoleIslandTriangles,
					a_footSoleBridgeTriangles,
					a_manualHiddenTriangles,
					a_manualKeptTriangles
				};
				publishedStatus.shapeFitSavePending =
					pendingShapeFitResult.has_value();
				publishedStatus.shapeFitSavePendingStrength =
					pendingShapeFitResult.has_value() ?
						pendingShapeFitResult->strength :
						0;
			}
			if (changed)
			{
				logger::info("[UnknownShoeClipping] {}", lastStatus);
			}
		}

#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
		[[nodiscard]] static std::uint64_t
			DiagnosticAllPositionFingerprint(
				const std::vector<Vec3>& a_vertices) noexcept
		{
			auto hash = HashValue(
				1469598103934665603ULL,
				a_vertices.size());
			for (std::size_t index = 0;
			     index < a_vertices.size();
			     ++index)
			{
				const auto& vertex = a_vertices[index];
				hash = HashValue(
					hash,
					static_cast<std::uint32_t>(index));
				hash = HashFloat(hash, vertex.x);
				hash = HashFloat(hash, vertex.y);
				hash = HashFloat(hash, vertex.z);
			}
			return hash;
		}

		[[nodiscard]] static std::uint64_t
			DiagnosticPositionFingerprint(
				const std::vector<Vec3>& a_vertices,
				const std::vector<std::uint32_t>& a_indices) noexcept
		{
			auto hash = HashValue(
				1469598103934665603ULL,
				a_indices.size());
			for (const auto index : a_indices)
			{
				if (index >= a_vertices.size())
				{
					return 0;
				}
				const auto& vertex =
					a_vertices[index];
				hash = HashValue(hash, index);
				hash = HashFloat(hash, vertex.x);
				hash = HashFloat(hash, vertex.y);
				hash = HashFloat(hash, vertex.z);
			}
			return hash;
		}

		[[nodiscard]] static std::optional<std::uint64_t>
			DiagnosticAllNormalFingerprint(
				const CapturedGeometry& a_geometry)
		{
			if (a_geometry.partition == nullptr ||
			    a_geometry.partition->numPartitions == 0 ||
			    a_geometry.partition->partitions[0].buffData ==
				    nullptr)
			{
				return std::nullopt;
			}
			const auto& buffers =
				a_geometry.partition->partitions[0].buffData;
			if (buffers->rawVertexData == nullptr ||
			    !buffers->vertexDesc.HasFlag(
				    RE::BSGraphics::Vertex::VF_NORMAL))
			{
				return std::nullopt;
			}
			const auto stride =
				buffers->vertexDesc.GetSize();
			const auto offset =
				buffers->vertexDesc.GetAttributeOffset(
					RE::BSGraphics::Vertex::VA_NORMAL);
			if (stride == 0 ||
			    offset + 4U > stride)
			{
				return std::nullopt;
			}
			auto hash = HashValue(
				1469598103934665603ULL,
				a_geometry.vertexCount);
			for (std::size_t index = 0;
			     index < a_geometry.vertexCount;
			     ++index)
			{
				const auto base =
					index * stride + offset;
				hash = HashValue(
					hash,
					static_cast<std::uint32_t>(index));
				for (std::size_t byte = 0;
				     byte < 4U;
				     ++byte)
				{
					hash = HashValue(
						hash,
						static_cast<std::uint8_t>(
							buffers
								->rawVertexData
									[base +
									 byte]));
				}
			}
			return hash;
		}

		[[nodiscard]] static std::optional<std::uint64_t>
			DiagnosticNormalFingerprint(
				const CapturedGeometry& a_geometry,
				const std::vector<std::uint32_t>& a_indices)
		{
			if (a_geometry.partition == nullptr ||
			    a_geometry.partition->numPartitions == 0 ||
			    a_geometry.partition->partitions[0].buffData ==
				    nullptr)
			{
				return std::nullopt;
			}
			const auto& buffers =
				a_geometry.partition->partitions[0].buffData;
			if (buffers->rawVertexData == nullptr ||
			    !buffers->vertexDesc.HasFlag(
				    RE::BSGraphics::Vertex::VF_NORMAL))
			{
				return std::nullopt;
			}
			const auto stride =
				buffers->vertexDesc.GetSize();
			const auto offset =
				buffers->vertexDesc.GetAttributeOffset(
					RE::BSGraphics::Vertex::VA_NORMAL);
			if (stride == 0 ||
			    offset + 4U > stride)
			{
				return std::nullopt;
			}
			auto hash = HashValue(
				1469598103934665603ULL,
				a_indices.size());
			for (const auto index : a_indices)
			{
				if (index >= a_geometry.vertexCount)
				{
					return std::nullopt;
				}
				const auto base =
					static_cast<std::size_t>(index) *
							stride +
					offset;
				hash = HashValue(hash, index);
				for (std::size_t byte = 0;
				     byte < 4U;
				     ++byte)
				{
					hash = HashValue(
						hash,
						static_cast<std::uint8_t>(
							buffers
								->rawVertexData
									[base +
									 byte]));
				}
			}
			return hash;
		}

		[[nodiscard]] static std::uint64_t
			DiagnosticLayoutFingerprint(
				const CapturedGeometry& a_geometry) noexcept
		{
			auto hash = HashValue(
				1469598103934665603ULL,
				a_geometry.vertexCount);
			hash = HashValue(
				hash,
				a_geometry.triangles.size());
			hash = HashValue(
				hash,
				a_geometry.partitionCount);
			hash = HashValue(
				hash,
				a_geometry.vertexStride);
			if (a_geometry.partition != nullptr)
			{
				hash = HashValue(
					hash,
					a_geometry.partition
						->numPartitions);
				hash = HashValue(
					hash,
					a_geometry.partition
						->vertexCount);
				for (const auto& partition :
				     a_geometry.partition
					     ->partitions)
				{
					hash = HashValue(
						hash,
						partition
							.triangles);
					hash = HashValue(
						hash,
						partition.vertices);
					if (partition.buffData !=
					    nullptr)
					{
						auto desc =
							partition.buffData
								->vertexDesc;
						hash = HashValue(
							hash,
							desc.GetSize());
						hash = HashValue(
							hash,
							desc.HasFlag(
								RE::BSGraphics::
									Vertex::
										VF_NORMAL));
						hash = HashValue(
							hash,
							desc.HasFlag(
								RE::BSGraphics::
									Vertex::
										VF_TANGENT));
						hash = HashValue(
							hash,
							desc.HasFlag(
								RE::BSGraphics::
									Vertex::
										VF_FULLPREC));
					}
				}
			}
			return hash;
		}

		[[nodiscard]] std::vector<
			AutoFitDiagnostics::MorphObservation>
			DiagnosticMorphObservation(
				RE::Actor& a_player,
				const std::vector<std::string>& a_channels) const
		{
			std::vector<
				AutoFitDiagnostics::MorphObservation>
				result;
			const auto& skee =
				SKEEIntegration::GetSingleton();
			result.reserve(a_channels.size());
			for (const auto& channel : a_channels)
			{
				AutoFitDiagnostics::MorphObservation
					observation;
				observation.channel = channel;
				observation.namespacedValue =
					skee.GetNamespacedMorphValue(
						a_player,
						channel);
				observation.aggregateValue =
					skee.GetAggregateMorphValue(
						a_player,
						channel);
				observation.keys =
					skee.GetMorphKeyValues(
						a_player,
						channel);
				result.push_back(
					std::move(observation));
			}
			return result;
		}

		[[nodiscard]] static std::size_t
			DiagnosticVisibleVertexCount(
				const CapturedGeometry& a_geometry) noexcept
		{
			std::vector<std::uint8_t> seen(
				a_geometry.vertexCount,
				0);
			for (const auto& triangle :
			     a_geometry.triangles)
			{
				if (triangle[0] == triangle[1] ||
				    triangle[0] == triangle[2] ||
				    triangle[1] == triangle[2])
				{
					continue;
				}
				for (const auto index : triangle)
				{
					if (index < seen.size())
					{
						seen[index] = 1;
					}
				}
			}
			return static_cast<std::size_t>(
				std::ranges::count(seen, 1U));
		}

		[[nodiscard]] static std::size_t
			DiagnosticVisibleTriangleCount(
				const CapturedGeometry& a_geometry) noexcept
		{
			std::size_t count = 0;
			for (const auto& triangle :
			     a_geometry.triangles)
			{
				if (triangle[0] != triangle[1] &&
				    triangle[0] != triangle[2] &&
				    triangle[1] != triangle[2])
				{
					++count;
				}
			}
			return count;
		}

		[[nodiscard]] static float
			DistanceSquared(
				const Vec3& a_lhs,
				const Vec3& a_rhs) noexcept
		{
			const float x = a_lhs.x - a_rhs.x;
			const float y = a_lhs.y - a_rhs.y;
			const float z = a_lhs.z - a_rhs.z;
			return x * x + y * y + z * z;
		}

		[[nodiscard]] AutoFitDiagnostics::ShapeObservation
			DiagnosticObserveShape(
				const DiagnosticShapeBaseline& a_baseline,
				const CapturedGeometry& a_current,
				const std::string& a_baseUnavailable)
		{
			AutoFitDiagnostics::ShapeObservation
				observation;
			observation.shapeName =
				a_baseline.baseline.shapeName;
			observation.geometryIdentity =
				reinterpret_cast<std::uintptr_t>(
					a_current.geometry.get());
			observation.skinIdentity =
				reinterpret_cast<std::uintptr_t>(
					a_current.skin.get());
			observation.partitionIdentity =
				reinterpret_cast<std::uintptr_t>(
					a_current.partition.get());
			observation.vertexCount =
				a_current.vertexCount;
			observation.triangleCount =
				static_cast<std::uint32_t>(
					a_current.triangles.size());
			observation.partitionCount =
				a_current.partitionCount;
			observation.layoutFingerprint =
				DiagnosticLayoutFingerprint(
					a_current);
			observation.topologyFingerprint =
				TopologySignature(
					a_current.vertices.size(),
					a_current.triangles);
			observation.vertexPositionFingerprint =
				DiagnosticAllPositionFingerprint(
					a_current.vertices);
			observation.vertexNormalFingerprint =
				DiagnosticAllNormalFingerprint(
					a_current);
			observation.affectedVertexCount =
				a_baseline.affectedIndices.size();
			observation.maxFitOffset =
				a_baseline.baseline.maxFitOffset;
			observation.averageFitOffset =
				a_baseline.baseline.averageFitOffset;
			observation.affectedPositionFingerprint =
				DiagnosticPositionFingerprint(
					a_current.vertices,
					a_baseline.affectedIndices);
			observation.affectedNormalFingerprint =
				DiagnosticNormalFingerprint(
					a_current,
					a_baseline.affectedIndices);
			observation.fitPresence =
				AutoFitDiagnostics::FitPresence::
					unavailable;
			observation.unavailable =
				a_baseUnavailable;

			const bool topologyCanUseIndices =
				observation.topologyFingerprint ==
					a_baseline.baseline
						.topologyFingerprint ||
				observation.topologyFingerprint ==
					a_baseline
						.appliedTopologyFingerprint;
			if (topologyCanUseIndices &&
			    observation.affectedVertexCount != 0)
			{
				double fitDistanceSum = 0.0;
				double inputDistanceSum = 0.0;
				float fitDistanceMax = 0.0F;
				float inputDistanceMax = 0.0F;
				bool usable = true;
				for (std::size_t index = 0;
				     index <
				     a_baseline.affectedIndices
					     .size();
				     ++index)
				{
					const auto vertex =
						a_baseline
							.affectedIndices[
								index];
					if (vertex >=
					    a_current.vertices.size())
					{
						usable = false;
						break;
					}
					const auto fittedDistance =
						std::sqrt(
							DistanceSquared(
								a_current
									.vertices
										[vertex],
								a_baseline
									.fittedPositions
										[index]));
					const auto inputDistance =
						std::sqrt(
							DistanceSquared(
								a_current
									.vertices
										[vertex],
								a_baseline
									.inputPositions
										[index]));
					fitDistanceMax =
						std::max(
							fitDistanceMax,
							fittedDistance);
					inputDistanceMax =
						std::max(
							inputDistanceMax,
							inputDistance);
					fitDistanceSum +=
						fittedDistance;
					inputDistanceSum +=
						inputDistance;
				}
				if (usable &&
				    !a_baseline.affectedIndices
					     .empty())
				{
					observation
						.maxDistanceFromBaselineFit =
						fitDistanceMax;
					observation
						.averageDistanceFromBaselineFit =
						static_cast<float>(
							fitDistanceSum /
							a_baseline
								.affectedIndices
								.size());
					if (observation
							    .affectedPositionFingerprint ==
					    a_baseline
						    .fittedPositionFingerprint ||
					    fitDistanceMax <= 1.0e-4F)
					{
						observation.fitPresence =
							AutoFitDiagnostics::
								FitPresence::
									present;
					}
					else if (observation
							     .affectedPositionFingerprint ==
						     a_baseline
							     .inputPositionFingerprint ||
					         inputDistanceMax <=
						         1.0e-4F)
					{
						observation.fitPresence =
							AutoFitDiagnostics::
								FitPresence::
									missing;
					}
					else
					{
						observation.fitPresence =
							AutoFitDiagnostics::
								FitPresence::
									indeterminate;
					}
					observation.unavailable.clear();
				}
			}

			const auto resolveMask =
				[&](const MaskIdentity& a_identity,
				    const std::string_view a_scope)
					-> ResolvedMaskLayer {
					return ResolveMaskLayer(
						maskStore.Find(
							a_identity,
							a_baseline
								.baseTriangles
								.size()),
						a_baseline
							.baseVertexCount,
						a_baseline
							.baseTriangles,
						a_baseline
							.baseline
							.shapeName,
						a_scope);
				};
			const auto appearance =
				resolveMask(
					a_baseline
						.appearanceMaskIdentity,
					"appearance");
			const auto shoe = resolveMask(
				a_baseline.shoeMaskIdentity,
				"shoe");
			observation.appearanceMaskExists =
				appearance.present;
			observation.appearanceMaskStale =
				appearance.stale;
			observation.shoeMaskExists =
				shoe.present;
			observation.shoeMaskStale =
				shoe.stale;
			const auto activeEntry =
				std::ranges::find_if(
					active,
					[&](const auto& a_entry) {
						return a_entry.geometry ==
							       a_current
								       .geometry &&
						       a_entry.shapeName ==
							       a_current
								       .shapeName;
					});
			const bool partitionIsOurs =
				activeEntry != active.end() &&
				activeEntry->ours ==
					a_current.partition;
			observation.fitPartitionOwned =
				partitionIsOurs;
			const bool hasMask =
				observation
					.appearanceMaskExists ||
				observation.shoeMaskExists ||
				(activeEntry != active.end() &&
				 activeEntry->hiddenTriangles != 0);
			observation.maskAppliedVertices =
				partitionIsOurs && hasMask ?
					std::optional<std::size_t>{
						DiagnosticVisibleVertexCount(
							a_current)
					} :
					std::optional<std::size_t>{ 0 };
			observation.maskAppliedTriangles =
				partitionIsOurs && hasMask ?
					std::optional<std::size_t>{
						DiagnosticVisibleTriangleCount(
							a_current)
					} :
					std::optional<std::size_t>{ 0 };
			observation.subdivisionExists =
				a_baseline.subdivisionPresent ||
				(activeEntry != active.end() &&
				 activeEntry->subdivided);
			observation.subdivisionApplied =
				partitionIsOurs &&
				activeEntry != active.end() &&
				activeEntry->subdivided &&
				observation.topologyFingerprint ==
					a_baseline
						.appliedTopologyFingerprint;
			observation.subdivisionMappingSupported =
				!observation.subdivisionExists ||
				observation.topologyFingerprint ==
					a_baseline.baseline
						.topologyFingerprint ||
				observation.topologyFingerprint ==
					a_baseline
						.appliedTopologyFingerprint;
			return observation;
		}

		void StartDiagnosticSession(
			const Snapshot& a_snapshot,
			RE::NiAVObject* a_stockingRoot,
			const std::vector<CapturedGeometry>&
				a_previousStockings,
			const std::string_view a_resultSource)
		{
			if (a_stockingRoot == nullptr)
			{
				logger::debug(
					"[AutoFitDiagnostics] session not started reason=stocking_root_unavailable");
				return;
			}
			auto* player =
				RE::PlayerCharacter::GetSingleton();
			if (player == nullptr)
			{
				return;
			}
			const auto equipmentKey = std::format(
				"{}|{}|{}",
				a_snapshot.profileId,
				a_snapshot.stockingKey,
				a_snapshot.shoeKey);
			if (diagnosticLastStartedKey ==
			    equipmentKey)
			{
				return;
			}

			auto currentStockings =
				CaptureAllStockingGeometries(
					a_stockingRoot);
			DiagnosticSessionBaseline baseline;
			baseline.equipmentKey =
				equipmentKey;
			baseline.profileId =
				a_snapshot.profileId;
			baseline.stockingKey =
				a_snapshot.stockingKey;
			baseline.shoeKey =
				a_snapshot.shoeKey;
			for (const auto& channel :
			     a_snapshot.channels)
			{
				if (channel.managed)
				{
					baseline.channels.push_back(
						channel.name);
				}
			}

			for (const auto& current :
			     currentStockings)
			{
				const auto original =
					std::ranges::find_if(
						a_previousStockings,
						[&](const auto& a_item) {
							return a_item
									   .geometry ==
							       current
									   .geometry &&
							       a_item
									   .shapeName ==
							       current
									   .shapeName;
						});
				if (original ==
				    a_previousStockings.end() ||
				    current.vertices.size() <
					    original
						    ->vertices.size())
				{
					continue;
				}

				DiagnosticShapeBaseline shape;
				shape.baseline.shapeName =
					current.shapeName;
				shape.baseVertexCount =
					static_cast<std::uint32_t>(
						original
							->vertices
							.size());
				shape.baseTriangles =
					original->triangles;
				shape.baseline.topologyFingerprint =
					TopologySignature(
						original
							->vertices
							.size(),
						original
							->triangles);
				shape.appliedTopologyFingerprint =
					TopologySignature(
						current.vertices
							.size(),
						current.triangles);
				shape.appearanceMaskIdentity =
					MakeMaskIdentity(
						a_snapshot,
						current.shapeName,
						shape.baseline
							.topologyFingerprint,
						MaskScope::appearance);
				shape.shoeMaskIdentity =
					MakeMaskIdentity(
						a_snapshot,
						current.shapeName,
						shape.baseline
							.topologyFingerprint,
						MaskScope::shoe);
				shape.appearanceMaskIdentity
					.shoeKey.clear();

				double movementSum = 0.0;
				float movementMax = 0.0F;
				for (std::size_t vertex = 0;
				     vertex <
				     original
					     ->vertices.size();
				     ++vertex)
				{
					const auto& input =
						original
							->vertices
								[vertex];
					const auto& fitted =
						current.vertices
							[vertex];
					const float movement =
						std::sqrt(
							DistanceSquared(
								fitted,
								input));
					if (movement <=
					    1.0e-5F)
					{
						continue;
					}
					shape.affectedIndices
						.push_back(
							static_cast<
								std::uint32_t>(
								vertex));
					shape.inputPositions
						.push_back(input);
					shape.fittedPositions
						.push_back(fitted);
					movementMax =
						std::max(
							movementMax,
							movement);
					movementSum += movement;
				}
				if (shape.affectedIndices
					    .empty())
				{
					continue;
				}

				shape.baseline.geometryIdentity =
					reinterpret_cast<
						std::uintptr_t>(
						current
							.geometry
							.get());
				shape.baseline.skinIdentity =
					reinterpret_cast<
						std::uintptr_t>(
						current
							.skin
							.get());
				shape.baseline.partitionIdentity =
					reinterpret_cast<
						std::uintptr_t>(
						current
							.partition
							.get());
				shape.baseline.vertexCount =
					current.vertexCount;
				shape.baseline.triangleCount =
					static_cast<
						std::uint32_t>(
						current
							.triangles
							.size());
				shape.baseline.partitionCount =
					current.partitionCount;
				shape.baseline.layoutFingerprint =
					DiagnosticLayoutFingerprint(
						current);
				shape.baseline
					.vertexPositionFingerprint =
					DiagnosticAllPositionFingerprint(
						current.vertices);
				shape.baseline
					.vertexNormalFingerprint =
					DiagnosticAllNormalFingerprint(
						current);
				shape.baseline
					.affectedVertexCount =
					shape.affectedIndices
						.size();
				shape.baseline.maxFitOffset =
					movementMax;
				shape.baseline.averageFitOffset =
					static_cast<float>(
						movementSum /
						shape
							.affectedIndices
							.size());
				shape.inputPositionFingerprint =
					DiagnosticPositionFingerprint(
						original
							->vertices,
						shape
							.affectedIndices);
				shape.fittedPositionFingerprint =
					DiagnosticPositionFingerprint(
						current.vertices,
						shape
							.affectedIndices);
				shape.baseline
					.affectedPositionFingerprint =
					shape
						.fittedPositionFingerprint;
				shape.baseline
					.affectedNormalFingerprint =
					DiagnosticNormalFingerprint(
						current,
						shape
							.affectedIndices);
				shape.baseline.fitPresence =
					AutoFitDiagnostics::
						FitPresence::present;

				const auto appearance =
					ResolveMaskLayer(
						maskStore.Find(
							shape
								.appearanceMaskIdentity,
							shape
								.baseTriangles
								.size()),
						shape.baseVertexCount,
						shape.baseTriangles,
						current.shapeName,
						"appearance");
				const auto shoe =
					ResolveMaskLayer(
						maskStore.Find(
							shape
								.shoeMaskIdentity,
							shape
								.baseTriangles
								.size()),
						shape.baseVertexCount,
						shape.baseTriangles,
						current.shapeName,
						"shoe");
				shape.appearanceMaskPresent =
					appearance.present;
				shape.shoeMaskPresent =
					shoe.present;
				shape.baseline
					.appearanceMaskExists =
					appearance.present;
				shape.baseline
					.appearanceMaskStale =
					appearance.stale;
				shape.baseline.shoeMaskExists =
					shoe.present;
				shape.baseline.shoeMaskStale =
					shoe.stale;
				const auto activeEntry =
					std::ranges::find_if(
						active,
						[&](const auto& a_entry) {
							return a_entry
									       .geometry ==
							       current
									       .geometry &&
							       a_entry
									       .shapeName ==
							       current
									       .shapeName;
						});
				const bool partitionIsOurs =
					activeEntry !=
						active.end() &&
					activeEntry->ours ==
						current
							.partition;
				shape.baseline.fitPartitionOwned =
					partitionIsOurs;
				shape.subdivisionPresent =
					activeEntry !=
						active.end() &&
					activeEntry
						->subdivided;
				shape.baseline
					.subdivisionExists =
					shape
						.subdivisionPresent;
				shape.baseline
					.subdivisionApplied =
					shape
						.subdivisionPresent &&
					partitionIsOurs;
				shape.baseline
					.subdivisionMappingSupported =
					true;
				if (shape
					    .subdivisionPresent)
				{
					const auto* subdivisionSource =
						appearance.subdivided &&
								!appearance
									 .stale ?
							&appearance :
							(shoe.subdivided &&
									 !shoe.stale ?
								 &shoe :
								 nullptr);
					if (subdivisionSource !=
					    nullptr)
					{
						shape.refinedParents =
							subdivisionSource
								->record
								->refinedParents;
					}
				}
				const bool hasMask =
					appearance.present ||
					shoe.present ||
					(activeEntry !=
						 active.end() &&
					 activeEntry
							 ->hiddenTriangles !=
						 0);
				shape.baseline
					.maskAppliedVertices =
					partitionIsOurs &&
							hasMask ?
						std::optional<
							std::size_t>{
							DiagnosticVisibleVertexCount(
								current)
						} :
						std::optional<
							std::size_t>{
							0
						};
				shape.baseline
					.maskAppliedTriangles =
					partitionIsOurs &&
							hasMask ?
						std::optional<
							std::size_t>{
							DiagnosticVisibleTriangleCount(
								current)
						} :
						std::optional<
							std::size_t>{
							0
						};
				baseline.shapes.push_back(
					std::move(shape));
			}
			if (baseline.shapes.empty())
			{
				logger::debug(
					"[AutoFitDiagnostics] session not started reason=no_moved_shape_fit_vertices");
				return;
			}

			AutoFitDiagnostics::Observation
				baselineObservation;
			baselineObservation.available = true;
			baselineObservation.profileId =
				baseline.profileId;
			baselineObservation.stockingKey =
				baseline.stockingKey;
			baselineObservation.shoeKey =
				baseline.shoeKey;
			baselineObservation.morphs =
				DiagnosticMorphObservation(
					*player,
					baseline.channels);
			for (const auto& shape :
			     baseline.shapes)
			{
				baselineObservation.shapes
					.push_back(shape.baseline);
			}

			diagnosticBaseline =
				std::move(baseline);
			AutoFitDiagnostics::StartMetadata metadata;
			metadata.triggerKind =
				"explicit_manual_shape_fit";
			metadata.resultSource =
				std::string{ a_resultSource };
			metadata.shapeFitStrength =
				shapeFitStrength.load();
			metadata.bodymorphVersion =
				std::to_string(
					SKEEIntegration::
						GetSingleton()
							.GetBodyMorphVersion());
			metadata.v5CallbackRegistered =
				false;
			metadata.note =
				"explicit manual fit only; finite 1Hz main-thread sampler; no callback or repair";
			const auto started =
				AutoFitDiagnostics::Start(
					Manager::GetSingleton()
							.ConfigDirectory() /
						"auto-fit-diagnostics.log",
					std::move(metadata),
					std::move(
						baselineObservation),
					[this](
						const std::uint64_t
							a_sessionId) {
						return PostDiagnosticTick(
							a_sessionId);
					});
			if (started)
			{
				diagnosticLastStartedKey =
					diagnosticBaseline
						->equipmentKey;
				const auto watched =
					std::ranges::find_if(
						diagnosticBaseline
							->shapes,
						[](const auto& a_shape) {
							return a_shape
								.baseline
								.fitPartitionOwned;
						});
				if (watched !=
				    diagnosticBaseline
					    ->shapes
					    .end())
				{
					AutoFitDiagnostics::
						WatchPartition(
							watched
								->baseline
								.skinIdentity,
							watched
								->baseline
								.partitionIdentity,
							watched
								->baseline
								.shapeName);
				}
			}
			else
			{
				diagnosticBaseline.reset();
			}
		}

		[[nodiscard]] bool PostDiagnosticTick(
			const std::uint64_t a_sessionId)
		{
			auto* tasks = SKSE::GetTaskInterface();
			if (tasks == nullptr)
			{
				return false;
			}
			tasks->AddTask([this, a_sessionId]() {
				SubmitDiagnosticTick(a_sessionId);
			});
			return true;
		}

		void SubmitDiagnosticTick(
			const std::uint64_t a_sessionId)
		{
			if (!diagnosticBaseline.has_value() ||
			    AutoFitDiagnostics::SessionId() !=
				    a_sessionId)
			{
				return;
			}
			const auto snapshot =
				Manager::GetSingleton()
					.GetSnapshot();
			if (snapshot.profileId !=
				    diagnosticBaseline
					    ->profileId ||
			    snapshot.stockingKey !=
				    diagnosticBaseline
					    ->stockingKey ||
			    snapshot.shoeKey !=
				    diagnosticBaseline
					    ->shoeKey)
			{
				AutoFitDiagnostics::Stop(
					"equipment_or_profile_changed");
				return;
			}
			auto* player =
				RE::PlayerCharacter::GetSingleton();
			if (player == nullptr)
			{
				AutoFitDiagnostics::Stop(
					"player_unavailable");
				return;
			}
			const auto biped =
				player->GetBiped(false);
			if (!biped)
			{
				AutoFitDiagnostics::Stop(
					"biped_unavailable");
				return;
			}
			const auto* stockingObject =
				FindCurrentStockingObject(
					*biped,
					snapshot);
			if (stockingObject == nullptr ||
			    stockingObject
					    ->partClone ==
				    nullptr)
			{
				AutoFitDiagnostics::Stop(
					"target_stocking_unavailable");
				return;
			}

			AutoFitDiagnostics::Observation
				observation;
			observation.available = true;
			observation.profileId =
				diagnosticBaseline->profileId;
			observation.stockingKey =
				diagnosticBaseline
					->stockingKey;
			observation.shoeKey =
				diagnosticBaseline->shoeKey;
			observation.morphs =
				DiagnosticMorphObservation(
					*player,
					diagnosticBaseline
						->channels);
			bool shapeIdentityChanged =
				false;
			for (const auto& baseline :
			     diagnosticBaseline->shapes)
			{
				auto* geometry = FindGeometry(
					stockingObject
						->partClone
						.get(),
					baseline.baseline
						.shapeName);
				if (geometry == nullptr)
				{
					AutoFitDiagnostics::
						ShapeObservation
							missing =
							baseline
								.baseline;
					missing.geometryIdentity =
						0;
					missing.skinIdentity = 0;
					missing.partitionIdentity =
						0;
					missing.fitPresence =
						AutoFitDiagnostics::
							FitPresence::
								unavailable;
					missing.unavailable =
						"shape_not_found";
					observation.shapes
						.push_back(
							std::move(
								missing));
					shapeIdentityChanged =
						true;
					continue;
				}
				CapturedGeometry current;
				std::string reason;
				if (!CaptureGeometryFromPointer(
					    geometry,
					    GeometryRole::stocking,
					    current,
					    reason))
				{
					AutoFitDiagnostics::
						ShapeObservation
							unavailable =
							baseline
								.baseline;
					unavailable.geometryIdentity =
						reinterpret_cast<
							std::uintptr_t>(
							geometry);
					unavailable.skinIdentity =
						0;
					unavailable.partitionIdentity =
						0;
					unavailable.fitPresence =
						AutoFitDiagnostics::
							FitPresence::
								unavailable;
					unavailable.unavailable =
						reason;
					observation.shapes
						.push_back(
							std::move(
								unavailable));
					shapeIdentityChanged =
						true;
					continue;
				}
				shapeIdentityChanged =
					shapeIdentityChanged ||
					reinterpret_cast<
						std::uintptr_t>(
						geometry) !=
						baseline.baseline
							.geometryIdentity;
				observation.shapes.push_back(
					DiagnosticObserveShape(
						baseline,
						current,
						{}));
			}
			AutoFitDiagnostics::Submit(
				a_sessionId,
				std::move(observation));
			if (shapeIdentityChanged)
			{
				AutoFitDiagnostics::Stop(
					"shape_identity_changed");
			}
		}
#endif

#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
		void LogSceneReconstructionEvent(
			const std::string_view a_event,
			const std::string_view a_detail)
		{
			const auto now = std::chrono::steady_clock::now();
			if (sceneReconstructionWatching &&
			    now >= sceneReconstructionWindowEnd)
			{
				sceneReconstructionWatching = false;
			}
			if (!sceneReconstructionWatching)
			{
				if (active.empty() && a_event != "cache_hit")
				{
					return;
				}
				sceneReconstructionWatching = true;
				sceneReconstructionWindowEnd =
					now + std::chrono::seconds{ 60 };
				sceneReconstructionCacheHit = false;
				for (auto& shape : sceneReconstructionShapes)
				{
					shape.hasPrevious = false;
				}
			}

			auto* player = RE::PlayerCharacter::GetSingleton();
			const auto biped =
				player != nullptr ? player->GetBiped(false) : nullptr;
			const auto snapshot =
				Manager::GetSingleton().GetSnapshot();
			const auto* stockingObject =
				biped != nullptr ?
					FindCurrentStockingObject(*biped, snapshot) :
					nullptr;
			auto* partClone =
				stockingObject != nullptr ?
					stockingObject->partClone.get() :
					nullptr;
			if (!active.empty())
			{
				std::vector<SceneReconstructionShapeState> nextShapes;
				nextShapes.reserve(active.size());
				for (const auto& entry : active)
				{
					SceneReconstructionShapeState shape;
					shape.name = entry.shapeName;
					shape.appliedGeometry =
						reinterpret_cast<std::uintptr_t>(
							entry.geometry.get());
					shape.appliedSkin =
						reinterpret_cast<std::uintptr_t>(
							entry.skin.get());
					shape.appliedPartition =
						reinterpret_cast<std::uintptr_t>(
							entry.ours.get());
					const auto previous =
						std::ranges::find_if(
							sceneReconstructionShapes,
							[&](const auto& a_shape) {
								return a_shape.name ==
								       shape.name;
							});
					if (previous !=
					    sceneReconstructionShapes.end())
					{
						shape.previousGeometry =
							previous->previousGeometry;
						shape.previousSkin =
							previous->previousSkin;
						shape.previousPartition =
							previous->previousPartition;
						shape.hasPrevious =
							previous->hasPrevious;
					}
					nextShapes.push_back(std::move(shape));
				}
				sceneReconstructionShapes = std::move(nextShapes);
			}

			bool activeMounted = !active.empty();
			for (const auto& entry : active)
			{
				auto* current =
					partClone != nullptr ?
						FindGeometry(
							partClone,
							entry.shapeName) :
						nullptr;
				if (current == nullptr ||
				    current != entry.geometry.get() ||
				    !entry.skin ||
				    current->GetGeometryRuntimeData()
							.skinInstance.get() !=
						entry.skin.get() ||
				    !entry.ours ||
				    entry.skin->skinPartition.get() !=
						entry.ours.get())
				{
					activeMounted = false;
					break;
				}
			}

			bool expectedMounted =
				!sceneReconstructionShapes.empty();
			std::string shapeSummary;
			for (auto& shape : sceneReconstructionShapes)
			{
				auto* current =
					partClone != nullptr ?
						FindGeometry(partClone, shape.name) :
						nullptr;
				const auto geometry =
					reinterpret_cast<std::uintptr_t>(current);
				const auto* skin =
					current != nullptr ?
						current->GetGeometryRuntimeData()
							.skinInstance.get() :
						nullptr;
				const auto skinAddress =
					reinterpret_cast<std::uintptr_t>(skin);
				const auto partition =
					skin != nullptr ?
						skin->skinPartition.get() :
						nullptr;
				const auto partitionAddress =
					reinterpret_cast<std::uintptr_t>(partition);
				const bool attached =
					current != nullptr &&
					geometry == shape.appliedGeometry &&
					skinAddress == shape.appliedSkin &&
					partitionAddress ==
						shape.appliedPartition;
				expectedMounted =
					expectedMounted && attached;
				const char* changed = "first";
				if (shape.hasPrevious)
				{
					changed =
						(geometry != shape.previousGeometry ||
						 skinAddress != shape.previousSkin ||
						 partitionAddress !=
							 shape.previousPartition) ?
							"yes" :
							"no";
				}
				shapeSummary += std::format(
					" [shape='{}' geometry={:#x} skin={:#x} partition={:#x} expected_partition={:#x} attached={} changed={}]",
					shape.name,
					geometry,
					skinAddress,
					partitionAddress,
					shape.appliedPartition,
					attached,
					changed);
				shape.previousGeometry = geometry;
				shape.previousSkin = skinAddress;
				shape.previousPartition = partitionAddress;
				shape.hasPrevious = true;
			}
			if (a_event == "cache_hit")
			{
				sceneReconstructionCacheHit = true;
			}
			logger::info(
				"[SceneReconstructionDiag] event={} detail={} player={} biped={:#x} stocking={:#x} stocking_item={:#x} part_clone={:#x} active={} mounted={} expected_mounted={} cache_hit={} shapes={}{}",
				a_event,
				a_detail,
				player != nullptr,
				biped != nullptr ?
					reinterpret_cast<std::uintptr_t>(biped.get()) :
					0U,
				reinterpret_cast<std::uintptr_t>(stockingObject),
				stockingObject != nullptr ?
					reinterpret_cast<std::uintptr_t>(
						stockingObject->item) :
					0U,
				reinterpret_cast<std::uintptr_t>(partClone),
				active.size(),
				activeMounted,
				expectedMounted,
				sceneReconstructionCacheHit,
				sceneReconstructionShapes.size(),
				shapeSummary);
		}
#endif

		[[nodiscard]] bool
		ShouldPreserveAppliedShapeFitOnRefresh() const
		{
			if (active.empty())
			{
				return false;
			}
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (player == nullptr)
			{
				return false;
			}
			const auto biped = player->GetBiped(false);
			if (!biped)
			{
				return false;
			}
			const auto snapshot =
				Manager::GetSingleton().GetSnapshot();
			const auto* stockingObject =
				FindCurrentStockingObject(*biped, snapshot);
			if (stockingObject == nullptr ||
			    stockingObject->partClone == nullptr)
			{
				return false;
			}
			for (const auto& entry : active)
			{
				auto* current = FindGeometry(
					stockingObject->partClone.get(),
					entry.shapeName);
				if (current == nullptr)
				{
					return false;
				}
				if (current != entry.geometry.get() ||
				    !entry.skin ||
				    current->GetGeometryRuntimeData()
							.skinInstance.get() !=
						entry.skin.get() ||
				    !entry.ours ||
				    entry.skin->skinPartition.get() !=
						entry.ours.get())
				{
					return false;
				}
			}
			return true;
		}

		void EvaluateMain(const std::string_view a_reason)
		{
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
			AutoFitDiagnostics::Event(
				AutoFitDiagnostics::PluginEvent::evaluateMain,
				AutoFitDiagnostics::IsActive() &&
						a_reason == "player_node_update" ?
					"player_node_update observe_only_suppressed" :
					a_reason);
			if (AutoFitDiagnostics::IsActive() &&
			    a_reason == "player_node_update")
			{
				return;
			}
#endif
			PurgeRetired();
			ArmNextSceneVerificationIfNeeded(a_reason);
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
			LogSceneReconstructionEvent("evaluate", a_reason);
#endif
			const bool modelRefreshReason =
				a_reason == "player_node_update" ||
				a_reason == "post_load_final" ||
				a_reason == "player_scene_change_final" ||
				a_reason == "player_scene_verify" ||
				a_reason == "player_model_ready";
			if (modelRefreshReason)
			{
				auto* player = RE::PlayerCharacter::GetSingleton();
				const auto biped =
					player != nullptr ?
						player->GetBiped(false) :
						nullptr;
				const auto modelSnapshot =
					Manager::GetSingleton().GetSnapshot();
				const auto* stockingObject =
					biped != nullptr ?
						FindCurrentStockingObject(
							*biped,
							modelSnapshot) :
						nullptr;
				const bool stockingReady =
					stockingObject != nullptr &&
					stockingObject->partClone != nullptr;
				const bool expectsStocking =
					!active.empty() ||
					(modelSnapshot.stockingApplicable &&
					 modelSnapshot.profileVerified);
				if (player == nullptr || biped == nullptr ||
				    (expectsStocking && !stockingReady))
				{
					logger::debug(
						"[UnknownShoeShapeFit] {} deferred reason=model_not_ready player={} biped={} stocking={} part_clone={} active={}",
						a_reason,
						player != nullptr,
						biped != nullptr,
						stockingObject != nullptr,
						stockingReady,
						active.size());
					if (a_reason != "player_model_ready")
					{
						ArmPostLoadRecoveryIfIdle(
							"player_model_ready");
					}
					return;
				}
			}
			if ((a_reason == "player_node_update" ||
			     a_reason == "player_scene_change_final" ||
			     a_reason == "player_scene_verify" ||
			     a_reason == "player_model_ready") &&
			    ShouldPreserveAppliedShapeFitOnRefresh())
			{
				logger::debug(
					"[UnknownShoeShapeFit] {} kept intact applied fit shapes={}",
					a_reason,
					active.size());
				return;
			}
			if (geometryIdentityChanged.exchange(false))
			{
				persistentShapeInputTrust.clear();
				currentShapeInputTrust.clear();
			}
			if (morphPreviewActive.load())
			{
				morphPreviewDeferredRuntime.store(true);
				logger::debug(
					"[UnknownShoeClipping] morph_deferred=1 reason={}",
					a_reason);
				SetStatus("deferred: morph preview active");
				return;
			}
			if (a_reason == "post_load_game")
			{
				ArmPostLoadRecovery("post_load_final");
				logger::debug(
					"[UnknownShoeClipping] post-load fit deferred reason=await_loaded_pose");
				return;
			}
			if (a_reason == "player_scene_change")
			{
				if (!active.empty())
				{
					BeginSceneVerification();
					logger::debug(
						"[UnknownShoeClipping] scene verification started window_ms={} interval_ms={} shapes={}",
						std::chrono::duration_cast<
							std::chrono::milliseconds>(
							kSceneVerificationWindow)
							.count(),
						kSceneVerificationInterval.count(),
						active.size());
				}
				ArmPostLoadRecovery("player_scene_change_final");
				logger::debug(
					"[UnknownShoeClipping] scene-change fit deferred reason=await_loaded_pose");
				return;
			}
			if (geometryCacheRefresh.exchange(false))
			{
				cachedShoeRoot = nullptr;
				cachedShoe = {};
				cachedTargetRoot = nullptr;
				cachedTarget = {};
			}
			const auto settings = Manager::GetSingleton().GetSettings();
			const auto surfaceStrength =
				ClampClippingStrength(this->surfaceStrength.load());
			const auto toeStrength =
				ClampClippingStrength(this->toeStrength.load());
			const auto islandCleanup = this->islandCleanup.load();
			const auto shapeFitStrength = std::clamp(
				this->shapeFitStrength.load(),
				0,
				100);
			const auto snapshot =
				Manager::GetSingleton().GetSnapshot();
			const bool clippingRequested = settings.clippingExperiment;
			const bool fitRequested =
				settings.shapeFitExperiment &&
				this->shapeFit.load() &&
				shapeFitStrength > 0 &&
				!snapshot.shoeKey.empty();
			const bool runtimeEnabled =
				!settings.safeUninstallMode;
			std::optional<SavedShapeFitMorphReapply>
				savedShapeFitMorphRecovery;
			if (savedShapeFitMorphReapply.has_value() &&
			    savedShapeFitMorphReapply->finalGeometryReady)
			{
				savedShapeFitMorphRecovery =
					std::move(*savedShapeFitMorphReapply);
				savedShapeFitMorphReapply.reset();
			}
			const bool savedShapeFitMorphRecoveryMatches =
				fitRequested &&
				savedShapeFitMorphRecovery.has_value() &&
				FoldAscii(
					savedShapeFitMorphRecovery
						->profileId) ==
					FoldAscii(snapshot.profileId) &&
				FoldAscii(
					savedShapeFitMorphRecovery
						->stockingKey) ==
					FoldAscii(
						snapshot.stockingKey) &&
				FoldAscii(
					savedShapeFitMorphRecovery
						->shoeKey) ==
					FoldAscii(snapshot.shoeKey);
			if (savedShapeFitMorphRecovery.has_value() &&
			    !savedShapeFitMorphRecoveryMatches)
			{
				logger::warn(
					"[UnknownShoeShapeFit] saved Shape Fit final-geometry recovery cancelled because feature or equipment scope changed profile='{}' stocking='{}' shoe='{}'",
					snapshot.profileId,
					snapshot.stockingKey,
					snapshot.shoeKey);
			}
			else if (savedShapeFitMorphRecoveryMatches)
			{
				logger::info(
					"[UnknownShoeShapeFit] saved Shape Fit final-geometry recovery armed once profile='{}' stocking='{}' shoe='{}'",
					snapshot.profileId,
					snapshot.stockingKey,
					snapshot.shoeKey);
			}
			if (fitRequested && runtimeEnabled)
			{
				LoadPackagedFlatFootReferences();
			}
			else
			{
				ClearShapeFitSession();
			}
			if ((!clippingRequested && !fitRequested) ||
			    !runtimeEnabled)
			{
				RestoreApplied("feature_disabled");
				SetStatus(
					"idle: feature disabled",
					ShapeFitState::disabled,
					ClippingState::disabled);
				return;
			}
			if (clippingRequested)
			{
				EnsureMaskStoreLoaded();
			}

			auto* player = RE::PlayerCharacter::GetSingleton();
			if (player == nullptr)
			{
				RestoreApplied("no_player");
				ResolveAutoCalibration(
					autoCalibrationTransaction.load(),
					false,
					ShapeFitState::missingFeet,
					"player_unavailable");
				return;
			}
			const auto biped = player->GetBiped(false);
			if (!biped) {
				RestoreApplied("no_biped");
				ResolveAutoCalibration(
					autoCalibrationTransaction.load(),
					false,
					ShapeFitState::missingFeet,
					"biped_unavailable");
				return;
			}
			auto& feet = biped->objects[RE::BIPED_OBJECTS::kFeet];
			const auto* stockingObject =
				FindCurrentStockingObject(*biped, snapshot);
			if (!snapshot.stockingApplicable ||
			    !snapshot.profileVerified ||
			    stockingObject == nullptr)
			{
				RestoreApplied("unsupported_equipment");
				const auto failureState =
					fitRequested ?
						ShapeFitState::missingFeet :
						ShapeFitState::disabled;
				SetStatus(
					"idle: no verified Cos stocking profile context",
					failureState,
					clippingRequested ?
						ClippingState::noShoeSurface :
						ClippingState::disabled);
				if (fitRequested)
				{
					ResolveAutoCalibration(
						autoCalibrationTransaction.load(),
						false,
						failureState,
						"unsupported_equipment");
				}
				return;
			}
			const auto fitSessionKey =
				BuildShapeFitSessionKey(
					snapshot.profileId,
					snapshot.stockingKey,
					snapshot.shoeKey,
					shapeFitStrength);
			const auto fitSessionMode =
				fitRequested ?
					ObserveShapeFitSession(fitSessionKey) :
					ShapeFitSessionMode::none;
			// Only an explicit player-triggered calibration request may start
			// the Shape Fit Worker. Saved-result Morph recovery stays a
			// cache-replay path and never falls back to automatic calculation.
			const bool explicitShapeFitCalibration =
				fitSessionMode ==
					ShapeFitSessionMode::none &&
				this->shapeFitCalibrationRequested.load();

			// A replacement partition is authoritative for display, but it is
			// not proof that Shape Fit may use it as a clean input. Keep that
			// decision per shape and let other proven shapes continue.
			const auto restoreReport =
				RestoreAppliedDetailed("recompute");
			if (restoreReport.retryCount != 0)
			{
				const auto retry =
					restoreRetryAttempts.fetch_add(
						1U) +
					1U;
				if (retry <= 12U)
				{
					Runtime::GetSingleton().RequestEvaluation(
						"restore_retry");
				}
			}
			else
			{
				restoreRetryAttempts.store(0U);
			}
			if (a_reason == "player_node_update" &&
			    restoreReport.replacedCount != 0)
			{
				logger::debug(
					"[UnknownShoeShapeFit] player node update kept unverified replacement shapes={} for cache replay only",
					restoreReport.replacedCount);
			}
			if (!restoreReport.AllRestored())
			{
				logger::warn(
					"[UnknownShoeShapeFit] recompute baseline has untrusted shapes replaced={} retry={} abandoned={}; eligible shapes will continue independently",
					restoreReport.replacedCount,
					restoreReport.retryCount,
					restoreReport.abandonedCount);
			}

			const auto captureStarted = std::chrono::steady_clock::now();
			auto stockings = CaptureAllStockingGeometries(
				stockingObject->partClone.get(),
				{},
				&currentShapeInputTrust);
			if (stockings.empty())
			{
				SetStatus("skipped: no capturable verified stocking shapes");
				ResolveAutoCalibration(
					autoCalibrationTransaction.load(),
					false,
					ShapeFitState::noSafeVertices,
					"no_stocking_shapes");
				return;
			}
			const bool captureFlatReference =
				ShouldCaptureFlatFootReference(
					this->hasNoHeelState.load(),
					this->noheelState.load());
			(void)CacheFlatFootReferences(snapshot, stockings);
			CapturedGeometry emptyShoe;
			const CapturedGeometry* shoe = &emptyShoe;
			std::string shoeReason;
			bool hasShoeGeometry = false;
			if (fitRequested)
			{
				if (cachedShoeRoot == feet.partClone.get() &&
				    !cachedShoe.vertices.empty())
				{
					shoe = &cachedShoe;
					hasShoeGeometry = true;
				}
				else
				{
					cachedShoeRoot = nullptr;
					cachedShoe = {};
					auto captured =
						CaptureAllShoeGeometries(
							feet.partClone.get());
					shoeReason = std::move(captured.reason);
					if (captured.available)
					{
						cachedShoeRoot = feet.partClone.get();
						cachedShoe =
							std::move(captured.geometry);
						shoe = &cachedShoe;
						hasShoeGeometry = true;
					}
				}
			}
			if (fitRequested && !hasShoeGeometry)
			{
				logger::debug(
					"[UnknownShoeShapeFit] shoe guard capture unavailable; fitting will use safe bounds only ({})",
					shoeReason);
			}

			CapturedFeetGeometry emptySourceFeet;
			const CapturedFeetGeometry* sourceFeet = &emptySourceFeet;
			if (fitRequested)
			{
				if (!cachedReferenceFeet.available)
				{
					CapturePlayerReferenceFeet(
						cachedReferenceFeet,
						cachedReferenceFeetReason);
				}
				if (cachedReferenceFeet.available)
				{
					sourceFeet = &cachedReferenceFeet;
				}
			}
			if (fitRequested && !sourceFeet->available)
			{
				logger::debug(
					"[UnknownShoeShapeFit] player reference Feet C unavailable; exact fitting skipped ({})",
					cachedReferenceFeetReason);
			}

			CapturedFeetGeometry emptyTargetFeet;
			const CapturedFeetGeometry* targetFeet = &emptyTargetFeet;
			std::string targetReason;
			bool hasTargetFeet = false;
			if (fitRequested)
			{
				if (cachedTargetRoot == feet.partClone.get() &&
				    cachedTarget.available)
				{
					targetFeet = &cachedTarget;
					hasTargetFeet = true;
				}
				else
				{
					cachedTargetRoot = nullptr;
					cachedTarget = {};
					if (CaptureTargetFeetGeometries(
							feet.partClone.get(),
							cachedTarget,
							targetReason))
					{
						cachedTargetRoot = feet.partClone.get();
						targetFeet = &cachedTarget;
						hasTargetFeet = true;
					}
				}
			}
			if (fitRequested && !hasTargetFeet)
			{
				logger::debug(
					"[UnknownShoeShapeFit] target Feet unavailable; continuing clipping only ({})",
					targetReason);
			}
			const bool targetFeetAmbiguous =
				fitRequested &&
				!hasTargetFeet &&
				targetReason == "feet_ambiguous_variants";
			if (!clippingRequested &&
			    (!fitRequested || !hasTargetFeet))
			{
				std::string detail =
					!clippingRequested ?
					"clipping disabled" :
					"no runnable geometry";
				if (fitRequested && !hasTargetFeet)
				{
					detail += "; target Feet unavailable";
				}
				const auto failureState =
					targetFeetAmbiguous ?
						ShapeFitState::ambiguousFeet :
						(fitRequested ?
						(hasTargetFeet ?
							ShapeFitState::noSafeVertices :
							ShapeFitState::missingFeet) :
						ShapeFitState::disabled);
				SetStatus(
					std::format("idle: no runnable geometry ({})", detail),
					failureState,
					clippingRequested ?
						ClippingState::noCandidate :
						ClippingState::disabled);
				if (fitRequested)
				{
					ResolveAutoCalibration(
						autoCalibrationTransaction.load(),
						false,
						failureState,
						targetReason);
				}
				return;
			}
			const auto captureMs =
				std::chrono::duration_cast<std::chrono::milliseconds>(
					std::chrono::steady_clock::now() - captureStarted)
					.count();
			logger::debug(
				"[UnknownShoeClipping] capture stockings={} shoe={} reference_feet={} target_feet={} target_partitions={} current_noheel={:.2f} flat_reference_capture={} cache_shoe={} cache_target={} ms={}",
				stockings.size(),
				hasShoeGeometry,
				sourceFeet->available,
				hasTargetFeet,
				targetFeet->partitionCount,
				this->noheelState.load(),
				captureFlatReference ? 1 : 0,
				shoe == &cachedShoe,
				targetFeet == &cachedTarget,
				captureMs);

			std::vector<std::vector<Vec3>> flatStockings(
				stockings.size());
			bool hasFlatReference = false;
			std::size_t sharedFlatReferenceHits = 0;
			std::string firstReferenceSource;
			for (std::size_t index = 0;
			     index < stockings.size();
			     ++index)
			{
				const auto& stocking = stockings[index];
				if (!HasUsableWeightVectors(
						stocking.footWeights,
						stocking.toeWeights,
						stocking.vertices.size()))
				{
					continue;
				}
				const auto slice =
					BuildFootReferenceSlice(
						stocking.triangles,
						stocking.footWeights,
						stocking.toeWeights);
				if (slice.topology == 0)
				{
					continue;
				}
				const auto key =
					BuildFlatFootReferenceBucketKey(
						snapshot.profileId,
						slice.topology);
				const auto iter =
					this->flatFootReferenceCache.find(key);
				if (iter == this->flatFootReferenceCache.end())
				{
					continue;
				}
				const auto match =
					std::ranges::find_if(
						iter->second,
						[&](const auto& a_cached) {
							return FootReferenceMatches(
								a_cached,
								slice,
								stocking.footWeights,
								stocking.toeWeights);
						});
				if (match == iter->second.end())
				{
					continue;
				}
				flatStockings[index] = stocking.vertices;
				for (std::size_t local = 0;
				     local < slice.vertexIndices.size();
				     ++local)
				{
					flatStockings[index][
						slice.vertexIndices[local]] =
						match->flatVertices[local];
				}
				hasFlatReference = true;
				++sharedFlatReferenceHits;
				if (firstReferenceSource.empty())
				{
					firstReferenceSource = std::format(
						"{}|{}",
						match->sourceStockingKey,
						match->sourceShapeName);
				}
			}
			if (sharedFlatReferenceHits != 0)
			{
				logger::debug(
					"[UnknownShoeShapeFit] shared flat foot reference hits={} profile='{}' requested_stocking='{}' reference_source='{}'",
					sharedFlatReferenceHits,
					snapshot.profileId,
					snapshot.stockingKey,
					firstReferenceSource);
			}
			if (fitRequested &&
			    hasTargetFeet &&
			    (!sourceFeet->available || !hasFlatReference))
			{
				logger::debug(
					"[UnknownShoeShapeFit] exact reference transfer skipped reference_feet={} flat_stocking={}",
					sourceFeet->available,
					hasFlatReference);
			}

			std::shared_ptr<const ShapeFitWorkerResult>
				fitWorkerResult;
			bool fitPending = false;
			bool fitCacheHit = false;
			bool fitFromPersistedCache = false;
			bool fitMissingTargetWeights = false;
			std::string shapeFitPersistentKey;
			std::string legacyShapeFitPersistentKey;
			std::string shapeFitContextKey;
			if (fitRequested &&
			    hasTargetFeet &&
			    sourceFeet->available &&
			    hasFlatReference)
			{
				if (!HasUsableWeightVectors(
						targetFeet->footWeights,
						targetFeet->toeWeights,
						targetFeet->vertices.size()))
				{
					InvalidateShapeFit();
					fitMissingTargetWeights = true;
				}
				else
				{
					shapeFitContextKey =
						BuildShapeFitContextKey(
							snapshot,
							stockings,
							flatStockings,
							*sourceFeet,
							*targetFeet,
							hasShoeGeometry ? shoe : nullptr,
							shapeFitStrength);
					shapeFitPersistentKey =
						BuildShapeFitContextKey(
							snapshot,
							stockings,
							flatStockings,
							*sourceFeet,
							*targetFeet,
							hasShoeGeometry ?
								shoe :
								nullptr,
							shapeFitStrength,
							false,
							true);
					legacyShapeFitPersistentKey =
						BuildShapeFitContextKey(
							snapshot,
							stockings,
							flatStockings,
							*sourceFeet,
							*targetFeet,
							hasShoeGeometry ?
								shoe :
								nullptr,
							shapeFitStrength,
							false,
							false,
							false);
					auto lookup =
						LookupShapeFitContext(
							shapeFitContextKey);
					if (!lookup.contextMatched &&
					    !explicitShapeFitCalibration)
					{
						fitWorkerResult =
							BuildPersistedShapeFitResult(
								shapeFitPersistentKey,
								legacyShapeFitPersistentKey,
								shapeFitContextKey,
								snapshot,
								stockings,
								flatStockings,
								*targetFeet,
								hasShoeGeometry ?
									shoe :
									nullptr,
								shapeFitStrength,
								true);
						if (fitWorkerResult != nullptr)
						{
							fitCacheHit = true;
							fitFromPersistedCache =
								true;
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
							LogSceneReconstructionEvent(
								"cache_hit",
								"persisted_with_references");
#endif
							logger::debug(
								"[UnknownShoeShapeFit] persisted result cache hit profile='{}' stocking='{}' shoe='{}' strength={}",
								snapshot.profileId,
								snapshot.stockingKey,
								snapshot.shoeKey,
								shapeFitStrength);
							if (savedShapeFitMorphRecoveryMatches)
							{
								logger::info(
									"[UnknownShoeShapeFit] saved Shape Fit final-geometry recovery started once profile='{}' stocking='{}' shoe='{}'",
									snapshot.profileId,
									snapshot.stockingKey,
									snapshot.shoeKey);
							}
						}
					}
					if (!lookup.contextMatched &&
					    explicitShapeFitCalibration &&
					    fitWorkerResult == nullptr)
					{
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
						this->diagnosticManualFitArmed =
							true;
#endif
						lookup = ResolveShapeFitJob(
							BuildShapeFitJob(
								snapshot,
								stockings,
								flatStockings,
								*sourceFeet,
								*targetFeet,
								hasShoeGeometry ?
									shoe :
									nullptr,
								shapeFitContextKey,
								shapeFitStrength));
						this->shapeFitCalibrationRequested.store(
							false);
					}
					if (!fitFromPersistedCache)
					{
						fitWorkerResult =
							lookup.result;
						fitPending =
							lookup.pending;
						fitCacheHit =
							lookup.cacheHit;
					}
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
					if (fitCacheHit)
					{
						AutoFitDiagnostics::Event(
							AutoFitDiagnostics::
								PluginEvent::
									shapeFitCacheHit,
							std::format(
								"source={} pending={}",
								fitFromPersistedCache ?
									"persisted" :
									"memory",
								fitPending ? "yes" :
											 "no"));
					}
#endif
				}
			}
			else if (fitRequested &&
			         !explicitShapeFitCalibration)
			{
				// Replaying a saved format-4 displacement does not need the
				// computation references (source/target Feet or A_flat).
				// Verify identity, topology and geometry constraints instead
				// of starting the Shape Fit Worker.
				fitWorkerResult =
					BuildPersistedShapeFitResult(
						shapeFitPersistentKey,
						legacyShapeFitPersistentKey,
						shapeFitContextKey,
						snapshot,
						stockings,
						flatStockings,
						*targetFeet,
						hasShoeGeometry ? shoe : nullptr,
						shapeFitStrength,
						true);
				if (fitWorkerResult != nullptr)
				{
					fitCacheHit = true;
					fitFromPersistedCache = true;
#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
					LogSceneReconstructionEvent(
						"cache_hit",
						"persisted_without_references");
#endif
					logger::debug(
						"[UnknownShoeShapeFit] persisted result cache hit without reference inputs profile='{}' stocking='{}' shoe='{}' strength={}",
						snapshot.profileId,
						snapshot.stockingKey,
						snapshot.shoeKey,
						shapeFitStrength);
					if (savedShapeFitMorphRecoveryMatches)
					{
						logger::info(
							"[UnknownShoeShapeFit] saved Shape Fit final-geometry recovery started once profile='{}' stocking='{}' shoe='{}'",
							snapshot.profileId,
							snapshot.stockingKey,
							snapshot.shoeKey);
					}
				}
			}
			else
			{
				InvalidateShapeFit();
			}
			const bool skipShapeFitRevalidation =
				fitFromPersistedCache ||
				(a_reason == "manual_mask_saved" &&
				 fitCacheHit &&
				 !fitFromPersistedCache &&
				 fitWorkerResult != nullptr);
			if (skipShapeFitRevalidation)
			{
				if (fitFromPersistedCache)
				{
					logger::debug(
						"[UnknownShoeShapeFit] retained validated persisted result profile='{}' stocking='{}' shoe='{}'",
						snapshot.profileId,
						snapshot.stockingKey,
						snapshot.shoeKey);
				}
				else
				{
					logger::debug(
						"[UnknownShoeShapeFit] retained already validated in-memory result after manual mask save profile='{}' stocking='{}' shoe='{}'",
						snapshot.profileId,
						snapshot.stockingKey,
						snapshot.shoeKey);
				}
			}
			else if (fitWorkerResult != nullptr)
			{
				fitWorkerResult =
					ValidateShapeFitWorkerResult(
						fitWorkerResult,
						shapeFitContextKey,
						snapshot,
						stockings,
						flatStockings,
						*targetFeet,
						hasShoeGeometry ?
							shoe :
							nullptr,
						shapeFitStrength);
			}
			if (savedShapeFitMorphRecoveryMatches &&
			    fitWorkerResult == nullptr &&
			    !fitPending)
			{
				logger::warn(
					"[UnknownShoeShapeFit] saved Shape Fit final-geometry recovery could not start; cache replay unavailable, waiting for an explicit retry profile='{}' stocking='{}' shoe='{}'",
					snapshot.profileId,
					snapshot.stockingKey,
					snapshot.shoeKey);
				SetStatus(
					"failed: saved auto-fit recovery could not replay on the final Morph geometry",
					ShapeFitState::calibrationRequired,
					clippingRequested ?
						ClippingState::noShoeSurface :
						ClippingState::disabled);
				return;
			}
			const bool fitCalibrationRequired =
				fitRequested &&
				hasTargetFeet &&
				fitSessionMode == ShapeFitSessionMode::none &&
				!fitPending &&
				fitWorkerResult == nullptr &&
				!explicitShapeFitCalibration;
			const auto started = std::chrono::steady_clock::now();
			std::size_t plannedShapes = 0;
			std::size_t hiddenTriangles = 0;
			std::size_t coveredVertices = 0;
			std::size_t safeCoveredVertices = 0;
			std::size_t toeExtendedVertices = 0;
			std::size_t envelopeExtendedVertices = 0;
			std::size_t surfaceExtendedVertices = 0;
			std::size_t surfaceSeedComponents = 0;
			std::size_t surfaceSeedVertices = 0;
			std::size_t surfaceCapHits = 0;
			std::size_t islandCleanupTriangles = 0;
			std::size_t bridgeCleanupTriangles = 0;
			std::size_t surfaceDirectTriangles = 0;
			std::size_t surfaceEdgeTriangles = 0;
			std::size_t toeDirectTriangles = 0;
			std::size_t toeEdgeTriangles = 0;
			std::size_t manualHiddenTriangles = 0;
			std::size_t manualKeptTriangles = 0;
			std::size_t appearanceHiddenTriangles = 0;
			std::size_t appearanceRestoredTriangles = 0;
			std::size_t shoeHiddenTriangles = 0;
			std::size_t shoeRestoredTriangles = 0;
			std::size_t manualStaleShapes = 0;
			std::size_t fitShapes = 0;
			std::size_t fitMovedVertices = 0;
			std::size_t fitBoundVertices = 0;
			std::size_t fitClearanceFixes = 0;
			std::size_t fitLocalFallbacks = 0;
			float fitMaxPush = 0.0F;
			float fitMaxPull = 0.0F;
			float fitStrengthApplied = 0.0F;
			bool fitReduced = false;
			bool fitTopologyFallback = false;
			bool fitMissingSourceWeights = false;
			bool fitRejectedFlips = false;
			bool fitRejectedStretch = false;
			std::string fitFailureReason;
			std::string reason;
			for (std::size_t stockingIndex = 0;
			     stockingIndex < stockings.size();
			     ++stockingIndex)
			{
				const auto& stocking =
					stockings[stockingIndex];
				PlanResult plan;
				const auto topology = TopologySignature(
					stocking.vertices.size(),
					stocking.triangles);
				const auto appearanceMask =
					clippingRequested ?
						ResolveMaskLayer(
							maskStore.Find(
								MakeMaskIdentity(
									snapshot,
									stocking.shapeName,
									topology,
									MaskScope::appearance),
								stocking.triangles.size()),
							static_cast<std::uint32_t>(
								stocking.vertices.size()),
							stocking.triangles,
							stocking.shapeName,
							"appearance") :
						ResolvedMaskLayer{};
				const auto shoeMask =
					clippingRequested &&
							!snapshot.shoeKey.empty() ?
						ResolveMaskLayer(
							maskStore.Find(
								MakeMaskIdentity(
									snapshot,
									stocking.shapeName,
									topology,
									MaskScope::shoe),
								stocking.triangles.size()),
							static_cast<std::uint32_t>(
								stocking.vertices.size()),
							stocking.triangles,
							stocking.shapeName,
							"shoe") :
						ResolvedMaskLayer{};
				const bool hasManualMask =
					(appearanceMask.present && !appearanceMask.stale) ||
					(shoeMask.present && !shoeMask.stale);
				const auto* subdivisionSource =
					shoeMask.subdivided && !shoeMask.stale ?
						&shoeMask :
						(appearanceMask.subdivided &&
								 !appearanceMask.stale ?
								&appearanceMask :
								nullptr);
				const bool manualSubdivision =
					subdivisionSource != nullptr;
				const MeshSubdivision::TopologyResult* targetTopology =
					nullptr;
				std::size_t targetTriangleCount =
					stocking.triangles.size();
				if (manualSubdivision)
				{
					if (subdivisionSource->topology.triangles.empty())
					{
						targetTriangleCount =
							stocking.triangles.size() * 4U;
					}
					else
					{
						targetTopology =
							&subdivisionSource->topology;
						targetTriangleCount =
							targetTopology->triangles.size();
					}
				}
				const auto appearanceAtTarget =
					MapLayerMaskToTopology(
						appearanceMask,
						stocking.triangles.size(),
						targetTopology,
						manualSubdivision);
				const auto shoeAtTarget =
					MapLayerMaskToTopology(
						shoeMask,
						stocking.triangles.size(),
						targetTopology,
						manualSubdivision);
				const auto composedMask = ComposeManualClipMasks(
					targetTriangleCount,
					appearanceAtTarget.hidden,
					appearanceAtTarget.keepVisible,
					shoeAtTarget.hidden,
					shoeAtTarget.keepVisible);
				ClipMaskRecord composedRecord;
				const ClipMaskRecord* activeManualRecord = nullptr;
				std::vector<std::uint32_t> manualHidden =
					manualSubdivision ?
						(targetTopology != nullptr ?
								MeshSubdivision::
									CollapseMappedChildRangesToParents(
										composedMask
											.hiddenTriangles,
										targetTopology
											->parentTriangle,
										stocking.triangles.size(),
										false) :
								MeshSubdivision::
									CollapseChildRangesToParents(
										composedMask
											.hiddenTriangles,
										stocking.triangles.size(),
										false)) :
						composedMask.hiddenTriangles;
				if (manualSubdivision)
				{
					composedRecord.identity =
						subdivisionSource->record->identity;
					composedRecord.identity.subdivision = 2;
					composedRecord.refinedParents =
						subdivisionSource->record->refinedParents;
					composedRecord.hidden =
						composedMask.hiddenTriangles;
					activeManualRecord = &composedRecord;
				}
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
				if (hasManualMask || manualSubdivision)
				{
					AutoFitDiagnostics::Event(
						AutoFitDiagnostics::
							PluginEvent::maskRecomposed,
						std::format(
							"shape={} appearance_present={} shoe_present={} appearance_hidden={} shoe_hidden={} appearance_restored={} shoe_restored={} shoe_restore_blocked={} stale_appearance={} stale_shoe={} manual_subdivision={}",
							stocking.shapeName,
							appearanceMask.present ? "yes" :
													  "no",
							shoeMask.present ? "yes" :
												"no",
							composedMask
								.appearanceHidden,
							composedMask.shoeHidden,
							composedMask
								.appearanceRestored,
							composedMask.shoeRestored,
							composedMask
										.shoeRestoreBlocked ?
								"yes" :
								"no",
							appearanceMask.stale ? "yes" :
												   "no",
							shoeMask.stale ? "yes" :
											  "no",
							manualSubdivision ? "yes" :
												 "no"));
				}
#endif
				manualHiddenTriangles +=
					composedMask.appearanceHidden +
					composedMask.shoeHidden;
				manualKeptTriangles +=
					composedMask.appearanceRestored +
					composedMask.shoeRestored;
				appearanceHiddenTriangles +=
					composedMask.appearanceHidden;
				appearanceRestoredTriangles +=
					composedMask.appearanceRestored;
				shoeHiddenTriangles += composedMask.shoeHidden;
				shoeRestoredTriangles +=
					composedMask.shoeRestored;
				if (composedMask.shoeRestoreBlocked)
				{
					logger::debug(
						"[UnknownShoeClipping] mask composition kept appearance protection shape='{}'",
						stocking.shapeName);
				}
				if (appearanceMask.stale || shoeMask.stale)
				{
					++manualStaleShapes;
				}
				if (hasManualMask)
				{
					plan.hiddenTriangles = manualHidden;
					RebuildCulledIndices(plan, stocking.triangles);
					if (plan.hiddenTriangles.empty() &&
					    !manualSubdivision)
					{
						plan.status = PlanStatus::noCandidate;
						plan.reason = "manual_mask_hides_nothing";
					}
					else
					{
						plan.status = PlanStatus::planned;
						plan.reason =
							manualSubdivision ?
								"manual_mask_subdivision" :
								"manual_layered_mask";
					}
				}
				const bool clippingPlanned =
					plan.status == PlanStatus::planned;

				std::vector<std::uint8_t> visibleVertices(
					stocking.vertices.size(),
					1);
				if (clippingPlanned)
				{
					std::vector<std::uint8_t> hiddenTriangle(
						stocking.triangles.size(),
						0);
					for (const auto triangle : plan.hiddenTriangles)
					{
						hiddenTriangle[triangle] = 1;
					}
					std::fill(
						visibleVertices.begin(),
						visibleVertices.end(),
						0);
					for (std::size_t triangle = 0;
					     triangle < stocking.triangles.size();
					     ++triangle)
					{
						if (hiddenTriangle[triangle])
						{
							continue;
						}
						for (const auto vertex :
							stocking.triangles[triangle])
						{
							visibleVertices[vertex] = 1;
						}
					}
				}

				ShapeFit::ShapeFitResult emptyFitResult;
				emptyFitResult.status =
					ShapeFit::ShapeFitStatus::noCandidate;
				emptyFitResult.reason =
					!ShapeFit::AllowsShapeFitInput(
						stocking.inputStatus) ?
					"shape_fit_input_untrusted" :
					"shape_fit_result_missing";
				const ShapeFit::ShapeFitResult* fitResult =
					&emptyFitResult;
				bool fitApplied = false;
				if (fitWorkerResult != nullptr)
				{
					const auto partIter =
						std::ranges::find_if(
							fitWorkerResult
								->parts,
							[&](const auto& a_part) {
								return a_part
										   .topology ==
									       topology &&
								       a_part
										   .shapeName ==
									       stocking
										       .shapeName;
							});
					if (partIter !=
					    fitWorkerResult->parts.end())
					{
						const auto& partResult =
							*partIter;
						fitResult = &partResult.result;
						logger::debug(
							"[UnknownShoeShapeFit] result shape='{}' status={} reason={} bound={} moved={} clearance={} fallbacks={} flips={} edge={:.3f}..{:.3f} constraint_basis='{}' result_source='{}' route={}",
							stocking.shapeName,
							ShapeFit::StatusName(
								partResult.result.status),
							partResult.result.reason,
							partResult.result.stats
								.boundVertices,
							partResult.result.stats
								.movedVertices,
							partResult.result.stats
								.clearanceFixes,
							partResult.result.stats
								.localFallbackVertices,
							partResult.result.stats
								.flippedTriangles,
							partResult.result.stats
								.minimumEdgeRatio,
							partResult.result.stats
								.maximumEdgeRatio,
							partResult.topologyFallback ?
								"current" :
								"flat",
							fitFromPersistedCache ?
								"saved" :
								"computed",
							partResult.topologyFallback ?
								"topology_fallback" :
								"exact_reference");
						if (partResult.result.status ==
						    ShapeFit::ShapeFitStatus::
							    missingSourceWeights)
						{
							fitMissingSourceWeights = true;
						}
						if (partResult.result.status ==
						    ShapeFit::ShapeFitStatus::
							    rejectedFlips)
						{
							fitRejectedFlips = true;
							if (fitFailureReason.empty())
							{
								fitFailureReason =
									partResult.result.reason;
							}
						}
						if (partResult.result.status ==
						    ShapeFit::ShapeFitStatus::
							    rejectedStretch)
						{
							fitRejectedStretch = true;
							if (fitFailureReason.empty())
							{
								fitFailureReason =
									partResult.result.reason;
							}
						}
						if (partResult.result.status ==
						    ShapeFit::ShapeFitStatus::
							    planned)
						{
							fitApplied = true;
							fitReduced =
								fitReduced ||
								partResult.reduced;
							fitTopologyFallback =
								fitTopologyFallback ||
								partResult.topologyFallback;
							fitStrengthApplied =
								partResult
									.strengthApplied;
						}
					}
				}
				std::vector<Vec3> combinedVertices;
				if (fitApplied)
				{
					combinedVertices = fitResult->vertices;
					if (clippingPlanned)
					{
						for (std::size_t vertex = 0;
						     vertex < combinedVertices.size();
						     ++vertex)
						{
							if (!visibleVertices[vertex])
							{
								combinedVertices[vertex] =
									stocking.vertices[vertex];
							}
						}
					}
				}
				if (!fitApplied && !clippingPlanned)
				{
					logger::debug(
						"[UnknownShoeClipping] shape='{}' skipped fit_status={} fit_reason={} clip_status={} clip_reason={} covered={} safe={} toe_extended={} envelope_extended={} surface_extended={} triangles={} shoe_triangles={}",
						stocking.shapeName,
						ShapeFit::StatusName(fitResult->status),
						fitResult->reason,
						StatusName(plan.status),
						plan.reason,
						plan.stats.coveredVertices,
						plan.stats.safeCoveredVertices,
						plan.stats.toeExtendedVertices,
						plan.stats.envelopeExtendedVertices,
						plan.stats.surfaceExtendedVertices,
						plan.stats.inputTriangles,
						plan.stats.shoeTriangles);
					continue;
				}

				reason.clear();
				if (!ApplyPlan(
						stocking,
						plan,
						fitApplied ? &combinedVertices : nullptr,
						nullptr,
						nullptr,
						clippingPlanned,
						activeManualRecord,
						reason))
				{
					RestoreApplied("partial_apply_failure");
					SetStatus(std::format(
						"skipped: apply failed shape='{}' ({})",
						stocking.shapeName,
						reason));
					ResolveAutoCalibration(
						autoCalibrationTransaction.load(),
						false,
						ShapeFitState::noSafeVertices,
						reason);
					return;
				}
				++plannedShapes;
				if (clippingPlanned)
				{
					hiddenTriangles += plan.hiddenTriangles.size();
					coveredVertices += plan.stats.coveredVertices;
					safeCoveredVertices += plan.stats.safeCoveredVertices;
					toeExtendedVertices += plan.stats.toeExtendedVertices;
					envelopeExtendedVertices += plan.stats.envelopeExtendedVertices;
					surfaceExtendedVertices += plan.stats.surfaceExtendedVertices;
					surfaceSeedComponents += plan.stats.surfaceSeedComponents;
					surfaceSeedVertices += plan.stats.surfaceSeedVertices;
					surfaceCapHits += plan.stats.surfaceCapHits;
					islandCleanupTriangles += plan.stats.islandCleanupTriangles;
					bridgeCleanupTriangles += plan.stats.bridgeCleanupTriangles;
					surfaceDirectTriangles += plan.stats.surfaceDirectTriangles;
					surfaceEdgeTriangles += plan.stats.surfaceEdgeTriangles;
					toeDirectTriangles += plan.stats.toeDirectTriangles;
					toeEdgeTriangles += plan.stats.toeEdgeTriangles;
				}
				if (fitApplied)
				{
					++fitShapes;
					fitBoundVertices +=
						fitResult->stats.boundVertices;
					fitClearanceFixes +=
						fitResult->stats.clearanceFixes;
					fitLocalFallbacks +=
						fitResult->stats
							.localFallbackVertices;
					std::size_t moved = 0;
					for (std::size_t vertex = 0;
					     vertex < combinedVertices.size();
					     ++vertex)
					{
						if (combinedVertices[vertex].x !=
						        stocking.vertices[vertex].x ||
						    combinedVertices[vertex].y !=
						        stocking.vertices[vertex].y ||
						    combinedVertices[vertex].z !=
						        stocking.vertices[vertex].z)
						{
							++moved;
						}
					}
					fitMovedVertices += moved;
					fitMaxPush = std::max(
						fitMaxPush,
						fitResult->stats.maxPushObserved);
					fitMaxPull = std::max(
						fitMaxPull,
						fitResult->stats.maxPullObserved);
				}
			}
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
			if (fitShapes != 0 &&
			    diagnosticManualFitArmed)
			{
				StartDiagnosticSession(
					snapshot,
					stockingObject->partClone.get(),
					stockings,
					"manual_worker_final");
				diagnosticManualFitArmed = false;
			}
#endif
			if (fitShapes != 0 &&
			    !fitFromPersistedCache &&
			    !shapeFitPersistentKey.empty())
			{
				PersistShapeFitResult(
					shapeFitPersistentKey,
					shapeFitContextKey,
					snapshot,
					shapeFitStrength,
					stockings,
					fitWorkerResult);
			}
			const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now() - started);
			const auto shapeFitState =
				fitShapes != 0 ?
				(fitTopologyFallback ?
						ShapeFitState::topologyFallback :
				(fitReduced ?
						ShapeFitState::reduced :
						ShapeFitState::applied)) :
				(fitPending ?
						ShapeFitState::pending :
				(fitMissingTargetWeights ?
						ShapeFitState::missingTargetWeights :
				(targetFeetAmbiguous ?
						ShapeFitState::ambiguousFeet :
						(fitMissingSourceWeights ?
								ShapeFitState::missingSourceWeights :
						(fitRejectedFlips ?
								ShapeFitState::rejectedFlips :
						(fitRejectedStretch ?
								ShapeFitState::rejectedStretch :
						(fitCalibrationRequired ?
								ShapeFitState::calibrationRequired :
						(fitRequested ?
								(hasTargetFeet ?
										ShapeFitState::noSafeVertices :
										ShapeFitState::missingFeet) :
								ShapeFitState::disabled))))))));
			const auto autoCalibrationTransactionId =
				autoCalibrationTransaction.load();
			if (fitShapes != 0)
			{
				ResolveAutoCalibration(
					autoCalibrationTransactionId,
					true,
					ShapeFitState::disabled,
					{});
			}
			else if (fitRequested &&
			         !fitPending)
			{
				ResolveAutoCalibration(
					autoCalibrationTransactionId,
					false,
					shapeFitState,
					fitFailureReason.empty() ?
						std::string_view{
							"shape_fit_not_applied"
						} :
						std::string_view{
							fitFailureReason
						});
			}
			const auto clippingState =
				!clippingRequested ?
				ClippingState::disabled :
				(hiddenTriangles != 0 ?
						ClippingState::applied :
						ClippingState::noCandidate);
			if (plannedShapes == 0)
			{
				if (fitPending)
				{
					SetStatus(
						std::format(
							"background: shape-fit planning capture_ms={} cache_hit=0 cancelled=0",
							captureMs),
						ShapeFitState::pending,
						clippingState);
					return;
				}
				SetStatus(std::format(
					"idle: no shape-fit or clipping candidate in {} stocking shapes",
					stockings.size()),
					shapeFitState,
					clippingState);
				return;
			}
			const auto workerPlanMs =
				fitWorkerResult != nullptr ?
					fitWorkerResult->planMs :
					0ULL;
			auto appliedStatus = std::format(
				"applied: mode=manual shapes={}/{} shoe='{}' hidden={} covered={} safe={} surface_direct={} surface_edge={} toe_direct={} toe_edge={} toe_extended={} envelope_extended={} surface_extended={} surface_seed_components={} surface_seed_vertices={} surface_cap_hits={} island_cleanup={} islands={} bridge_islands={} manual_hidden={} manual_kept={} appearance_hidden={} appearance_kept={} shoe_hidden={} shoe_kept={} manual_stale={} shape_fit={} fit_shapes={} fit_moved={} fit_bound={} fit_source={} fit_target_partitions={} fit_clearance_fixes={} fit_local_fallbacks={} fit_max_push={:.3f} fit_max_pull={:.3f} fit_strength_applied={:.1f} surface_strength={} toe_strength={} surface_curve={} shape_fit_strength={} capture_ms={} worker_plan_ms={} apply_ms={} cache_hit={} cancelled=0 morph_deferred={}",
				plannedShapes,
				stockings.size(),
				snapshot.shoeName,
				hiddenTriangles,
				coveredVertices,
				safeCoveredVertices,
				surfaceDirectTriangles,
				surfaceEdgeTriangles,
				toeDirectTriangles,
				toeEdgeTriangles,
				toeExtendedVertices,
				envelopeExtendedVertices,
				surfaceExtendedVertices,
				surfaceSeedComponents,
				surfaceSeedVertices,
				surfaceCapHits,
				islandCleanup ? "on" : "off",
				islandCleanupTriangles,
				bridgeCleanupTriangles,
				manualHiddenTriangles,
				manualKeptTriangles,
				appearanceHiddenTriangles,
				appearanceRestoredTriangles,
				shoeHiddenTriangles,
				shoeRestoredTriangles,
				manualStaleShapes,
				fitPending ?
					"pending" :
					(fitRequested && hasTargetFeet ?
						"on" :
						"off"),
				fitShapes,
				fitMovedVertices,
				fitBoundVertices,
				fitTopologyFallback ?
					"compatibility" :
					(fitWorkerResult != nullptr &&
						fitWorkerResult->flatReferenceUsed ?
					"reference" :
					"none"),
				targetFeet->partitionCount,
				fitClearanceFixes,
				fitLocalFallbacks,
				fitMaxPush,
				fitMaxPull,
				fitStrengthApplied,
				surfaceStrength,
				toeStrength,
				static_cast<std::uint32_t>(surfaceCurveVersion),
				shapeFitStrength,
				captureMs,
				workerPlanMs,
				elapsed.count(),
				fitCacheHit ? 1 : 0,
				0);
			SetAppliedStatus(
				std::move(appliedStatus),
				shapeFitState,
				clippingState,
				fitShapes != 0,
				hiddenTriangles != 0,
				fitReduced,
				false,
				fitMovedVertices,
				fitBoundVertices,
				fitClearanceFixes,
				fitLocalFallbacks,
				fitStrengthApplied,
				targetFeet->partitionCount,
				targetFeet->vertices.size(),
				sourceFeet->available,
				hiddenTriangles,
				surfaceDirectTriangles,
				surfaceEdgeTriangles,
				toeDirectTriangles,
				toeEdgeTriangles,
				islandCleanupTriangles,
				bridgeCleanupTriangles,
				manualHiddenTriangles,
				manualKeptTriangles);
			if (fitShapes != 0)
			{
				CompleteShapeFitSession(fitSessionKey);
			}
			RequestPainterRefreshAfterApply();
		}

		bool TrySubdividePartition(
			const CapturedGeometry& a_stocking,
			RE::NiSkinPartition* a_copied,
			RE::NiSkinPartition::Partition& a_part,
			const std::span<const std::uint32_t> a_refinedParents,
			MeshSubdivision::TopologyResult& a_topology,
			std::string& a_reason)
		{
			if (a_copied == nullptr ||
			    a_stocking.partition == nullptr ||
			    a_stocking.partition->numPartitions == 0 ||
			    a_part.buffData == nullptr ||
			    a_part.buffData->vertexBuffer == nullptr ||
			    a_part.buffData->indexBuffer == nullptr ||
			    a_part.buffData->rawVertexData == nullptr ||
			    a_part.buffData->rawIndexData == nullptr)
			{
				a_reason = "subdivision_buffer_missing";
				return false;
			}
			const auto* sourceBuffers =
				a_stocking.partition->partitions[0].buffData;
			if (sourceBuffers == nullptr ||
			    a_part.buffData->vertexBuffer ==
				    sourceBuffers->vertexBuffer ||
			    a_part.buffData->indexBuffer ==
				    sourceBuffers->indexBuffer ||
			    a_part.buffData->rawVertexData ==
				    sourceBuffers->rawVertexData ||
			    a_part.buffData->rawIndexData ==
				    sourceBuffers->rawIndexData)
			{
				a_reason = "subdivision_shared_buffer_storage";
				return false;
			}
			if (a_part.bones != nullptr ||
			    a_part.weights != nullptr ||
			    a_part.vertexMap != nullptr ||
			    a_part.bonePalette != nullptr ||
			    a_part.triList != nullptr ||
			    a_part.stripLengths != nullptr ||
			    a_part.strips != 0)
			{
				a_reason = "subdivision_cpu_skin_arrays";
				return false;
			}
			if (a_part.vertexDesc.GetSize() !=
			        a_part.buffData->vertexDesc.GetSize() ||
			    a_part.vertexDesc.GetFlags() !=
			        a_part.buffData->vertexDesc.GetFlags())
			{
				a_reason = "subdivision_vertex_desc_mismatch";
				return false;
			}

			const auto flags =
				a_part.buffData->vertexDesc.GetFlags();
			const auto flagBits =
				static_cast<std::uint16_t>(flags);
			constexpr auto kAllowedFlags =
				static_cast<std::uint16_t>(
					RE::BSGraphics::Vertex::VF_VERTEX |
					RE::BSGraphics::Vertex::VF_UV |
					RE::BSGraphics::Vertex::VF_NORMAL |
					RE::BSGraphics::Vertex::VF_TANGENT |
					RE::BSGraphics::Vertex::VF_COLORS |
					RE::BSGraphics::Vertex::VF_SKINNED |
					RE::BSGraphics::Vertex::VF_FULLPREC);
			if ((flagBits & ~kAllowedFlags) != 0 ||
			    (flagBits &
			     RE::BSGraphics::Vertex::VF_VERTEX) == 0)
			{
				a_reason = "subdivision_unsupported_vertex_flags";
				return false;
			}

			const auto stride =
				a_part.buffData->vertexDesc.GetSize();
			const auto positionOffset =
				a_part.buffData->vertexDesc
					.GetAttributeOffset(
						RE::BSGraphics::Vertex::VA_POSITION);
			const auto positionSize =
				a_stocking.positionsFullPrecision ?
					12U :
					6U;
			if (stride < 6U ||
			    stride > 256U ||
			    positionOffset + positionSize > stride ||
			    a_stocking.vertexCount != a_part.vertices ||
			    a_stocking.vertexCount !=
				    a_copied->vertexCount)
			{
				a_reason = "subdivision_unsafe_layout";
				return false;
			}

			std::uint32_t uvOffset = 0;
			if (a_part.buffData->vertexDesc.HasFlag(
					RE::BSGraphics::Vertex::VF_UV))
			{
				uvOffset =
					a_part.buffData->vertexDesc
						.GetAttributeOffset(
							RE::BSGraphics::Vertex::
								VA_TEXCOORD0);
				if (uvOffset + 4U > stride)
				{
					a_reason = "subdivision_uv_layout";
					return false;
				}
			}
			std::uint32_t colorOffset = 0;
			if (a_part.buffData->vertexDesc.HasFlag(
					RE::BSGraphics::Vertex::VF_COLORS))
			{
				colorOffset =
					a_part.buffData->vertexDesc
						.GetAttributeOffset(
							RE::BSGraphics::Vertex::VA_COLOR);
				if (colorOffset + 4U > stride)
				{
					a_reason = "subdivision_color_layout";
					return false;
				}
			}

			if (!MeshSubdivision::BuildAdaptiveMidpointTopology(
					a_stocking.vertexCount,
					a_stocking.triangles,
					a_refinedParents,
					a_topology,
					a_reason))
			{
				return false;
			}
			const auto newVertexCount =
				a_topology.VertexCount();
			const auto newTriangleCount =
				static_cast<std::uint32_t>(
					a_topology.triangles.size());
			if (newVertexCount > 65535U ||
			    newTriangleCount > 65535U)
			{
				a_reason = "subdivision_capacity";
				return false;
			}

			std::vector<std::uint8_t> vertexBytes(
				static_cast<std::size_t>(newVertexCount) *
					stride,
				0);
			std::memcpy(
				vertexBytes.data(),
				a_part.buffData->rawVertexData,
				static_cast<std::size_t>(
					a_stocking.vertexCount) *
					stride);

			for (std::size_t edge = 0;
			     edge < a_topology.midpointEdges.size();
			     ++edge)
			{
				const auto& endpoints =
					a_topology.midpointEdges[edge];
				const auto destinationIndex =
					a_topology.originalVertexCount +
					static_cast<std::uint32_t>(edge);
				auto* destination =
					vertexBytes.data() +
					static_cast<std::size_t>(
						destinationIndex) *
						stride;
				const auto* first =
					a_part.buffData->rawVertexData +
					static_cast<std::size_t>(
						endpoints[0]) *
						stride;
				const auto* second =
					a_part.buffData->rawVertexData +
					static_cast<std::size_t>(
						endpoints[1]) *
						stride;
				// 未知编码的法线、切线和蒙皮块从合法父顶点原样继承；
				// 位置、UV 和颜色在已知布局中做中点插值。
				std::memcpy(destination, first, stride);
				const auto firstVertex =
					VertexCodec::DecodePositions(
						first,
						1,
						stride,
						a_stocking.positionsFullPrecision)[0];
				const auto secondVertex =
					VertexCodec::DecodePositions(
						second,
						1,
						stride,
						a_stocking.positionsFullPrecision)[0];
				const Vec3 midpoint{
					(firstVertex.x + secondVertex.x) * 0.5F,
					(firstVertex.y + secondVertex.y) * 0.5F,
					(firstVertex.z + secondVertex.z) * 0.5F
				};
				auto* position =
					destination + positionOffset;
				if (a_stocking.positionsFullPrecision)
				{
					const float values[3]{
						midpoint.x,
						midpoint.y,
						midpoint.z
					};
					std::memcpy(position, values, sizeof(values));
				}
				else
				{
					const std::uint16_t values[3]{
						VertexCodec::FloatToHalf(midpoint.x),
						VertexCodec::FloatToHalf(midpoint.y),
						VertexCodec::FloatToHalf(midpoint.z)
					};
					std::memcpy(position, values, sizeof(values));
				}
				if (uvOffset != 0)
				{
					const auto* uvFirst =
						reinterpret_cast<
							const std::uint16_t*>(
							first + uvOffset);
					const auto* uvSecond =
						reinterpret_cast<
							const std::uint16_t*>(
							second + uvOffset);
					auto* uv =
						reinterpret_cast<std::uint16_t*>(
							destination + uvOffset);
					for (auto component = 0;
					     component < 2;
					     ++component)
					{
						uv[component] =
							VertexCodec::FloatToHalf(
								(VertexCodec::HalfToFloat(
									 uvFirst[component]) +
								 VertexCodec::HalfToFloat(
									 uvSecond[component])) *
								0.5F);
					}
				}
				if (colorOffset != 0)
				{
					for (auto component = 0;
					     component < 4;
					     ++component)
					{
						destination[colorOffset + component] =
							static_cast<std::uint8_t>(
								(static_cast<
									 std::uint32_t>(
									 first[colorOffset +
										 component]) +
								 static_cast<
									 std::uint32_t>(
									 second[colorOffset +
										 component])) /
								2U);
					}
				}
			}

			std::vector<std::uint16_t> indexBytes;
			indexBytes.reserve(
				a_topology.triangles.size() * 3U);
			for (const auto& triangle :
			     a_topology.triangles)
			{
				indexBytes.push_back(
					static_cast<std::uint16_t>(
						triangle[0]));
				indexBytes.push_back(
					static_cast<std::uint16_t>(
						triangle[1]));
				indexBytes.push_back(
					static_cast<std::uint16_t>(
						triangle[2]));
			}

			const auto vertexByteCount =
				static_cast<std::uint32_t>(
					vertexBytes.size());
			const auto indexByteCount =
				static_cast<std::uint32_t>(
					indexBytes.size() *
					sizeof(std::uint16_t));
			auto* vertexBuffer =
				CreateRuntimeSubdivisionBuffer(
					a_part.buffData->vertexBuffer,
					vertexBytes.data(),
					vertexByteCount);
			auto* indexBuffer =
				CreateRuntimeSubdivisionBuffer(
					a_part.buffData->indexBuffer,
					indexBytes.data(),
					indexByteCount);
			if (vertexBuffer == nullptr ||
			    indexBuffer == nullptr)
			{
				if (vertexBuffer != nullptr)
				{
					reinterpret_cast<::ID3D11Buffer*>(
						vertexBuffer)
						->Release();
				}
				if (indexBuffer != nullptr)
				{
					reinterpret_cast<::ID3D11Buffer*>(
						indexBuffer)
						->Release();
				}
				a_reason =
					"subdivision_gpu_buffer_create_failed";
				return false;
			}

			auto* newRawVertex =
				RE::calloc<std::uint8_t>(
					vertexByteCount);
			auto* newRawIndex =
				RE::calloc<std::uint16_t>(
					indexBytes.size());
			if (newRawVertex == nullptr ||
			    newRawIndex == nullptr)
			{
				if (newRawVertex != nullptr)
				{
					RE::free(newRawVertex);
				}
				if (newRawIndex != nullptr)
				{
					RE::free(newRawIndex);
				}
				reinterpret_cast<::ID3D11Buffer*>(
					vertexBuffer)
					->Release();
				reinterpret_cast<::ID3D11Buffer*>(
					indexBuffer)
					->Release();
				a_reason = "subdivision_cpu_alloc_failed";
				return false;
			}
			std::memcpy(
				newRawVertex,
				vertexBytes.data(),
				vertexByteCount);
			std::memcpy(
				newRawIndex,
				indexBytes.data(),
				indexByteCount);

			auto* oldVertexBuffer =
				a_part.buffData->vertexBuffer;
			auto* oldIndexBuffer =
				a_part.buffData->indexBuffer;
			auto* oldRawVertex =
				a_part.buffData->rawVertexData;
			auto* oldRawIndex =
				a_part.buffData->rawIndexData;
			a_part.buffData->vertexBuffer = vertexBuffer;
			a_part.buffData->indexBuffer = indexBuffer;
			a_part.buffData->rawVertexData = newRawVertex;
			a_part.buffData->rawIndexData = newRawIndex;
			a_part.buffData->refCount = 1;
			a_part.vertices =
				static_cast<std::uint16_t>(newVertexCount);
			a_part.triangles =
				static_cast<std::uint16_t>(newTriangleCount);
			a_copied->vertexCount = newVertexCount;
			reinterpret_cast<::ID3D11Buffer*>(
				oldVertexBuffer)
				->Release();
			reinterpret_cast<::ID3D11Buffer*>(
				oldIndexBuffer)
				->Release();
			RE::free(oldRawVertex);
			RE::free(oldRawIndex);
			return true;
		}

		bool ApplyPlan(
			const CapturedGeometry& a_stocking,
			const PlanResult& a_plan,
			const std::vector<Vec3>* a_fittedVertices,
			const std::vector<Vec3>* a_fittedNormals,
			const std::vector<std::uint8_t>* a_fittedShadingMask,
			const bool a_updateIndices,
			const ClipMaskRecord* a_manualRecord,
			std::string& a_reason)
		{
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
			AutoFitDiagnostics::Event(
				AutoFitDiagnostics::PluginEvent::applyPlanStarted,
				a_stocking.shapeName);
#endif
			if (!a_stocking.geometry ||
			    !a_stocking.skin ||
			    !a_stocking.partition ||
			    a_stocking.skin->skinPartition.get() != a_stocking.partition.get())
			{
				a_reason = "source_partition_changed";
				return false;
			}

			RE::NiPointer<RE::NiObject> copiedObject;
			a_stocking.partition->CreateDeepCopy(copiedObject);
			auto* copied = copiedObject ?
				netimmerse_cast<RE::NiSkinPartition*>(copiedObject.get()) :
				nullptr;
			if (copied == nullptr ||
			    copied == a_stocking.partition.get() ||
			    copied->numPartitions != 1)
			{
				a_reason = "deep_copy_failed";
				return false;
			}
			RE::NiPointer<RE::NiSkinPartition> copiedPointer;
			copiedPointer.reset(copied);
			auto& sourcePart = a_stocking.partition->partitions[0];
			auto& copyPart = copied->partitions[0];
			if (!copyPart.buffData ||
			    !sourcePart.buffData ||
			    copyPart.buffData == sourcePart.buffData)
			{
				a_reason = "deep_copy_buffer_data_missing";
				return false;
			}
			if (a_updateIndices &&
			    (copyPart.buffData->rawIndexData == sourcePart.buffData->rawIndexData ||
			     copyPart.buffData->indexBuffer == sourcePart.buffData->indexBuffer))
			{
				a_reason = "deep_copy_shares_index_storage";
				return false;
			}
			if (a_fittedVertices != nullptr)
			{
				if (a_stocking.vertexCount == 0 ||
				    a_stocking.vertexCount != a_stocking.partition->vertexCount ||
				    a_stocking.vertexCount != a_fittedVertices->size() ||
				    (a_fittedNormals != nullptr &&
				     a_stocking.vertexCount != a_fittedNormals->size()) ||
				    a_stocking.vertexStride != copyPart.buffData->vertexDesc.GetSize() ||
				    copyPart.buffData->rawVertexData == nullptr ||
				    copyPart.buffData->vertexBuffer == nullptr ||
				    copyPart.buffData->rawVertexData == sourcePart.buffData->rawVertexData ||
				    copyPart.buffData->vertexBuffer == sourcePart.buffData->vertexBuffer)
				{
					a_reason = "unsafe_or_shared_vertex_buffer";
					return false;
				}
				if (!VertexCodec::EncodeAndVerifyPositions(
						copyPart.buffData->rawVertexData,
						*a_fittedVertices,
						a_stocking.vertexCount,
						a_stocking.vertexStride,
						a_stocking.positionsFullPrecision))
				{
					a_reason = "vertex_position_encode_verify_failed";
					return false;
				}
				if (a_fittedNormals != nullptr)
				{
					const auto desc =
						copyPart.buffData->vertexDesc;
					if (!desc.HasFlag(
							RE::BSGraphics::Vertex::
								VF_NORMAL))
					{
						a_reason =
							"shape_fit_normal_channel_missing";
						return false;
					}
					const bool hasTangent = desc.HasFlag(
						RE::BSGraphics::Vertex::VF_TANGENT);
					const std::span<const std::uint8_t>
						updateMask =
							a_fittedShadingMask != nullptr &&
								a_fittedShadingMask->size() ==
									a_stocking.vertexCount ?
								std::span<const std::uint8_t>{
									*a_fittedShadingMask
								} :
								std::span<const std::uint8_t>{};
					if (!VertexCodec::
							EncodeAndVerifyShadingAttributes(
								copyPart.buffData
									->rawVertexData,
								*a_fittedNormals,
								a_stocking.vertexCount,
								a_stocking.vertexStride,
								desc.GetAttributeOffset(
									RE::BSGraphics::Vertex::
										VA_NORMAL),
								hasTangent,
								desc.GetAttributeOffset(
									RE::BSGraphics::Vertex::
										VA_BINORMAL),
								updateMask))
					{
						a_reason =
							"shape_fit_shading_attribute_encode_failed";
						return false;
					}
				}
			}

			std::vector<std::uint16_t> narrowIndices;
			bool subdivided = false;
			std::size_t hiddenSubTriangles = 0;
			MeshSubdivision::TopologyResult subdivisionTopology;
			if (a_updateIndices)
			{
				if (a_manualRecord != nullptr &&
				    a_manualRecord->identity.subdivision == 2)
				{
					std::string subdivisionReason;
					std::vector<std::uint32_t> fullParents;
					auto refinedParents =
						std::span<const std::uint32_t>{
							a_manualRecord->refinedParents
						};
					if (refinedParents.empty())
					{
						fullParents.resize(
							a_stocking.triangles.size());
						std::ranges::iota(fullParents, 0U);
						refinedParents = fullParents;
					}
					if (TrySubdividePartition(
							a_stocking,
							copied,
							copyPart,
							refinedParents,
							subdivisionTopology,
							subdivisionReason))
					{
						std::vector<std::uint8_t> hidden(
							subdivisionTopology.triangles.size(),
							0);
						for (const auto child :
						     a_manualRecord->hidden)
						{
							if (child < hidden.size())
							{
								hidden[child] = 1;
							}
						}
						for (const auto child :
						     a_manualRecord->keepVisible)
						{
							if (child < hidden.size())
							{
								hidden[child] = 0;
							}
						}
						narrowIndices.reserve(
							subdivisionTopology.triangles.size() *
							3U);
						for (std::size_t child = 0;
						     child <
						     subdivisionTopology.triangles.size();
						     ++child)
						{
							const auto& triangle =
								subdivisionTopology.triangles[child];
							if (hidden[child])
							{
								++hiddenSubTriangles;
								narrowIndices.push_back(
									static_cast<std::uint16_t>(
										triangle[0]));
								narrowIndices.push_back(
									static_cast<std::uint16_t>(
										triangle[0]));
								narrowIndices.push_back(
									static_cast<std::uint16_t>(
										triangle[0]));
							}
							else
							{
								narrowIndices.push_back(
									static_cast<std::uint16_t>(
										triangle[0]));
								narrowIndices.push_back(
									static_cast<std::uint16_t>(
										triangle[1]));
								narrowIndices.push_back(
									static_cast<std::uint16_t>(
										triangle[2]));
							}
						}
						subdivided = true;
					}
					else
					{
						logger::warn(
							"[UnknownShoeClipping] subdivision fallback shape='{}' reason={}",
							a_stocking.shapeName,
							subdivisionReason);
					}
				}
				if (!subdivided)
				{
					if (copyPart.triangles !=
					        a_plan.culledIndices.size() / 3U ||
					    a_plan.culledIndices.size() % 3U != 0)
					{
						a_reason = "index_count_changed";
						return false;
					}
					if (!ConvertIndicesToUint16(
							a_plan.culledIndices,
							narrowIndices) ||
					    narrowIndices.size() !=
						    static_cast<std::size_t>(
							    copyPart.triangles) *
							    3U)
					{
						a_reason = "index_exceeds_uint16";
						return false;
					}
					std::memcpy(
						copyPart.buffData->rawIndexData,
						narrowIndices.data(),
						narrowIndices.size() *
							sizeof(std::uint16_t));
				}
				else
				{
					// TrySubdividePartition already uploaded new buffers.
					std::memcpy(
						copyPart.buffData->rawIndexData,
						narrowIndices.data(),
						narrowIndices.size() *
							sizeof(std::uint16_t));
				}
			}

			RendererLock lock;
			if (!lock)
			{
				a_reason = "renderer_lock_unavailable";
				return false;
			}
			if (a_fittedVertices != nullptr &&
			    !UploadBufferLocked(
					copyPart.buffData->vertexBuffer,
					copyPart.buffData->rawVertexData,
					a_stocking.vertexCount * a_stocking.vertexStride))
			{
				a_reason = "vertex_upload_failed";
				return false;
			}
			if (a_updateIndices &&
			    !UploadBufferLocked(
					copyPart.buffData->indexBuffer,
					copyPart.buffData->rawIndexData,
					static_cast<std::uint32_t>(
						copyPart.triangles * 3U * sizeof(std::uint16_t))))
			{
				a_reason = "index_upload_failed";
				return false;
			}
			if (a_stocking.skin->skinPartition.get() != a_stocking.partition.get())
			{
				a_reason = "source_partition_changed_during_apply";
				return false;
			}
			if (subdivided)
			{
				logger::info(
					"[UnknownShoeClipping] subdivision applied shape='{}' old_vertices={} new_vertices={} old_triangles={} new_triangles={} refined_parents={} hidden_children={}",
					a_stocking.shapeName,
					a_stocking.vertexCount,
					subdivisionTopology.VertexCount(),
					a_stocking.triangles.size(),
					subdivisionTopology.triangles.size(),
					subdivisionTopology.refinedParents.size(),
					hiddenSubTriangles);
			}

			ActivePartition applied;
			applied.geometry = a_stocking.geometry;
			applied.skin = a_stocking.skin;
			applied.original = a_stocking.partition;
			applied.ours = copiedPointer;
			applied.shapeName = a_stocking.shapeName;
			applied.hiddenTriangles =
				subdivided ?
					hiddenSubTriangles :
					(a_updateIndices ?
						 a_plan.hiddenTriangles.size() :
						 0);
			applied.positionsFullPrecision =
				a_stocking.positionsFullPrecision;
			applied.subdivided = subdivided;
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
			const bool diagnosticNewPristine =
				!pristinePartitions.contains(
					a_stocking.geometry.get());
#endif
			if (!pristinePartitions.contains(
					a_stocking.geometry.get()))
			{
				pristinePartitions.emplace(
					a_stocking.geometry.get(),
					PristinePartition{
						a_stocking.geometry,
						a_stocking.skin,
						a_stocking.partition,
						a_stocking.shapeName
					});
			}
			active.push_back(std::move(applied));
			a_stocking.skin->skinPartition = copiedPointer;
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
			if (diagnosticNewPristine)
			{
				AutoFitDiagnostics::Event(
					AutoFitDiagnostics::PluginEvent::
						pristineBaselineEstablished,
					std::format(
						"source=apply_plan shape={} partition={} vertex_count={}",
						a_stocking.shapeName,
						reinterpret_cast<std::uintptr_t>(
							a_stocking
								.partition
								.get()),
						a_stocking.vertexCount));
			}
			if (a_updateIndices || subdivided)
			{
				AutoFitDiagnostics::Event(
					AutoFitDiagnostics::PluginEvent::
						maskApplied,
					std::format(
						"shape={} update_indices={} subdivided={} hidden_triangles={} manual_record={}",
						a_stocking.shapeName,
						a_updateIndices ? "yes" :
										  "no",
						subdivided ? "yes" : "no",
						subdivided ?
							hiddenSubTriangles :
							(a_updateIndices ?
								 a_plan.hiddenTriangles
									 .size() :
								 0U),
						a_manualRecord != nullptr ?
							"yes" :
							"no"));
			}
			AutoFitDiagnostics::Event(
				AutoFitDiagnostics::PluginEvent::applyPlanCommitted,
				std::format(
					"shape={} subdivided={}",
					a_stocking.shapeName,
					subdivided));
#endif
			return true;
		}

		[[nodiscard]] bool BuildFlatBaselineCandidate(
			const CapturedGeometry& a_stocking,
			const Snapshot& a_snapshot,
			std::vector<Vec3>& a_candidate,
			bool& a_applicable,
			std::string& a_reason)
		{
			a_applicable = false;
			if (!HasUsableWeightVectors(
				    a_stocking.footWeights,
				    a_stocking.toeWeights,
				    a_stocking.vertices.size()))
			{
				a_reason = "foot_weights_unavailable";
				return false;
			}
			a_applicable = true;
			const auto slice =
				BuildFootReferenceSlice(
					a_stocking.triangles,
					a_stocking.footWeights,
					a_stocking.toeWeights);
			if (slice.topology == 0)
			{
				a_reason =
					"foot_reference_topology_invalid";
				return false;
			}
			const auto key =
				BuildFlatFootReferenceBucketKey(
					a_snapshot.profileId,
					slice.topology);
			const auto iter =
				flatFootReferenceCache.find(key);
			if (iter == flatFootReferenceCache.end())
			{
				a_reason = "flat_reference_missing";
				return false;
			}
			const auto match =
				std::ranges::find_if(
					iter->second,
					[&](const auto& a_cached) {
						return FootReferenceMatches(
							a_cached,
							slice,
							a_stocking
								.footWeights,
							a_stocking
								.toeWeights);
					});
			if (match == iter->second.end())
			{
				a_reason =
					"flat_reference_binding_mismatch";
				return false;
			}
			if (match->flatVertices.size() !=
				    slice.vertexIndices.size() ||
			    match->footWeights.size() !=
				    slice.vertexIndices.size() ||
			    match->toeWeights.size() !=
				    slice.vertexIndices.size())
			{
				a_reason =
					"flat_reference_shape_mismatch";
				return false;
			}

			a_candidate = a_stocking.vertices;
			for (std::size_t local = 0;
			     local < slice.vertexIndices.size();
			     ++local)
			{
				const auto global =
					slice.vertexIndices[local];
				if (global >= a_candidate.size() ||
				    !IsFinite(
					    match->flatVertices[local]))
				{
					a_candidate.clear();
					a_reason =
						"flat_reference_non_finite";
					return false;
				}
				a_candidate[global] =
					match->flatVertices[local];
			}
			return true;
		}

		StockingMeshRefreshResult ValidateShapeFitBaseline(
			const std::string_view a_reason)
		{
			StockingMeshRefreshResult result;
			(void)RestoreAppliedDetailed(a_reason);
			const auto snapshot =
				Manager::GetSingleton().GetSnapshot();
			auto* player =
				RE::PlayerCharacter::GetSingleton();
			const auto biped =
				player != nullptr ?
					player->GetBiped(false) :
					nullptr;
			if (biped == nullptr ||
			    !snapshot.stockingApplicable ||
			    !snapshot.profileVerified)
			{
				return result;
			}
			auto* stockingObject =
				FindCurrentStockingObject(
					*biped,
					snapshot);
			if (stockingObject == nullptr)
			{
				return result;
			}

			LoadPackagedFlatFootReferences();
			auto stockings = CaptureAllStockingGeometries(
				stockingObject->partClone.get(),
				{},
				&currentShapeInputTrust);
			if (stockings.empty())
			{
				return result;
			}
			(void)CacheFlatFootReferences(snapshot, stockings);
			result.shapes.reserve(stockings.size());
			std::size_t skipped = 0;
			for (const auto& stocking : stockings)
			{
				if (!ShapeFit::AllowsShapeFitInput(
					    stocking.inputStatus))
				{
					result.shapes.push_back(
						StockingMeshRefreshShape{
							stocking.shapeName,
							StockingMeshRefreshShapeStatus::
								skipped,
							std::format(
								"input_source_untrusted:{}",
								ShapeFit::
									GeometrySourceName(
										stocking
											.inputStatus))
						});
					++skipped;
					continue;
				}
				std::vector<Vec3> candidate;
				bool isApplicable = false;
				std::string reason;
				if (!BuildFlatBaselineCandidate(
					    stocking,
					    snapshot,
					    candidate,
					    isApplicable,
					    reason))
				{
					result.shapes.push_back(
						StockingMeshRefreshShape{
							stocking.shapeName,
							isApplicable ?
								StockingMeshRefreshShapeStatus::
									skipped :
								StockingMeshRefreshShapeStatus::
									notApplicable,
							std::move(reason)
						});
					if (isApplicable)
					{
						++skipped;
					}
					continue;
				}
				++result.trustedShapes;
				result.shapes.push_back(
					StockingMeshRefreshShape{
						stocking.shapeName,
						StockingMeshRefreshShapeStatus::
							trusted,
						{}
					});
			}
			result.hasUsableShapes =
				HasTrustedStockingMeshBaseline(
					result.shapes);
			result.complete = result.hasUsableShapes;
			logger::info(
				"[UnknownShoeShapeFit] baseline validation reason={} shapes={} trusted={} skipped={} usable={}",
				a_reason,
				result.shapes.size(),
				result.trustedShapes,
				skipped,
				result.hasUsableShapes ?
					"yes" :
					"no");
			return result;
		}

		bool PrepareSavedShapeFitMorphRecovery()
		{
			if (!savedShapeFitMorphReapply.has_value())
			{
				logger::warn(
					"[UnknownShoeClipping] saved Shape Fit Morph reapply has no saved result to restore");
				return false;
			}
			auto& saved =
				*savedShapeFitMorphReapply;
			const auto snapshot =
				Manager::GetSingleton().GetSnapshot();
			if (FoldAscii(saved.profileId) !=
				    FoldAscii(snapshot.profileId) ||
			    FoldAscii(saved.stockingKey) !=
				    FoldAscii(snapshot.stockingKey) ||
			    FoldAscii(saved.shoeKey) !=
				    FoldAscii(snapshot.shoeKey))
			{
				logger::warn(
					"[UnknownShoeClipping] saved Shape Fit Morph reapply scope mismatch; preserving saved geometry without reapplication saved_profile='{}' saved_stocking='{}' saved_shoe='{}' current_profile='{}' current_stocking='{}' current_shoe='{}'",
					saved.profileId,
					saved.stockingKey,
					saved.shoeKey,
					snapshot.profileId,
					snapshot.stockingKey,
					snapshot.shoeKey);
				savedShapeFitMorphReapply.reset();
				return false;
			}
			const std::unordered_set<std::string>
				savedShapeNames(
					saved.shapeNames.begin(),
					saved.shapeNames.end());
			std::vector<std::size_t> accepted;
			for (std::size_t index = 0;
			     index < active.size();
			     ++index)
			{
				auto& entry = active[index];
				if (!savedShapeNames.contains(
					    entry.shapeName))
				{
					continue;
				}
				const bool geometryIdentityMatches =
					entry.geometry != nullptr &&
					entry.skin != nullptr &&
					entry.geometry
							->GetGeometryRuntimeData()
							.skinInstance.get() ==
						entry.skin.get();
				auto* current =
					entry.skin != nullptr ?
						entry.skin
							->skinPartition
							.get() :
						nullptr;
				const bool layoutCompatible =
					SamePartitionLayout(
						current,
						entry.ours.get()) &&
					SamePartitionLayout(
						current,
						entry.original.get());
				if (!geometryIdentityMatches ||
				    !layoutCompatible)
				{
					logger::warn(
						"[UnknownShoeClipping] saved Shape Fit Morph reapply skipped incompatible shape='{}' geometry_identity={} layout_compatible={}",
						entry.shapeName,
						geometryIdentityMatches ?
							"yes" :
							"no",
						layoutCompatible ?
							"yes" :
							"no");
					continue;
				}
				if (entry.ours != nullptr &&
				    current != entry.ours.get() &&
				    PartitionsMatch(current, entry.ours.get()))
				{
					RE::NiPointer<RE::NiSkinPartition>
						alreadyFitted;
					alreadyFitted.reset(current);
					RendererLock lock;
					if (!lock ||
					    entry.original == nullptr ||
					    entry.skin->skinPartition.get() !=
						    current)
					{
						logger::warn(
							"[UnknownShoeClipping] saved Shape Fit Morph reapply skipped an already-fitted copy shape='{}' reason=deferred_restore_unavailable",
							entry.shapeName);
						continue;
					}
					entry.skin->skinPartition =
						entry.original;
					Retire(alreadyFitted);
					current = entry.original.get();
					logger::info(
						"[UnknownShoeClipping] saved Shape Fit Morph recovery restored base from an already-fitted copy shape='{}'",
						entry.shapeName);
				}
				RE::NiPointer<RE::NiSkinPartition>
					currentPointer;
				currentPointer.reset(current);
				pristinePartitions[
					entry.geometry.get()] =
					PristinePartition{
						entry.geometry,
						entry.skin,
						std::move(currentPointer),
						entry.shapeName
					};
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
				AutoFitDiagnostics::Event(
					AutoFitDiagnostics::PluginEvent::
						pristineBaselineEstablished,
					std::format(
						"source=saved_morph_recovery shape={} partition={}",
						entry.shapeName,
						reinterpret_cast<std::uintptr_t>(
							current)));
#endif
				const auto trust =
					entry.original != nullptr &&
							(current ==
									entry.original
										.get() ||
							 PartitionsMatch(
								 current,
								 entry
									 .original
									 .get())) ?
						ShapeFit::GeometrySource::
							restoredExact :
						ShapeFit::GeometrySource::
							restoredAdopted;
				currentShapeInputTrust[
					entry.geometry.get()] =
					trust;
				persistentShapeInputTrust[
					entry.geometry.get()] =
					trust;
				Retire(entry.ours);
				accepted.push_back(index);
			}
			if (accepted.empty())
			{
				logger::warn(
					"[UnknownShoeClipping] saved Shape Fit Morph reapply found no compatible active shape shape_count={}",
					saved.shapeNames.size());
				savedShapeFitMorphReapply.reset();
				return false;
			}
			for (auto iter = accepted.rbegin();
			     iter != accepted.rend();
			     ++iter)
			{
				active.erase(
					active.begin() +
					static_cast<std::ptrdiff_t>(
						*iter));
			}
			saved.finalGeometryReady = true;
			logger::info(
				"[UnknownShoeClipping] saved Shape Fit Morph recovery prepared from known Morph rebuild shapes={} profile='{}' stocking='{}' shoe='{}'",
				accepted.size(),
				saved.profileId,
				saved.stockingKey,
				saved.shoeKey);
			return true;
		}

		void NotifyKnownMorphModelUpdateCompleted(
			const bool a_reapplySavedShapeFit = false)
		{
			if (a_reapplySavedShapeFit &&
			    deferredStockingMeshBases.has_value())
			{
				logger::warn(
					"[UnknownShoeClipping] saved Shape Fit Morph reapply deferred to active automatic calibration transaction={}",
					deferredStockingMeshBases
						->transactionId);
			}
			else if (a_reapplySavedShapeFit)
			{
				(void)PrepareSavedShapeFitMorphRecovery();
			}
			if (!deferredStockingMeshBases.has_value() ||
			    deferredStockingMeshBases->shapes.empty())
			{
				return;
			}
			auto& transaction =
				*deferredStockingMeshBases;
			const bool allStaged =
				std::ranges::all_of(
					transaction.shapes,
					[](const auto& a_shape) {
						return a_shape.phase ==
						       DeferredStockingMeshBasePhase::
							       staged;
					});
			const bool allActivated =
				std::ranges::all_of(
					transaction.shapes,
					[](const auto& a_shape) {
						return a_shape.phase ==
						       DeferredStockingMeshBasePhase::
							       activated;
					});
			if (!allStaged && !allActivated)
			{
				return;
			}
			for (auto& shape : transaction.shapes)
			{
				shape.knownMorphRebuildPending = true;
			}
			logger::debug(
				"[UnknownShoeClipping] deferred baseline observed known Morph update transaction={} phase={} shapes={}",
				transaction.transactionId,
				allStaged ?
					"staged" :
					"activated",
				transaction.shapes.size());
		}

		StockingMeshRefreshResult RefreshCurrentStockingMesh(
			const std::string_view a_reason,
			const StockingMeshBaseCommitMode a_commitMode,
			const std::uint64_t a_transactionId,
			const bool a_allowUnverifiedPristineRestore)
		{
			StockingMeshRefreshResult result;
			if (a_allowUnverifiedPristineRestore &&
			    deferredStockingMeshBases.has_value())
			{
				logger::warn(
					"[UnknownShoeClipping] manual pristine restore blocked by an unresolved automatic calibration reason={} active_transaction={}",
					a_reason,
					deferredStockingMeshBases
						->transactionId);
				return result;
			}
			if (a_commitMode ==
			        StockingMeshBaseCommitMode::deferred &&
			    (a_transactionId == 0 ||
			     deferredStockingMeshBases.has_value()))
			{
				logger::warn(
					"[UnknownShoeClipping] deferred stocking baseline cannot start reason={} transaction={} pending={}",
					a_reason,
					a_transactionId,
					deferredStockingMeshBases.has_value() ?
						"yes" :
						"no");
				return result;
			}
			if (a_commitMode ==
			    StockingMeshBaseCommitMode::deferred)
			{
				deferredStockingMeshBases.emplace();
				deferredStockingMeshBases
					->transactionId = a_transactionId;
			}
			const auto restoreReport =
				RestoreAppliedDetailed(a_reason);
			std::unordered_map<
				RE::BSGeometry*,
				std::string>
				pristineRecoveryFailures;
			if (a_allowUnverifiedPristineRestore)
			{
				std::vector<RE::BSGeometry*>
					recoveryCandidates;
				for (const auto& [geometry, status] :
				     persistentShapeInputTrust)
				{
					if (status ==
						    ShapeFit::GeometrySource::
							    replacedUnverified &&
					    pristinePartitions.contains(
						    geometry))
					{
						recoveryCandidates.push_back(
							geometry);
					}
				}
				if (!recoveryCandidates.empty())
				{
					const auto recordFailure =
						[&](RE::BSGeometry* a_geometry,
						    const std::string_view a_failure) {
							pristineRecoveryFailures[
								a_geometry] =
								std::string{
									a_failure
								};
							const auto iter =
								pristinePartitions
									.find(
										a_geometry);
							const auto shapeName =
								iter !=
										pristinePartitions
											.end() ?
									iter->second
										.shapeName :
									std::string{
										"<unknown>"
									};
							logger::warn(
								"[UnknownShoeClipping] manual pristine restore rejected shape='{}' reason={} detail={}",
								shapeName,
								a_reason,
								a_failure);
						};
					RendererLock lock;
					if (!lock)
					{
						for (auto* geometry :
						     recoveryCandidates)
						{
							recordFailure(
								geometry,
								"renderer_lock_unavailable");
						}
					}
					else
					{
						for (auto* geometry :
						     recoveryCandidates)
						{
							const auto iter =
								pristinePartitions
									.find(
										geometry);
							if (iter ==
							    pristinePartitions
								    .end())
							{
								recordFailure(
									geometry,
									"pristine_record_missing");
								continue;
							}
							auto& pristine =
								iter->second;
							auto* current =
								pristine.skin
									!= nullptr ?
								pristine.skin
									->skinPartition
									.get() :
								nullptr;
							const auto decision =
								ResolveManualPristineRecovery(
									pristine.geometry
											.get() ==
										geometry &&
										pristine.skin !=
											nullptr &&
										pristine.partition !=
											nullptr,
									pristine.skin !=
											nullptr &&
										geometry
												->GetGeometryRuntimeData()
												.skinInstance
												.get() ==
											pristine.skin
												.get(),
									current ==
										pristine.partition
											.get(),
									current == nullptr ||
										current ==
											pristine
												.partition
												.get() ||
										SamePartitionLayout(
											current,
											pristine
												.partition
												.get()));
							if (decision !=
							    ManualPristineRecoveryDecision::
								    restore)
							{
								recordFailure(
									geometry,
									decision ==
											ManualPristineRecoveryDecision::
												ownershipIncomplete ?
										"pristine_ownership_incomplete" :
										(decision ==
													ManualPristineRecoveryDecision::
														skinIdentityMismatch ?
											 "skin_instance_identity_mismatch" :
											 "partition_layout_mismatch"));
								continue;
							}
							if (current !=
							    pristine.partition.get())
							{
								RE::NiPointer<
									RE::NiSkinPartition>
									currentPointer;
								if (current !=
								    nullptr)
								{
									currentPointer
										.reset(
											current);
								}
								pristine.skin
									->skinPartition =
									pristine
										.partition;
								Retire(
									currentPointer);
							}
							for (auto activeIter =
									 active.begin();
							     activeIter !=
							     active.end();)
							{
								if (activeIter
									    ->geometry
									    .get() !=
								    geometry)
								{
									++activeIter;
									continue;
								}
								if (activeIter->ours !=
								    pristine
									    .partition)
								{
									Retire(
										activeIter
											->ours);
								}
								if (activeIter
									    ->original !=
								    pristine
									    .partition)
								{
									Retire(
										activeIter
											->original);
								}
								activeIter =
									active.erase(
										activeIter);
							}
							persistentShapeInputTrust
								.erase(
									geometry);
							currentShapeInputTrust
								.erase(
									geometry);
							pristinePartitions
								.erase(iter);
							++result
								  .restoredPristineShapes;
						}
					}
				}
			}
			auto& manager = Manager::GetSingleton();
			const auto snapshot = manager.GetSnapshot();
			auto* player = RE::PlayerCharacter::GetSingleton();
			const auto biped =
				player != nullptr ?
					player->GetBiped(false) :
					nullptr;
			if (biped == nullptr ||
			    !snapshot.stockingApplicable ||
			    !snapshot.profileVerified)
			{
				logger::warn(
					"[UnknownShoeClipping] force refresh unavailable reason={}",
					a_reason);
				return result;
			}
			auto* stockingObject =
				FindCurrentStockingObject(
					*biped,
					snapshot);
			if (stockingObject == nullptr)
			{
				logger::warn(
					"[UnknownShoeClipping] force refresh found no verified stocking reason={}",
					a_reason);
				return result;
			}

			LoadPackagedFlatFootReferences();
			auto stockings = CaptureAllStockingGeometries(
				stockingObject->partClone.get(),
				{},
				&currentShapeInputTrust);
			if (stockings.empty())
			{
				return result;
			}
			(void)CacheFlatFootReferences(snapshot, stockings);
			result.shapes.reserve(stockings.size());
			std::size_t skipped = 0;
			const auto rollbackAddedShape =
				[&](const std::size_t a_activeBefore) {
					if (active.size() <= a_activeBefore)
					{
						return;
					}
					auto entry = std::move(active.back());
					active.pop_back();
					RendererLock lock;
					if (lock &&
					    entry.skin != nullptr &&
					    entry.original != nullptr &&
					    entry.skin->skinPartition ==
						    entry.ours)
					{
						entry.skin->skinPartition =
							entry.original;
						Retire(entry.ours);
					}
				};
			const auto reject = [&](std::string a_shape,
			                        std::string a_reason) {
				result.shapes.push_back(
					StockingMeshRefreshShape{
						std::move(a_shape),
						StockingMeshRefreshShapeStatus::
							failed,
						std::move(a_reason)
					});
			};
			for (auto& stocking : stockings)
			{
				if (!ShapeFit::AllowsShapeFitInput(
					    stocking.inputStatus))
				{
					const auto recoveryFailure =
						pristineRecoveryFailures
							.find(
								stocking
									.geometry
									.get());
					result.shapes.push_back(
						StockingMeshRefreshShape{
							stocking.shapeName,
							recoveryFailure !=
									pristineRecoveryFailures
										.end() ?
								StockingMeshRefreshShapeStatus::
									failed :
								StockingMeshRefreshShapeStatus::
									skipped,
							recoveryFailure !=
									pristineRecoveryFailures
										.end() ?
								std::format(
									"manual_pristine_restore_failed:{}",
									recoveryFailure
										->second) :
								std::format(
									"input_source_untrusted:{}",
									ShapeFit::
										GeometrySourceName(
											stocking
												.inputStatus))
						});
					++skipped;
					continue;
				}
				std::vector<Vec3> candidate;
				bool isApplicable = false;
				std::string baselineReason;
				if (!BuildFlatBaselineCandidate(
					    stocking,
					    snapshot,
					    candidate,
					    isApplicable,
					    baselineReason))
				{
					if (isApplicable)
					{
						++skipped;
					}
					result.shapes.push_back(
						StockingMeshRefreshShape{
							stocking.shapeName,
							isApplicable ?
								StockingMeshRefreshShapeStatus::
									skipped :
								StockingMeshRefreshShapeStatus::
									notApplicable,
							std::move(
								baselineReason)
						});
					continue;
				}
				PlanResult refreshPlan;
				std::string applyReason;
				const auto activeBefore =
					active.size();
				if (!ApplyPlan(
						stocking,
						refreshPlan,
						&candidate,
						nullptr,
						nullptr,
						false,
						nullptr,
						applyReason))
				{
					logger::warn(
						"[UnknownShoeClipping] force refresh write failed shape='{}' reason={} detail={}",
						stocking.shapeName,
						a_reason,
						applyReason);
					reject(
						stocking.shapeName,
						applyReason);
					continue;
				}
				if (active.size() <= activeBefore ||
				    active.back().geometry !=
					    stocking.geometry ||
				    active.back().ours == nullptr)
				{
					logger::warn(
						"[UnknownShoeClipping] force refresh could not retain reversible base shape='{}' reason={}",
						stocking.shapeName,
						a_reason);
					rollbackAddedShape(activeBefore);
					reject(
						stocking.shapeName,
						"refresh_reversible_base_missing");
					continue;
				}
				RE::NiPointer<RE::NiObject> refreshedBaseObject;
				active.back().ours->CreateDeepCopy(
					refreshedBaseObject);
				if (!refreshedBaseObject)
				{
					logger::warn(
						"[UnknownShoeClipping] force refresh base copy failed shape='{}' reason={}",
						stocking.shapeName,
						a_reason);
					rollbackAddedShape(activeBefore);
					reject(
						stocking.shapeName,
						"refresh_base_copy_failed");
					continue;
				}
				auto* refreshedBase =
					refreshedBaseObject ?
						netimmerse_cast<
							RE::NiSkinPartition*>(
							refreshedBaseObject.get()) :
						nullptr;
				if (refreshedBase == nullptr)
				{
					logger::warn(
						"[UnknownShoeClipping] force refresh base copy type mismatch shape='{}' reason={}",
						stocking.shapeName,
						a_reason);
					rollbackAddedShape(activeBefore);
					reject(
						stocking.shapeName,
						"refresh_base_type_mismatch");
					continue;
				}
				RE::NiPointer<RE::NiSkinPartition>
					refreshedBasePointer;
				refreshedBasePointer.reset(refreshedBase);
				if (a_commitMode ==
				    StockingMeshBaseCommitMode::deferred)
				{
					DeferredStockingMeshBaseShape deferred;
					deferred.geometry =
						active.back().geometry;
					deferred.skin =
						active.back().skin;
					deferred.rollbackOriginal =
						active.back().original;
					deferred.refreshedBase =
						std::move(refreshedBasePointer);
					deferred.staged =
						active.back().ours;
					deferred.shapeName =
						stocking.shapeName;
					deferredStockingMeshBases
						->shapes.push_back(
							std::move(deferred));
				}
				else
				{
					active.back().original =
						std::move(refreshedBasePointer);
					if (stocking.geometry != nullptr)
					{
						persistentShapeInputTrust.erase(
							stocking.geometry.get());
						currentShapeInputTrust.erase(
							stocking.geometry.get());
					}
				}
				++result.trustedShapes;
				result.shapes.push_back(
					StockingMeshRefreshShape{
						stocking.shapeName,
						StockingMeshRefreshShapeStatus::
							trusted,
						{}
					});
			}

			if (result.trustedShapes != 0 &&
			    a_commitMode ==
				    StockingMeshBaseCommitMode::immediate)
			{
				geometryCacheRefresh.store(true);
			}
			result.hasUsableShapes =
				HasTrustedStockingMeshBaseline(
					result.shapes);
			result.complete =
				result.hasUsableShapes &&
				std::ranges::all_of(
					result.shapes,
					[](const auto& a_shape) {
						return a_shape.status !=
						       StockingMeshRefreshShapeStatus::
							       failed;
					});
			logger::info(
				"[UnknownShoeClipping] force refreshed stocking base reason={} shapes={} trusted={} skipped={} complete={} restore_replaced={} restore_retry={}",
				a_reason,
				result.shapes.size(),
				result.trustedShapes,
				skipped,
				result.complete ? "yes" : "no",
				restoreReport.replacedCount,
				restoreReport.retryCount);
			if (result.complete &&
			    a_commitMode ==
				    StockingMeshBaseCommitMode::immediate)
			{
				ClearShapeFitSession();
				SetStatus(
					"idle: stocking mesh refreshed",
					ShapeFitState::disabled,
					ClippingState::disabled);
			}
			return result;
		}

		bool ActivateDeferredStockingMeshBase(
			const std::uint64_t a_transactionId,
			const std::string_view a_reason)
		{
			if (!deferredStockingMeshBases.has_value() ||
			    deferredStockingMeshBases->transactionId !=
				    a_transactionId ||
			    deferredStockingMeshBases->shapes.empty())
			{
				logger::error(
					"[UnknownShoeClipping] deferred baseline activation has no matching transaction reason={} transaction={}",
					a_reason,
					a_transactionId);
				return false;
			}
			auto& transaction =
				*deferredStockingMeshBases;
			const auto allActivated =
				std::ranges::all_of(
					transaction.shapes,
					[](const auto& a_shape) {
						return a_shape.phase ==
						       DeferredStockingMeshBasePhase::
							       activated;
					});
			if (allActivated)
			{
				return true;
			}
			if (std::ranges::any_of(
				    transaction.shapes,
				    [](const auto& a_shape) {
					    return a_shape.phase ==
					           DeferredStockingMeshBasePhase::
						           activated;
				    }))
			{
				logger::error(
					"[UnknownShoeClipping] deferred baseline activation found a partial prior activation reason={} transaction={}",
					a_reason,
					a_transactionId);
				return false;
			}

			const auto validate = [&]() {
				for (const auto& shape :
				     transaction.shapes)
				{
					if (shape.geometry == nullptr ||
					    shape.skin == nullptr ||
					    shape.rollbackOriginal == nullptr ||
					    shape.refreshedBase == nullptr ||
					    shape.staged == nullptr)
					{
						logger::error(
							"[UnknownShoeClipping] deferred baseline activation has incomplete ownership shape='{}' reason={} transaction={}",
							shape.shapeName,
							a_reason,
							a_transactionId);
						return false;
					}
					const bool geometryIdentityMatches =
						shape.geometry
								->GetGeometryRuntimeData()
								.skinInstance.get() ==
							shape.skin.get();
					if (!geometryIdentityMatches)
					{
						logger::error(
							"[UnknownShoeClipping] deferred baseline activation geometry skin identity changed shape='{}' reason={} transaction={}",
							shape.shapeName,
							a_reason,
							a_transactionId);
						return false;
					}
					auto* current =
						shape.skin->skinPartition.get();
					const auto decision =
						ResolveDeferredStockingMeshBaseDecision(
							DeferredStockingMeshBaseRequest::
								activate,
							shape.phase,
							PartitionIdentity(current),
							PartitionIdentity(
								shape.staged.get()),
							PartitionIdentity(
								shape.refreshedBase.get()),
							PartitionIdentity(
								shape.rollbackOriginal.get()));
					if (decision !=
					    DeferredStockingMeshBaseDecision::
						    activateRefreshed)
					{
						const bool layoutCompatible =
							SamePartitionLayout(
								current,
								shape.staged.get()) &&
							SamePartitionLayout(
								current,
								shape.refreshedBase.get()) &&
							SamePartitionLayout(
								current,
								shape.rollbackOriginal.get());
						if (CanAcceptKnownMorphRebuildForDeferredActivation(
							    shape.phase,
							    geometryIdentityMatches,
							    true,
							    layoutCompatible,
							    shape
								    .knownMorphRebuildPending))
						{
							logger::info(
								"[UnknownShoeClipping] deferred baseline activation accepted known Morph rebuild shape='{}' reason={} transaction={}",
								shape.shapeName,
								a_reason,
								a_transactionId);
						}
						else
						{
							logger::error(
								"[UnknownShoeClipping] deferred baseline activation identity mismatch shape='{}' reason={} transaction={} known_morph={} layout_compatible={}",
								shape.shapeName,
								a_reason,
								a_transactionId,
								shape
										.knownMorphRebuildPending ?
									"yes" :
									"no",
								layoutCompatible ?
									"yes" :
									"no");
							return false;
						}
					}
					const auto activeMatches =
						std::ranges::count_if(
							active,
							[&](const auto& a_entry) {
								return a_entry.geometry ==
										   shape.geometry &&
								       a_entry.original ==
										   shape.rollbackOriginal &&
								       a_entry.ours ==
										   shape.staged;
							});
					if (activeMatches != 1)
					{
						logger::error(
							"[UnknownShoeClipping] deferred baseline activation lost active rollback entry shape='{}' reason={} transaction={} matches={}",
							shape.shapeName,
							a_reason,
							a_transactionId,
							activeMatches);
						return false;
					}
				}
				return true;
			};
			if (!validate())
			{
				return false;
			}

			RendererLock lock;
			if (!lock)
			{
				logger::error(
					"[UnknownShoeClipping] deferred baseline activation renderer lock unavailable reason={} transaction={}",
					a_reason,
					a_transactionId);
				return false;
			}
			if (!validate())
			{
				return false;
			}

			for (auto& shape : transaction.shapes)
			{
				shape.skin->skinPartition =
					shape.refreshedBase;
				const auto iter =
					std::ranges::find_if(
						active,
						[&](const auto& a_entry) {
							return a_entry.geometry ==
									   shape.geometry &&
							       a_entry.original ==
									   shape.rollbackOriginal &&
							       a_entry.ours ==
									   shape.staged;
						});
				auto entry = std::move(*iter);
				active.erase(iter);
				Retire(entry.ours);
				shape.phase =
					DeferredStockingMeshBasePhase::
						activated;
				shape.staged.reset();
			}
			geometryCacheRefresh.store(true);
			logger::info(
				"[UnknownShoeClipping] deferred stocking baseline activated reason={} transaction={} shapes={}",
				a_reason,
				a_transactionId,
				transaction.shapes.size());
			return true;
		}

		bool CommitDeferredStockingMeshBase(
			const std::uint64_t a_transactionId,
			const std::string_view a_reason)
		{
			if (!deferredStockingMeshBases.has_value() ||
			    deferredStockingMeshBases->transactionId !=
				    a_transactionId ||
			    deferredStockingMeshBases->shapes.empty())
			{
				logger::error(
					"[UnknownShoeClipping] deferred baseline commit has no matching transaction reason={} transaction={}",
					a_reason,
					a_transactionId);
				return false;
			}
			auto& transaction =
				*deferredStockingMeshBases;
			for (const auto& shape :
			     transaction.shapes)
			{
				if (shape.skin == nullptr ||
				    shape.refreshedBase == nullptr ||
				    shape.rollbackOriginal == nullptr)
				{
					logger::error(
						"[UnknownShoeClipping] deferred baseline commit has incomplete ownership shape='{}' reason={} transaction={}",
						shape.shapeName,
						a_reason,
						a_transactionId);
					return false;
				}
				const auto decision =
					ResolveDeferredStockingMeshBaseDecision(
						DeferredStockingMeshBaseRequest::
							commit,
						shape.phase,
						PartitionIdentity(
							shape.skin != nullptr ?
								shape.skin
									->skinPartition
									.get() :
								nullptr),
						PartitionIdentity(
							shape.staged.get()),
						PartitionIdentity(
							shape.refreshedBase.get()),
						PartitionIdentity(
							shape.rollbackOriginal.get()));
				if (decision !=
				    DeferredStockingMeshBaseDecision::
					    commitRefreshed)
				{
					logger::error(
						"[UnknownShoeClipping] deferred baseline commit identity mismatch shape='{}' reason={} transaction={}",
						shape.shapeName,
						a_reason,
						a_transactionId);
					return false;
				}
			}
			for (const auto& shape :
			     transaction.shapes)
			{
				if (shape.geometry != nullptr)
				{
					persistentShapeInputTrust.erase(
						shape.geometry.get());
					currentShapeInputTrust.erase(
						shape.geometry.get());
				}
			}
			const auto shapes =
				transaction.shapes.size();
			deferredStockingMeshBases.reset();
			geometryCacheRefresh.store(true);
			logger::info(
				"[UnknownShoeClipping] deferred stocking baseline committed reason={} transaction={} shapes={}",
				a_reason,
				a_transactionId,
				shapes);
			return true;
		}

		bool RollbackDeferredStockingMeshBase(
			const std::uint64_t a_transactionId,
			const std::string_view a_reason)
		{
			if (!deferredStockingMeshBases.has_value())
			{
				if (a_transactionId == 0)
				{
					return true;
				}
				logger::error(
					"[UnknownShoeClipping] deferred baseline rollback has no matching transaction reason={} transaction={}",
					a_reason,
					a_transactionId);
				return false;
			}
			if (deferredStockingMeshBases->transactionId !=
			    a_transactionId)
			{
				logger::error(
					"[UnknownShoeClipping] deferred baseline rollback transaction mismatch reason={} requested={} active={}",
					a_reason,
					a_transactionId,
					deferredStockingMeshBases->transactionId);
				return false;
			}
			if (deferredStockingMeshBases->shapes.empty())
			{
				deferredStockingMeshBases.reset();
				return true;
			}

			struct RollbackPlan
			{
				std::size_t shapeIndex{};
				RE::NiSkinPartition* activeOurs{};
			};
			auto& transaction =
				*deferredStockingMeshBases;
			std::vector<RollbackPlan> plans;
			plans.reserve(transaction.shapes.size());

			RendererLock lock;
			if (!lock)
			{
				logger::error(
					"[UnknownShoeClipping] deferred baseline rollback renderer lock unavailable reason={} transaction={}",
					a_reason,
					a_transactionId);
				return false;
			}

			for (std::size_t shapeIndex = 0;
			     shapeIndex < transaction.shapes.size();
			     ++shapeIndex)
			{
				auto& shape =
					transaction.shapes[shapeIndex];
				if (shape.skin == nullptr ||
				    shape.rollbackOriginal == nullptr ||
				    shape.refreshedBase == nullptr)
				{
					logger::error(
						"[UnknownShoeClipping] deferred baseline rollback has incomplete ownership shape='{}' reason={} transaction={}",
						shape.shapeName,
						a_reason,
						a_transactionId);
					return false;
				}
				const bool geometryIdentityMatches =
					shape.geometry != nullptr &&
					shape.geometry
							->GetGeometryRuntimeData()
							.skinInstance.get() ==
						shape.skin.get();
				if (!geometryIdentityMatches)
				{
					logger::error(
						"[UnknownShoeClipping] deferred baseline rollback geometry skin identity changed shape='{}' reason={} transaction={}",
						shape.shapeName,
						a_reason,
						a_transactionId);
					return false;
				}
				auto* current =
					shape.skin->skinPartition.get();
				auto normalizedCurrent =
					PartitionIdentity(current);
				RE::NiSkinPartition* activeOurs =
					nullptr;

				if (current !=
				        shape.rollbackOriginal.get() &&
				    current !=
				        shape.refreshedBase.get())
				{
					std::size_t matches = 0;
					for (const auto& entry :
					     active)
					{
						const bool matchesActiveFit =
							shape.phase ==
								DeferredStockingMeshBasePhase::
									activated &&
							entry.geometry ==
								shape.geometry &&
							entry.original ==
								shape.refreshedBase &&
							entry.ours.get() == current;
						const bool matchesStagedBase =
							shape.phase ==
								DeferredStockingMeshBasePhase::
									staged &&
							entry.geometry ==
								shape.geometry &&
							entry.original ==
								shape.rollbackOriginal &&
							entry.ours ==
								shape.staged;
						if (!matchesActiveFit &&
						    !matchesStagedBase)
						{
							continue;
						}
						++matches;
						activeOurs =
							entry.ours.get();
						normalizedCurrent =
							PartitionIdentity(
								entry.original
									.get());
					}
					if (matches != 1)
					{
						const bool layoutCompatible =
							SamePartitionLayout(
								current,
								shape.refreshedBase.get()) &&
							SamePartitionLayout(
								current,
								shape.rollbackOriginal.get());
						if (matches == 0 &&
						    CanAcceptKnownMorphRebuildForDeferredRollback(
							    shape.phase,
							    geometryIdentityMatches,
							    true,
							    layoutCompatible,
							    shape
								    .knownMorphRebuildPending))
						{
							std::size_t activeMatches = 0;
							for (const auto& entry :
							     active)
							{
								const bool matchesKnownMorphOwner =
									(shape.phase ==
											DeferredStockingMeshBasePhase::
												staged &&
									 entry.geometry ==
											shape.geometry &&
									 entry.original ==
											shape.rollbackOriginal &&
									 entry.ours ==
											shape.staged) ||
									(shape.phase ==
											DeferredStockingMeshBasePhase::
												activated &&
									 entry.geometry ==
											shape.geometry &&
									 entry.original ==
											shape.refreshedBase);
								if (!matchesKnownMorphOwner)
								{
									continue;
								}
								++activeMatches;
								activeOurs =
									entry.ours.get();
							}
							const bool ownershipCountValid =
								shape.phase ==
										DeferredStockingMeshBasePhase::
											staged ?
									activeMatches == 1 :
									activeMatches <= 1;
							if (!ownershipCountValid)
							{
								logger::error(
									"[UnknownShoeClipping] known Morph rebuild rollback found invalid active ownership shape='{}' reason={} transaction={} phase={} matches={}",
									shape.shapeName,
									a_reason,
									a_transactionId,
									shape.phase ==
											DeferredStockingMeshBasePhase::
												staged ?
										"staged" :
										"activated",
									activeMatches);
								return false;
							}
							normalizedCurrent =
								PartitionIdentity(
									shape
										.rollbackOriginal
										.get());
							logger::info(
								"[UnknownShoeClipping] deferred baseline rollback accepted known Morph rebuild shape='{}' reason={} transaction={} active_entries={}",
								shape.shapeName,
								a_reason,
								a_transactionId,
								activeMatches);
						}
						else
						{
							logger::error(
								"[UnknownShoeClipping] deferred baseline rollback found an unexpected active state shape='{}' reason={} transaction={} matches={} known_morph={} layout_compatible={}",
								shape.shapeName,
								a_reason,
								a_transactionId,
								matches,
								shape
										.knownMorphRebuildPending ?
									"yes" :
									"no",
								layoutCompatible ?
									"yes" :
									"no");
							return false;
						}
					}
				}

				const auto decision =
					ResolveDeferredStockingMeshBaseDecision(
						DeferredStockingMeshBaseRequest::
							rollback,
						shape.phase,
						normalizedCurrent,
						PartitionIdentity(
							shape.staged.get()),
						PartitionIdentity(
							shape.refreshedBase.get()),
						PartitionIdentity(
							shape.rollbackOriginal.get()));
				if (decision !=
				    DeferredStockingMeshBaseDecision::
					    rollbackOriginal)
				{
					logger::error(
						"[UnknownShoeClipping] deferred baseline rollback identity mismatch shape='{}' reason={} transaction={}",
						shape.shapeName,
						a_reason,
						a_transactionId);
					return false;
				}
				plans.push_back(
					RollbackPlan{
						shapeIndex,
						activeOurs
					});
			}

			for (const auto& plan : plans)
			{
				auto& shape =
					transaction.shapes[
						plan.shapeIndex];
				if (plan.activeOurs != nullptr)
				{
					const auto iter =
						std::ranges::find_if(
							active,
							[&](const auto& a_entry) {
								return a_entry.geometry ==
										   shape.geometry &&
								       a_entry.ours.get() ==
										   plan.activeOurs;
							});
					if (iter == active.end())
					{
						logger::error(
							"[UnknownShoeClipping] deferred baseline rollback lost its validated active entry shape='{}' reason={} transaction={}",
							shape.shapeName,
							a_reason,
							a_transactionId);
						return false;
					}
					shape.skin->skinPartition =
						iter->original;
					auto entry = std::move(*iter);
					active.erase(iter);
					Retire(entry.ours);
				}
				if (shape.skin->skinPartition.get() !=
				    shape.rollbackOriginal.get())
				{
					shape.skin->skinPartition =
						shape.rollbackOriginal;
					if (shape.phase ==
					    DeferredStockingMeshBasePhase::
						    activated)
					{
						Retire(shape.refreshedBase);
					}
				}
			}
			const auto shapes =
				transaction.shapes.size();
			deferredStockingMeshBases.reset();
			geometryCacheRefresh.store(true);
			logger::info(
				"[UnknownShoeClipping] deferred stocking baseline rolled back reason={} transaction={} shapes={}",
				a_reason,
				a_transactionId,
				shapes);
			return true;
		}
	};

	Runtime::Runtime()
		: m_impl(std::make_unique<Impl>())
	{}

	Runtime::~Runtime() = default;

	Runtime& Runtime::GetSingleton()
	{
		static Runtime singleton;
		return singleton;
	}

	void Runtime::Register()
	{
		m_impl->Register();
	}

	void Runtime::SetTuning(
		const int a_surfaceStrength,
		const int a_toeStrength,
		const bool a_islandCleanup,
		const std::uint32_t a_surfaceCurveVersion)
	{
		const auto surface = ClampClippingStrength(a_surfaceStrength);
		const auto toe = ClampClippingStrength(a_toeStrength);
		const auto curveVersion =
			std::clamp<std::uint32_t>(a_surfaceCurveVersion, 1, 2);
		bool changed = false;
		changed |= m_impl->surfaceStrength.exchange(surface) != surface;
		changed |= m_impl->toeStrength.exchange(toe) != toe;
		changed |= m_impl->islandCleanup.exchange(a_islandCleanup) !=
		           a_islandCleanup;
		changed |= m_impl->surfaceCurveVersion.exchange(curveVersion) !=
		           curveVersion;
		if (changed)
		{
			RequestEvaluation("clipping_tuning_changed");
		}
	}

	void Runtime::SetTuning(
		const int a_surfaceStrength,
		const int a_toeStrength,
		const bool a_islandCleanup,
		const bool a_fitShape,
		const int a_fitStrength,
		const std::uint32_t a_surfaceCurveVersion)
	{
		const auto surface = ClampClippingStrength(a_surfaceStrength);
		const auto toe = ClampClippingStrength(a_toeStrength);
		const auto fitStrength = std::clamp(a_fitStrength, 0, 100);
		const auto curveVersion =
			std::clamp<std::uint32_t>(a_surfaceCurveVersion, 1, 2);
		bool changed = false;
		changed |= m_impl->surfaceStrength.exchange(surface) != surface;
		changed |= m_impl->toeStrength.exchange(toe) != toe;
		changed |= m_impl->islandCleanup.exchange(a_islandCleanup) != a_islandCleanup;
		changed |= m_impl->surfaceCurveVersion.exchange(curveVersion) !=
		           curveVersion;
		changed |= m_impl->shapeFit.exchange(a_fitShape) != a_fitShape;
		changed |= m_impl->shapeFitStrength.exchange(fitStrength) != fitStrength;
		if (changed)
		{
			RequestEvaluation("shoe_tuning_changed");
		}
	}

	void Runtime::SetShapeFitTuning(
		const bool a_fitShape,
		const int a_fitStrength,
		const bool a_requestEvaluation)
	{
		const auto fitStrength = std::clamp(a_fitStrength, 0, 100);
		const auto effectiveFitShape = a_fitShape && fitStrength > 0;
		bool changed = false;
		changed |=
			m_impl->shapeFit.exchange(effectiveFitShape) != effectiveFitShape;
		changed |=
			m_impl->shapeFitStrength.exchange(fitStrength) != fitStrength;
		if (changed &&
		    a_requestEvaluation)
		{
			RequestEvaluation("shape_fit_tuning_changed");
		}
	}

	void Runtime::SetFootReferenceState(
		const bool a_hasNoHeel,
		const float a_noheel)
	{
		m_impl->hasNoHeelState.store(a_hasNoHeel);
		m_impl->noheelState.store(
			std::isfinite(a_noheel) ?
				std::clamp(a_noheel, 0.0F, 1.0F) :
				0.0F);
	}

	auto Runtime::GetStatus() const -> RuntimeStatus
	{
		std::scoped_lock lock{ m_impl->statusMutex };
		return m_impl->publishedStatus;
	}

	auto Runtime::GetPersistedShapeFitShoes()
		-> std::vector<PersistedShapeFitShoe>
	{
		m_impl->LoadShapeFitResultCache();
		std::vector<PersistedShapeFitShoe> result;
		result.reserve(
			m_impl->shapeFitResultCache.size());
		for (const auto& [_, record] :
		     m_impl->shapeFitResultCache)
		{
			PersistedShapeFitShoe shoe;
			shoe.profileId = record.profileId;
			shoe.stockingKey = record.stockingKey;
			shoe.shoeKey = record.shoeKey;
			shoe.shoeName =
				record.shoeName.empty() ?
					record.shoeKey :
					record.shoeName;
			shoe.updatedAt = record.updatedAt;
			shoe.strength = record.strength;
			for (const auto& part : record.parts)
			{
				shoe.movedVertices +=
					part.movedVertices;
			}
			result.push_back(std::move(shoe));
		}
		std::ranges::sort(
			result,
			[](const auto& a_left,
			   const auto& a_right) {
				return a_left.shoeKey <
				       a_right.shoeKey;
			});
		return result;
	}

	auto Runtime::GetPersistedMaskShoes()
		-> std::vector<PersistedMaskShoe>
	{
		m_impl->EnsureMaskStoreLoaded();
		std::unordered_map<std::string, PersistedMaskShoe>
			byShoe;
		for (const auto& record :
		     m_impl->maskStore.Records())
		{
			if (record.identity.scope !=
			        MaskScope::shoe ||
			    record.identity.profileId.empty() ||
			    record.identity.shoeKey.empty())
			{
				continue;
			}
			const auto key =
				std::format(
					"{}|{}",
					FoldAscii(
						record.identity
							.profileId),
					FoldAscii(
						record.identity
							.shoeKey));
			auto& summary = byShoe[key];
			summary.profileId =
				record.identity.profileId;
			summary.shoeKey =
				record.identity.shoeKey;
			++summary.recordCount;
			summary.hiddenTriangles +=
				record.hidden.size();
		}
		std::vector<PersistedMaskShoe> result;
		result.reserve(byShoe.size());
		for (auto& [_, summary] : byShoe)
		{
			result.push_back(std::move(summary));
		}
		std::ranges::sort(
			result,
			[](const auto& a_left,
			   const auto& a_right) {
				return a_left.shoeKey <
				       a_right.shoeKey;
			});
		return result;
	}

	auto Runtime::CommitPendingShapeFitResult(
		const std::string_view a_profileId,
		const std::string_view a_stockingKey,
		const std::string_view a_shoeKey) -> bool
	{
		if (!m_impl->pendingShapeFitResult.has_value())
		{
			return false;
		}
		const auto& record =
			*m_impl->pendingShapeFitResult;
		if (FoldAscii(record.profileId) !=
			    FoldAscii(a_profileId) ||
		    FoldAscii(record.stockingKey) !=
			    FoldAscii(a_stockingKey) ||
		    FoldAscii(record.shoeKey) !=
			    FoldAscii(a_shoeKey))
		{
			logger::warn(
				"[UnknownShoeShapeFit] pending result scope mismatch; refusing save pending_profile='{}' pending_stocking='{}' pending_shoe='{}' current_profile='{}' current_stocking='{}' current_shoe='{}'",
				record.profileId,
				record.stockingKey,
				record.shoeKey,
				a_profileId,
				a_stockingKey,
				a_shoeKey);
			return false;
		}
		std::string error;
		if (!m_impl->StoreShapeFitResult(
				record,
				error))
		{
			logger::warn(
				"[UnknownShoeShapeFit] saving the pending result was aborted; the pending draft was preserved: {}",
				error);
			return false;
		}
		auto committedRecord =
			std::move(*m_impl->pendingShapeFitResult);
		m_impl->pendingShapeFitResult.reset();
		m_impl->savedShapeFitMorphReapply.emplace();
		auto& reapply =
			*m_impl->savedShapeFitMorphReapply;
		reapply.profileId =
			std::move(committedRecord.profileId);
		reapply.stockingKey =
			std::move(committedRecord.stockingKey);
		reapply.shoeKey =
			std::move(committedRecord.shoeKey);
		for (const auto& part : committedRecord.parts)
		{
			reapply.shapeNames.push_back(
				part.shapeName);
		}
		m_impl->CancelPostLoadRecovery();
		{
			std::scoped_lock lock{
				m_impl->statusMutex
			};
			m_impl->publishedStatus.shapeFitSavePending =
				false;
			m_impl->publishedStatus.shapeFitSavePendingStrength =
				0;
		}
		Manager::GetSingleton().RequestApply(
			"reason.shape_fit_result_saved",
			true,
			true);
		return true;
	}

	auto Runtime::DeletePersistedShoeData(
		const std::string_view a_profileId,
		const std::string_view a_shoeKey)
		-> PersistedDataMutationResult
	{
		PersistedDataMutationResult result;
		m_impl->LoadShapeFitResultCache();
		const auto profile = FoldAscii(a_profileId);
		const auto shoe = FoldAscii(a_shoeKey);
		auto nextShapeFitResults =
			m_impl->shapeFitResultCache;
		const auto fitRecordsRemoved = std::ranges::count_if(
			nextShapeFitResults,
			[&](const auto& a_entry) {
				const auto& record =
					a_entry.second;
				return FoldAscii(record.profileId) ==
					       profile &&
				       FoldAscii(record.shoeKey) ==
					       shoe;
			});
		if (fitRecordsRemoved != 0)
		{
			std::erase_if(
				nextShapeFitResults,
				[&](const auto& a_entry) {
					const auto& record =
						a_entry.second;
					return FoldAscii(record.profileId) ==
						       profile &&
					       FoldAscii(record.shoeKey) ==
						       shoe;
				});
		}
		const bool pendingMatches =
		    m_impl->pendingShapeFitResult.has_value() &&
		    FoldAscii(
			    m_impl->pendingShapeFitResult
				    ->profileId) == profile &&
		    FoldAscii(
			    m_impl->pendingShapeFitResult
				    ->shoeKey) == shoe;

		m_impl->EnsureMaskStoreLoaded();
		auto nextMasks = m_impl->maskStore;
		std::vector<MaskIdentity> maskErase;
		for (const auto& record :
		     nextMasks.Records())
		{
			if (record.identity.scope ==
				    MaskScope::shoe &&
			    FoldAscii(record.identity.profileId) ==
				    profile &&
			    FoldAscii(record.identity.shoeKey) ==
				    shoe)
			{
				maskErase.push_back(
					record.identity);
			}
		}
		std::size_t maskRecordsRemoved = 0;
		for (const auto& identity : maskErase)
		{
			if (nextMasks.Erase(identity))
			{
				++maskRecordsRemoved;
			}
		}
		const bool shapeFitChanged = fitRecordsRemoved != 0;
		const bool masksChanged = maskRecordsRemoved != 0;
		if (!shapeFitChanged && !masksChanged && !pendingMatches)
		{
			return result;
		}

		const auto configDirectory =
			Manager::GetSingleton().ConfigDirectory();
		const auto shapeFitPath =
			configDirectory / kShapeFitResultCacheFile;
		const auto maskPath =
			configDirectory / "clipping-masks.json";
		bool shapeFitSaved = false;
		std::string error;
		if (shapeFitChanged &&
		    !m_impl->SaveShapeFitResultCache(
		        nextShapeFitResults,
		        shapeFitPath,
		        error))
		{
			result.succeeded = false;
			result.message =
				std::format(
					"could not save shape-fit-results.json: {}",
					error);
			return result;
		}
		if (shapeFitChanged)
		{
			shapeFitSaved = true;
		}
		if (masksChanged &&
		    !nextMasks.Save(maskPath, error))
		{
			result.succeeded = false;
			result.message =
				std::format(
					"could not save clipping-masks.json: {}",
					error);
			if (shapeFitSaved)
			{
				std::string rollbackError;
				if (!m_impl->SaveShapeFitResultCache(
						m_impl->shapeFitResultCache,
						shapeFitPath,
						rollbackError))
				{
					result.message +=
						std::format(
							"; shape-fit-results.json rollback failed: {}",
							rollbackError);
				}
			}
			logger::warn(
				"[UnknownShoeClipping] unified shoe delete could not save clipping masks: {}",
				result.message);
			return result;
		}

		if (shapeFitChanged)
		{
			m_impl->shapeFitResultCache =
				std::move(nextShapeFitResults);
		}
		if (masksChanged)
		{
			m_impl->maskStore = std::move(nextMasks);
		}
		if (pendingMatches)
		{
			m_impl->pendingShapeFitResult.reset();
			std::scoped_lock lock{
				m_impl->statusMutex
			};
			m_impl->publishedStatus.shapeFitSavePending =
				false;
			m_impl->publishedStatus.shapeFitSavePendingStrength =
				0;
		}
		Manager::GetSingleton().RequestApply(
			"reason.shoe_data_deleted",
			true);
		result.changed = true;
		return result;
	}

	auto Runtime::ClearPersistedExperimentData()
		-> PersistedDataMutationResult
	{
		PersistedDataMutationResult result;
		m_impl->LoadShapeFitResultCache();
		m_impl->EnsureMaskStoreLoaded();

		const auto previousShapeFitResults =
			m_impl->shapeFitResultCache;
		const auto previousMasks =
			m_impl->maskStore;
		const std::unordered_map<
			std::string,
			Impl::CachedShapeFitResult>
			emptyShapeFitResults;
		const ClipMaskStore emptyMasks;
		const auto configDirectory =
			Manager::GetSingleton().ConfigDirectory();
		const auto shapeFitPath =
			configDirectory / kShapeFitResultCacheFile;
		const auto maskPath =
			configDirectory / "clipping-masks.json";

		std::string error;
		if (!m_impl->SaveShapeFitResultCache(
				emptyShapeFitResults,
				shapeFitPath,
				error))
		{
			result.succeeded = false;
			result.message =
				std::format(
					"could not clear shape-fit-results.json: {}",
					error);
			return result;
		}
		if (!emptyMasks.Save(maskPath, error))
		{
			result.succeeded = false;
			result.message =
				std::format(
					"could not clear clipping-masks.json: {}",
					error);
			std::string rollbackError;
			if (!m_impl->SaveShapeFitResultCache(
					previousShapeFitResults,
					shapeFitPath,
					rollbackError))
			{
				result.message +=
					std::format(
						"; shape-fit-results.json rollback failed: {}",
						rollbackError);
			}
			return result;
		}

		if (!RemoveRecoveryCopies(shapeFitPath, error))
		{
			result.succeeded = false;
			result.message =
				std::format(
					"could not finish clearing shape-fit-results.json: {}",
					error);
		}
		else if (!RemoveRecoveryCopies(maskPath, error))
		{
			result.succeeded = false;
			result.message =
				std::format(
					"could not finish clearing clipping-masks.json: {}",
					error);
		}
		if (!result.succeeded)
		{
			std::string rollbackError;
			const auto restoredShapeFit =
				m_impl->SaveShapeFitResultCache(
					previousShapeFitResults,
					shapeFitPath,
					rollbackError);
			std::string maskRollbackError;
			const auto restoredMasks =
				previousMasks.Save(
					maskPath,
					maskRollbackError);
			if (!restoredShapeFit || !restoredMasks)
			{
				result.message +=
					std::format(
						"; rollback incomplete (shapeFit={}, masks={})",
						restoredShapeFit,
						restoredMasks);
			}
			return result;
		}

		m_impl->shapeFitResultCache.clear();
		m_impl->pendingShapeFitResult.reset();
		m_impl->savedShapeFitResultGenerations.clear();
		m_impl->shapeFitResultCacheLoaded = true;
		m_impl->maskStore = ClipMaskStore{};
		m_impl->maskStoreLoaded = true;
		m_impl->flatFootReferenceCache.clear();
		m_impl->packagedFootReferencesLoaded = false;
		{
			std::scoped_lock lock{
				m_impl->statusMutex
			};
			m_impl->publishedStatus.shapeFitSavePending =
				false;
			m_impl->publishedStatus.shapeFitSavePendingStrength =
				0;
		}
		result.changed = true;
		return result;
	}

	auto Runtime::RequestMaskPainter() -> std::uint64_t
	{
		std::uint64_t request = 0;
		{
			std::scoped_lock lock{ m_impl->painterMutex };
			request = ++m_impl->painterRequestSequence;
			m_impl->painterLoadRequest = request;
			m_impl->painterLoadCompleted = 0;
			m_impl->painterLoadSucceeded = false;
			m_impl->painterLoadMessage.clear();
			m_impl->painterSession.reset();
			m_impl->painterHintRequest = 0;
			m_impl->painterHintCompleted = 0;
			m_impl->painterHintSucceeded = false;
			m_impl->painterHintMessage.clear();
			m_impl->painterHintSuggestedHidden.clear();
		}
		auto* tasks = SKSE::GetTaskInterface();
		if (tasks == nullptr)
		{
			std::scoped_lock lock{ m_impl->painterMutex };
			if (m_impl->painterLoadRequest == request)
			{
				m_impl->painterLoadCompleted = request;
				m_impl->painterLoadMessage =
					"SKSE task interface is unavailable";
			}
			return request;
		}
		tasks->AddTask([this, request]() {
			m_impl->BuildMaskPainterSession(request);
		});
		return request;
	}

	auto Runtime::GetMaskPainterResult(
		const std::uint64_t a_requestId) const -> MaskPainterLoadResult
	{
		MaskPainterLoadResult result;
		result.requestId = a_requestId;
		std::scoped_lock lock{ m_impl->painterMutex };
		if (a_requestId == 0 ||
		    m_impl->painterLoadRequest != a_requestId ||
		    m_impl->painterLoadCompleted != a_requestId)
		{
			return result;
		}
		result.complete = true;
		result.succeeded = m_impl->painterLoadSucceeded;
		result.message = m_impl->painterLoadMessage;
		result.geometryRefreshStale =
			m_impl->painterGeometryRefreshStale;
		result.geometryRefreshMessage =
			m_impl->painterGeometryRefreshMessage;
		if (result.succeeded)
		{
			result.session = m_impl->painterSession;
		}
		return result;
	}

	void Runtime::RequestMaskPainterGeometryRefresh(
		const std::uint64_t a_sessionRequestId)
	{
		if (a_sessionRequestId == 0)
		{
			return;
		}
		auto pending = m_impl->painterGeometryRefreshPendingRequest.load(
			std::memory_order_relaxed);
		while (pending < a_sessionRequestId &&
		       !m_impl->painterGeometryRefreshPendingRequest
					.compare_exchange_weak(
						pending,
						a_sessionRequestId,
						std::memory_order_acq_rel,
						std::memory_order_relaxed))
		{
		}
		if (m_impl->painterGeometryRefreshQueued.exchange(true))
		{
			return;
		}
		{
			std::scoped_lock lock{ m_impl->painterMutex };
			const auto latestRequest =
				m_impl->painterGeometryRefreshPendingRequest.load(
					std::memory_order_acquire);
			if (latestRequest == 0 ||
			    m_impl->painterLoadCompleted != latestRequest ||
			    !m_impl->painterLoadSucceeded ||
			    m_impl->painterSession == nullptr)
			{
				m_impl->painterGeometryRefreshQueued.store(false);
				return;
			}
		}

		auto* tasks = SKSE::GetTaskInterface();
		if (tasks == nullptr)
		{
			m_impl->painterGeometryRefreshQueued.store(false);
			return;
		}
		tasks->AddTask([this]() {
			const auto requested =
				m_impl->painterGeometryRefreshPendingRequest.exchange(
					0,
					std::memory_order_acq_rel);
			bool ready = false;
			if (requested != 0)
			{
				std::scoped_lock lock{ m_impl->painterMutex };
				ready =
					m_impl->painterLoadCompleted == requested &&
					m_impl->painterLoadSucceeded &&
					m_impl->painterSession != nullptr;
			}
			if (ready)
			{
				m_impl->RefreshMaskPainterGeometryMain(
					requested);
			}
			else if (requested != 0)
			{
				auto pending = m_impl
					->painterGeometryRefreshPendingRequest
					.load(std::memory_order_relaxed);
				while (pending < requested &&
				       !m_impl
							->painterGeometryRefreshPendingRequest
							.compare_exchange_weak(
								pending,
								requested,
								std::memory_order_acq_rel,
								std::memory_order_relaxed))
				{
				}
			}
			m_impl->painterGeometryRefreshQueued.store(false);
			const auto laterRequest =
				m_impl->painterGeometryRefreshPendingRequest
					.load(std::memory_order_acquire);
			if (laterRequest != 0)
			{
				Runtime::GetSingleton()
					.RequestMaskPainterGeometryRefresh(
						laterRequest);
			}
		});
	}

	auto Runtime::RequestMaskPainterHint(
		const std::uint64_t a_sessionRequestId) -> std::uint64_t
	{
		std::uint64_t request = 0;
		std::shared_ptr<const MaskPainterSession> session;
		std::string failure;
		{
			std::scoped_lock lock{ m_impl->painterMutex };
			request = ++m_impl->painterHintRequestSequence;
			m_impl->painterHintRequest = request;
			m_impl->painterHintCompleted = 0;
			m_impl->painterHintSucceeded = false;
			m_impl->painterHintMessage.clear();
			m_impl->painterHintSuggestedHidden.clear();
			if (a_sessionRequestId == 0 ||
				m_impl->painterLoadCompleted != a_sessionRequestId ||
				!m_impl->painterLoadSucceeded ||
				m_impl->painterSession == nullptr)
			{
				failure =
					"the mesh painter session is no longer current";
				m_impl->painterHintCompleted = request;
				m_impl->painterHintMessage = failure;
			}
			else
			{
				session = m_impl->painterSession;
			}
		}
		if (!failure.empty())
		{
			return request;
		}

		{
			std::scoped_lock lock{ m_impl->hintMutex };
			m_impl->hintJob = Impl::HintJob{
				.request = request,
				.sessionRequest = a_sessionRequestId,
				.session = std::move(session)
			};
		}
		m_impl->hintCv.notify_one();
		return request;
	}

	auto Runtime::GetMaskPainterHintResult(
		const std::uint64_t a_requestId) const -> MaskPainterHintResult
	{
		MaskPainterHintResult result;
		result.requestId = a_requestId;
		std::scoped_lock lock{ m_impl->painterMutex };
		if (a_requestId == 0 ||
		    m_impl->painterHintRequest != a_requestId ||
		    m_impl->painterHintCompleted != a_requestId)
		{
			return result;
		}
		result.complete = true;
		result.succeeded = m_impl->painterHintSucceeded;
		result.message = m_impl->painterHintMessage;
		if (result.succeeded)
		{
			result.suggestedHidden =
				m_impl->painterHintSuggestedHidden;
		}
		return result;
	}

	void Runtime::CloseMaskPainter()
	{
		{
			std::scoped_lock lock{ m_impl->painterMutex };
			m_impl->painterLoadRequest = 0;
			m_impl->painterLoadCompleted = 0;
			m_impl->painterLoadSucceeded = false;
			m_impl->painterLoadMessage.clear();
			m_impl->painterSession.reset();
			m_impl->painterHintRequest = 0;
			m_impl->painterHintCompleted = 0;
			m_impl->painterHintSucceeded = false;
			m_impl->painterHintMessage.clear();
			m_impl->painterHintSuggestedHidden.clear();
		}
		{
			std::scoped_lock lock{ m_impl->hintMutex };
			m_impl->hintJob.reset();
		}
	}

	void Runtime::SetMorphPreviewActive(const bool a_active)
	{
		const auto previous =
			m_impl->morphPreviewActive.exchange(a_active);
		if (previous &&
		    !a_active &&
		    m_impl->morphPreviewDeferredRuntime.exchange(false))
		{
			RequestEvaluation("morph_preview_deferred_runtime");
		}
	}

	void Runtime::RefreshMaskPainterAfterMorphUpdate()
	{
		std::uint64_t request = 0;
		{
			std::scoped_lock lock{ m_impl->painterMutex };
			if (m_impl->painterLoadCompleted != 0 &&
			    m_impl->painterLoadSucceeded &&
			    m_impl->painterSession != nullptr)
			{
				request = m_impl->painterLoadCompleted;
			}
		}
		if (request != 0)
		{
			// QueueModelUpdate 已把本函数安排到游戏主线程；在
			// ApplyBodyMorphs 之后直接刷新，避免再次排队时画布仍读到
			// 本次 Morph 写入前的旧顶点。
			m_impl->RefreshMaskPainterGeometryMain(request);
		}
	}

	auto Runtime::RefreshCurrentStockingMesh(
		const std::string_view a_reason,
		const StockingMeshBaseCommitMode a_commitMode,
		const std::uint64_t a_transactionId,
		const bool a_allowUnverifiedPristineRestore)
		-> StockingMeshRefreshResult
	{
		if (!m_impl->ready.load())
		{
			return {};
		}
		m_impl->CancelPostLoadRecovery();
		return m_impl->RefreshCurrentStockingMesh(
			a_reason,
			a_commitMode,
			a_transactionId,
			a_allowUnverifiedPristineRestore);
	}

	bool Runtime::ActivateDeferredStockingMeshBase(
		const std::uint64_t a_transactionId,
		const std::string_view a_reason)
	{
		if (!m_impl->ready.load())
		{
			return false;
		}
		m_impl->CancelPostLoadRecovery();
		return m_impl->ActivateDeferredStockingMeshBase(
			a_transactionId,
			a_reason);
	}

	bool Runtime::CommitDeferredStockingMeshBase(
		const std::uint64_t a_transactionId,
		const std::string_view a_reason)
	{
		if (!m_impl->ready.load())
		{
			return false;
		}
		return m_impl->CommitDeferredStockingMeshBase(
			a_transactionId,
			a_reason);
	}

	bool Runtime::RollbackDeferredStockingMeshBase(
		const std::uint64_t a_transactionId,
		const std::string_view a_reason)
	{
		if (!m_impl->ready.load())
		{
			return true;
		}
		return m_impl->RollbackDeferredStockingMeshBase(
			a_transactionId,
			a_reason);
	}

	auto Runtime::PendingDeferredStockingMeshBaseTransaction() const
		-> std::uint64_t
	{
		if (!m_impl->deferredStockingMeshBases.has_value())
		{
			return 0;
		}
		return m_impl->deferredStockingMeshBases
			->transactionId;
	}

	void Runtime::
		ContinueDeferredStockingMeshBaseForAutoCalibration(
			const std::uint64_t a_transactionId)
	{
		if (a_transactionId == 0)
		{
			return;
		}
		if (!m_impl->ready.load())
		{
			Manager::GetSingleton()
				.OnAutoCalibrationResolved(
					a_transactionId,
					false,
					"runtime_unavailable");
			return;
		}
		m_impl->CancelPostLoadRecovery();
		m_impl->autoCalibrationTransaction.store(
			a_transactionId);
		if (!m_impl->ActivateDeferredStockingMeshBase(
				a_transactionId,
				"auto_calibrate_activate"))
		{
			m_impl->ResolveAutoCalibration(
				a_transactionId,
				false,
				ShapeFitState::calibrationRequired,
				"deferred_baseline_activation_failed");
			return;
		}
		RequestShapeFitCalibration(
			"auto_calibrate_requested",
			a_transactionId);
	}

	void Runtime::NotifyKnownMorphModelUpdateCompleted(
		const bool a_reapplySavedShapeFit)
	{
		if (!m_impl->ready.load())
		{
			return;
		}
		m_impl->NotifyKnownMorphModelUpdateCompleted(
			a_reapplySavedShapeFit);
	}

	auto Runtime::ValidateShapeFitBaseline(
		const std::string_view a_reason)
		-> StockingMeshRefreshResult
	{
		if (!m_impl->ready.load())
		{
			return {};
		}
		m_impl->CancelPostLoadRecovery();
		return m_impl->ValidateShapeFitBaseline(a_reason);
	}

	void Runtime::ResetShapeFitSession()
	{
		m_impl->ClearShapeFitSession();
	}

	void Runtime::OnBarefootSnapshot(const std::string_view a_reason)
	{
		if (!m_impl->ready.load())
		{
			return;
		}
		m_impl->CancelPostLoadRecovery();
		m_impl->ClearShapeFitSession();
		if (m_impl->RestoreApplied(a_reason))
		{
			m_impl->restoreRetryAttempts.store(0U);
			m_impl->SetStatus(
				"idle: barefoot base restored",
				ShapeFitState::disabled,
				ClippingState::disabled);
		}
		else
		{
			const auto retry =
				m_impl->restoreRetryAttempts.fetch_add(1U) +
				1U;
			if (retry <= 12U)
			{
				RequestEvaluation("barefoot_restore_retry");
			}
		}
	}

	void Runtime::RequestPostLoadRecovery()
	{
		if (!m_impl->ready.load())
		{
			return;
		}
		RequestEvaluation("post_load_game");
	}

	void Runtime::RequestSceneChangeRecovery()
	{
		if (!m_impl->ready.load())
		{
			return;
		}
		bool cancelPending = false;
		{
			std::scoped_lock lock{
				m_impl->postLoadRecoveryMutex
			};
			if (m_impl->postLoadRecoveryArmed &&
			    m_impl->postLoadRecoveryFinalReason ==
				    "post_load_final")
			{
				return;
			}
			if (m_impl->postLoadRecoveryArmed)
			{
				m_impl->postLoadRecoveryArmed = false;
				++m_impl->postLoadRecoverySequence;
				cancelPending = true;
			}
		}
		m_impl->CancelSceneVerification();
		if (cancelPending)
		{
			m_impl->postLoadRecoveryCv.notify_all();
		}
		RequestEvaluation("player_scene_change");
	}

#ifdef COS_SCENE_RECONSTRUCTION_DIAGNOSTIC_BUILD
	void Runtime::LogSceneReconstructionEvent(
		const std::string_view a_event,
		const std::string_view a_detail)
	{
		if (!m_impl->ready.load())
		{
			return;
		}
		m_impl->LogSceneReconstructionEvent(a_event, a_detail);
	}
#endif

	void Runtime::RequestShapeFitCalibration(
		const std::string_view a_reason,
		const std::uint64_t a_autoCalibrationTransaction)
	{
		if (a_autoCalibrationTransaction != 0)
		{
			m_impl->autoCalibrationTransaction.store(
				a_autoCalibrationTransaction);
		}
		const auto settings =
			Manager::GetSingleton().GetSettings();
		const auto snapshot =
			Manager::GetSingleton().GetSnapshot();
		if (settings.safeUninstallMode ||
		    !settings.shapeFitExperiment ||
		    !m_impl->shapeFit.load() ||
		    m_impl->shapeFitStrength.load() <= 0 ||
		    snapshot.profileId.empty() ||
		    snapshot.stockingKey.empty() ||
		    snapshot.shoeKey.empty() ||
		    !snapshot.stockingApplicable ||
		    !snapshot.profileVerified)
		{
			m_impl->ResolveAutoCalibration(
				a_autoCalibrationTransaction,
				false,
				ShapeFitState::calibrationRequired,
				"shape_fit_precondition_failed");
			return;
		}
		// Explicit calibration forces one fresh calculation. Normal equipment
		// and node refreshes may reuse a saved result, but never start Shape
		// Fit when the result is missing or incompatible.
		m_impl->CancelPostLoadRecovery();
		m_impl->ClearShapeFitSession();
		m_impl->autoCalibrationTransaction.store(
			a_autoCalibrationTransaction);
		m_impl->shapeFitCalibrationRequested.store(true);
		m_impl->geometryCacheRefresh.store(true);
		RequestEvaluation(a_reason);
	}

	auto Runtime::SaveMaskPainter(
		const std::uint64_t a_sessionRequestId,
		std::vector<MaskPainterPartSave> a_parts) -> std::uint64_t
	{
		std::uint64_t request = 0;
		{
			std::scoped_lock lock{ m_impl->painterMutex };
			request = ++m_impl->painterSaveRequestSequence;
			m_impl->painterSaveRequest = request;
			m_impl->painterSaveCompleted = 0;
			m_impl->painterSaveSucceeded = false;
			m_impl->painterSaveMessage.clear();
		}
		auto* tasks = SKSE::GetTaskInterface();
		if (tasks == nullptr)
		{
			std::scoped_lock lock{ m_impl->painterMutex };
			if (m_impl->painterSaveRequest == request)
			{
				m_impl->painterSaveCompleted = request;
				m_impl->painterSaveMessage =
					"SKSE task interface is unavailable";
			}
			return request;
		}
		tasks->AddTask(
			[this,
			 a_sessionRequestId,
			 request,
			 parts = std::move(a_parts)]() mutable {
				m_impl->SaveMaskPainterSession(
					a_sessionRequestId,
					request,
					std::move(parts));
			});
		return request;
	}

	auto Runtime::GetMaskPainterSaveResult(
		const std::uint64_t a_requestId) const -> MaskPainterSaveResult
	{
		MaskPainterSaveResult result;
		result.requestId = a_requestId;
		std::scoped_lock lock{ m_impl->painterMutex };
		if (a_requestId == 0 ||
		    m_impl->painterSaveRequest != a_requestId ||
		    m_impl->painterSaveCompleted != a_requestId)
		{
			return result;
		}
		result.complete = true;
		result.succeeded = m_impl->painterSaveSucceeded;
		result.message = m_impl->painterSaveMessage;
		return result;
	}

	void Runtime::RequestEvaluation(const std::string_view a_reason)
	{
		if (!m_impl->ready.load())
		{
			return;
		}
		if (a_reason == "player_scene_verify" &&
		    !m_impl->SceneVerificationActive())
		{
			return;
		}
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
		if (AutoFitDiagnostics::IsActive() &&
		    a_reason == "player_node_update")
		{
			AutoFitDiagnostics::Event(
				AutoFitDiagnostics::PluginEvent::
					requestEvaluation,
				"player_node_update observe_only_suppressed");
			return;
		}
#endif
		const bool cancelSceneVerification =
			a_reason == "equip" ||
			a_reason == "post_load_game" ||
			a_reason == "new_game" ||
			a_reason == "profile_changed" ||
			a_reason == "profiles_reloaded" ||
			a_reason == "shape_fit_tuning_changed" ||
			a_reason == "clipping_tuning_changed" ||
			a_reason == "shoe_tuning_changed";
		if (cancelSceneVerification)
		{
			m_impl->CancelSceneVerification();
		}
		if (a_reason == "player_node_update" ||
		    a_reason == "player_scene_change" ||
		    a_reason == "player_scene_verify" ||
		    a_reason == "player_model_ready")
		{
			m_impl->geometryCacheRefresh.store(true);
		}
		if (a_reason == "player_scene_change")
		{
			m_impl->geometryIdentityChanged.store(true);
		}
#ifdef COS_AUTO_FIT_DIAGNOSTIC_BUILD
		AutoFitDiagnostics::Event(
			AutoFitDiagnostics::PluginEvent::requestEvaluation,
			a_reason);
		const bool diagnosticIdentityBoundary =
			a_reason == "equip" ||
			a_reason == "post_load_game" ||
			a_reason == "player_scene_change" ||
			a_reason == "new_game" ||
			a_reason == "barefoot_snapshot" ||
			a_reason == "profile_changed" ||
			a_reason == "profiles_reloaded" ||
			a_reason == "shape_fit_tuning_changed";
		if (diagnosticIdentityBoundary)
		{
			if (AutoFitDiagnostics::IsActive())
			{
				AutoFitDiagnostics::Stop(
					std::string{ a_reason });
			}
			m_impl->diagnosticBaseline.reset();
			m_impl->diagnosticLastStartedKey.clear();
			m_impl->diagnosticManualFitArmed = false;
		}
#endif
		if (a_reason == "equip" ||
		    a_reason == "post_load_game")
		{
			if (a_reason == "equip")
			{
				m_impl->CancelPostLoadRecovery();
			}
			ResetShapeFitSession();
			m_impl->geometryCacheRefresh.store(true);
			m_impl->geometryIdentityChanged.store(true);
		}
		{
			std::scoped_lock lock{ m_impl->requestMutex };
			m_impl->requestReason = std::string{ a_reason };
			++m_impl->dispatchGeneration;
		}
		m_impl->dispatchCv.notify_one();
	}

	void Runtime::RestoreNow(const std::string_view a_reason)
	{
		m_impl->CancelSceneVerification();
		m_impl->CancelPostLoadRecovery();
		m_impl->PurgeRetired();
		m_impl->RestorePristineApplied(a_reason);
		m_impl->SetStatus("idle: restored");
	}

	void Runtime::RestoreActiveNow(
		const std::string_view a_reason)
	{
		m_impl->CancelSceneVerification();
		m_impl->CancelPostLoadRecovery();
		m_impl->PurgeRetired();
		const auto report =
			m_impl->RestoreAppliedDetailed(a_reason);
		m_impl->restoreRetryAttempts.store(
			report.retryCount != 0 ? 1U : 0U);
		m_impl->SetStatus(
			report.AllRestored() ?
				"idle: active geometry restored" :
				"idle: active geometry restore pending");
	}

	void Runtime::OnDisable(const std::string_view a_reason)
	{
		RestoreNow(a_reason);
	}
}
