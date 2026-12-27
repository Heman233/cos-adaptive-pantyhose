#include "UnknownShoeShapeFit/ShapeFitPlanner.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <ranges>
#include <unordered_map>
#include <vector>

namespace CosAdaptive::ShapeFit
{
	namespace
	{
		constexpr float kEpsilon = 1.0e-8F;
		constexpr std::size_t kMaximumGridCellsPerTriangle = 4096;

		[[nodiscard]] Vec3 Add(const Vec3 a_lhs, const Vec3 a_rhs) noexcept
		{
			return {
				a_lhs.x + a_rhs.x,
				a_lhs.y + a_rhs.y,
				a_lhs.z + a_rhs.z
			};
		}

		[[nodiscard]] Vec3 Subtract(const Vec3 a_lhs, const Vec3 a_rhs) noexcept
		{
			return {
				a_lhs.x - a_rhs.x,
				a_lhs.y - a_rhs.y,
				a_lhs.z - a_rhs.z
			};
		}

		[[nodiscard]] Vec3 Scale(const Vec3 a_value, const float a_scale) noexcept
		{
			return {
				a_value.x * a_scale,
				a_value.y * a_scale,
				a_value.z * a_scale
			};
		}

		[[nodiscard]] float Dot(const Vec3 a_lhs, const Vec3 a_rhs) noexcept
		{
			return a_lhs.x * a_rhs.x +
			       a_lhs.y * a_rhs.y +
			       a_lhs.z * a_rhs.z;
		}

		[[nodiscard]] Vec3 Cross(const Vec3 a_lhs, const Vec3 a_rhs) noexcept
		{
			return {
				a_lhs.y * a_rhs.z - a_lhs.z * a_rhs.y,
				a_lhs.z * a_rhs.x - a_lhs.x * a_rhs.z,
				a_lhs.x * a_rhs.y - a_lhs.y * a_rhs.x
			};
		}

		[[nodiscard]] float Length(const Vec3 a_value) noexcept
		{
			return std::sqrt(Dot(a_value, a_value));
		}

		[[nodiscard]] bool Finite(const Vec3 a_value) noexcept
		{
			return std::isfinite(a_value.x) &&
			       std::isfinite(a_value.y) &&
			       std::isfinite(a_value.z);
		}

		[[nodiscard]] float Saturate(const float a_value) noexcept
		{
			return std::clamp(a_value, 0.0F, 1.0F);
		}

		[[nodiscard]] float SmoothStep(const float a_value) noexcept
		{
			const float value = Saturate(a_value);
			return value * value * (3.0F - 2.0F * value);
		}

		[[nodiscard]] int SideOf(const float a_x) noexcept
		{
			if (a_x < -kEpsilon)
			{
				return -1;
			}
			if (a_x > kEpsilon)
			{
				return 1;
			}
			return 0;
		}

		[[nodiscard]] Vec3 ClosestPointOnTriangle(
			const Vec3 a_point,
			const Vec3 a_a,
			const Vec3 a_b,
			const Vec3 a_c) noexcept
		{
			const Vec3 ab = Subtract(a_b, a_a);
			const Vec3 ac = Subtract(a_c, a_a);
			const Vec3 ap = Subtract(a_point, a_a);
			const float d1 = Dot(ab, ap);
			const float d2 = Dot(ac, ap);
			if (d1 <= 0.0F && d2 <= 0.0F)
			{
				return a_a;
			}

			const Vec3 bp = Subtract(a_point, a_b);
			const float d3 = Dot(ab, bp);
			const float d4 = Dot(ac, bp);
			if (d3 >= 0.0F && d4 <= d3)
			{
				return a_b;
			}

			const float vc = d1 * d4 - d3 * d2;
			if (vc <= 0.0F && d1 >= 0.0F && d3 <= 0.0F)
			{
				const float fraction = d1 / (d1 - d3);
				return Add(a_a, Scale(ab, fraction));
			}

			const Vec3 cp = Subtract(a_point, a_c);
			const float d5 = Dot(ab, cp);
			const float d6 = Dot(ac, cp);
			if (d6 >= 0.0F && d5 <= d6)
			{
				return a_c;
			}

			const float vb = d5 * d2 - d1 * d6;
			if (vb <= 0.0F && d2 >= 0.0F && d6 <= 0.0F)
			{
				const float fraction = d2 / (d2 - d6);
				return Add(a_a, Scale(ac, fraction));
			}

			const float va = d3 * d6 - d5 * d4;
			if (va <= 0.0F &&
			    (d4 - d3) >= 0.0F &&
			    (d5 - d6) >= 0.0F)
			{
				const float denominator = (d4 - d3) + (d5 - d6);
				if (denominator > kEpsilon)
				{
					const float fraction = (d4 - d3) / denominator;
					const Vec3 bc = Subtract(a_c, a_b);
					return Add(a_b, Scale(bc, fraction));
				}
			}

			const float denominator = va + vb + vc;
			if (denominator <= kEpsilon)
			{
				return a_a;
			}
			const float inverse = 1.0F / denominator;
			const float v = vb * inverse;
			const float w = vc * inverse;
			return Add(a_a, Add(Scale(ab, v), Scale(ac, w)));
		}

		struct TriangleSurface
		{
			std::uint32_t a{};
			std::uint32_t b{};
			std::uint32_t c{};
			Vec3 normal{};
		};

		struct Cell
		{
			std::int32_t x{};
			std::int32_t y{};
			std::int32_t z{};

			[[nodiscard]] bool operator==(const Cell&) const noexcept = default;
		};

		struct CellHash
		{
			[[nodiscard]] std::size_t operator()(const Cell& a_cell) const noexcept
			{
				std::size_t result = static_cast<std::uint32_t>(a_cell.x);
				result = result * 0x9E3779B185EBCA87ULL ^
				         static_cast<std::uint32_t>(a_cell.y);
				result = result * 0xC2B2AE3D27D4EB4FULL ^
				         static_cast<std::uint32_t>(a_cell.z);
				return result;
			}
		};

		struct SurfaceGrid
		{
			std::vector<TriangleSurface> triangles;
			std::unordered_map<Cell, std::vector<std::uint32_t>, CellHash> cells;
			float topZ{ std::numeric_limits<float>::lowest() };
			float cellSize{ 1.0F };
		};

		[[nodiscard]] Cell CellFor(const Vec3 a_point, const float a_cellSize) noexcept
		{
			return {
				static_cast<std::int32_t>(std::floor(a_point.x / a_cellSize)),
				static_cast<std::int32_t>(std::floor(a_point.y / a_cellSize)),
				static_cast<std::int32_t>(std::floor(a_point.z / a_cellSize))
			};
		}

		bool ValidateMesh(
			const MeshView& a_mesh,
			const std::string_view a_name,
			std::string& a_reason)
		{
			if (a_mesh.vertices.empty() || a_mesh.triangles.empty())
			{
				a_reason = a_name == "stocking" ?
					"stocking_mesh_empty" :
					"target_mesh_empty";
				return false;
			}
			if (!a_mesh.eligibleVertices.empty() &&
			    a_mesh.eligibleVertices.size() != a_mesh.vertices.size())
			{
				a_reason = "eligible_vertex_mask_size_mismatch";
				return false;
			}
			for (const auto& vertex : a_mesh.vertices)
			{
				if (!Finite(vertex))
				{
					a_reason = "non_finite_vertex";
					return false;
				}
			}
			for (const auto& triangle : a_mesh.triangles)
			{
				if (triangle[0] >= a_mesh.vertices.size() ||
				    triangle[1] >= a_mesh.vertices.size() ||
				    triangle[2] >= a_mesh.vertices.size())
				{
					a_reason = "triangle_index_out_of_range";
					return false;
				}
			}
			return true;
		}

		bool ValidateConfig(
			const ShapeFitConfig& a_config,
			std::string& a_reason)
		{
			const auto finite = [](const float a_value) {
				return std::isfinite(a_value);
			};
			if (!finite(a_config.strength) ||
			    a_config.strength < 0.0F ||
			    a_config.strength > 1.0F ||
			    !finite(a_config.maxBindDistance) ||
			    a_config.maxBindDistance <= 0.0F ||
			    !finite(a_config.gridCellSize) ||
			    a_config.gridCellSize < 0.25F ||
			    !finite(a_config.targetClearance) ||
			    a_config.targetClearance < 0.0F ||
			    !finite(a_config.maxPush) ||
			    a_config.maxPush < 0.0F ||
			    !finite(a_config.maxPull) ||
			    a_config.maxPull < 0.0F ||
			    !finite(a_config.ankleFadeStart) ||
			    !finite(a_config.ankleFadeEnd) ||
			    a_config.ankleFadeEnd <= a_config.ankleFadeStart ||
			    !finite(a_config.minimumNormalDot) ||
			    a_config.minimumNormalDot < -1.0F ||
			    a_config.minimumNormalDot > 1.0F ||
			    !finite(a_config.maximumEdgeStretch) ||
			    a_config.maximumEdgeStretch <= 1.0F ||
			    a_config.smoothingIterations > 4U)
			{
				a_reason = "invalid_shape_fit_config";
				return false;
			}
			return true;
		}

		bool BuildSurfaces(
			const MeshView& a_target,
			const ShapeFitConfig& a_config,
			std::array<SurfaceGrid, 2>& a_surfaces,
			std::string& a_reason)
		{
			std::array<Vec3, 2> centers{};
			std::array<std::size_t, 2> centerCounts{};
			for (const auto& vertex : a_target.vertices)
			{
				const int side = SideOf(vertex.x);
				if (side == 0)
				{
					continue;
				}
				const auto index = static_cast<std::size_t>(side < 0 ? 0 : 1);
				centers[index] = Add(centers[index], vertex);
				++centerCounts[index];
				a_surfaces[index].topZ =
					std::max(a_surfaces[index].topZ, vertex.z);
			}
			for (std::size_t index = 0; index < centers.size(); ++index)
			{
				if (centerCounts[index] != 0)
				{
					centers[index] = Scale(
						centers[index],
						1.0F / static_cast<float>(centerCounts[index]));
				}
			}

			struct RawTriangle
			{
				TriangleSurface surface;
				Vec3 centroid;
				Vec3 minimum;
				Vec3 maximum;
			};
			std::array<std::vector<RawTriangle>, 2> rawBySide;
			for (const auto& triangle : a_target.triangles)
			{
				const auto& a = a_target.vertices[triangle[0]];
				const auto& b = a_target.vertices[triangle[1]];
				const auto& c = a_target.vertices[triangle[2]];
				const int sideA = SideOf(a.x);
				const int sideB = SideOf(b.x);
				const int sideC = SideOf(c.x);
				if (sideA == 0 ||
				    sideA != sideB ||
				    sideA != sideC)
				{
					continue;
				}
				const Vec3 normal = Cross(Subtract(b, a), Subtract(c, a));
				const float normalLength = Length(normal);
				if (normalLength <= kEpsilon)
				{
					continue;
				}
				const auto index = static_cast<std::size_t>(sideA < 0 ? 0 : 1);
				rawBySide[index].push_back({
					{ triangle[0],
					  triangle[1],
					  triangle[2],
					  Scale(normal, 1.0F / normalLength) },
					Scale(Add(Add(a, b), c), 1.0F / 3.0F),
					{ std::min({ a.x, b.x, c.x }),
					  std::min({ a.y, b.y, c.y }),
					  std::min({ a.z, b.z, c.z }) },
					{ std::max({ a.x, b.x, c.x }),
					  std::max({ a.y, b.y, c.y }),
					  std::max({ a.z, b.z, c.z }) }
				});
			}

			for (std::size_t side = 0; side < a_surfaces.size(); ++side)
			{
				auto& surface = a_surfaces[side];
				auto& raw = rawBySide[side];
				if (raw.empty())
				{
					continue;
				}
				float orientation = 0.0F;
				for (const auto& triangle : raw)
				{
					orientation += Dot(
						triangle.surface.normal,
						Subtract(triangle.centroid, centers[side]));
				}
				if (orientation < 0.0F)
				{
					for (auto& triangle : raw)
					{
						triangle.surface.normal =
							Scale(triangle.surface.normal, -1.0F);
					}
				}
				surface.cellSize = a_config.gridCellSize;
				surface.triangles.reserve(raw.size());
				for (auto& triangle : raw)
				{
					const auto triangleIndex =
						static_cast<std::uint32_t>(surface.triangles.size());
					surface.triangles.push_back(triangle.surface);
					const std::int32_t minimumX = static_cast<std::int32_t>(
						std::floor(
							(triangle.minimum.x - a_config.maxBindDistance) /
							surface.cellSize));
					const std::int32_t maximumX = static_cast<std::int32_t>(
						std::floor(
							(triangle.maximum.x + a_config.maxBindDistance) /
							surface.cellSize));
					const std::int32_t minimumY = static_cast<std::int32_t>(
						std::floor(
							(triangle.minimum.y - a_config.maxBindDistance) /
							surface.cellSize));
					const std::int32_t maximumY = static_cast<std::int32_t>(
						std::floor(
							(triangle.maximum.y + a_config.maxBindDistance) /
							surface.cellSize));
					const std::int32_t minimumZ = static_cast<std::int32_t>(
						std::floor(
							(triangle.minimum.z - a_config.maxBindDistance) /
							surface.cellSize));
					const std::int32_t maximumZ = static_cast<std::int32_t>(
						std::floor(
							(triangle.maximum.z + a_config.maxBindDistance) /
							surface.cellSize));
					const std::size_t cells =
						static_cast<std::size_t>(
							static_cast<std::int64_t>(maximumX) - minimumX + 1) *
						static_cast<std::size_t>(
							static_cast<std::int64_t>(maximumY) - minimumY + 1) *
						static_cast<std::size_t>(
							static_cast<std::int64_t>(maximumZ) - minimumZ + 1);
					if (cells > kMaximumGridCellsPerTriangle)
					{
						a_reason = "shape_grid_exceeds_budget";
						return false;
					}
					for (std::int32_t z = minimumZ; z <= maximumZ; ++z)
					{
						for (std::int32_t y = minimumY; y <= maximumY; ++y)
						{
							for (std::int32_t x = minimumX; x <= maximumX; ++x)
							{
								surface.cells[{ x, y, z }]
									.push_back(triangleIndex);
							}
						}
					}
				}
			}
			if (rawBySide[0].empty() && rawBySide[1].empty())
			{
				a_reason = "target_has_no_left_right_surface";
				return false;
			}
			return true;
		}

		std::vector<Vec3> BuildSmoothNormals(
			const std::span<const Vec3> a_vertices,
			const std::span<const std::array<std::uint32_t, 3>> a_triangles)
		{
			std::vector<Vec3> result(a_vertices.size(), Vec3{});
			for (const auto& triangle : a_triangles)
			{
				const auto& a = a_vertices[triangle[0]];
				const auto& b = a_vertices[triangle[1]];
				const auto& c = a_vertices[triangle[2]];
				const Vec3 normal = Cross(Subtract(b, a), Subtract(c, a));
				result[triangle[0]] = Add(result[triangle[0]], normal);
				result[triangle[1]] = Add(result[triangle[1]], normal);
				result[triangle[2]] = Add(result[triangle[2]], normal);
			}
			for (auto& normal : result)
			{
				const float length = Length(normal);
				if (length > kEpsilon)
				{
					normal = Scale(normal, 1.0F / length);
				}
			}
			return result;
		}

		void BuildAdjacency(
			const MeshView& a_stocking,
			std::vector<std::vector<std::uint32_t>>& a_adjacency)
		{
			a_adjacency.assign(a_stocking.vertices.size(), {});
			for (const auto& triangle : a_stocking.triangles)
			{
				const auto addPair = [&](const std::uint32_t a, const std::uint32_t b) {
					a_adjacency[a].push_back(b);
					a_adjacency[b].push_back(a);
				};
				addPair(triangle[0], triangle[1]);
				addPair(triangle[1], triangle[2]);
				addPair(triangle[2], triangle[0]);
			}
			for (auto& neighbors : a_adjacency)
			{
				std::ranges::sort(neighbors);
				neighbors.erase(
					std::unique(neighbors.begin(), neighbors.end()),
					neighbors.end());
			}
		}

		ShapeFitResult FinishWithStatus(
			ShapeFitResult a_result,
			const ShapeFitStatus a_status,
			const std::string_view a_reason)
		{
			a_result.status = a_status;
			a_result.reason = a_reason;
			a_result.vertices.clear();
			a_result.normals.clear();
			return a_result;
		}

		struct NormalizedWeight
		{
			float foot{};
			float toe{};
			float confidence{};
			bool usable{};
		};

		[[nodiscard]] NormalizedWeight NormalizeWeight(
			const float a_foot,
			const float a_toe) noexcept
		{
			if (!std::isfinite(a_foot) || !std::isfinite(a_toe))
			{
				return {};
			}
			const float foot = std::max(a_foot, 0.0F);
			const float toe = std::max(a_toe, 0.0F);
			const float total = foot + toe;
			if (total <= kEpsilon)
			{
				return {};
			}
			return {
				foot / total,
				toe / total,
				std::min(total, 1.0F),
				true
			};
		}

		[[nodiscard]] NormalizedWeight NormalizeWeight(
			const WeightedFootView& a_mesh,
			const std::size_t a_vertex) noexcept
		{
			return NormalizeWeight(
				a_mesh.footWeights[a_vertex],
				a_mesh.toeWeights[a_vertex]);
		}

		[[nodiscard]] bool HasUsableWeights(
			const std::span<const float> a_footWeights,
			const std::span<const float> a_toeWeights,
			const std::size_t a_expectedVertices) noexcept
		{
			if (a_footWeights.size() != a_expectedVertices ||
			    a_toeWeights.size() != a_expectedVertices)
			{
				return false;
			}
			for (std::size_t index = 0; index < a_expectedVertices; ++index)
			{
				if (NormalizeWeight(
						a_footWeights[index],
						a_toeWeights[index])
						.usable)
				{
					return true;
				}
			}
			return false;
		}

		[[nodiscard]] bool WeightCompatible(
			const NormalizedWeight a_source,
			const NormalizedWeight a_target) noexcept
		{
			if (!a_source.usable || !a_target.usable)
			{
				return false;
			}
			const float dot =
				a_source.foot * a_target.foot +
				a_source.toe * a_target.toe;
			return dot >= 0.5F;
		}

		struct BarycentricPoint
		{
			Vec3 point{};
			Vec3 normal{};
			float a{ 1.0F };
			float b{};
			float c{};
		};

		[[nodiscard]] BarycentricPoint ClosestPointWithBarycentric(
			const Vec3 a_point,
			const Vec3 a_a,
			const Vec3 a_b,
			const Vec3 a_c,
			const Vec3 a_normal) noexcept
		{
			const Vec3 ab = Subtract(a_b, a_a);
			const Vec3 ac = Subtract(a_c, a_a);
			const float abab = Dot(ab, ab);
			const float acac = Dot(ac, ac);
			const float abac = Dot(ab, ac);
			const float denominator = abab * acac - abac * abac;
			if (denominator <= kEpsilon)
			{
				const float distanceA = Dot(
					Subtract(a_point, a_a),
					Subtract(a_point, a_a));
				const float distanceB = Dot(
					Subtract(a_point, a_b),
					Subtract(a_point, a_b));
				const float distanceC = Dot(
					Subtract(a_point, a_c),
					Subtract(a_point, a_c));
				if (distanceA <= distanceB && distanceA <= distanceC)
				{
					return { a_a, a_normal, 1.0F, 0.0F, 0.0F };
				}
				if (distanceB <= distanceC)
				{
					return { a_b, a_normal, 0.0F, 1.0F, 0.0F };
				}
				return { a_c, a_normal, 0.0F, 0.0F, 1.0F };
			}

			const Vec3 ap = Subtract(a_point, a_a);
			const float d1 = Dot(ab, ap);
			const float d2 = Dot(ac, ap);
			if (d1 <= 0.0F && d2 <= 0.0F)
			{
				return { a_a, a_normal, 1.0F, 0.0F, 0.0F };
			}

			const Vec3 bp = Subtract(a_point, a_b);
			const float d3 = Dot(ab, bp);
			const float d4 = Dot(ac, bp);
			if (d3 >= 0.0F && d4 <= d3)
			{
				return { a_b, a_normal, 0.0F, 1.0F, 0.0F };
			}

			const float vc = d1 * d4 - d3 * d2;
			if (vc <= 0.0F && d1 >= 0.0F && d3 <= 0.0F)
			{
				const float fraction = d1 / (d1 - d3);
				return {
					Add(a_a, Scale(ab, fraction)),
					a_normal,
					1.0F - fraction,
					fraction,
					0.0F
				};
			}

			const Vec3 cp = Subtract(a_point, a_c);
			const float d5 = Dot(ab, cp);
			const float d6 = Dot(ac, cp);
			if (d6 >= 0.0F && d5 <= d6)
			{
				return { a_c, a_normal, 0.0F, 0.0F, 1.0F };
			}

			const float vb = d5 * d2 - d1 * d6;
			if (vb <= 0.0F && d2 >= 0.0F && d6 <= 0.0F)
			{
				const float fraction = d2 / (d2 - d6);
				return {
					Add(a_a, Scale(ac, fraction)),
					a_normal,
					1.0F - fraction,
					0.0F,
					fraction
				};
			}

			const float va = d3 * d6 - d5 * d4;
			if (va <= 0.0F &&
			    (d4 - d3) >= 0.0F &&
			    (d5 - d6) >= 0.0F)
			{
				const float edgeDenominator =
					(d4 - d3) + (d5 - d6);
				if (edgeDenominator > kEpsilon)
				{
					const float fraction =
						(d4 - d3) / edgeDenominator;
					return {
						Add(
							a_b,
							Scale(
								Subtract(a_c, a_b),
								fraction)),
						a_normal,
						0.0F,
						1.0F - fraction,
						fraction
					};
				}
			}

			const float interiorDenominator = va + vb + vc;
			if (interiorDenominator <= kEpsilon)
			{
				return { a_a, a_normal, 1.0F, 0.0F, 0.0F };
			}
			const float inverse = 1.0F / interiorDenominator;
			const float b = vb * inverse;
			const float c = vc * inverse;
			return {
				Add(
					a_a,
					Add(Scale(ab, b), Scale(ac, c))),
				a_normal,
				1.0F - b - c,
				b,
				c
			};
		}

		struct WeightedBinding
		{
			std::uint32_t triangle{};
			BarycentricPoint hit;
			float distance{};
		};

		[[nodiscard]] bool FindWeightedBinding(
			const Vec3 a_point,
			const NormalizedWeight a_sourceWeight,
			const WeightedFootView& a_target,
			const SurfaceGrid& a_surface,
			const ShapeFitConfig& a_config,
			WeightedBinding& a_binding)
		{
			if (!a_sourceWeight.usable)
			{
				return false;
			}
			const int side = SideOf(a_point.x);
			if (side == 0)
			{
				return false;
			}
			const auto cell = CellFor(a_point, a_config.gridCellSize);
			const auto cellIter = a_surface.cells.find(cell);
			if (cellIter == a_surface.cells.end())
			{
				return false;
			}

			const float maximumDistanceSquared =
				a_config.maxBindDistance * a_config.maxBindDistance;
			float bestDistanceSquared = std::numeric_limits<float>::max();
			std::uint32_t bestTriangle =
				std::numeric_limits<std::uint32_t>::max();
			BarycentricPoint bestHit;
			for (const auto triangleIndex : cellIter->second)
			{
				const auto& triangle = a_surface.triangles[triangleIndex];
				const auto weightA = NormalizeWeight(a_target, triangle.a);
				const auto weightB = NormalizeWeight(a_target, triangle.b);
				const auto weightC = NormalizeWeight(a_target, triangle.c);
				const auto triangleWeight = NormalizeWeight(
					(weightA.foot + weightB.foot + weightC.foot) /
						3.0F,
					(weightA.toe + weightB.toe + weightC.toe) /
						3.0F);
				if (!WeightCompatible(a_sourceWeight, triangleWeight))
				{
					continue;
				}
				const auto hit = ClosestPointWithBarycentric(
					a_point,
					a_target.vertices[triangle.a],
					a_target.vertices[triangle.b],
					a_target.vertices[triangle.c],
					triangle.normal);
				const Vec3 offset = Subtract(a_point, hit.point);
				const float distanceSquared = Dot(offset, offset);
				if (distanceSquared < bestDistanceSquared ||
				    (distanceSquared == bestDistanceSquared &&
				     triangleIndex < bestTriangle))
				{
					bestDistanceSquared = distanceSquared;
					bestTriangle = triangleIndex;
					bestHit = hit;
				}
			}
			if (bestTriangle == std::numeric_limits<std::uint32_t>::max() ||
			    bestDistanceSquared > maximumDistanceSquared)
			{
				return false;
			}
			a_binding = {
				bestTriangle,
				bestHit,
				std::sqrt(bestDistanceSquared)
			};
			return true;
		}

		[[nodiscard]] Vec3 LimitDisplacement(
			const Vec3 a_displacement,
			const Vec3 a_outwardNormal,
			const float a_strength,
			const float a_regionConfidence,
			const ShapeFitConfig& a_config,
			std::int8_t& a_direction) noexcept
		{
			const float length = Length(a_displacement);
			if (length <= kEpsilon || a_strength <= kEpsilon ||
			    a_regionConfidence <= kEpsilon)
			{
				a_direction = 0;
				return {};
			}
			const bool pushes = Dot(a_displacement, a_outwardNormal) >= 0.0F;
			const float limit = pushes ? a_config.maxPush : a_config.maxPull;
			if (limit <= kEpsilon)
			{
				a_direction = 0;
				return {};
			}
			a_direction = pushes ? 1 : -1;
			const float scaledLength =
				std::min(length, limit) *
				a_regionConfidence *
				a_strength;
			return Scale(a_displacement, scaledLength / length);
		}
	}

	const char* StatusName(const ShapeFitStatus a_status) noexcept
	{
		switch (a_status)
		{
		case ShapeFitStatus::disabled:
			return "disabled";
		case ShapeFitStatus::planned:
			return "planned";
		case ShapeFitStatus::noCandidate:
			return "no_candidate";
		case ShapeFitStatus::noTarget:
			return "no_target";
		case ShapeFitStatus::missingSourceWeights:
			return "missing_source_weights";
		case ShapeFitStatus::missingTargetWeights:
			return "missing_target_weights";
		case ShapeFitStatus::invalidInput:
			return "invalid_input";
		case ShapeFitStatus::rejectedFlips:
			return "rejected_flips";
		case ShapeFitStatus::rejectedStretch:
			return "rejected_stretch";
		}
		return "invalid_input";
	}

	std::uint64_t ProductionShapeFitResultAbiIdentity() noexcept
	{
		return
			(static_cast<std::uint64_t>(
				 kShapeFitResultAbiVersion) <<
			 32U) |
			sizeof(ShapeFitResult);
	}

	ShapeFitConstraintResult ApplyLocalShapeFitConstraints(
		const MeshView& a_stocking,
		const ShapeFitConfig& a_config,
		std::vector<Vec3>& a_candidate)
	{
		ShapeFitConstraintResult result;
		if (a_candidate.size() != a_stocking.vertices.size() ||
		    a_config.maximumEdgeStretch <= kEpsilon)
		{
			result.valid = false;
			return result;
		}
		const auto& pristine = a_stocking.vertices;
		struct LocalConstraintCheck
		{
			std::size_t flips{};
			float minimumEdgeRatio{ 1.0F };
			float maximumEdgeRatio{ 1.0F };
			std::vector<std::uint8_t> affectedVertices;
		};
		const auto checkConstraints =
			[&](const std::vector<Vec3>& a_trial,
			    const bool a_collectAffected)
		{
			LocalConstraintCheck check;
			if (a_collectAffected)
			{
				check.affectedVertices.assign(
					pristine.size(),
					0);
			}
			const float inverseStretch =
				1.0F / a_config.maximumEdgeStretch;
			const auto mark =
				[&](const std::uint32_t a_vertex) {
					if (a_collectAffected &&
					    a_vertex <
						    check.affectedVertices.size())
					{
						check.affectedVertices[a_vertex] = 1;
					}
				};
			for (const auto& triangle : a_stocking.triangles)
			{
				const auto& oldA = pristine[triangle[0]];
				const auto& oldB = pristine[triangle[1]];
				const auto& oldC = pristine[triangle[2]];
				const auto& newA = a_trial[triangle[0]];
				const auto& newB = a_trial[triangle[1]];
				const auto& newC = a_trial[triangle[2]];
				const Vec3 oldNormal = Cross(
					Subtract(oldB, oldA),
					Subtract(oldC, oldA));
				const Vec3 newNormal = Cross(
					Subtract(newB, newA),
					Subtract(newC, newA));
				const float oldNormalLength =
					Dot(oldNormal, oldNormal);
				const float newNormalLength =
					Dot(newNormal, newNormal);
				const float normalDot =
					Dot(oldNormal, newNormal);
				if (oldNormalLength > kEpsilon &&
				    (newNormalLength <= kEpsilon ||
				     normalDot <= 0.0F ||
				     normalDot <
					     a_config.minimumNormalDot *
						     std::sqrt(
							     oldNormalLength *
							     newNormalLength)))
				{
					++check.flips;
					for (const auto vertex : triangle)
					{
						mark(vertex);
					}
				}

				const auto checkEdge =
					[&](const std::uint32_t a,
					    const std::uint32_t b) {
						const float oldLength = Length(
							Subtract(
								pristine[b],
								pristine[a]));
						if (oldLength <= kEpsilon)
						{
							return;
						}
						const float newLength = Length(
							Subtract(
								a_trial[b],
								a_trial[a]));
						const float ratio =
							newLength / oldLength;
						check.minimumEdgeRatio =
							std::min(
								check.minimumEdgeRatio,
								ratio);
						check.maximumEdgeRatio =
							std::max(
								check.maximumEdgeRatio,
								ratio);
						if (ratio < inverseStretch ||
						    ratio >
							    a_config.maximumEdgeStretch)
						{
							mark(a);
							mark(b);
						}
					};
				checkEdge(triangle[0], triangle[1]);
				checkEdge(triangle[1], triangle[2]);
				checkEdge(triangle[2], triangle[0]);
			}
			return check;
		};
		const auto isWithinLimits =
			[&](const LocalConstraintCheck& a_check) {
				return a_check.flips == 0 &&
				       a_check.minimumEdgeRatio >=
					       1.0F /
						       a_config
							       .maximumEdgeStretch &&
				       a_check.maximumEdgeRatio <=
					       a_config.maximumEdgeStretch;
			};

		std::vector<std::uint8_t> locallyReduced(
			a_candidate.size(),
			0);
		auto constraints =
			checkConstraints(a_candidate, true);
		for (std::uint32_t iteration = 0;
		     iteration < 12U && !isWithinLimits(constraints);
		     ++iteration)
		{
			for (std::size_t index = 0;
			     index < a_candidate.size();
			     ++index)
			{
				if (!constraints.affectedVertices[index])
				{
					continue;
				}
				const Vec3 delta = Subtract(
					a_candidate[index],
					pristine[index]);
				if (Length(delta) <= kEpsilon)
				{
					continue;
				}
				a_candidate[index] =
					Add(pristine[index], Scale(delta, 0.5F));
				locallyReduced[index] = 1;
			}
			constraints =
				checkConstraints(a_candidate, true);
		}
		for (std::uint32_t iteration = 0;
		     iteration < 4U && !isWithinLimits(constraints);
		     ++iteration)
		{
			for (std::size_t index = 0;
			     index < a_candidate.size();
			     ++index)
			{
				if (!constraints.affectedVertices[index])
				{
					continue;
				}
				if (Length(Subtract(
					    a_candidate[index],
					    pristine[index])) > kEpsilon)
				{
					locallyReduced[index] = 1;
				}
				a_candidate[index] = pristine[index];
			}
			constraints =
				checkConstraints(a_candidate, true);
		}
		result.flippedTriangles = constraints.flips;
		result.minimumEdgeRatio = constraints.minimumEdgeRatio;
		result.maximumEdgeRatio = constraints.maximumEdgeRatio;
		result.localFallbackVertices =
			static_cast<std::size_t>(std::ranges::count(
				locallyReduced,
				std::uint8_t{ 1 }));
		result.valid = isWithinLimits(constraints);
		return result;
	}

	void StabilizeReferenceShapeFitDisplacement(
		const MeshView& a_stocking,
		const std::span<const float> a_footWeights,
		const std::span<const float> a_toeWeights,
		const ShapeFitConfig& a_config,
		std::vector<Vec3>& a_displacement,
		const bool a_compensateLegacyLinearConfidence)
	{
		if (a_displacement.size() !=
			    a_stocking.vertices.size() ||
		    a_footWeights.size() !=
			    a_stocking.vertices.size() ||
		    a_toeWeights.size() !=
			    a_stocking.vertices.size())
		{
			return;
		}

		if (a_compensateLegacyLinearConfidence)
		{
			for (std::size_t index = 0;
			     index < a_displacement.size();
			     ++index)
			{
				const auto weight =
					NormalizeWeight(
						a_footWeights[index],
						a_toeWeights[index]);
				if (!weight.usable ||
				    weight.confidence <=
					    kEpsilon)
				{
					a_displacement[index] =
						Vec3{};
					continue;
				}
				const float targetScale =
					SmoothStep(
						weight.confidence);
				const float compensation =
					std::min(
						1.0F,
						targetScale /
							weight.confidence);
				a_displacement[index] =
					Scale(
						a_displacement[index],
						compensation);
			}
		}

		if (a_config.smoothingIterations == 0)
		{
			return;
		}
		std::vector<std::vector<std::uint32_t>>
			adjacency;
		BuildAdjacency(
			a_stocking,
			adjacency);
		for (std::uint32_t iteration = 0;
		     iteration < a_config.smoothingIterations;
		     ++iteration)
		{
			auto smoothed = a_displacement;
			for (std::size_t index = 0;
			     index < smoothed.size();
			     ++index)
			{
				const auto weight =
					NormalizeWeight(
						a_footWeights[index],
						a_toeWeights[index]);
				if (!weight.usable ||
				    adjacency[index].empty())
				{
					continue;
				}
				bool smoothBoundary =
					weight.confidence < 0.75F;
				if (!smoothBoundary)
				{
					const float jumpLimit =
						std::max(
							a_config.maxPush,
							a_config.maxPull) *
						0.125F;
					for (const auto neighbor :
					     adjacency[index])
					{
						if (Length(Subtract(
							    a_displacement[
								    index],
							    a_displacement[
								    neighbor])) >
						    jumpLimit)
						{
							smoothBoundary =
								true;
							break;
						}
					}
				}
				if (!smoothBoundary)
				{
					continue;
				}
				Vec3 average{};
				for (const auto neighbor :
				     adjacency[index])
				{
					average = Add(
						average,
						a_displacement[
							neighbor]);
				}
				average = Scale(
					average,
					1.0F /
						static_cast<float>(
							adjacency[index]
								.size()));
				smoothed[index] = Add(
					Scale(
						a_displacement[index],
						0.75F),
					Scale(average, 0.25F));
			}
			a_displacement =
				std::move(smoothed);
		}
	}

	ShapeFitResult PlanShapeFit(
		const MeshView& a_stocking,
		const MeshView& a_targetFeet,
		const ShapeFitConfig& a_config)
	{
		ShapeFitResult result;
		result.stats.inputVertices = a_stocking.vertices.size();
		result.stats.inputTriangles = a_stocking.triangles.size();
		result.stats.targetVertices = a_targetFeet.vertices.size();
		result.stats.targetTriangles = a_targetFeet.triangles.size();
		result.status = ShapeFitStatus::invalidInput;

		if (!ValidateConfig(a_config, result.reason))
		{
			return result;
		}
		if (a_config.strength <= kEpsilon)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::disabled,
				"strength_zero");
		}
		if (a_targetFeet.vertices.empty() || a_targetFeet.triangles.empty())
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noTarget,
				"target_mesh_empty");
		}
		if (!ValidateMesh(a_stocking, "stocking", result.reason) ||
		    !ValidateMesh(a_targetFeet, "target", result.reason))
		{
			return result;
		}
		if (a_config.maxPush <= kEpsilon && a_config.maxPull <= kEpsilon)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"zero_movement_limit");
		}

		std::array<SurfaceGrid, 2> surfaces;
		if (!BuildSurfaces(
				a_targetFeet,
				a_config,
				surfaces,
				result.reason))
		{
			result.status = result.reason == "target_has_no_left_right_surface" ?
				ShapeFitStatus::noTarget :
				ShapeFitStatus::invalidInput;
			return result;
		}
		if (surfaces[0].triangles.empty() && surfaces[1].triangles.empty())
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noTarget,
				"target_has_no_usable_surface");
		}

		std::vector<std::vector<std::uint32_t>> adjacency;
		BuildAdjacency(a_stocking, adjacency);
		std::vector<Vec3> displacement(
			a_stocking.vertices.size(),
			Vec3{});
		std::vector<std::int8_t> direction(a_stocking.vertices.size(), 0);

		const float maxBindSquared =
			a_config.maxBindDistance * a_config.maxBindDistance;
		for (std::size_t vertexIndex = 0;
		     vertexIndex < a_stocking.vertices.size();
		     ++vertexIndex)
		{
			if (!a_stocking.eligibleVertices.empty() &&
			    a_stocking.eligibleVertices[vertexIndex] == 0)
			{
				continue;
			}
			++result.stats.eligibleVertices;
			const auto& point = a_stocking.vertices[vertexIndex];
			const int side = SideOf(point.x);
			if (side == 0)
			{
				continue;
			}
			const auto& surface =
				surfaces[static_cast<std::size_t>(side < 0 ? 0 : 1)];
			if (surface.triangles.empty() ||
			    surface.topZ == std::numeric_limits<float>::lowest())
			{
				continue;
			}
			const auto cell = CellFor(point, surface.cellSize);
			const auto cellIter = surface.cells.find(cell);
			if (cellIter == surface.cells.end())
			{
				continue;
			}

			float bestDistanceSquared = std::numeric_limits<float>::max();
			std::uint32_t bestTriangle =
				std::numeric_limits<std::uint32_t>::max();
			Vec3 bestClosest{};
			for (const auto triangleIndex : cellIter->second)
			{
				const auto& triangle = surface.triangles[triangleIndex];
				const auto closest = ClosestPointOnTriangle(
					point,
					a_targetFeet.vertices[triangle.a],
					a_targetFeet.vertices[triangle.b],
					a_targetFeet.vertices[triangle.c]);
				const Vec3 offset = Subtract(point, closest);
				const float distanceSquared = Dot(offset, offset);
				if (distanceSquared < bestDistanceSquared ||
				    (distanceSquared == bestDistanceSquared &&
				     triangleIndex < bestTriangle))
				{
					bestDistanceSquared = distanceSquared;
					bestTriangle = triangleIndex;
					bestClosest = closest;
				}
			}
			if (bestTriangle == std::numeric_limits<std::uint32_t>::max() ||
			    bestDistanceSquared > maxBindSquared)
			{
				continue;
			}

			const auto& triangle = surface.triangles[bestTriangle];
			const float distance = std::sqrt(bestDistanceSquared);
			const float distanceConfidence =
				1.0F - SmoothStep(distance / a_config.maxBindDistance);
			const float fadeStart = surface.topZ + a_config.ankleFadeStart;
			const float fadeEnd = surface.topZ + a_config.ankleFadeEnd;
			const float ankleConfidence = point.z <= fadeStart ?
				1.0F :
				(point.z >= fadeEnd ?
						0.0F :
						1.0F - SmoothStep(
										 (point.z - fadeStart) /
										 (fadeEnd - fadeStart)));
			const float confidence =
				distanceConfidence * ankleConfidence * a_config.strength;
			const float signedDistance = Dot(
				Subtract(point, bestClosest),
				triangle.normal);
			const float error = a_config.targetClearance - signedDistance;
			if (std::abs(error) <= kEpsilon || confidence <= kEpsilon)
			{
				continue;
			}
			++result.stats.boundVertices;
			const float magnitude = error > 0.0F ?
				std::min(error * confidence, a_config.maxPush) :
				std::min(-error * confidence, a_config.maxPull);
			if (magnitude <= kEpsilon)
			{
				continue;
			}
			const float signedMagnitude = error > 0.0F ? magnitude : -magnitude;
			displacement[vertexIndex] =
				Scale(triangle.normal, signedMagnitude);
			direction[vertexIndex] = error > 0.0F ? 1 : -1;
			if (error > 0.0F)
			{
				++result.stats.pushedVertices;
				result.stats.maxPushObserved =
					std::max(result.stats.maxPushObserved, magnitude);
			}
			else
			{
				++result.stats.pulledVertices;
				result.stats.maxPullObserved =
					std::max(result.stats.maxPullObserved, magnitude);
			}
		}

		if (result.stats.pushedVertices == 0 &&
		    result.stats.pulledVertices == 0)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"no_vertex_within_trusted_foot_band");
		}

		const float movementLimit = std::max(
			a_config.maxPush,
			a_config.maxPull);
		for (std::uint32_t iteration = 0;
		     iteration < a_config.smoothingIterations;
		     ++iteration)
		{
			std::vector<Vec3> smoothed = displacement;
			for (std::size_t index = 0; index < displacement.size(); ++index)
			{
				if (direction[index] == 0 || adjacency[index].empty())
				{
					continue;
				}
				Vec3 average{};
				for (const auto neighbor : adjacency[index])
				{
					average = Add(average, displacement[neighbor]);
				}
				average = Scale(
					average,
					1.0F / static_cast<float>(adjacency[index].size()));
				Vec3 value = Add(
					Scale(displacement[index], 0.75F),
					Scale(average, 0.25F));
				const float length = Length(value);
				if (length > movementLimit)
				{
					value = Scale(value, movementLimit / length);
				}
				smoothed[index] = value;
			}
			displacement = std::move(smoothed);
		}

		std::vector<Vec3> candidate(
			a_stocking.vertices.begin(),
			a_stocking.vertices.end());
		for (std::size_t index = 0; index < candidate.size(); ++index)
		{
			const float magnitude = Length(displacement[index]);
			if (magnitude > kEpsilon)
			{
				candidate[index] = Add(candidate[index], displacement[index]);
				++result.stats.movedVertices;
				if (direction[index] > 0)
				{
					result.stats.maxPushObserved =
						std::max(result.stats.maxPushObserved, magnitude);
				}
				else if (direction[index] < 0)
				{
					result.stats.maxPullObserved =
						std::max(result.stats.maxPullObserved, magnitude);
				}
			}
		}
		if (result.stats.movedVertices == 0)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"smoothing_removed_all_displacement");
		}

		std::size_t flips = 0;
		float minimumEdgeRatio = 1.0F;
		float maximumEdgeRatio = 1.0F;
		for (const auto& triangle : a_stocking.triangles)
		{
			const auto& oldA = a_stocking.vertices[triangle[0]];
			const auto& oldB = a_stocking.vertices[triangle[1]];
			const auto& oldC = a_stocking.vertices[triangle[2]];
			const auto& newA = candidate[triangle[0]];
			const auto& newB = candidate[triangle[1]];
			const auto& newC = candidate[triangle[2]];
			const Vec3 oldNormal = Cross(
				Subtract(oldB, oldA),
				Subtract(oldC, oldA));
			const Vec3 newNormal = Cross(
				Subtract(newB, newA),
				Subtract(newC, newA));
			const float oldNormalLength = Dot(oldNormal, oldNormal);
			const float newNormalLength = Dot(newNormal, newNormal);
			const float normalDot = Dot(oldNormal, newNormal);
			if (oldNormalLength > kEpsilon &&
			    (newNormalLength <= kEpsilon ||
			     normalDot <= 0.0F ||
			     normalDot <
				     a_config.minimumNormalDot *
					     std::sqrt(oldNormalLength * newNormalLength)))
			{
				++flips;
			}

			const auto checkEdge = [&](const std::uint32_t a, const std::uint32_t b) {
				const float oldLength = Length(
					Subtract(a_stocking.vertices[b], a_stocking.vertices[a]));
				if (oldLength <= kEpsilon)
				{
					return;
				}
				const float newLength = Length(
					Subtract(candidate[b], candidate[a]));
				const float ratio = newLength / oldLength;
				minimumEdgeRatio = std::min(minimumEdgeRatio, ratio);
				maximumEdgeRatio = std::max(maximumEdgeRatio, ratio);
			};
			checkEdge(triangle[0], triangle[1]);
			checkEdge(triangle[1], triangle[2]);
			checkEdge(triangle[2], triangle[0]);
		}
		result.stats.flippedTriangles = flips;
		result.stats.minimumEdgeRatio = minimumEdgeRatio;
		result.stats.maximumEdgeRatio = maximumEdgeRatio;
		if (flips != 0)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::rejectedFlips,
				"shape_fit_would_flip_triangles");
		}
		const float inverseStretch = 1.0F / a_config.maximumEdgeStretch;
		if (minimumEdgeRatio < inverseStretch ||
		    maximumEdgeRatio > a_config.maximumEdgeStretch)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::rejectedStretch,
				"shape_fit_would_exceed_edge_stretch_limit");
		}

		result.normals = BuildSmoothNormals(candidate, a_stocking.triangles);
		result.vertices = std::move(candidate);
		result.status = ShapeFitStatus::planned;
		result.reason = "trusted_local_foot_band";
		return result;
	}

	ShapeFitResult PlanBoundShapeFit(
		const MeshView& a_stocking,
		const std::span<const float> a_stockingFootWeights,
		const std::span<const float> a_stockingToeWeights,
		const WeightedFootView& a_sourceReference,
		const WeightedFootView& a_targetFeet,
		const ShapeFitConfig& a_config)
	{
		ShapeFitResult result;
		result.stats.inputVertices = a_stocking.vertices.size();
		result.stats.inputTriangles = a_stocking.triangles.size();
		result.stats.sourceVertices = a_sourceReference.vertices.size();
		result.stats.sourceTriangles = a_sourceReference.triangles.size();
		result.stats.targetVertices = a_targetFeet.vertices.size();
		result.stats.targetTriangles = a_targetFeet.triangles.size();
		result.status = ShapeFitStatus::invalidInput;

		if (!ValidateConfig(a_config, result.reason))
		{
			return result;
		}
		if (a_config.strength <= kEpsilon)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::disabled,
				"strength_zero");
		}
		if (a_targetFeet.vertices.empty() || a_targetFeet.triangles.empty())
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noTarget,
				"target_mesh_empty");
		}
		const MeshView targetMeshView{
			.vertices = a_targetFeet.vertices,
			.normals = {},
			.triangles = a_targetFeet.triangles,
			.eligibleVertices = {}
		};
		if (!ValidateMesh(a_stocking, "stocking", result.reason) ||
		    !ValidateMesh(targetMeshView, "target", result.reason))
		{
			return result;
		}
		if (a_targetFeet.footWeights.size() !=
		        a_targetFeet.vertices.size() ||
		    a_targetFeet.toeWeights.size() !=
		        a_targetFeet.vertices.size())
		{
			result.reason = "target_weight_size_mismatch";
			return result;
		}
		if (!HasUsableWeights(
				a_targetFeet.footWeights,
				a_targetFeet.toeWeights,
				a_targetFeet.vertices.size()))
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::missingTargetWeights,
				"target_foot_toe_weights_unavailable");
		}
		if (a_stockingFootWeights.size() !=
		        a_stocking.vertices.size() ||
		    a_stockingToeWeights.size() !=
		        a_stocking.vertices.size())
		{
			result.reason = "stocking_weight_size_mismatch";
			return result;
		}
		if (!HasUsableWeights(
				a_stockingFootWeights,
				a_stockingToeWeights,
				a_stocking.vertices.size()))
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::missingSourceWeights,
				"stocking_foot_toe_weights_unavailable");
		}
		for (std::size_t index = 0;
		     index < a_stocking.vertices.size();
		     ++index)
		{
			if (NormalizeWeight(
					a_stockingFootWeights[index],
					a_stockingToeWeights[index])
					.usable)
			{
				++result.stats.weightedSourceVertices;
			}
		}
		for (std::size_t index = 0;
		     index < a_targetFeet.vertices.size();
		     ++index)
		{
			if (NormalizeWeight(a_targetFeet, index).usable)
			{
				++result.stats.weightedTargetVertices;
			}
		}

		const bool hasSourceFeet =
			!a_sourceReference.vertices.empty() ||
			!a_sourceReference.triangles.empty();
		if (hasSourceFeet)
		{
			const MeshView sourceMeshView{
				.vertices = a_sourceReference.vertices,
				.normals = {},
				.triangles = a_sourceReference.triangles,
				.eligibleVertices = {}
			};
			if (!ValidateMesh(sourceMeshView, "source", result.reason))
			{
				return result;
			}
			if (a_sourceReference.footWeights.size() !=
			        a_sourceReference.vertices.size() ||
			    a_sourceReference.toeWeights.size() !=
			        a_sourceReference.vertices.size())
			{
				result.reason = "source_weight_size_mismatch";
				return result;
			}
			if (!HasUsableWeights(
					a_sourceReference.footWeights,
					a_sourceReference.toeWeights,
					a_sourceReference.vertices.size()))
			{
				return FinishWithStatus(
					std::move(result),
					ShapeFitStatus::missingSourceWeights,
					"source_foot_feet_weights_unavailable");
			}
		}

		std::array<SurfaceGrid, 2> targetSurfaces;
		if (!BuildSurfaces(
				targetMeshView,
				a_config,
				targetSurfaces,
				result.reason))
		{
			result.status =
				result.reason == "target_has_no_left_right_surface" ?
				ShapeFitStatus::noTarget :
				ShapeFitStatus::invalidInput;
			return result;
		}
		if (targetSurfaces[0].triangles.empty() &&
		    targetSurfaces[1].triangles.empty())
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noTarget,
				"target_has_no_usable_surface");
		}

		std::array<SurfaceGrid, 2> sourceSurfaces;
		if (hasSourceFeet)
		{
			const MeshView sourceMeshView{
				.vertices = a_sourceReference.vertices,
				.normals = {},
				.triangles = a_sourceReference.triangles,
				.eligibleVertices = {}
			};
			if (!BuildSurfaces(
					sourceMeshView,
					a_config,
					sourceSurfaces,
					result.reason))
			{
				return FinishWithStatus(
					std::move(result),
					ShapeFitStatus::noCandidate,
					"source_feet_have_no_usable_surface");
			}
		}

		std::vector<std::vector<std::uint32_t>> adjacency;
		BuildAdjacency(a_stocking, adjacency);
		std::vector<Vec3> displacement(
			a_stocking.vertices.size(),
			Vec3{});
		std::vector<std::int8_t> direction(
			a_stocking.vertices.size(),
			0);

		const auto moveWithinLimit = [&](
										const Vec3 a_point,
										const Vec3 a_desired,
										const Vec3 a_normal,
										const float a_strength,
										const float a_confidence,
										std::int8_t& a_direction) {
			return LimitDisplacement(
				Subtract(a_desired, a_point),
				a_normal,
				a_strength,
				a_confidence,
				a_config,
				a_direction);
		};

		if (hasSourceFeet)
		{
			std::vector<Vec3> sourceDisplacement(
				a_sourceReference.vertices.size(),
				Vec3{});
			std::size_t boundSourceVertices = 0;
			for (std::size_t sourceIndex = 0;
			     sourceIndex < a_sourceReference.vertices.size();
			     ++sourceIndex)
			{
				const auto sourceWeight =
					NormalizeWeight(a_sourceReference, sourceIndex);
				if (!sourceWeight.usable)
				{
					continue;
				}
				const int side =
					SideOf(a_sourceReference.vertices[sourceIndex].x);
				if (side == 0)
				{
					continue;
				}
				WeightedBinding binding;
				if (!FindWeightedBinding(
						a_sourceReference.vertices[sourceIndex],
						sourceWeight,
						a_targetFeet,
						targetSurfaces[
							static_cast<std::size_t>(
								side < 0 ? 0 : 1)],
						a_config,
						binding))
				{
					continue;
				}
				std::int8_t ignoredDirection{};
				sourceDisplacement[sourceIndex] =
					moveWithinLimit(
						a_sourceReference.vertices[sourceIndex],
						binding.hit.point,
						binding.hit.normal,
						1.0F,
						1.0F,
						ignoredDirection);
				if (Length(sourceDisplacement[sourceIndex]) > kEpsilon)
				{
					++boundSourceVertices;
				}
			}
			if (boundSourceVertices == 0)
			{
				return FinishWithStatus(
					std::move(result),
					ShapeFitStatus::noCandidate,
					"source_feet_could_not_bind_to_target");
			}

			for (std::size_t vertexIndex = 0;
			     vertexIndex < a_stocking.vertices.size();
			     ++vertexIndex)
			{
				++result.stats.eligibleVertices;
				const auto sourceWeight = NormalizeWeight(
					a_stockingFootWeights[vertexIndex],
					a_stockingToeWeights[vertexIndex]);
				if (!sourceWeight.usable)
				{
					continue;
				}
				const auto& point = a_stocking.vertices[vertexIndex];
				const int side = SideOf(point.x);
				if (side == 0)
				{
					continue;
				}
				WeightedBinding binding;
				if (!FindWeightedBinding(
						point,
						sourceWeight,
						a_sourceReference,
						sourceSurfaces[
							static_cast<std::size_t>(
								side < 0 ? 0 : 1)],
						a_config,
						binding))
				{
					continue;
				}
				++result.stats.boundVertices;
				const auto& triangle =
					sourceSurfaces[
						static_cast<std::size_t>(
							side < 0 ? 0 : 1)]
						.triangles[binding.triangle];
				const Vec3 interpolated = Add(
					Add(
						Scale(
							sourceDisplacement[triangle.a],
							binding.hit.a),
						Scale(
							sourceDisplacement[triangle.b],
							binding.hit.b)),
					Scale(
						sourceDisplacement[triangle.c],
						binding.hit.c));
				if (Length(interpolated) <= kEpsilon)
				{
					continue;
				}
				std::int8_t vertexDirection{};
				const Vec3 limited = LimitDisplacement(
					interpolated,
					triangle.normal,
					a_config.strength,
					// Skin weights are blended across several bones. Treating
					// a small Foot weight as a literal movement multiplier
					// suppresses otherwise valid foot-area edits; the square
					// root keeps zero weights immobile while retaining useful
					// influence for partial Foot/Toe weights.
					std::sqrt(
						std::clamp(
							sourceWeight.confidence,
							0.0F,
							1.0F)),
					a_config,
					vertexDirection);
				if (vertexDirection == 0 ||
				    Length(limited) <= kEpsilon)
				{
					continue;
				}
				displacement[vertexIndex] = limited;
				direction[vertexIndex] = vertexDirection;
			}
		}
		else
		{
			for (std::size_t vertexIndex = 0;
			     vertexIndex < a_stocking.vertices.size();
			     ++vertexIndex)
			{
				++result.stats.eligibleVertices;
				const auto sourceWeight = NormalizeWeight(
					a_stockingFootWeights[vertexIndex],
					a_stockingToeWeights[vertexIndex]);
				if (!sourceWeight.usable)
				{
					continue;
				}
				const auto& point = a_stocking.vertices[vertexIndex];
				const int side = SideOf(point.x);
				if (side == 0)
				{
					continue;
				}
				WeightedBinding binding;
				if (!FindWeightedBinding(
						point,
						sourceWeight,
						a_targetFeet,
						targetSurfaces[
							static_cast<std::size_t>(
								side < 0 ? 0 : 1)],
						a_config,
						binding))
				{
					continue;
				}
				++result.stats.boundVertices;
				const Vec3 desired = Add(
					binding.hit.point,
					Scale(
						binding.hit.normal,
						a_config.targetClearance));
				const float distanceConfidence =
					std::max(
						0.25F,
						1.0F -
							SmoothStep(
								binding.distance /
								a_config.maxBindDistance));
				std::int8_t vertexDirection{};
				const Vec3 limited = moveWithinLimit(
					point,
					desired,
					binding.hit.normal,
					a_config.strength,
					std::sqrt(
						std::clamp(
							sourceWeight.confidence,
							0.0F,
							1.0F)) *
						distanceConfidence,
					vertexDirection);
				if (vertexDirection == 0 ||
				    Length(limited) <= kEpsilon)
				{
					continue;
				}
				displacement[vertexIndex] = limited;
				direction[vertexIndex] = vertexDirection;
			}
		}

		std::size_t targetDirectionCount = 0;
		for (const auto value : direction)
		{
			if (value != 0)
			{
				++targetDirectionCount;
			}
		}
		if (targetDirectionCount == 0)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				hasSourceFeet ?
					"stocking_could_not_bind_to_source_feet" :
					"no_weighted_stocking_vertex_within_target_band");
		}

		const float movementLimit =
			std::max(a_config.maxPush, a_config.maxPull) *
			a_config.strength;
		for (std::uint32_t iteration = 0;
		     iteration < a_config.smoothingIterations;
		     ++iteration)
		{
			std::vector<Vec3> smoothed = displacement;
			for (std::size_t index = 0;
			     index < displacement.size();
			     ++index)
			{
				if (direction[index] == 0 ||
				    adjacency[index].empty())
				{
					continue;
				}
				Vec3 average{};
				std::size_t weightedNeighborCount = 0;
				for (const auto neighbor : adjacency[index])
				{
					if (direction[neighbor] == 0)
					{
						continue;
					}
					average = Add(average, displacement[neighbor]);
					++weightedNeighborCount;
				}
				if (weightedNeighborCount == 0)
				{
					continue;
				}
				average = Scale(
					average,
					1.0F /
						static_cast<float>(weightedNeighborCount));
				Vec3 value = Add(
					Scale(displacement[index], 0.75F),
					Scale(average, 0.25F));
				const float length = Length(value);
				if (length > movementLimit)
				{
					value = Scale(value, movementLimit / length);
				}
				smoothed[index] = value;
			}
			displacement = std::move(smoothed);
		}

		std::vector<Vec3> candidate(
			a_stocking.vertices.begin(),
			a_stocking.vertices.end());
		for (std::size_t index = 0;
		     index < candidate.size();
		     ++index)
		{
			const float magnitude = Length(displacement[index]);
			if (magnitude <= kEpsilon)
			{
				continue;
			}
			candidate[index] = Add(
				candidate[index],
				displacement[index]);
			++result.stats.movedVertices;
			if (direction[index] > 0)
			{
				++result.stats.pushedVertices;
				result.stats.maxPushObserved =
					std::max(
						result.stats.maxPushObserved,
						magnitude);
			}
			else
			{
				++result.stats.pulledVertices;
				result.stats.maxPullObserved =
					std::max(
						result.stats.maxPullObserved,
						magnitude);
			}
		}
		if (result.stats.movedVertices == 0)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"smoothing_removed_all_displacement");
		}

		const auto constraints = ApplyLocalShapeFitConstraints(
			a_stocking,
			a_config,
			candidate);
		result.stats.flippedTriangles =
			constraints.flippedTriangles;
		result.stats.minimumEdgeRatio =
			constraints.minimumEdgeRatio;
		result.stats.maximumEdgeRatio =
			constraints.maximumEdgeRatio;
		result.stats.localFallbackVertices =
			constraints.localFallbackVertices;
		if (result.stats.flippedTriangles != 0)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::rejectedFlips,
				"shape_fit_would_flip_triangles");
		}
		if (!constraints.valid)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::rejectedStretch,
				"shape_fit_would_exceed_edge_stretch_limit");
		}

		result.stats.movedVertices = 0;
		result.stats.pushedVertices = 0;
		result.stats.pulledVertices = 0;
		result.stats.maxPushObserved = 0.0F;
		result.stats.maxPullObserved = 0.0F;
		for (std::size_t index = 0;
		     index < candidate.size();
		     ++index)
		{
			const Vec3 finalDelta = Subtract(
				candidate[index],
				a_stocking.vertices[index]);
			const float magnitude = Length(finalDelta);
			if (magnitude <= kEpsilon)
			{
				continue;
			}
			++result.stats.movedVertices;
			if (direction[index] > 0)
			{
				++result.stats.pushedVertices;
				result.stats.maxPushObserved =
					std::max(
						result.stats.maxPushObserved,
						magnitude);
			}
			else
			{
				++result.stats.pulledVertices;
				result.stats.maxPullObserved =
					std::max(
						result.stats.maxPullObserved,
						magnitude);
			}
		}
		if (result.stats.movedVertices == 0)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"local_constraints_removed_all_displacement");
		}

		result.normals = BuildSmoothNormals(
			candidate,
			a_stocking.triangles);
		result.vertices = std::move(candidate);
		result.status = ShapeFitStatus::planned;
		result.reason = hasSourceFeet ?
			"weighted_source_to_target_binding" :
			"foot_weight_target_projection";
		return result;
	}

	ShapeFitResult PlanReferenceShapeTransfer(
		const MeshView& a_currentStocking,
		const MeshView& a_flatStocking,
		const std::span<const float> a_stockingFootWeights,
		const std::span<const float> a_stockingToeWeights,
		const WeightedFootView& a_sourceReference,
		const WeightedFootView& a_targetFeet,
		const ShapeFitConfig& a_config)
	{
		constexpr float kMaximumClearanceFix = 0.25F;
		constexpr std::uint32_t kMaximumClearancePasses = 4U;

		ShapeFitResult result;
		result.status = ShapeFitStatus::invalidInput;
		result.stats.inputVertices =
			a_currentStocking.vertices.size();
		result.stats.inputTriangles =
			a_currentStocking.triangles.size();
		result.stats.sourceVertices =
			a_sourceReference.vertices.size();
		result.stats.sourceTriangles =
			a_sourceReference.triangles.size();
		result.stats.targetVertices =
			a_targetFeet.vertices.size();
		result.stats.targetTriangles =
			a_targetFeet.triangles.size();

		if (!ValidateConfig(a_config, result.reason))
		{
			return result;
		}
		if (a_config.strength <= kEpsilon)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::disabled,
				"strength_zero");
		}
		if (a_currentStocking.vertices.empty() ||
		    a_currentStocking.triangles.empty() ||
		    a_flatStocking.vertices.empty() ||
		    a_flatStocking.triangles.empty())
		{
			result.reason = "stocking_or_flat_reference_empty";
			return result;
		}
		if (!ValidateMesh(
				a_currentStocking,
				"stocking",
				result.reason) ||
		    !ValidateMesh(
				a_flatStocking,
				"flat_stocking",
				result.reason))
		{
			return result;
		}
		if (a_currentStocking.vertices.size() !=
		        a_flatStocking.vertices.size() ||
		    !std::ranges::equal(
				a_currentStocking.triangles,
				a_flatStocking.triangles))
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::invalidInput,
				"flat_reference_topology_mismatch");
		}
		if (a_sourceReference.vertices.empty() ||
		    a_sourceReference.triangles.empty())
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"reference_feet_unavailable");
		}
		if (a_targetFeet.vertices.empty() ||
		    a_targetFeet.triangles.empty())
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noTarget,
				"target_mesh_empty");
		}

		const MeshView sourceMeshView{
			.vertices = a_sourceReference.vertices,
			.normals = {},
			.triangles = a_sourceReference.triangles,
			.eligibleVertices = {}
		};
		const MeshView targetMeshView{
			.vertices = a_targetFeet.vertices,
			.normals = {},
			.triangles = a_targetFeet.triangles,
			.eligibleVertices = {}
		};
		if (!ValidateMesh(sourceMeshView, "source", result.reason) ||
		    !ValidateMesh(targetMeshView, "target", result.reason))
		{
			return result;
		}
		if (a_sourceReference.footWeights.size() !=
		        a_sourceReference.vertices.size() ||
		    a_sourceReference.toeWeights.size() !=
		        a_sourceReference.vertices.size() ||
		    a_targetFeet.footWeights.size() !=
		        a_targetFeet.vertices.size() ||
		    a_targetFeet.toeWeights.size() !=
		        a_targetFeet.vertices.size())
		{
			result.reason = "reference_weight_size_mismatch";
			return result;
		}
		if (!HasUsableWeights(
				a_sourceReference.footWeights,
				a_sourceReference.toeWeights,
				a_sourceReference.vertices.size()) ||
		    !HasUsableWeights(
				a_targetFeet.footWeights,
				a_targetFeet.toeWeights,
				a_targetFeet.vertices.size()))
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::missingTargetWeights,
				"reference_foot_toe_weights_unavailable");
		}
		if (a_stockingFootWeights.size() !=
		        a_currentStocking.vertices.size() ||
		    a_stockingToeWeights.size() !=
		        a_currentStocking.vertices.size())
		{
			result.reason = "stocking_weight_size_mismatch";
			return result;
		}
		if (!HasUsableWeights(
				a_stockingFootWeights,
				a_stockingToeWeights,
				a_currentStocking.vertices.size()))
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::missingSourceWeights,
				"stocking_foot_toe_weights_unavailable");
		}

		// The exact path stays index-exact and never silently switches to
		// nearest-surface matching. Return a distinct reason so the runtime
		// can choose an explicit bounded compatibility fallback when allowed.
		if (a_sourceReference.vertices.size() !=
		        a_targetFeet.vertices.size() ||
		    !std::ranges::equal(
				a_sourceReference.triangles,
				a_targetFeet.triangles))
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"reference_foot_topology_mismatch");
		}

		std::size_t incompatibleWeightVertices = 0;
		std::size_t weightedReferenceVertices = 0;
		for (std::size_t index = 0;
		     index < a_sourceReference.vertices.size();
		     ++index)
		{
			const float sourceFoot =
				std::max(a_sourceReference.footWeights[index], 0.0F);
			const float sourceToe =
				std::max(a_sourceReference.toeWeights[index], 0.0F);
			const float targetFoot =
				std::max(a_targetFeet.footWeights[index], 0.0F);
			const float targetToe =
				std::max(a_targetFeet.toeWeights[index], 0.0F);
			if (sourceFoot + sourceToe <= kEpsilon ||
			    targetFoot + targetToe <= kEpsilon)
			{
				continue;
			}
			++weightedReferenceVertices;
			const auto sourceWeight =
				NormalizeWeight(sourceFoot, sourceToe);
			const auto targetWeight =
				NormalizeWeight(targetFoot, targetToe);
			const bool sameSemantics =
				WeightCompatible(sourceWeight, targetWeight);
			const bool toeFolded =
				targetToe <= 0.05F &&
				std::abs((sourceFoot + sourceToe) - targetFoot) <=
					0.15F;
			if (!sameSemantics && !toeFolded)
			{
				++incompatibleWeightVertices;
			}
		}
		const std::size_t maximumIncompatibleWeights =
			std::max<std::size_t>(
				16U,
				weightedReferenceVertices / 50U);
		if (weightedReferenceVertices == 0 ||
		    incompatibleWeightVertices > maximumIncompatibleWeights)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"reference_foot_weight_semantics_mismatch");
		}

		std::array<SurfaceGrid, 2> sourceSurfaces;
		std::array<SurfaceGrid, 2> targetSurfaces;
		if (!BuildSurfaces(
				sourceMeshView,
				a_config,
				sourceSurfaces,
				result.reason) ||
		    !BuildSurfaces(
				targetMeshView,
				a_config,
				targetSurfaces,
				result.reason))
		{
			result.status = ShapeFitStatus::noCandidate;
			return result;
		}
		if ((sourceSurfaces[0].triangles.empty() &&
		     sourceSurfaces[1].triangles.empty()) ||
		    (targetSurfaces[0].triangles.empty() &&
		     targetSurfaces[1].triangles.empty()))
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"reference_feet_have_no_usable_surface");
		}

		std::vector<Vec3> referenceDelta(
			a_sourceReference.vertices.size(),
			Vec3{});
		for (std::size_t index = 0;
		     index < referenceDelta.size();
		     ++index)
		{
			referenceDelta[index] = Subtract(
				a_targetFeet.vertices[index],
				a_sourceReference.vertices[index]);
			if (!Finite(referenceDelta[index]))
			{
				return FinishWithStatus(
					std::move(result),
					ShapeFitStatus::invalidInput,
					"reference_delta_not_finite");
			}
		}

		std::vector<Vec3> candidate(
			a_currentStocking.vertices.begin(),
			a_currentStocking.vertices.end());
		std::vector<Vec3> transferDisplacement(
			candidate.size(),
			Vec3{});
		std::vector<std::uint8_t> moved(candidate.size(), 0);
		std::vector<std::uint8_t> clearanceEligible(
			candidate.size(),
			0);
		const auto currentNormals = BuildSmoothNormals(
			a_currentStocking.vertices,
			a_currentStocking.triangles);

		for (std::size_t vertexIndex = 0;
		     vertexIndex < candidate.size();
		     ++vertexIndex)
		{
			++result.stats.eligibleVertices;
			const auto sourceWeight = NormalizeWeight(
				a_stockingFootWeights[vertexIndex],
				a_stockingToeWeights[vertexIndex]);
			if (!sourceWeight.usable)
			{
				continue;
			}
			const auto& flatPoint =
				a_flatStocking.vertices[vertexIndex];
			const int side = SideOf(flatPoint.x);
			if (side == 0)
			{
				continue;
			}
			WeightedBinding binding;
			if (!FindWeightedBinding(
					flatPoint,
					sourceWeight,
					a_sourceReference,
					sourceSurfaces[
						static_cast<std::size_t>(
							side < 0 ? 0 : 1)],
					a_config,
					binding))
			{
				continue;
			}
			++result.stats.boundVertices;
			const auto& triangle =
				sourceSurfaces[
					static_cast<std::size_t>(
						side < 0 ? 0 : 1)]
					.triangles[binding.triangle];
			const Vec3 interpolated = Add(
				Add(
					Scale(
						referenceDelta[triangle.a],
						binding.hit.a),
					Scale(
						referenceDelta[triangle.b],
						binding.hit.b)),
				Scale(
					referenceDelta[triangle.c],
					binding.hit.c));
			const Vec3 referenceTarget = Add(
				flatPoint,
				interpolated);

			const float regionConfidence = std::clamp(
				sourceWeight.confidence,
				0.0F,
				1.0F);
			const float smoothConfidence =
				std::min(
					regionConfidence,
					SmoothStep(
						regionConfidence));
			const float transferScale =
				a_config.strength * smoothConfidence;
			if (transferScale <= kEpsilon)
			{
				continue;
			}
			if (regionConfidence >= 0.35F)
			{
				clearanceEligible[vertexIndex] = 1;
			}

			// The transferred target is anchored to the flat-foot stocking.
			// Blending from the live NoHeel pose made an oversized manual
			// slider value (for example NoHeel=-0.55) amplify the boundary
			// discontinuity until COCO's otherwise valid transfer flipped.
			const float flatBlend =
				smoothConfidence *
				a_config.strength;
			const Vec3 currentPoint =
				a_currentStocking.vertices[vertexIndex];
			const Vec3 finalPoint{
				currentPoint.x +
					(flatPoint.x - currentPoint.x) *
						flatBlend +
					(referenceTarget.x - flatPoint.x) *
						transferScale,
				currentPoint.y +
					(flatPoint.y - currentPoint.y) *
						flatBlend +
					(referenceTarget.y - flatPoint.y) *
						transferScale,
				currentPoint.z +
					(flatPoint.z - currentPoint.z) *
						flatBlend +
					(referenceTarget.z - flatPoint.z) *
						transferScale
			};
			const Vec3 displacement = Subtract(
				finalPoint,
				a_currentStocking.vertices[vertexIndex]);
			if (Length(displacement) <= kEpsilon)
			{
				continue;
			}
			transferDisplacement[vertexIndex] =
				displacement;
			moved[vertexIndex] = 1;
		}

		StabilizeReferenceShapeFitDisplacement(
			a_currentStocking,
			a_stockingFootWeights,
			a_stockingToeWeights,
			a_config,
			transferDisplacement);

		for (std::size_t index = 0;
		     index < candidate.size();
		     ++index)
		{
			const Vec3 displacement =
				transferDisplacement[index];
			if (Length(displacement) <= kEpsilon)
			{
				candidate[index] =
					a_currentStocking
						.vertices[index];
				moved[index] = 0;
				continue;
			}
			candidate[index] = Add(
				a_currentStocking.vertices[index],
				displacement);
			moved[index] = 1;
		}

		if (result.stats.boundVertices == 0 ||
		    std::ranges::none_of(
				moved,
				[](const std::uint8_t a_value) {
					return a_value != 0;
				}))
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"stocking_could_not_bind_to_reference_feet");
		}

		// Clearance is a real signed-distance correction against the target
		// foot surface. It is bounded per vertex, matching the verified
		// reference path; an unbounded repeated push amplified local folds.
		const auto preClearance = candidate;
		std::vector<float> clearanceApplied(
			candidate.size(),
			0.0F);
		std::size_t clearanceFixes = 0;
		for (std::uint32_t pass = 0;
		     pass < kMaximumClearancePasses;
		     ++pass)
		{
			bool changed = false;
			for (std::size_t vertexIndex = 0;
			     vertexIndex < candidate.size();
			     ++vertexIndex)
			{
				if (!clearanceEligible[vertexIndex])
				{
					continue;
				}
				const auto sourceWeight = NormalizeWeight(
					a_stockingFootWeights[vertexIndex],
					a_stockingToeWeights[vertexIndex]);
				if (!sourceWeight.usable)
				{
					continue;
				}
				const int side = SideOf(candidate[vertexIndex].x);
				if (side == 0)
				{
					continue;
				}
				WeightedBinding binding;
				if (!FindWeightedBinding(
						candidate[vertexIndex],
						sourceWeight,
						a_targetFeet,
						targetSurfaces[
							static_cast<std::size_t>(
								side < 0 ? 0 : 1)],
						a_config,
						binding))
				{
					continue;
				}
				const float signedDistance = Dot(
					Subtract(
						candidate[vertexIndex],
						binding.hit.point),
					binding.hit.normal);
				const float deficit =
					a_config.targetClearance - signedDistance;
				if (deficit <= kEpsilon)
				{
					continue;
				}
				const float remaining = std::max(
					0.0F,
					kMaximumClearanceFix -
						clearanceApplied[vertexIndex]);
				if (remaining <= kEpsilon)
				{
					continue;
				}
				const float correction = std::min(
					deficit,
					remaining);
				candidate[vertexIndex] = Add(
					candidate[vertexIndex],
					Scale(binding.hit.normal, correction));
				clearanceApplied[vertexIndex] += correction;
				++clearanceFixes;
				changed = true;
			}
			if (!changed)
			{
				break;
			}
		}
		auto constraints =
			ApplyLocalShapeFitConstraints(
				a_flatStocking,
				a_config,
				candidate);
		if ((constraints.flippedTriangles != 0 ||
		     !constraints.valid) &&
		    clearanceFixes != 0)
		{
			auto withoutClearance = preClearance;
			auto fallbackConstraints =
				ApplyLocalShapeFitConstraints(
					a_flatStocking,
					a_config,
					withoutClearance);
			if (fallbackConstraints.flippedTriangles == 0 &&
			    fallbackConstraints.valid)
			{
				candidate = std::move(withoutClearance);
				constraints = fallbackConstraints;
				clearanceFixes = 0;
			}
		}
		result.stats.clearanceFixes = clearanceFixes;
		result.stats.flippedTriangles =
			constraints.flippedTriangles;
		result.stats.minimumEdgeRatio =
			constraints.minimumEdgeRatio;
		result.stats.maximumEdgeRatio =
			constraints.maximumEdgeRatio;
		result.stats.localFallbackVertices =
			constraints.localFallbackVertices;
		if (result.stats.flippedTriangles != 0)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::rejectedFlips,
				"reference_shape_fit_would_flip_triangles");
		}
		if (!constraints.valid)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::rejectedStretch,
				"reference_shape_fit_would_exceed_edge_stretch_limit");
		}

		for (std::size_t index = 0;
		     index < candidate.size();
		     ++index)
		{
			const Vec3 delta = Subtract(
				candidate[index],
				a_currentStocking.vertices[index]);
			const float magnitude = Length(delta);
			if (magnitude <= kEpsilon)
			{
				continue;
			}
			++result.stats.movedVertices;
			if (Dot(delta, currentNormals[index]) >= 0.0F)
			{
				++result.stats.pushedVertices;
				result.stats.maxPushObserved =
					std::max(
						result.stats.maxPushObserved,
						magnitude);
			}
			else
			{
				++result.stats.pulledVertices;
				result.stats.maxPullObserved =
					std::max(
						result.stats.maxPullObserved,
						magnitude);
			}
		}
		if (result.stats.movedVertices == 0)
		{
			return FinishWithStatus(
				std::move(result),
				ShapeFitStatus::noCandidate,
				"reference_shape_fit_made_no_change");
		}

		result.normals = BuildSmoothNormals(
			candidate,
			a_currentStocking.triangles);
		result.vertices = std::move(candidate);
		result.status = ShapeFitStatus::planned;
		result.reason = "exact_reference_shape_transfer";
		return result;
	}
}
