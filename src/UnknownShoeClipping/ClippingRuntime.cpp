#include "pch.h"

#include "UnknownShoeClipping/ClippingRuntime.h"
#include "UnknownShoeClipping/ClipPlanner.h"
#include "CosAdaptive.h"

#include <d3d11.h>

#include <array>
#include <memory>
#include <optional>
#include <span>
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
		constexpr int kClippingStrengthBase = 50;
		constexpr float kBaseOverflowDistance = 2.5F;
		constexpr std::uint32_t kBaseToeOverflowRings = 12;
		constexpr std::uint32_t kBaseSurfaceOverflowRings = 64;
		constexpr float kIslandCleanupDistance = 2.5F;
		constexpr std::uint32_t kMaxIslandCleanupTriangles = 512;

		[[nodiscard]] auto ClampClippingStrength(const int a_strength) -> int
		{
			return std::clamp(
				a_strength,
				kUnknownShoeClippingStrengthMin,
				kUnknownShoeClippingStrengthMax);
		}

		[[nodiscard]] auto ScaleOverflowDistance(
			const int a_strength,
			const float a_baseDistance) -> float
		{
			return a_baseDistance *
			       static_cast<float>(ClampClippingStrength(a_strength)) /
			       static_cast<float>(kClippingStrengthBase);
		}

		[[nodiscard]] auto ScaleOverflowRings(
			const int a_strength,
			const std::uint32_t a_baseRings) -> std::uint32_t
		{
			const auto strength = static_cast<std::uint32_t>(
				ClampClippingStrength(a_strength));
			return (a_baseRings * strength + 25U) / 50U;
		}

		struct CapturedGeometry
		{
			std::vector<Vec3> vertices;
			std::vector<std::array<std::uint32_t, 3>> triangles;
			RE::NiPointer<RE::BSGeometry> geometry;
			RE::NiPointer<RE::NiSkinInstance> skin;
			RE::NiPointer<RE::NiSkinPartition> partition;
			std::string shapeName;
		};

		struct ActivePartition
		{
			RE::NiPointer<RE::BSGeometry> geometry;
			RE::NiPointer<RE::NiSkinInstance> skin;
			RE::NiPointer<RE::NiSkinPartition> original;
			RE::NiPointer<RE::NiSkinPartition> ours;
			std::string shapeName;
			std::size_t hiddenTriangles{};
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
			const bool a_isShoe,
			CapturedGeometry& a_out,
			std::string& a_reason)
		{
			if (a_geometry == nullptr)
			{
				a_reason = "shape_null";
				return false;
			}
			if (a_isShoe)
			{
				std::string_view materialReason;
				if (!IsOpaqueLightingShape(a_geometry, materialReason))
				{
					a_reason = std::string{ materialReason };
					return false;
				}
			}
			else if (!HasLightingShader(a_geometry))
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
				a_isShoe,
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
							false,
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
							true,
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

		bool UploadIndexBufferLocked(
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

		bool SameIndexLayout(
			RE::NiSkinPartition* a_lhs,
			RE::NiSkinPartition* a_rhs)
		{
			if (a_lhs == nullptr ||
			    a_rhs == nullptr ||
			    a_lhs->numPartitions != a_rhs->numPartitions)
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
				    lhs.buffData == nullptr ||
				    rhs.buffData == nullptr ||
				    lhs.buffData->rawIndexData == nullptr ||
				    rhs.buffData->rawIndexData == nullptr)
				{
					return false;
				}
			}
			return true;
		}

		bool IndicesMatch(
			RE::NiSkinPartition* a_actual,
			RE::NiSkinPartition* a_expected)
		{
			if (!SameIndexLayout(a_actual, a_expected))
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
			}
			return true;
		}

		enum class AdoptedRestore
		{
			notDerived,
			restored,
			failed
		};

		AdoptedRestore RestoreAdoptedPartition(
			RE::NiSkinPartition* a_current,
			RE::NiSkinPartition* a_original,
			RE::NiSkinPartition* a_ours)
		{
			if (!SameIndexLayout(a_current, a_original) ||
			    !SameIndexLayout(a_current, a_ours))
			{
				return AdoptedRestore::notDerived;
			}
			if (IndicesMatch(a_current, a_original))
			{
				return AdoptedRestore::restored;
			}
			if (!IndicesMatch(a_current, a_ours))
			{
				return AdoptedRestore::notDerived;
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
				const auto bytes = static_cast<std::uint32_t>(
					current.triangles * 3U * sizeof(std::uint16_t));
				std::memcpy(
					current.buffData->rawIndexData,
					original.buffData->rawIndexData,
					bytes);
				if (!UploadIndexBufferLocked(
						current.buffData->indexBuffer,
						current.buffData->rawIndexData,
						bytes))
				{
					return AdoptedRestore::failed;
				}
			}
			return AdoptedRestore::restored;
		}

		class EventSink final :
			public RE::BSTEventSink<RE::TESEquipEvent>,
			public RE::BSTEventSink<SKSE::NiNodeUpdateEvent>,
			public RE::BSTEventSink<RE::MenuOpenCloseEvent>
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
				if (auto* source = SKSE::GetNiNodeUpdateEventSource();
					source != nullptr)
				{
					source->AddEventSink(this);
				}
				if (auto* ui = RE::UI::GetSingleton(); ui != nullptr)
				{
					ui->AddEventSink<RE::MenuOpenCloseEvent>(this);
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

			RE::BSEventNotifyControl ProcessEvent(
				const SKSE::NiNodeUpdateEvent* a_event,
				RE::BSTEventSource<SKSE::NiNodeUpdateEvent>*) override
			{
				if (a_event == nullptr)
				{
					return RE::BSEventNotifyControl::kContinue;
				}
				if (a_event->reference != nullptr &&
				    a_event->reference->IsPlayerRef())
				{
					Runtime::GetSingleton().RequestEvaluation("node_update");
				}
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(
				const RE::MenuOpenCloseEvent* a_event,
				RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (a_event == nullptr || a_event->opening)
				{
					return RE::BSEventNotifyControl::kContinue;
				}
				static const std::unordered_set<std::string_view> menus{
					"InventoryMenu",
					"ContainerMenu",
					"MagicMenu",
					"FavoritesMenu",
					"RaceSex Menu"
				};
				if (menus.contains(a_event->menuName.c_str()))
				{
					Runtime::GetSingleton().RequestEvaluation("menu_close");
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	struct Runtime::Impl
	{
		std::atomic_bool ready{ false };
		std::atomic_bool taskQueued{ false };
		std::atomic<int> surfaceStrength{ kUnknownShoeClippingStrengthDefault };
		std::atomic<int> toeStrength{ kUnknownShoeClippingStrengthDefault };
		std::atomic_bool islandCleanup{ true };
		std::mutex requestMutex;
		std::string requestReason;
		std::vector<ActivePartition> active;
		std::vector<
			std::pair<
				std::chrono::steady_clock::time_point,
				RE::NiPointer<RE::NiSkinPartition>>>
			retiredPartitions;
		std::string lastStatus;

		void Register()
		{
			if (ready.exchange(true))
			{
				return;
			}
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

		void RestoreApplied(const std::string_view a_reason)
		{
			if (active.empty())
			{
				return;
			}
			std::size_t restoredCount = 0;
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

				const auto adopted = RestoreAdoptedPartition(
					current,
					entry.original.get(),
					entry.ours.get());
				if (adopted == AdoptedRestore::restored)
				{
					++restoredCount;
					Retire(entry.ours);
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

				// Another mod rebuilt incompatible topology while this entry was
				// active. Never write our old indices into that new object.
				Retire(entry.ours);
				++abandonedCount;
				logger::warn(
					"[UnknownShoeClipping] external partition topology changed shape='{}'; restore skipped",
					entry.shapeName);
			}
			logger::info(
				"[UnknownShoeClipping] restore reason={} shapes={} restored={} retry={} abandoned={}",
				a_reason,
				active.size(),
				restoredCount,
				retryCount,
				abandonedCount);
			active = std::move(remaining);
		}

		void SetStatus(std::string a_status)
		{
			if (a_status == lastStatus)
			{
				return;
			}
			lastStatus = std::move(a_status);
			logger::info("[UnknownShoeClipping] {}", lastStatus);
		}

		void EvaluateMain()
		{
			PurgeRetired();
			const auto settings = Manager::GetSingleton().GetSettings();
			if (!settings.clippingExperiment ||
			    settings.safeUninstallMode ||
			    !settings.builtInData)
			{
				RestoreApplied("feature_disabled");
				SetStatus("idle: feature disabled");
				return;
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
				SetStatus("idle: no verified Cos stocking or opaque shoe equipped");
				return;
			}

			// Rebuild from the pristine partition every time so Morph updates can
			// change the geometry without compounding previous index edits.
			RestoreApplied("recompute");

			auto stockings = CaptureAllStockingGeometries(
				stockingObject->partClone.get());
			if (stockings.empty())
			{
				SetStatus("skipped: no capturable verified stocking shapes");
				return;
			}
			std::string reason;
			CapturedGeometry shoe;
			if (!CaptureAllShoeGeometries(
					feet.partClone.get(),
					shoe,
					reason))
			{
				SetStatus(std::format(
					"skipped: shoe capture failed ({})",
					reason));
				return;
			}

			const MeshView shoeView{
				.vertices = shoe.vertices,
				.normals = {},
				.triangles = shoe.triangles,
				.eligibleVertices = {}
			};
			const auto started = std::chrono::steady_clock::now();
			const auto surfaceStrength =
				ClampClippingStrength(this->surfaceStrength.load());
			const auto toeStrength =
				ClampClippingStrength(this->toeStrength.load());
			const auto islandCleanup = this->islandCleanup.load();
			PlannerConfig plannerConfig;
			plannerConfig.toeRegionDepth = 3.5F;
			plannerConfig.toeCoverDistance = 1.5F;
			plannerConfig.toeMinimumNormalAlignment = 0.35F;
			plannerConfig.relaxToeBoundary = true;
			plannerConfig.toeOverflowDistance =
				ScaleOverflowDistance(toeStrength, kBaseOverflowDistance);
			plannerConfig.toeOverflowMargin =
				ScaleOverflowDistance(toeStrength, kBaseOverflowDistance);
			plannerConfig.toeOverflowRings =
				ScaleOverflowRings(toeStrength, kBaseToeOverflowRings);
			plannerConfig.surfaceOverflowDistance =
				ScaleOverflowDistance(surfaceStrength, kBaseOverflowDistance);
			plannerConfig.surfaceOverflowRings =
				ScaleOverflowRings(surfaceStrength, kBaseSurfaceOverflowRings);
			plannerConfig.islandCleanupDistance =
				islandCleanup ?
				kIslandCleanupDistance :
				0.0F;
			plannerConfig.maxIslandCleanupTriangles =
				islandCleanup ?
				kMaxIslandCleanupTriangles :
				0;
			std::size_t plannedShapes = 0;
			std::size_t hiddenTriangles = 0;
			std::size_t coveredVertices = 0;
			std::size_t safeCoveredVertices = 0;
			std::size_t toeExtendedVertices = 0;
			std::size_t envelopeExtendedVertices = 0;
			std::size_t surfaceExtendedVertices = 0;
			std::size_t islandCleanupTriangles = 0;
			for (const auto& stocking : stockings)
			{
				auto normals = BuildSmoothNormals(
					stocking.vertices,
					stocking.triangles);
				const MeshView stockingView{
					.vertices = stocking.vertices,
					.normals = normals,
					.triangles = stocking.triangles,
					.eligibleVertices = {}
				};
				const auto plan =
					PlanClipping(stockingView, shoeView, plannerConfig);
				if (plan.status != PlanStatus::planned)
				{
					logger::debug(
						"[UnknownShoeClipping] shape='{}' skipped status={} reason={} covered={} safe={} toe_extended={} envelope_extended={} surface_extended={} triangles={} shoe_triangles={}",
						stocking.shapeName,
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
				if (!ApplyPlan(stocking, plan, reason))
				{
					RestoreApplied("partial_apply_failure");
					SetStatus(std::format(
						"skipped: apply failed shape='{}' ({})",
						stocking.shapeName,
						reason));
					return;
				}
				++plannedShapes;
				hiddenTriangles += plan.hiddenTriangles.size();
				coveredVertices += plan.stats.coveredVertices;
				safeCoveredVertices += plan.stats.safeCoveredVertices;
				toeExtendedVertices += plan.stats.toeExtendedVertices;
				envelopeExtendedVertices += plan.stats.envelopeExtendedVertices;
				surfaceExtendedVertices += plan.stats.surfaceExtendedVertices;
				islandCleanupTriangles += plan.stats.islandCleanupTriangles;
			}
			const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now() - started);
			if (plannedShapes == 0)
			{
				SetStatus(std::format(
					"idle: no clipping candidate in {} stocking shapes",
					stockings.size()));
				return;
			}
			SetStatus(std::format(
				"applied: shapes={}/{} shoe='{}' hidden={} covered={} safe={} toe_extended={} envelope_extended={} surface_extended={} island_cleanup={} islands={} surface_strength={} toe_strength={} plan_ms={}",
				plannedShapes,
				stockings.size(),
				shoe.shapeName,
				hiddenTriangles,
				coveredVertices,
				safeCoveredVertices,
				toeExtendedVertices,
				envelopeExtendedVertices,
				surfaceExtendedVertices,
				islandCleanup ? "on" : "off",
				islandCleanupTriangles,
				surfaceStrength,
				toeStrength,
				elapsed.count()));
		}

		bool ApplyPlan(
			const CapturedGeometry& a_stocking,
			const PlanResult& a_plan,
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
			    copyPart.buffData == sourcePart.buffData ||
			    copyPart.buffData->rawIndexData == sourcePart.buffData->rawIndexData ||
			    copyPart.buffData->indexBuffer == sourcePart.buffData->indexBuffer)
			{
				a_reason = "deep_copy_shares_index_storage";
				return false;
			}
			if (copyPart.triangles != a_plan.culledIndices.size() / 3U ||
			    a_plan.culledIndices.size() % 3U != 0)
			{
				a_reason = "index_count_changed";
				return false;
			}
			std::vector<std::uint16_t> narrowIndices;
			if (!ConvertIndicesToUint16(
					a_plan.culledIndices,
					narrowIndices) ||
			    narrowIndices.size() !=
				    static_cast<std::size_t>(copyPart.triangles) * 3U)
			{
				a_reason = "index_exceeds_uint16";
				return false;
			}

			std::memcpy(
				copyPart.buffData->rawIndexData,
				narrowIndices.data(),
				narrowIndices.size() * sizeof(std::uint16_t));

			RendererLock lock;
			if (!lock)
			{
				a_reason = "renderer_lock_unavailable";
				return false;
			}
			if (!UploadIndexBufferLocked(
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

			ActivePartition applied;
			applied.geometry = a_stocking.geometry;
			applied.skin = a_stocking.skin;
			applied.original = a_stocking.partition;
			applied.ours = copiedPointer;
			applied.shapeName = a_stocking.shapeName;
			applied.hiddenTriangles = a_plan.hiddenTriangles.size();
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
		const bool a_islandCleanup)
	{
		const auto surface = ClampClippingStrength(a_surfaceStrength);
		const auto toe = ClampClippingStrength(a_toeStrength);
		bool changed = false;
		changed |= m_impl->surfaceStrength.exchange(surface) != surface;
		changed |= m_impl->toeStrength.exchange(toe) != toe;
		changed |= m_impl->islandCleanup.exchange(a_islandCleanup) != a_islandCleanup;
		if (changed)
		{
			RequestEvaluation("shoe_tuning_changed");
		}
	}

	void Runtime::RequestEvaluation(const std::string_view a_reason)
	{
		if (!m_impl->ready.load())
		{
			return;
		}
		{
			std::scoped_lock lock{ m_impl->requestMutex };
			m_impl->requestReason = std::string{ a_reason };
		}
		if (m_impl->taskQueued.exchange(true))
		{
			return;
		}
		auto* tasks = SKSE::GetTaskInterface();
		if (tasks == nullptr)
		{
			m_impl->taskQueued.store(false);
			return;
		}
		tasks->AddTask([impl = m_impl.get()]() {
			impl->taskQueued.store(false);
			std::string reason;
			{
				std::scoped_lock lock{ impl->requestMutex };
				reason = impl->requestReason;
			}
			logger::debug(
				"[UnknownShoeClipping] evaluation reason={}",
				reason);
			impl->EvaluateMain();
		});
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
