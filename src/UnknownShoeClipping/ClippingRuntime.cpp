#include "pch.h"

#include "UnknownShoeClipping/ClippingRuntime.h"
#include "UnknownShoeClipping/ClipMaskStore.h"
#include "UnknownShoeClipping/ClipPlanner.h"
#include "UnknownShoeClipping/MaskPainterMath.h"
#include "UnknownShoeClipping/MeshSubdivision.h"
#include "UnknownShoeClipping/TuningCurve.h"
#include "UnknownShoeClipping/VertexCodec.h"
#include "UnknownShoeShapeFit/ShapeFitPlanner.h"
#include "CosAdaptive.h"

#include <d3d11.h>

#include <array>
#include <cctype>
#include <condition_variable>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <thread>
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
		constexpr int kShapeFitStrengthDefault = 50;
		constexpr auto kEvaluationDebounce = std::chrono::milliseconds{ 180 };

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
			RE::NiPointer<RE::BSGeometry> geometry;
			RE::NiPointer<RE::NiSkinInstance> skin;
			RE::NiPointer<RE::NiSkinPartition> partition;
			std::string shapeName;
			std::uint32_t vertexStride{};
			std::uint32_t vertexCount{};
			bool positionsFullPrecision{ true };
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

		bool IsFinite(const Vec3& a_value) noexcept
		{
			return std::isfinite(a_value.x) &&
			       std::isfinite(a_value.y) &&
			       std::isfinite(a_value.z);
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
			std::string& a_reason)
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
			auto* partition = skin != nullptr ? skin->skinPartition.get() : nullptr;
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

			a_out.vertices = std::move(vertices);
			a_out.triangles = std::move(triangles);
			a_out.geometry.reset(a_geometry);
			a_out.skin.reset(skin);
			a_out.partition.reset(partition);
			a_out.shapeName = a_geometry->name.c_str();
			a_out.vertexStride = stride;
			a_out.vertexCount = vertexCount;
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
			RE::NiAVObject* a_root)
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
					if (CaptureGeometryFromPointer(
							a_geometry,
							GeometryRole::stocking,
							captured,
							reason))
					{
						result.push_back(std::move(captured));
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

		bool CaptureAllShoeGeometries(
			RE::NiAVObject* a_root,
			CapturedGeometry& a_combined,
			std::string& a_reason)
		{
			if (a_root == nullptr)
			{
				a_reason = "shoe_root_missing";
				return false;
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
						static_cast<std::uint32_t>(a_combined.vertices.size());
					a_combined.vertices.insert(
						a_combined.vertices.end(),
						shape.vertices.begin(),
						shape.vertices.end());
					for (auto triangle : shape.triangles)
					{
						triangle[0] += offset;
						triangle[1] += offset;
						triangle[2] += offset;
						a_combined.triangles.push_back(triangle);
					}
					shapeNames.push_back(std::move(shape.shapeName));
					return RE::BSVisit::BSVisitControl::kContinue;
				});
			if (a_combined.vertices.empty() || shapeNames.empty())
			{
				a_reason = "no_opaque_single_partition_lighting_shapes";
				return false;
			}
			a_combined.shapeName.clear();
			for (std::size_t index = 0; index < shapeNames.size(); ++index)
			{
				if (index != 0)
				{
					a_combined.shapeName += "+";
				}
				a_combined.shapeName += shapeNames[index];
			}
			return true;
		}

		bool CaptureTargetFeetGeometries(
			RE::NiAVObject* a_root,
			CapturedGeometry& a_combined,
			std::string& a_reason)
		{
			if (a_root == nullptr)
			{
				a_reason = "shoe_root_missing";
				return false;
			}
			std::vector<std::string> shapeNames;
			std::unordered_set<RE::BSGeometry*> seen;
			RE::BSVisit::TraverseScenegraphGeometries(
				a_root,
				[&](RE::BSGeometry* a_geometry) {
					if (a_geometry == nullptr ||
					    !seen.insert(a_geometry).second ||
					    !EqualsAsciiInsensitive(
							a_geometry->name.c_str(),
							"Feet"))
					{
						return RE::BSVisit::BSVisitControl::kContinue;
					}
					CapturedGeometry shape;
					std::string reason;
					if (!CaptureGeometryFromPointer(
							a_geometry,
							GeometryRole::targetFeet,
							shape,
							reason))
					{
						logger::debug(
							"[UnknownShoeShapeFit] target shape '{}' skipped: {}",
							a_geometry->name.c_str(),
							reason);
						return RE::BSVisit::BSVisitControl::kContinue;
					}
					const auto offset =
						static_cast<std::uint32_t>(a_combined.vertices.size());
					a_combined.vertices.insert(
						a_combined.vertices.end(),
						shape.vertices.begin(),
						shape.vertices.end());
					for (auto triangle : shape.triangles)
					{
						triangle[0] += offset;
						triangle[1] += offset;
						triangle[2] += offset;
						a_combined.triangles.push_back(triangle);
					}
					shapeNames.push_back(std::move(shape.shapeName));
					return RE::BSVisit::BSVisitControl::kContinue;
				});
			if (a_combined.vertices.empty() || shapeNames.empty())
			{
				a_reason = "feet_shape_not_available";
				return false;
			}
			a_combined.shapeName.clear();
			for (std::size_t index = 0; index < shapeNames.size(); ++index)
			{
				if (index != 0)
				{
					a_combined.shapeName += "+";
				}
				a_combined.shapeName += shapeNames[index];
			}
			return true;
		}

		std::vector<Vec3> BuildSmoothNormals(
			const std::vector<Vec3>& a_vertices,
			const std::vector<std::array<std::uint32_t, 3>>& a_triangles)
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

		enum class AdoptedRestore
		{
			restored,
			replaced,
			failed
		};

		AdoptedRestore RestoreAdoptedPartition(
			RE::NiSkinPartition* a_current,
			RE::NiSkinPartition* a_original,
			RE::NiSkinPartition* a_ours,
			const bool a_fullPrecision)
		{
			if (!SamePartitionLayout(a_current, a_original) ||
			    !SamePartitionLayout(a_current, a_ours))
			{
				return AdoptedRestore::replaced;
			}
			if (PartitionsMatch(a_current, a_original))
			{
				return AdoptedRestore::restored;
			}

			const bool exactOurs = PartitionsMatch(a_current, a_ours);
			bool derived = exactOurs;
			if (!derived)
			{
				for (std::uint32_t index = 0;
				     index < a_current->numPartitions && !derived;
				     ++index)
				{
					auto& current = a_current->partitions[index];
					auto& original = a_original->partitions[index];
					auto& ours = a_ours->partitions[index];
					const auto indexBytes =
						static_cast<std::size_t>(current.triangles) *
						3U * sizeof(std::uint16_t);
					const auto indexChanged =
						std::memcmp(
							original.buffData->rawIndexData,
							ours.buffData->rawIndexData,
							indexBytes) != 0;
					if (indexChanged &&
					    std::memcmp(
							current.buffData->rawIndexData,
							ours.buffData->rawIndexData,
							indexBytes) == 0)
					{
						derived = true;
						break;
					}
				}
			}
			if (!derived)
			{
				// A completely rebuilt partition is authoritative. Our old
				// staging object is detached, so retire it and evaluate the
				// replacement instead of repeatedly refusing every commit.
				return AdoptedRestore::replaced;
			}

			RendererLock lock;
			if (!lock)
			{
				return AdoptedRestore::failed;
			}
			for (std::uint32_t index = 0;
			     index < a_current->numPartitions;
			     ++index)
			{
				auto& current = a_current->partitions[index];
				auto& original = a_original->partitions[index];
				auto& ours = a_ours->partitions[index];
				const auto bytes = static_cast<std::uint32_t>(
					current.triangles * 3U * sizeof(std::uint16_t));
				std::memcpy(
					current.buffData->rawIndexData,
					original.buffData->rawIndexData,
					bytes);
				const auto vertexBytes = static_cast<std::uint32_t>(
					a_current->vertexCount *
					current.buffData->vertexDesc.GetSize());
				if (exactOurs)
				{
					std::memcpy(
						current.buffData->rawVertexData,
						original.buffData->rawVertexData,
						vertexBytes);
				}
				else
				{
					const auto stride = current.vertexDesc.GetSize();
					const auto currentPositions = DecodePositions(
						current.buffData->rawVertexData,
						a_current->vertexCount,
						stride,
						a_fullPrecision);
					const auto originalPositions = DecodePositions(
						original.buffData->rawVertexData,
						a_current->vertexCount,
						stride,
						a_fullPrecision);
					const auto ourPositions = DecodePositions(
						ours.buffData->rawVertexData,
						a_current->vertexCount,
						stride,
						a_fullPrecision);
					if (currentPositions.size() != a_current->vertexCount ||
					    originalPositions.size() != a_current->vertexCount ||
					    ourPositions.size() != a_current->vertexCount)
					{
						return AdoptedRestore::failed;
					}
					std::vector<Vec3> restored;
					restored.reserve(currentPositions.size());
					for (std::size_t vertex = 0;
					     vertex < currentPositions.size();
					     ++vertex)
					{
						const auto delta = Subtract(
							ourPositions[vertex],
							originalPositions[vertex]);
						restored.push_back(Subtract(
							currentPositions[vertex],
							delta));
					}
					if (!EncodeAndVerifyPositions(
							current.buffData->rawVertexData,
							restored,
							a_current->vertexCount,
							stride,
							a_fullPrecision))
					{
						return AdoptedRestore::failed;
					}
				}
				if (!UploadBufferLocked(
						current.buffData->indexBuffer,
						current.buffData->rawIndexData,
						bytes) ||
				    !UploadBufferLocked(
						current.buffData->vertexBuffer,
						current.buffData->rawVertexData,
						vertexBytes))
				{
					return AdoptedRestore::failed;
				}
			}
			return AdoptedRestore::restored;
		}

		class EventSink final :
			public RE::BSTEventSink<RE::TESEquipEvent>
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
					Runtime::GetSingleton().RequestEvaluation("equip");
				}
				return RE::BSEventNotifyControl::kContinue;
			}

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
		std::atomic_bool morphPreviewActive{ false };
		std::atomic_bool geometryCacheRefresh{ true };
		std::mutex requestMutex;
		std::condition_variable dispatchCv;
		std::string requestReason;
		std::uint64_t dispatchGeneration{};
		bool dispatchStop{ false };
		std::thread dispatchThread;
		const void* cachedShoeRoot{};
		CapturedGeometry cachedShoe;
		const void* cachedTargetRoot{};
		CapturedGeometry cachedTarget;
		std::vector<ActivePartition> active;
		std::vector<
			std::pair<
				std::chrono::steady_clock::time_point,
				RE::NiPointer<RE::NiSkinPartition>>>
			retiredPartitions;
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
		std::shared_ptr<const MaskPainterSession> painterSession;
		std::atomic_bool painterGeometryRefreshQueued{ false };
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

		~Impl()
		{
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
			dispatchThread = std::thread(
				[this]() {
					DispatchLoop();
				});
			hintThread = std::thread(
				[this]() {
					HintLoop();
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
			dispatchCv.notify_all();
			hintCv.notify_all();
			if (dispatchThread.joinable())
			{
				dispatchThread.join();
			}
			if (hintThread.joinable())
			{
				hintThread.join();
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

		bool RestoreApplied(const std::string_view a_reason)
		{
			if (active.empty())
			{
				return true;
			}
			std::size_t restoredCount = 0;
			std::size_t replacedCount = 0;
			std::size_t retryCount = 0;
			std::size_t abandonedCount = 0;
			std::vector<ActivePartition> remaining;
			remaining.reserve(active.size());
			for (auto& entry : active)
			{
				auto* current =
					entry.skin != nullptr ?
					entry.skin->skinPartition.get() :
					nullptr;
				if (current == nullptr)
				{
					Retire(entry.ours);
					++abandonedCount;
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
						Retire(entry.ours);
						continue;
					}
					logger::warn(
						"[UnknownShoeClipping] direct restore deferred shape='{}'",
						entry.shapeName);
					++retryCount;
					remaining.push_back(std::move(entry));
					continue;
				}
				if (entry.subdivided)
				{
					// A rebuilt engine partition has original topology; the
					// subdivided staging copy cannot be merged into it.
					Retire(entry.ours);
					++replacedCount;
					continue;
				}

				const auto adopted = RestoreAdoptedPartition(
					current,
					entry.original.get(),
					entry.ours.get(),
					entry.positionsFullPrecision);
				if (adopted == AdoptedRestore::restored)
				{
					++restoredCount;
					Retire(entry.ours);
					continue;
				}
				if (adopted == AdoptedRestore::replaced)
				{
					// The engine or another plugin installed a rebuilt
					// partition. Our old staging copy is detached; retire it
					// and treat the replacement as the new authoritative base.
					Retire(entry.ours);
					++replacedCount;
					continue;
				}
				if (adopted == AdoptedRestore::failed)
				{
					logger::warn(
						"[UnknownShoeClipping] adopted restore deferred shape='{}'",
						entry.shapeName);
					++retryCount;
					remaining.push_back(std::move(entry));
					continue;
				}

				// Defensive fallback for an unexpected restore state.
				Retire(entry.ours);
				++abandonedCount;
				logger::warn(
					"[UnknownShoeClipping] restore left an unusable state shape='{}'",
					entry.shapeName);
			}
			logger::info(
				"[UnknownShoeClipping] restore reason={} shapes={} restored={} replaced={} retry={} abandoned={}",
				a_reason,
				active.size(),
				restoredCount,
				replacedCount,
				retryCount,
				abandonedCount);
			active = std::move(remaining);
			return abandonedCount == 0;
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
			else if (!loaded.message.empty())
			{
				logger::warn(
					"[UnknownShoeClipping] manual mask store: {}",
					loaded.message);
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

		void BuildMaskPainterSession(const std::uint64_t a_requestId)
		{
			std::string failure;
			std::shared_ptr<MaskPainterSession> session;
			const auto settings = Manager::GetSingleton().GetSettings();
			if (settings.safeUninstallMode ||
			    !settings.builtInData)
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
			     !snapshot.profileVerified ||
			     snapshot.shoeKey.empty()))
			{
				failure = "current stocking or shoe is unsupported";
			}
			auto* stockingObject = failure.empty() ?
				FindCurrentStockingObject(*biped, snapshot) :
				nullptr;
			if (failure.empty() && stockingObject == nullptr)
			{
				failure = "current verified stocking object is unavailable";
			}
			if (failure.empty() &&
			    !RestoreApplied("mask_painter_capture"))
			{
				failure = "could not restore the current stocking partition";
			}

			std::vector<CapturedGeometry> stockings;
			CapturedGeometry shoe;
			std::string captureReason;
			if (failure.empty())
			{
				stockings = CaptureAllStockingGeometries(
					stockingObject->partClone.get());
				if (stockings.empty())
				{
					failure = "no capturable stocking shapes";
				}
			}
			if (failure.empty() &&
			    !CaptureAllShoeGeometries(
					biped->objects[RE::BIPED_OBJECTS::kFeet]
						.partClone.get(),
					shoe,
					captureReason))
			{
				failure = std::format(
					"no opaque shoe shell: {}",
					captureReason);
			}

			if (failure.empty())
			{
				EnsureMaskStoreLoaded();
				session = std::make_shared<MaskPainterSession>();
				session->profileId = snapshot.profileId;
				session->stockingKey = snapshot.stockingKey;
				session->shoeKey = snapshot.shoeKey;
				session->shoeName = snapshot.shoeName;
				session->heelElevation = snapshot.heelElevation;
				session->channels.reserve(snapshot.channels.size());
				for (const auto& channel : snapshot.channels)
				{
					session->channels.emplace_back(
						channel.name,
						channel.value);
				}
				session->shoeVertices = shoe.vertices;
				session->shoeNormals = BuildSmoothNormals(
					shoe.vertices,
					shoe.triangles);
				session->shoeTriangles = shoe.triangles;
				for (const auto& stocking : stockings)
				{
					MaskPainterPart part;
					part.shapeName = stocking.shapeName;
					part.topology = TopologySignature(
						stocking.vertices.size(),
						stocking.triangles);
					part.vertices = stocking.vertices;
					part.triangles = stocking.triangles;
					const MaskIdentity baseIdentity{
						.profileId = snapshot.profileId,
						.stockingKey = snapshot.stockingKey,
						.shoeKey = snapshot.shoeKey,
						.shapeName = stocking.shapeName,
						.topology = part.topology,
						.subdivision = 1
					};
					const auto lookup = maskStore.Find(
						baseIdentity,
						stocking.triangles.size());
					// uint16 indices cannot expand every parent on dense
					// stockings. Refine the nearest shoe-area parents and
					// persist that exact parent set for runtime replay.
					std::vector<std::uint32_t> priorityParents;
					if (lookup.record != nullptr &&
					    !lookup.topologyMismatch &&
					    lookup.record->identity.subdivision == 2 &&
					    lookup.record->refinedParents.empty())
					{
						priorityParents.reserve(
							lookup.record->hidden.size() +
							lookup.record->keepVisible.size());
						for (const auto child :
						     lookup.record->hidden)
						{
							priorityParents.push_back(child / 4U);
						}
						for (const auto child :
						     lookup.record->keepVisible)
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
							shoe.vertices,
							lookup.record != nullptr &&
									!lookup.topologyMismatch &&
									lookup.record->identity.subdivision == 2 ?
								lookup.record->refinedParents :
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
						part.subdivision = 2;
						part.refinedParents =
							subdivision.refinedParents;
						part.parentTriangle =
							subdivision.parentTriangle;
						part.vertices.resize(
							subdivision.VertexCount());
						for (std::size_t edge = 0;
						     edge < subdivision.midpointEdges.size();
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
					session->parts.push_back(std::move(part));
				}
			}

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
				}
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

			const auto settings = Manager::GetSingleton().GetSettings();
			if (settings.safeUninstallMode || !settings.builtInData)
			{
				return;
			}
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (player == nullptr)
			{
				return;
			}
			const auto biped = player->GetBiped(false);
			if (!biped)
			{
				return;
			}
			const auto snapshot = Manager::GetSingleton().GetSnapshot();
			const auto* stockingObject =
				FindCurrentStockingObject(*biped, snapshot);
			if (stockingObject == nullptr ||
			    stockingObject->partClone == nullptr)
			{
				return;
			}

			const auto stockings = CaptureAllStockingGeometries(
				stockingObject->partClone.get());
			if (stockings.empty())
			{
				return;
			}

			// 只在运行时副本中替换顶点位置与法线；三角形拓扑、手动遮罩、
			// 撤销历史和相机参数保持不变，避免重建整个画布会话。
			auto refreshed =
				std::make_shared<MaskPainterSession>(*current);
			bool matched = false;
			for (auto& part : refreshed->parts)
			{
				const auto found = std::ranges::find_if(
					stockings,
					[&](const CapturedGeometry& a_capture) {
						return a_capture.shapeName == part.shapeName &&
						       TopologySignature(
								   a_capture.vertices.size(),
								   a_capture.triangles) ==
							   part.topology;
					});
				if (found == stockings.end())
				{
					continue;
				}
				if (part.subdivision == 2 &&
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
				matched = true;
			}
			if (!matched)
			{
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

			{
				std::scoped_lock lock{ painterMutex };
				if (painterLoadCompleted == a_sessionRequestId &&
				    painterSession.get() == current.get())
				{
					painterSession = std::move(refreshed);
				}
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
						.shoeKey = session->shoeKey,
						.shapeName = found->shapeName,
						.topology = found->topology,
						.subdivision = found->subdivision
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
				publishedStatus.hiddenTriangles = 0;
				publishedStatus.surfaceDirectTriangles = 0;
				publishedStatus.surfaceEdgeTriangles = 0;
				publishedStatus.toeDirectTriangles = 0;
				publishedStatus.toeEdgeTriangles = 0;
				publishedStatus.footSoleIslandTriangles = 0;
				publishedStatus.footSoleBridgeTriangles = 0;
				publishedStatus.manualHiddenTriangles = 0;
				publishedStatus.manualKeptTriangles = 0;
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
			}
			if (changed)
			{
				logger::info("[UnknownShoeClipping] {}", lastStatus);
			}
		}

		void EvaluateMain(const std::string_view a_reason)
		{
			PurgeRetired();
			if (morphPreviewActive.load())
			{
				logger::debug(
					"[UnknownShoeClipping] morph_deferred=1 reason={}",
					a_reason);
				SetStatus("deferred: morph preview active");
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
			const bool clippingRequested = settings.clippingExperiment;
			const bool fitRequested =
				settings.shapeFitExperiment &&
				this->shapeFit.load() &&
				shapeFitStrength > 0 &&
				(a_reason == "shape_fit_tuning_changed" ||
				 a_reason == "shoe_tuning_changed");
			if ((!clippingRequested && !fitRequested) ||
			    settings.safeUninstallMode ||
			    !settings.builtInData)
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
				return;
			}
			const auto biped = player->GetBiped(false);
			if (!biped) {
				RestoreApplied("no_biped");
				return;
			}
			auto& feet = biped->objects[RE::BIPED_OBJECTS::kFeet];
			const auto snapshot = Manager::GetSingleton().GetSnapshot();
			const auto* stockingObject =
				FindCurrentStockingObject(*biped, snapshot);
			if (!snapshot.stockingApplicable ||
			    !snapshot.profileVerified ||
			    stockingObject == nullptr ||
			    feet.item == nullptr ||
			    feet.partClone == nullptr)
			{
				RestoreApplied("unsupported_equipment");
				SetStatus(
					"idle: no verified Cos stocking or opaque shoe equipped",
					fitRequested ?
						ShapeFitState::missingFeet :
						ShapeFitState::disabled,
					clippingRequested ?
						ClippingState::noShoeSurface :
						ClippingState::disabled);
				return;
			}

			// Rebuild from the pristine partition every time so Morph updates can
			// change the geometry without compounding previous index edits.
			if (!RestoreApplied("recompute"))
			{
				SetStatus(
					"skipped: an applied partition became unavailable; refusing a partial commit");
				return;
			}

			const auto captureStarted = std::chrono::steady_clock::now();
			auto stockings = CaptureAllStockingGeometries(
				stockingObject->partClone.get());
			if (stockings.empty())
			{
				SetStatus("skipped: no capturable verified stocking shapes");
				return;
			}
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
					if (CaptureAllShoeGeometries(
							feet.partClone.get(),
							cachedShoe,
							shoeReason))
					{
						cachedShoeRoot = feet.partClone.get();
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

			CapturedGeometry emptyTargetFeet;
			const CapturedGeometry* targetFeet = &emptyTargetFeet;
			std::string targetReason;
			bool hasTargetFeet = false;
			if (fitRequested)
			{
				if (cachedTargetRoot == feet.partClone.get() &&
				    !cachedTarget.vertices.empty())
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
				SetStatus(
					std::format("idle: no runnable geometry ({})", detail),
					fitRequested ?
						(hasTargetFeet ?
							ShapeFitState::noSafeVertices :
							ShapeFitState::missingFeet) :
						ShapeFitState::disabled,
					clippingRequested ?
						ClippingState::noCandidate :
						ClippingState::disabled);
				return;
			}
			const auto captureMs =
				std::chrono::duration_cast<std::chrono::milliseconds>(
					std::chrono::steady_clock::now() - captureStarted)
					.count();
			logger::debug(
				"[UnknownShoeClipping] capture stockings={} shoe={} target_feet={} cache_shoe={} cache_target={} ms={}",
				stockings.size(),
				hasShoeGeometry,
				hasTargetFeet,
				shoe == &cachedShoe,
				targetFeet == &cachedTarget,
				captureMs);

			const MeshView shoeView{
				.vertices = shoe->vertices,
				.normals = {},
				.triangles = shoe->triangles,
				.eligibleVertices = {}
			};
			const MeshView targetFeetView{
				.vertices = targetFeet->vertices,
				.normals = {},
				.triangles = targetFeet->triangles,
				.eligibleVertices = {}
			};
			const auto started = std::chrono::steady_clock::now();
			const auto plannerConfig = MakeHintPlannerConfig();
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
			std::size_t manualStaleShapes = 0;
			std::size_t fitShapes = 0;
			std::size_t fitMovedVertices = 0;
			float fitMaxPush = 0.0F;
			float fitMaxPull = 0.0F;
			float fitStrengthApplied = 0.0F;
			bool fitReduced = false;
			bool fitSkippedForPenetration = false;
			std::string reason;
			for (const auto& stocking : stockings)
			{
				const auto baseNormals = BuildSmoothNormals(
					stocking.vertices,
					stocking.triangles);
				const MeshView baseStockingView{
					.vertices = stocking.vertices,
					.normals = baseNormals,
					.triangles = stocking.triangles,
					.eligibleVertices = {}
				};
				PlanResult plan;
				const auto topology = TopologySignature(
					stocking.vertices.size(),
					stocking.triangles);
				const MaskIdentity maskIdentity{
					.profileId = snapshot.profileId,
					.stockingKey = snapshot.stockingKey,
					.shoeKey = snapshot.shoeKey,
					.shapeName = stocking.shapeName,
					.topology = topology,
					.subdivision = 1
				};
				const auto maskLookup = maskStore.Find(
					maskIdentity,
					stocking.triangles.size());
				const bool hasManualMask =
					maskLookup.record != nullptr &&
					!maskLookup.topologyMismatch;
				bool manualSubdivision =
					hasManualMask &&
					maskLookup.record->identity.subdivision == 2;
				std::vector<std::uint32_t> manualHidden;
				std::size_t manualHiddenCount = 0;
				std::size_t manualRestoredCount = 0;
				bool manualStale = false;
				if (manualSubdivision)
				{
					std::vector<std::uint32_t> protectedParents;
					if (maskLookup.record->refinedParents.empty())
					{
						manualHidden =
							MeshSubdivision::
								CollapseChildRangesToParents(
									maskLookup.record->hidden,
									stocking.triangles.size(),
									false);
						protectedParents =
							MeshSubdivision::
								CollapseChildRangesToParents(
									maskLookup.record->keepVisible,
									stocking.triangles.size(),
									false);
					}
					else
					{
						MeshSubdivision::TopologyResult layout;
						std::string layoutReason;
						if (MeshSubdivision::
								BuildAdaptiveMidpointTopology(
									static_cast<std::uint32_t>(
										stocking.vertices.size()),
									stocking.triangles,
									maskLookup.record->refinedParents,
									layout,
									layoutReason))
						{
							manualHidden =
								MeshSubdivision::
									CollapseMappedChildRangesToParents(
										maskLookup.record->hidden,
										layout.parentTriangle,
										stocking.triangles.size(),
										false);
							protectedParents =
								MeshSubdivision::
									CollapseMappedChildRangesToParents(
										maskLookup.record->keepVisible,
										layout.parentTriangle,
										stocking.triangles.size(),
										false);
						}
						else
						{
							manualSubdivision = false;
							manualStale = true;
							logger::warn(
								"[UnknownShoeClipping] subdivision mask layout fallback shape='{}' reason={}",
								stocking.shapeName,
								layoutReason);
						}
					}
					for (const auto parent : protectedParents)
					{
						std::erase(manualHidden, parent);
					}
					manualHiddenCount =
						maskLookup.record->hidden.size();
					manualRestoredCount =
						maskLookup.record->keepVisible.size();
				}
				else
				{
					const auto mergedMask = MergeManualClipMask(
						stocking.triangles.size(),
						{},
						maskLookup);
					manualHidden = mergedMask.hiddenTriangles;
					manualHiddenCount = mergedMask.manualHidden;
					manualRestoredCount = mergedMask.manualRestored;
					manualStale = mergedMask.stale;
				}
				manualHiddenTriangles += manualHiddenCount;
				manualKeptTriangles += manualRestoredCount;
				if (manualStale)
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
								"manual_mask";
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

				ShapeFit::ShapeFitResult fitResult;
				bool fitApplied = false;
				bool fitRejectedForPenetration = false;
				if (hasTargetFeet && fitRequested)
				{
					constexpr std::array<float, 5> kFitScales{
						1.0F,
						0.75F,
						0.50F,
						0.25F,
						0.0F
					};
					for (const auto scale : kFitScales)
					{
						const auto strength =
							static_cast<float>(shapeFitStrength) *
							scale / 100.0F;
						if (strength <= 0.0F)
						{
							break;
						}
						ShapeFit::ShapeFitConfig shapeFitConfig;
						shapeFitConfig.strength = strength;
						shapeFitConfig.maxBindDistance = 4.0F;
						shapeFitConfig.gridCellSize = 2.0F;
						shapeFitConfig.targetClearance = 0.10F;
						shapeFitConfig.maxPush = 1.2F;
						shapeFitConfig.maxPull = 0.8F;
						shapeFitConfig.ankleFadeStart = 0.0F;
						shapeFitConfig.ankleFadeEnd = 4.0F;
						shapeFitConfig.minimumNormalDot = 0.05F;
						shapeFitConfig.maximumEdgeStretch = 2.5F;
						shapeFitConfig.smoothingIterations = 1;
						auto candidate = ShapeFit::PlanShapeFit(
							baseStockingView,
							targetFeetView,
							shapeFitConfig);
						if (candidate.status !=
						    ShapeFit::ShapeFitStatus::planned)
						{
							fitResult = std::move(candidate);
							continue;
						}
						if (hasShoeGeometry)
						{
							const MeshView fittedView{
								.vertices = candidate.vertices,
								.normals = candidate.normals,
								.triangles = stocking.triangles,
								.eligibleVertices = visibleVertices
							};
							const auto penetrations =
								CountShapeFitShoePenetrations(
									baseStockingView,
									fittedView,
									shoeView,
									plannerConfig);
							if (penetrations != 0)
							{
								fitResult = std::move(candidate);
								fitRejectedForPenetration = true;
								continue;
							}
						}
						fitResult = std::move(candidate);
						fitApplied = true;
						fitReduced =
							fitReduced ||
							strength + 1.0e-6F <
								static_cast<float>(
									shapeFitStrength) /
									100.0F;
						fitStrengthApplied = strength * 100.0F;
						break;
					}
				}
				if (!fitApplied && fitRejectedForPenetration)
				{
					fitSkippedForPenetration = true;
				}
				std::vector<Vec3> combinedVertices;
				if (fitApplied)
				{
					combinedVertices = fitResult.vertices;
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
						ShapeFit::StatusName(fitResult.status),
						fitResult.reason,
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
						clippingPlanned,
						manualSubdivision ?
							maskLookup.record :
							nullptr,
						reason))
				{
					RestoreApplied("partial_apply_failure");
					SetStatus(std::format(
						"skipped: apply failed shape='{}' ({})",
						stocking.shapeName,
						reason));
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
						fitResult.stats.maxPushObserved);
					fitMaxPull = std::max(
						fitMaxPull,
						fitResult.stats.maxPullObserved);
				}
			}
			const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now() - started);
			const auto shapeFitState =
				fitShapes != 0 ?
				(fitReduced ?
						ShapeFitState::reduced :
						ShapeFitState::applied) :
				(fitSkippedForPenetration ?
						ShapeFitState::skippedForPenetration :
						(fitRequested ?
								(hasTargetFeet ?
										ShapeFitState::noSafeVertices :
										ShapeFitState::missingFeet) :
								ShapeFitState::disabled));
			const auto clippingState =
				!clippingRequested ?
				ClippingState::disabled :
				(hiddenTriangles != 0 ?
						ClippingState::applied :
						ClippingState::noCandidate);
			if (plannedShapes == 0)
			{
				SetStatus(std::format(
					"idle: no shape-fit or clipping candidate in {} stocking shapes",
					stockings.size()),
					shapeFitState,
					clippingState);
				return;
			}
			auto appliedStatus = std::format(
				"applied: mode=manual shapes={}/{} shoe='{}' hidden={} covered={} safe={} surface_direct={} surface_edge={} toe_direct={} toe_edge={} toe_extended={} envelope_extended={} surface_extended={} surface_seed_components={} surface_seed_vertices={} surface_cap_hits={} island_cleanup={} islands={} bridge_islands={} manual_hidden={} manual_kept={} manual_stale={} shape_fit={} fit_shapes={} fit_moved={} fit_max_push={:.3f} fit_max_pull={:.3f} fit_strength_applied={:.1f} surface_strength={} toe_strength={} surface_curve={} shape_fit_strength={} capture_ms={} plan_ms={} manual_reapply_ms={} morph_deferred={}",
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
				manualStaleShapes,
				fitRequested && hasTargetFeet ? "on" : "off",
				fitShapes,
				fitMovedVertices,
				fitMaxPush,
				fitMaxPull,
				fitStrengthApplied,
				surfaceStrength,
				toeStrength,
				static_cast<std::uint32_t>(surfaceCurveVersion),
				shapeFitStrength,
				captureMs,
				elapsed.count(),
				elapsed.count(),
				0);
			SetAppliedStatus(
				std::move(appliedStatus),
				shapeFitState,
				clippingState,
				fitShapes != 0,
				hiddenTriangles != 0,
				fitReduced,
				fitSkippedForPenetration,
				fitMovedVertices,
				hiddenTriangles,
				surfaceDirectTriangles,
				surfaceEdgeTriangles,
				toeDirectTriangles,
				toeEdgeTriangles,
				islandCleanupTriangles,
				bridgeCleanupTriangles,
				manualHiddenTriangles,
				manualKeptTriangles);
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
			const bool a_updateIndices,
			const ClipMaskRecord* a_manualRecord,
			std::string& a_reason)
		{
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
			active.push_back(std::move(applied));
			a_stocking.skin->skinPartition = copiedPointer;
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
		const int a_fitStrength)
	{
		const auto fitStrength = std::clamp(a_fitStrength, 0, 100);
		const auto effectiveFitShape = a_fitShape && fitStrength > 0;
		bool changed = false;
		changed |=
			m_impl->shapeFit.exchange(effectiveFitShape) != effectiveFitShape;
		changed |=
			m_impl->shapeFitStrength.exchange(fitStrength) != fitStrength;
		if (changed)
		{
			RequestEvaluation("shape_fit_tuning_changed");
		}
	}

	auto Runtime::GetStatus() const -> RuntimeStatus
	{
		std::scoped_lock lock{ m_impl->statusMutex };
		return m_impl->publishedStatus;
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
		if (result.succeeded)
		{
			result.session = m_impl->painterSession;
		}
		return result;
	}

	void Runtime::RequestMaskPainterGeometryRefresh(
		const std::uint64_t a_sessionRequestId)
	{
		if (a_sessionRequestId == 0 ||
		    m_impl->painterGeometryRefreshQueued.exchange(true))
		{
			return;
		}
		{
			std::scoped_lock lock{ m_impl->painterMutex };
			if (m_impl->painterLoadCompleted != a_sessionRequestId ||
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
		tasks->AddTask([this, a_sessionRequestId]() {
			m_impl->RefreshMaskPainterGeometryMain(
				a_sessionRequestId);
			m_impl->painterGeometryRefreshQueued.store(false);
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
		RequestEvaluation("mask_painter_closed");
	}

	void Runtime::SetMorphPreviewActive(const bool a_active)
	{
		const auto previous =
			m_impl->morphPreviewActive.exchange(a_active);
		if (previous && !a_active)
		{
			RequestEvaluation("morph_preview_end");
		}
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
		if (a_reason == "equip")
		{
			m_impl->geometryCacheRefresh.store(true);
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
		m_impl->PurgeRetired();
		m_impl->RestoreApplied(a_reason);
		m_impl->SetStatus("idle: restored");
	}

	void Runtime::OnDisable(const std::string_view a_reason)
	{
		RestoreNow(a_reason);
	}
}
