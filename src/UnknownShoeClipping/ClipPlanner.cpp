#include "UnknownShoeClipping/ClipPlanner.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace CosAdaptive::Clipping
{
	namespace
	{
		constexpr double kEpsilon = 1.0e-9;
		constexpr std::uint32_t kMaxGridReach = 8;
		constexpr std::uint32_t kMaxCellsPerTriangle = 4096;

		struct CellKey
		{
			std::int64_t x{};
			std::int64_t y{};
			std::int64_t z{};

			bool operator==(const CellKey&) const = default;
		};

		struct CellHash
		{
			std::size_t operator()(const CellKey& a_key) const noexcept
			{
				auto mix = [](std::uint64_t a_value) {
					a_value ^= a_value >> 30;
					a_value *= 0xbf58476d1ce4e5b9ULL;
					a_value ^= a_value >> 27;
					a_value *= 0x94d049bb133111ebULL;
					a_value ^= a_value >> 31;
					return a_value;
				};
				const auto value =
					mix(static_cast<std::uint64_t>(a_key.x)) ^
					(mix(static_cast<std::uint64_t>(a_key.y)) << 1) ^
					(mix(static_cast<std::uint64_t>(a_key.z)) << 2);
				return static_cast<std::size_t>(value);
			}
		};

		struct EdgeKey
		{
			std::uint32_t a{};
			std::uint32_t b{};

			bool operator==(const EdgeKey&) const = default;
		};

		struct EdgeHash
		{
			std::size_t operator()(const EdgeKey& a_key) const noexcept
			{
				return (static_cast<std::size_t>(a_key.a) << 32U) |
				       static_cast<std::size_t>(a_key.b);
			}
		};

		struct ShoeTriangle
		{
			Vec3 v0;
			Vec3 v1;
			Vec3 v2;
			Vec3 normal;
			bool protectedByBoundary{ false };
		};

		struct Grid
		{
			std::unordered_map<CellKey, std::vector<std::uint32_t>, CellHash> cells;
		};

		struct RayHit
		{
			double distance{ std::numeric_limits<double>::infinity() };
		};

		bool IsFinite(const Vec3& a_value) noexcept
		{
			return std::isfinite(a_value.x) &&
			       std::isfinite(a_value.y) &&
			       std::isfinite(a_value.z);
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

		double DotD(const Vec3& a_lhs, const Vec3& a_rhs) noexcept
		{
			return static_cast<double>(a_lhs.x) * a_rhs.x +
			       static_cast<double>(a_lhs.y) * a_rhs.y +
			       static_cast<double>(a_lhs.z) * a_rhs.z;
		}

		bool Normalize(const Vec3& a_value, Vec3& a_result) noexcept
		{
			const double length = std::sqrt(DotD(a_value, a_value));
			if (!std::isfinite(length) || length <= kEpsilon)
			{
				return false;
			}
			const double inverse = 1.0 / length;
			a_result = {
				static_cast<float>(a_value.x * inverse),
				static_cast<float>(a_value.y * inverse),
				static_cast<float>(a_value.z * inverse)
			};
			return IsFinite(a_result);
		}

		Vec3 Negated(const Vec3& a_value) noexcept
		{
			return { -a_value.x, -a_value.y, -a_value.z };
		}

		EdgeKey MakeEdge(const std::uint32_t a_lhs, const std::uint32_t a_rhs) noexcept
		{
			return {
				std::min(a_lhs, a_rhs),
				std::max(a_lhs, a_rhs)
			};
		}

		void AddAdjacent(
			std::vector<std::vector<std::uint32_t>>& a_adjacent,
			const std::uint32_t a_lhs,
			const std::uint32_t a_rhs)
		{
			if (a_lhs == a_rhs)
			{
				return;
			}
			a_adjacent[a_lhs].push_back(a_rhs);
			a_adjacent[a_rhs].push_back(a_lhs);
		}

		void SortAndUnique(std::vector<std::uint32_t>& a_values)
		{
			std::ranges::sort(a_values);
			a_values.erase(
				std::unique(a_values.begin(), a_values.end()),
				a_values.end());
		}

		PlanResult Invalid(std::string_view a_reason)
		{
			return {
				.status = PlanStatus::invalidInput,
				.reason = a_reason
			};
		}

		bool ValidConfig(const PlannerConfig& a_config) noexcept
		{
			return std::isfinite(a_config.maxCoverDistance) &&
			       a_config.maxCoverDistance > 0.0F &&
			       std::isfinite(a_config.cellSize) &&
			       a_config.cellSize > 0.0F &&
			       std::isfinite(a_config.minimumNormalAlignment) &&
			       a_config.minimumNormalAlignment >= 0.0F &&
			       a_config.minimumNormalAlignment <= 1.0F &&
			       std::isfinite(a_config.maxHiddenTriangleFraction) &&
			       a_config.maxHiddenTriangleFraction >= 0.0F &&
			       a_config.maxHiddenTriangleFraction <= 1.0F &&
			       std::isfinite(a_config.toeRegionDepth) &&
			       a_config.toeRegionDepth >= 0.0F &&
			       std::isfinite(a_config.toeCoverDistance) &&
			       a_config.toeCoverDistance > 0.0F &&
			       std::isfinite(a_config.toeMinimumNormalAlignment) &&
			       a_config.toeMinimumNormalAlignment >= 0.0F &&
			       a_config.toeMinimumNormalAlignment <= 1.0F &&
			       std::isfinite(a_config.toeOverflowDistance) &&
			       a_config.toeOverflowDistance >= 0.0F &&
			       std::isfinite(a_config.toeOverflowMargin) &&
			       a_config.toeOverflowMargin >= 0.0F &&
			       std::isfinite(a_config.envelopeOverflowMargin) &&
			       a_config.envelopeOverflowMargin >= 0.0F &&
			       std::isfinite(a_config.envelopeVerticalMargin) &&
			       a_config.envelopeVerticalMargin >= 0.0F &&
			       std::isfinite(a_config.surfaceOverflowDistance) &&
			       a_config.surfaceOverflowDistance >= 0.0F &&
			       std::isfinite(a_config.surfaceOverflowMinimumNormalAlignment) &&
			       a_config.surfaceOverflowMinimumNormalAlignment >= 0.0F &&
			       a_config.surfaceOverflowMinimumNormalAlignment <= 1.0F &&
			       a_config.surfaceOverflowMaxVerticesPerSeed <= 1024 &&
			       a_config.surfaceOverflowMaxVerticesPerSeedMultiplier <= 16 &&
			       a_config.surfaceOverflowMaxVerticesTotal <= 4096 &&
			       std::isfinite(a_config.islandCleanupDistance) &&
			       a_config.islandCleanupDistance >= 0.0F &&
			       a_config.bridgeCleanupErosionRings <= 8;
		}

		bool TryCellCoordinate(
			const float a_value,
			const float a_cellSize,
			std::int64_t& a_result) noexcept
		{
			if (!std::isfinite(a_value) || !std::isfinite(a_cellSize) || a_cellSize <= 0.0F)
			{
				return false;
			}
			const double coordinate = std::floor(static_cast<double>(a_value) / a_cellSize);
			if (coordinate < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
			    coordinate > static_cast<double>(std::numeric_limits<std::int32_t>::max()))
			{
				return false;
			}
			a_result = static_cast<std::int64_t>(coordinate);
			return true;
		}

		bool BuildShoeSurface(
			const MeshView& a_shoe,
			const PlannerConfig& a_config,
			std::vector<ShoeTriangle>& a_triangles,
			PlanStats& a_stats)
		{
			std::unordered_map<EdgeKey, std::uint32_t, EdgeHash> edgeCounts;
			std::vector<std::vector<std::uint32_t>> adjacent(a_shoe.vertices.size());
			for (const auto& indices : a_shoe.triangles)
			{
				if (indices[0] >= a_shoe.vertices.size() ||
				    indices[1] >= a_shoe.vertices.size() ||
				    indices[2] >= a_shoe.vertices.size())
				{
					return false;
				}
				const auto& v0 = a_shoe.vertices[indices[0]];
				const auto& v1 = a_shoe.vertices[indices[1]];
				const auto& v2 = a_shoe.vertices[indices[2]];
				Vec3 normal;
				if (!Normalize(Cross(Subtract(v1, v0), Subtract(v2, v0)), normal))
				{
					continue;
				}
				for (const auto edge :
					{ MakeEdge(indices[0], indices[1]),
						MakeEdge(indices[1], indices[2]),
						MakeEdge(indices[2], indices[0]) })
				{
					++edgeCounts[edge];
					AddAdjacent(adjacent, edge.a, edge.b);
				}
			}
			for (auto& neighbors : adjacent)
			{
				SortAndUnique(neighbors);
			}

			std::vector<std::uint8_t> protectedVertices(a_shoe.vertices.size(), 0);
			if (a_config.shoeBoundaryRings != 0)
			{
				for (const auto& [edge, count] : edgeCounts)
				{
					if (count == 1)
					{
						protectedVertices[edge.a] = 1;
						protectedVertices[edge.b] = 1;
					}
				}
				for (std::uint32_t ring = 1; ring < a_config.shoeBoundaryRings; ++ring)
				{
					auto expanded = protectedVertices;
					for (std::size_t vertex = 0; vertex < protectedVertices.size(); ++vertex)
					{
						if (!protectedVertices[vertex])
						{
							continue;
						}
						for (const auto neighbor : adjacent[vertex])
						{
							expanded[neighbor] = 1;
						}
					}
					protectedVertices = std::move(expanded);
				}
			}

			a_triangles.clear();
			for (const auto& indices : a_shoe.triangles)
			{
				if (indices[0] >= a_shoe.vertices.size() ||
				    indices[1] >= a_shoe.vertices.size() ||
				    indices[2] >= a_shoe.vertices.size())
				{
					continue;
				}
				const auto& v0 = a_shoe.vertices[indices[0]];
				const auto& v1 = a_shoe.vertices[indices[1]];
				const auto& v2 = a_shoe.vertices[indices[2]];
				Vec3 normal;
				if (!Normalize(Cross(Subtract(v1, v0), Subtract(v2, v0)), normal))
				{
					continue;
				}
				const bool protectedByBoundary =
					protectedVertices[indices[0]] ||
					protectedVertices[indices[1]] ||
					protectedVertices[indices[2]];
				a_triangles.push_back({
					.v0 = v0,
					.v1 = v1,
					.v2 = v2,
					.normal = normal,
					.protectedByBoundary = protectedByBoundary
				});
			}

			a_stats.shoeTriangles = a_triangles.size();
			a_stats.protectedShoeTriangles = static_cast<std::size_t>(
				std::ranges::count_if(
					a_triangles,
					[](const ShoeTriangle& a_triangle) {
						return a_triangle.protectedByBoundary;
					}));
			return !a_triangles.empty();
		}

		bool BuildGrid(
			const std::vector<ShoeTriangle>& a_triangles,
			const PlannerConfig& a_config,
			Grid& a_grid)
		{
			for (std::uint32_t index = 0; index < a_triangles.size(); ++index)
			{
				const auto& triangle = a_triangles[index];
				if (triangle.protectedByBoundary)
				{
					continue;
				}
				const float lowX = std::min({ triangle.v0.x, triangle.v1.x, triangle.v2.x });
				const float lowY = std::min({ triangle.v0.y, triangle.v1.y, triangle.v2.y });
				const float lowZ = std::min({ triangle.v0.z, triangle.v1.z, triangle.v2.z });
				const float highX = std::max({ triangle.v0.x, triangle.v1.x, triangle.v2.x });
				const float highY = std::max({ triangle.v0.y, triangle.v1.y, triangle.v2.y });
				const float highZ = std::max({ triangle.v0.z, triangle.v1.z, triangle.v2.z });
				std::int64_t minX{};
				std::int64_t minY{};
				std::int64_t minZ{};
				std::int64_t maxX{};
				std::int64_t maxY{};
				std::int64_t maxZ{};
				if (!TryCellCoordinate(lowX, a_config.cellSize, minX) ||
				    !TryCellCoordinate(lowY, a_config.cellSize, minY) ||
				    !TryCellCoordinate(lowZ, a_config.cellSize, minZ) ||
				    !TryCellCoordinate(highX, a_config.cellSize, maxX) ||
				    !TryCellCoordinate(highY, a_config.cellSize, maxY) ||
				    !TryCellCoordinate(highZ, a_config.cellSize, maxZ))
				{
					return false;
				}
				const auto spanX = static_cast<std::uint64_t>(maxX - minX + 1);
				const auto spanY = static_cast<std::uint64_t>(maxY - minY + 1);
				const auto spanZ = static_cast<std::uint64_t>(maxZ - minZ + 1);
				if (spanX > kMaxCellsPerTriangle ||
				    spanY > kMaxCellsPerTriangle / spanX)
				{
					return false;
				}
				const auto spanXY = spanX * spanY;
				if (spanZ > kMaxCellsPerTriangle / spanXY)
				{
					return false;
				}
				const std::uint64_t cellCount = spanXY * spanZ;
				if (cellCount > kMaxCellsPerTriangle)
				{
					return false;
				}
				for (auto x = minX; x <= maxX; ++x)
				{
					for (auto y = minY; y <= maxY; ++y)
					{
						for (auto z = minZ; z <= maxZ; ++z)
						{
							a_grid.cells[{ x, y, z }].push_back(index);
						}
					}
				}
			}
			return true;
		}

		RayHit Intersect(
			const Vec3& a_origin,
			const Vec3& a_direction,
			const ShoeTriangle& a_triangle,
			const double a_maxDistance,
			const double a_minimumAlignment)
		{
			const Vec3 edge1 = Subtract(a_triangle.v1, a_triangle.v0);
			const Vec3 edge2 = Subtract(a_triangle.v2, a_triangle.v0);
			const Vec3 pvec = Cross(a_direction, edge2);
			const double determinant = DotD(edge1, pvec);
			if (std::abs(determinant) <= kEpsilon)
			{
				return {};
			}
			const double inverse = 1.0 / determinant;
			const Vec3 tvec = Subtract(a_origin, a_triangle.v0);
			const double u = DotD(tvec, pvec) * inverse;
			if (u < -kEpsilon || u > 1.0 + kEpsilon)
			{
				return {};
			}
			const Vec3 qvec = Cross(tvec, edge1);
			const double v = DotD(a_direction, qvec) * inverse;
			if (v < -kEpsilon || u + v > 1.0 + kEpsilon)
			{
				return {};
			}
			const double distance = DotD(edge2, qvec) * inverse;
			if (distance < -kEpsilon || distance > a_maxDistance)
			{
				return {};
			}
			if (std::abs(DotD(a_triangle.normal, a_direction)) < a_minimumAlignment)
			{
				return {};
			}
			return { std::max(0.0, distance) };
		}

		double PointTriangleDistanceSquared(
			const Vec3& a_point,
			const Vec3& a_a,
			const Vec3& a_b,
			const Vec3& a_c) noexcept
		{
			const Vec3 ab = Subtract(a_b, a_a);
			const Vec3 ac = Subtract(a_c, a_a);
			const Vec3 ap = Subtract(a_point, a_a);
			const double d1 = DotD(ab, ap);
			const double d2 = DotD(ac, ap);
			if (d1 <= 0.0 && d2 <= 0.0)
			{
				return DotD(ap, ap);
			}

			const Vec3 bp = Subtract(a_point, a_b);
			const double d3 = DotD(ab, bp);
			const double d4 = DotD(ac, bp);
			if (d3 >= 0.0 && d4 <= d3)
			{
				return DotD(bp, bp);
			}

			const double vc = d1 * d4 - d3 * d2;
			if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0)
			{
				const double v = d1 / (d1 - d3);
				const Vec3 closest{
					static_cast<float>(a_a.x + static_cast<double>(ab.x) * v),
					static_cast<float>(a_a.y + static_cast<double>(ab.y) * v),
					static_cast<float>(a_a.z + static_cast<double>(ab.z) * v)
				};
				const Vec3 delta = Subtract(a_point, closest);
				return DotD(delta, delta);
			}

			const Vec3 cp = Subtract(a_point, a_c);
			const double d5 = DotD(ab, cp);
			const double d6 = DotD(ac, cp);
			if (d6 >= 0.0 && d5 <= d6)
			{
				return DotD(cp, cp);
			}

			const double vb = d5 * d2 - d1 * d6;
			if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0)
			{
				const double w = d2 / (d2 - d6);
				const Vec3 closest{
					static_cast<float>(a_a.x + static_cast<double>(ac.x) * w),
					static_cast<float>(a_a.y + static_cast<double>(ac.y) * w),
					static_cast<float>(a_a.z + static_cast<double>(ac.z) * w)
				};
				const Vec3 delta = Subtract(a_point, closest);
				return DotD(delta, delta);
			}

			const double va = d3 * d6 - d5 * d4;
			if (va <= 0.0 &&
			    (d4 - d3) >= 0.0 &&
			    (d5 - d6) >= 0.0)
			{
				const double denominator = (d4 - d3) + (d5 - d6);
				const double w = denominator > kEpsilon ?
					(d4 - d3) / denominator :
					0.0;
				const Vec3 bc = Subtract(a_c, a_b);
				const Vec3 closest{
					static_cast<float>(a_b.x + static_cast<double>(bc.x) * w),
					static_cast<float>(a_b.y + static_cast<double>(bc.y) * w),
					static_cast<float>(a_b.z + static_cast<double>(bc.z) * w)
				};
				const Vec3 delta = Subtract(a_point, closest);
				return DotD(delta, delta);
			}

			const double denominator = va + vb + vc;
			const double inverse = denominator > kEpsilon ?
				1.0 / denominator :
				0.0;
			const double v = vb * inverse;
			const double w = vc * inverse;
			const Vec3 closest{
				static_cast<float>(
					a_a.x + static_cast<double>(ab.x) * v +
					static_cast<double>(ac.x) * w),
				static_cast<float>(
					a_a.y + static_cast<double>(ab.y) * v +
					static_cast<double>(ac.y) * w),
				static_cast<float>(
					a_a.z + static_cast<double>(ab.z) * v +
					static_cast<double>(ac.z) * w)
			};
			const Vec3 delta = Subtract(a_point, closest);
			return DotD(delta, delta);
		}

		void AppendCandidates(
			const Grid& a_grid,
			const PlannerConfig& a_config,
			const std::uint32_t a_reach,
			const Vec3& a_point,
			const std::vector<ShoeTriangle>& a_triangles,
			std::vector<std::uint32_t>& a_stampedTriangles,
			std::vector<std::uint32_t>& a_candidates,
			std::uint32_t& a_token)
		{
			std::int64_t x{};
			std::int64_t y{};
			std::int64_t z{};
			if (!TryCellCoordinate(a_point.x, a_config.cellSize, x) ||
			    !TryCellCoordinate(a_point.y, a_config.cellSize, y) ||
			    !TryCellCoordinate(a_point.z, a_config.cellSize, z))
			{
				return;
			}
			a_candidates.clear();
			if (++a_token == 0)
			{
				std::ranges::fill(a_stampedTriangles, 0);
				a_token = 1;
			}
			for (std::int64_t dx = -static_cast<std::int64_t>(a_reach);
			     dx <= static_cast<std::int64_t>(a_reach);
			     ++dx)
			{
				for (std::int64_t dy = -static_cast<std::int64_t>(a_reach);
				     dy <= static_cast<std::int64_t>(a_reach);
				     ++dy)
				{
					for (std::int64_t dz = -static_cast<std::int64_t>(a_reach);
					     dz <= static_cast<std::int64_t>(a_reach);
					     ++dz)
					{
						const auto found = a_grid.cells.find({ x + dx, y + dy, z + dz });
						if (found == a_grid.cells.end())
						{
							continue;
						}
						for (const auto triangle : found->second)
						{
							if (a_stampedTriangles[triangle] == a_token ||
							    a_triangles[triangle].protectedByBoundary)
							{
								continue;
							}
							a_stampedTriangles[triangle] = a_token;
							a_candidates.push_back(triangle);
						}
					}
				}
			}
		}

		PlanResult Finish(
			PlanStatus a_status,
			std::string_view a_reason,
			PlanResult&& a_result)
		{
			a_result.status = a_status;
			a_result.reason = a_reason;
			return std::move(a_result);
		}

		void CleanupDisconnectedIslands(
			const std::span<const Vec3> a_vertices,
			const std::span<const std::uint8_t> a_eligible,
			const std::span<const std::array<std::uint32_t, 3>> a_triangles,
			const std::span<const float> a_surfaceDistanceSquared,
			const float a_cleanupDistance,
			const std::uint32_t a_maxTriangles,
			std::vector<std::uint8_t>& a_hideMask,
			std::vector<std::uint8_t>& a_hiddenTriangleMask,
			PlanStats& a_stats)
		{
			if (a_cleanupDistance <= 0.0F ||
			    a_maxTriangles == 0 ||
			    a_triangles.empty() ||
			    a_triangles.size() > std::numeric_limits<std::uint32_t>::max())
			{
				return;
			}

			constexpr auto kNoComponent =
				std::numeric_limits<std::uint32_t>::max();
			const auto triangleCount =
				static_cast<std::uint32_t>(a_triangles.size());
			std::vector<std::uint32_t> parents(triangleCount, kNoComponent);
			std::vector<std::uint32_t> vertexOwner(a_vertices.size(), kNoComponent);

			const auto findRoot = [&](std::uint32_t a_node) {
				auto root = a_node;
				while (parents[root] != root)
				{
					root = parents[root];
				}
				while (parents[a_node] != a_node)
				{
					const auto next = parents[a_node];
					parents[a_node] = root;
					a_node = next;
				}
				return root;
			};
			const auto unite = [&](const std::uint32_t a_left, const std::uint32_t a_right) {
				const auto leftRoot = findRoot(a_left);
				const auto rightRoot = findRoot(a_right);
				if (leftRoot != rightRoot)
				{
					parents[rightRoot] = leftRoot;
				}
			};

			for (std::uint32_t index = 0; index < triangleCount; ++index)
			{
				const auto& triangle = a_triangles[index];
				if (a_hideMask[triangle[0]] &&
				    a_hideMask[triangle[1]] &&
				    a_hideMask[triangle[2]])
				{
					continue;
				}
				parents[index] = index;
				for (const auto vertex : triangle)
				{
					if (vertexOwner[vertex] == kNoComponent)
					{
						vertexOwner[vertex] = index;
					}
					else
					{
						unite(vertexOwner[vertex], index);
					}
				}
			}

			std::vector<std::uint32_t> componentTriangles(triangleCount, 0);
			for (std::uint32_t index = 0; index < triangleCount; ++index)
			{
				if (parents[index] != kNoComponent)
				{
					++componentTriangles[findRoot(index)];
				}
			}

			auto largestComponent = kNoComponent;
			auto largestTriangleCount = std::uint32_t{ 0 };
			for (std::uint32_t index = 0; index < triangleCount; ++index)
			{
				if (componentTriangles[index] > largestTriangleCount)
				{
					largestTriangleCount = componentTriangles[index];
					largestComponent = index;
				}
			}

			std::vector<std::uint32_t> vertexComponent(
				a_vertices.size(),
				kNoComponent);
			std::vector<std::uint32_t> componentVertices(triangleCount, 0);
			std::vector<std::uint32_t> componentNearVertices(triangleCount, 0);
			std::vector<std::uint8_t> componentHasIneligibleVertex(
				triangleCount,
				0);
			const auto maxDistanceSquared =
				a_cleanupDistance * a_cleanupDistance;
			for (std::uint32_t index = 0; index < triangleCount; ++index)
			{
				if (parents[index] == kNoComponent)
				{
					continue;
				}
				const auto root = findRoot(index);
				for (const auto vertex : a_triangles[index])
				{
					if (vertexComponent[vertex] != kNoComponent)
					{
						continue;
					}
					vertexComponent[vertex] = root;
					++componentVertices[root];
					if (!a_eligible[vertex])
					{
						componentHasIneligibleVertex[root] = 1;
					}
					if (a_surfaceDistanceSquared[vertex] <= maxDistanceSquared)
					{
						++componentNearVertices[root];
					}
				}
			}

			std::vector<std::uint8_t> selectedComponents(triangleCount, 0);
			for (std::uint32_t index = 0; index < triangleCount; ++index)
			{
				const auto triangleCountInComponent = componentTriangles[index];
				const auto vertexCountInComponent = componentVertices[index];
				if (triangleCountInComponent == 0 ||
				    index == largestComponent ||
				    triangleCountInComponent > a_maxTriangles ||
				    componentHasIneligibleVertex[index] ||
				    vertexCountInComponent == 0 ||
				    static_cast<std::size_t>(componentNearVertices[index]) * 4U <
				        static_cast<std::size_t>(vertexCountInComponent) * 3U)
				{
					continue;
				}
				selectedComponents[index] = 1;
			}

			std::vector<std::uint8_t> countedVertices(a_vertices.size(), 0);
			for (std::uint32_t index = 0; index < triangleCount; ++index)
			{
				if (parents[index] == kNoComponent ||
				    !selectedComponents[findRoot(index)])
				{
					continue;
				}
				for (const auto vertex : a_triangles[index])
				{
					if (!countedVertices[vertex])
					{
						countedVertices[vertex] = 1;
						++a_stats.islandCleanupVertices;
					}
				}
				a_hiddenTriangleMask[index] = 1;
				++a_stats.islandCleanupTriangles;
			}
		}

		void CleanupBridgedFootSoleResidue(
			const std::span<const Vec3> a_vertices,
			const std::span<const std::uint8_t> a_eligible,
			const std::span<const std::array<std::uint32_t, 3>> a_triangles,
			const std::span<const float> a_surfaceDistanceSquared,
			const float a_cleanupDistance,
			const std::uint32_t a_maxTriangles,
			const std::uint32_t a_erosionRings,
			const float a_toeThreshold,
			const float a_shoeMinZ,
			const float a_shoeMaxZ,
			std::vector<std::uint8_t>& a_hiddenTriangleMask,
			PlanStats& a_stats)
		{
			if (a_cleanupDistance <= 0.0F ||
			    a_maxTriangles == 0 ||
			    a_erosionRings == 0 ||
			    a_triangles.empty() ||
			    !std::isfinite(a_shoeMinZ) ||
			    !std::isfinite(a_shoeMaxZ) ||
			    a_shoeMaxZ <= a_shoeMinZ)
			{
				return;
			}

			const auto triangleCount = a_triangles.size();
			std::unordered_map<EdgeKey, std::vector<std::uint32_t>, EdgeHash> edgeTriangles;
			for (std::uint32_t index = 0; index < triangleCount; ++index)
			{
				const auto& triangle = a_triangles[index];
				for (const auto edge :
					{ MakeEdge(triangle[0], triangle[1]),
						MakeEdge(triangle[1], triangle[2]),
						MakeEdge(triangle[2], triangle[0]) })
				{
					edgeTriangles[edge].push_back(index);
				}
			}
			std::vector<std::vector<std::uint32_t>> triangleAdjacent(triangleCount);
			for (const auto& [_, triangles] : edgeTriangles)
			{
				for (std::size_t i = 0; i < triangles.size(); ++i)
				{
					for (std::size_t j = i + 1; j < triangles.size(); ++j)
					{
						AddAdjacent(triangleAdjacent, triangles[i], triangles[j]);
					}
				}
			}
			for (auto& neighbors : triangleAdjacent)
			{
				SortAndUnique(neighbors);
			}

			const auto maxDistanceSquared =
				a_cleanupDistance * a_cleanupDistance;
			const float soleCeiling =
				a_shoeMinZ + (a_shoeMaxZ - a_shoeMinZ) * 0.40F;
			std::vector<std::uint8_t> candidate(triangleCount, 0);
			for (std::uint32_t index = 0; index < triangleCount; ++index)
			{
				if (a_hiddenTriangleMask[index])
				{
					continue;
				}
				const auto& triangle = a_triangles[index];
				bool inside = true;
				for (const auto vertex : triangle)
				{
					inside =
						inside &&
						a_eligible[vertex] &&
						a_surfaceDistanceSquared[vertex] <= maxDistanceSquared &&
						a_vertices[vertex].y < a_toeThreshold &&
						a_vertices[vertex].z <= soleCeiling;
				}
				candidate[index] = inside ? 1 : 0;
			}

			// Peel candidate triangles from the protected non-candidate body.
			// A one- or two-triangle sole bridge disappears while a broad sole
			// block leaves a core that can be evaluated safely.
			std::vector<std::uint8_t> remaining = candidate;
			for (std::uint32_t ring = 0; ring < a_erosionRings; ++ring)
			{
				std::vector<std::uint32_t> peel;
				for (std::uint32_t index = 0; index < triangleCount; ++index)
				{
					if (!remaining[index])
					{
						continue;
					}
					for (const auto neighbor : triangleAdjacent[index])
					{
						if (!a_hiddenTriangleMask[neighbor] &&
						    !candidate[neighbor])
						{
							peel.push_back(index);
							break;
						}
					}
				}
				for (const auto index : peel)
				{
					remaining[index] = 0;
				}
				if (peel.empty())
				{
					break;
				}
			}

			std::vector<std::uint32_t> component(triangleCount, 0);
			std::uint32_t componentId = 0;
			std::vector<std::uint32_t> stack;
			for (std::uint32_t seed = 0; seed < triangleCount; ++seed)
			{
				if (!remaining[seed] || component[seed] != 0)
				{
					continue;
				}
				++componentId;
				component[seed] = componentId;
				stack.clear();
				stack.push_back(seed);
				while (!stack.empty())
				{
					const auto current = stack.back();
					stack.pop_back();
					for (const auto neighbor : triangleAdjacent[current])
					{
						if (remaining[neighbor] && component[neighbor] == 0)
						{
							component[neighbor] = componentId;
							stack.push_back(neighbor);
						}
					}
				}
			}

			std::vector<std::size_t> componentTriangles(
				static_cast<std::size_t>(componentId) + 1U,
				0);
			for (const auto value : component)
			{
				if (value != 0)
				{
					++componentTriangles[value];
				}
			}
			std::vector<std::uint8_t> selected(
				static_cast<std::size_t>(componentId) + 1U,
				0);
			for (std::uint32_t id = 1; id <= componentId; ++id)
			{
				selected[id] =
					componentTriangles[id] <= a_maxTriangles ? 1 : 0;
			}

			std::vector<std::uint8_t> countedVertices(a_vertices.size(), 0);
			for (std::uint32_t index = 0; index < triangleCount; ++index)
			{
				if (component[index] == 0 || !selected[component[index]])
				{
					continue;
				}
				for (const auto vertex : a_triangles[index])
				{
					if (!countedVertices[vertex])
					{
						countedVertices[vertex] = 1;
						++a_stats.bridgeCleanupVertices;
					}
				}
				a_hiddenTriangleMask[index] = 1;
				++a_stats.bridgeCleanupTriangles;
			}
		}
	}

	const char* StatusName(const PlanStatus a_status) noexcept
	{
		switch (a_status)
		{
		case PlanStatus::planned:
			return "planned";
		case PlanStatus::noCandidate:
			return "no_candidate";
		case PlanStatus::noEligibleVertices:
			return "no_eligible_vertices";
		case PlanStatus::noShoeSurface:
			return "no_shoe_surface";
		case PlanStatus::rejectedHideFraction:
			return "rejected_hide_fraction";
		case PlanStatus::invalidInput:
			return "invalid_input";
		}
		return "invalid_input";
	}

	bool ConvertIndicesToUint16(
		const std::span<const std::uint32_t> a_source,
		std::vector<std::uint16_t>& a_destination)
	{
		if (std::ranges::any_of(
				a_source,
				[](const std::uint32_t a_value) {
					return a_value > std::numeric_limits<std::uint16_t>::max();
				}))
		{
			a_destination.clear();
			return false;
		}
		a_destination.resize(a_source.size());
		std::ranges::transform(
			a_source,
			a_destination.begin(),
			[](const std::uint32_t a_value) {
				return static_cast<std::uint16_t>(a_value);
			});
		return true;
	}

	PlanResult PlanClipping(
		const MeshView& a_stocking,
		const MeshView& a_shoeSurface,
		const PlannerConfig& a_config)
	{
		if (!ValidConfig(a_config))
		{
			return Invalid("invalid_configuration");
		}
		if (a_stocking.vertices.empty() || a_stocking.triangles.empty())
		{
			return Invalid("empty_stocking_mesh");
		}
		if (a_stocking.normals.size() != a_stocking.vertices.size())
		{
			return Invalid("stocking_normal_count_mismatch");
		}
		if (!a_stocking.eligibleVertices.empty() &&
		    a_stocking.eligibleVertices.size() != a_stocking.vertices.size())
		{
			return Invalid("eligible_vertex_count_mismatch");
		}
		for (const auto& vertex : a_stocking.vertices)
		{
			if (!IsFinite(vertex))
			{
				return Invalid("non_finite_stocking_vertex");
			}
		}
		for (const auto& normal : a_stocking.normals)
		{
			if (!IsFinite(normal))
			{
				return Invalid("non_finite_stocking_normal");
			}
		}
		for (const auto& triangle : a_stocking.triangles)
		{
			if (triangle[0] >= a_stocking.vertices.size() ||
			    triangle[1] >= a_stocking.vertices.size() ||
			    triangle[2] >= a_stocking.vertices.size())
			{
				return Invalid("stocking_triangle_index_out_of_range");
			}
		}
		float searchRadius = a_config.maxCoverDistance;
		if (a_config.toeRegionDepth > 0.0F)
		{
			searchRadius = std::max(searchRadius, a_config.toeCoverDistance);
		}
		searchRadius = std::max(searchRadius, a_config.surfaceOverflowDistance);
		searchRadius = std::max(searchRadius, a_config.islandCleanupDistance);
		const double reachRatio =
			std::ceil(static_cast<double>(searchRadius) / a_config.cellSize);
		if (reachRatio > kMaxGridReach)
		{
			return Invalid("grid_reach_too_large");
		}

		PlanResult result;
		result.stats.inputVertices = a_stocking.vertices.size();
		result.stats.inputTriangles = a_stocking.triangles.size();

		std::vector<std::uint8_t> eligible(a_stocking.vertices.size(), 1);
		if (!a_stocking.eligibleVertices.empty())
		{
			eligible.assign(
				a_stocking.eligibleVertices.begin(),
				a_stocking.eligibleVertices.end());
		}
		for (const auto value : eligible)
		{
			if (value)
			{
				++result.stats.eligibleVertices;
			}
		}
		if (result.stats.eligibleVertices == 0)
		{
			return Finish(
				PlanStatus::noEligibleVertices,
				"no_eligible_stocking_vertices",
				std::move(result));
		}

		if (a_shoeSurface.vertices.empty() || a_shoeSurface.triangles.empty())
		{
			return Finish(
				PlanStatus::noShoeSurface,
				"empty_shoe_surface",
				std::move(result));
		}
		for (const auto& vertex : a_shoeSurface.vertices)
		{
			if (!IsFinite(vertex))
			{
				return Invalid("non_finite_shoe_vertex");
			}
		}
		for (const auto& triangle : a_shoeSurface.triangles)
		{
			if (triangle[0] >= a_shoeSurface.vertices.size() ||
			    triangle[1] >= a_shoeSurface.vertices.size() ||
			    triangle[2] >= a_shoeSurface.vertices.size())
			{
				return Invalid("shoe_triangle_index_out_of_range");
			}
		}
		const bool hasFootSoleCleanup =
			a_config.islandCleanupDistance > 0.0F &&
			a_config.maxIslandCleanupTriangles > 0;
		const bool hasToeMode =
			a_config.toeEnabled && a_config.toeRegionDepth > 0.0F;
		if (!a_config.surfaceEnabled && !hasToeMode && !hasFootSoleCleanup)
		{
			return Finish(
				PlanStatus::noCandidate,
				"all_clipping_modes_disabled",
				std::move(result));
		}

		std::vector<ShoeTriangle> shoes;
		shoes.reserve(a_shoeSurface.triangles.size());
		if (!BuildShoeSurface(a_shoeSurface, a_config, shoes, result.stats))
		{
			return Finish(
				PlanStatus::noShoeSurface,
				"no_valid_shoe_triangles",
				std::move(result));
		}
		Grid grid;
		if (!BuildGrid(shoes, a_config, grid))
		{
			return Invalid("shoe_grid_limit_exceeded");
		}
		std::size_t usableShoeTriangles = 0;
		for (const auto& triangle : shoes)
		{
			if (!triangle.protectedByBoundary)
			{
				++usableShoeTriangles;
			}
		}
		if (usableShoeTriangles == 0)
		{
			return Finish(
				PlanStatus::noShoeSurface,
				"shoe_surface_fully_protected_by_boundary",
				std::move(result));
		}
		float shoeMinX = std::numeric_limits<float>::infinity();
		float shoeMaxX = std::numeric_limits<float>::lowest();
		float shoeMinY = std::numeric_limits<float>::infinity();
		float shoeMaxY = std::numeric_limits<float>::lowest();
		float shoeMinZ = std::numeric_limits<float>::infinity();
		float shoeMaxZ = std::numeric_limits<float>::lowest();
		for (const auto& triangle : shoes)
		{
			if (triangle.protectedByBoundary)
			{
				continue;
			}
			for (const auto& vertex : { triangle.v0, triangle.v1, triangle.v2 })
			{
				shoeMinX = std::min(shoeMinX, vertex.x);
				shoeMaxX = std::max(shoeMaxX, vertex.x);
				shoeMinY = std::min(shoeMinY, vertex.y);
				shoeMaxY = std::max(shoeMaxY, vertex.y);
				shoeMinZ = std::min(shoeMinZ, vertex.z);
				shoeMaxZ = std::max(shoeMaxZ, vertex.z);
			}
		}
		const float toeThreshold =
			a_config.toeRegionDepth > 0.0F ?
			shoeMaxY - a_config.toeRegionDepth :
			std::numeric_limits<float>::infinity();
		float toeMinX = std::numeric_limits<float>::infinity();
		float toeMaxX = std::numeric_limits<float>::lowest();
		float toeMinZ = std::numeric_limits<float>::infinity();
		float toeMaxZ = std::numeric_limits<float>::lowest();
		if (a_config.toeRegionDepth > 0.0F)
		{
			for (const auto& triangle : shoes)
			{
				if (triangle.protectedByBoundary)
				{
					continue;
				}
				for (const auto& vertex : { triangle.v0, triangle.v1, triangle.v2 })
				{
					if (vertex.y < toeThreshold)
					{
						continue;
					}
					toeMinX = std::min(toeMinX, vertex.x);
					toeMaxX = std::max(toeMaxX, vertex.x);
					toeMinZ = std::min(toeMinZ, vertex.z);
					toeMaxZ = std::max(toeMaxZ, vertex.z);
				}
			}
		}

		std::vector<std::vector<std::uint32_t>> stockingAdjacent(
			a_stocking.vertices.size());
		for (const auto& triangle : a_stocking.triangles)
		{
			AddAdjacent(stockingAdjacent, triangle[0], triangle[1]);
			AddAdjacent(stockingAdjacent, triangle[1], triangle[2]);
			AddAdjacent(stockingAdjacent, triangle[2], triangle[0]);
			if (eligible[triangle[0]] || eligible[triangle[1]] || eligible[triangle[2]])
			{
				++result.stats.eligibleTriangles;
			}
		}
		for (auto& neighbors : stockingAdjacent)
		{
			SortAndUnique(neighbors);
		}

		std::vector<std::uint8_t> surfaceDirectRaw(
			a_stocking.vertices.size(),
			0);
		std::vector<std::uint8_t> toeDirectRaw(
			a_stocking.vertices.size(),
			0);
		std::vector<float> surfaceDistanceSquared(
			a_stocking.vertices.size(),
			std::numeric_limits<float>::infinity());
		std::vector<std::uint32_t> stamps(shoes.size(), 0);
		std::vector<std::uint32_t> candidates;
		std::uint32_t token = 0;
		const auto reach = static_cast<std::uint32_t>(reachRatio);
		for (std::size_t index = 0; index < a_stocking.vertices.size(); ++index)
		{
			if (!eligible[index])
			{
				continue;
			}
			Vec3 normal;
			if (!Normalize(a_stocking.normals[index], normal))
			{
				continue;
			}
			const bool toeRegion =
				a_config.toeRegionDepth > 0.0F &&
				a_stocking.vertices[index].y >= toeThreshold;
			const bool modeEnabled =
				toeRegion ?
				a_config.toeEnabled :
				a_config.surfaceEnabled;
			const float coverDistance =
				toeRegion ?
				a_config.toeCoverDistance :
				a_config.maxCoverDistance;
			const float normalAlignment =
				toeRegion ?
				a_config.toeMinimumNormalAlignment :
				a_config.minimumNormalAlignment;
			AppendCandidates(
				grid,
				a_config,
				reach,
				a_stocking.vertices[index],
				shoes,
				stamps,
				candidates,
				token);
			double nearest = std::numeric_limits<double>::infinity();
			double nearestSurfaceSquared = std::numeric_limits<double>::infinity();
			for (const auto shoeIndex : candidates)
			{
				const auto& triangle = shoes[shoeIndex];
				if (modeEnabled)
				{
					const auto forward = Intersect(
						a_stocking.vertices[index],
						normal,
						triangle,
						coverDistance,
						normalAlignment);
					const auto reverse = Intersect(
						a_stocking.vertices[index],
						Negated(normal),
						triangle,
						coverDistance,
						normalAlignment);
					nearest = std::min({
						nearest,
						forward.distance,
						reverse.distance
					});
				}
				nearestSurfaceSquared = std::min(
					nearestSurfaceSquared,
					PointTriangleDistanceSquared(
						a_stocking.vertices[index],
						triangle.v0,
						triangle.v1,
						triangle.v2));
			}
			if (std::isfinite(nearestSurfaceSquared))
			{
				surfaceDistanceSquared[index] = static_cast<float>(
					nearestSurfaceSquared);
			}
			if (std::isfinite(nearest))
			{
				if (toeRegion)
				{
					toeDirectRaw[index] = 1;
				}
				else
				{
					surfaceDirectRaw[index] = 1;
				}
				++result.stats.coveredVertices;
			}
		}

		auto surfaceDirect = surfaceDirectRaw;
		for (std::uint32_t ring = 0; ring < a_config.stockingEdgeRings; ++ring)
		{
			auto eroded = surfaceDirect;
			for (std::size_t index = 0; index < surfaceDirect.size(); ++index)
			{
				if (!surfaceDirect[index])
				{
					continue;
				}
				for (const auto neighbor : stockingAdjacent[index])
				{
					if (!surfaceDirect[neighbor])
					{
						eroded[index] = 0;
						break;
					}
				}
			}
			surfaceDirect = std::move(eroded);
		}

		auto toeDirect = toeDirectRaw;
		for (std::uint32_t ring = 0; ring < a_config.stockingEdgeRings; ++ring)
		{
			auto eroded = toeDirect;
			for (std::size_t index = 0; index < toeDirect.size(); ++index)
			{
				if (!toeDirect[index])
				{
					continue;
				}
				const bool keepToeBoundary =
					a_config.relaxToeBoundary &&
					a_config.toeRegionDepth > 0.0F &&
					a_stocking.vertices[index].y >= toeThreshold;
				for (const auto neighbor : stockingAdjacent[index])
				{
					if (!toeDirect[neighbor] && !keepToeBoundary)
					{
						eroded[index] = 0;
						break;
					}
				}
			}
			toeDirect = std::move(eroded);
		}

		for (std::size_t index = 0; index < a_stocking.vertices.size(); ++index)
		{
			if (a_config.surfaceEnabled && surfaceDirect[index])
			{
				++result.stats.surfaceDirectVertices;
			}
			if (a_config.toeEnabled && toeDirect[index])
			{
				++result.stats.toeDirectVertices;
			}
		}
		result.stats.safeCoveredVertices =
			result.stats.surfaceDirectVertices +
			result.stats.toeDirectVertices;

		std::vector<std::uint8_t> hideMask(
			a_stocking.vertices.size(),
			0);
		std::vector<std::uint8_t> surfaceEdge(
			a_stocking.vertices.size(),
			0);
		std::vector<std::uint8_t> toeEdge(
			a_stocking.vertices.size(),
			0);
		for (std::size_t index = 0; index < hideMask.size(); ++index)
		{
			hideMask[index] =
				(a_config.surfaceEnabled && surfaceDirect[index]) ||
				(a_config.toeEnabled && toeDirect[index]) ?
				1 :
				0;
		}
		std::vector<std::uint8_t> hiddenTriangleMask(
			a_stocking.triangles.size(),
			0);
		if (a_config.toeEnabled &&
		    a_config.toeOverflowDistance > 0.0F &&
		    a_config.toeOverflowRings > 0 &&
		    std::isfinite(toeMinX) &&
		    std::isfinite(toeMaxX) &&
		    std::isfinite(toeMinZ) &&
		    std::isfinite(toeMaxZ))
		{
			const float minX = toeMinX - a_config.toeOverflowMargin;
			const float maxX = toeMaxX + a_config.toeOverflowMargin;
			const float minY = toeThreshold;
			const float maxY = shoeMaxY + a_config.toeOverflowDistance;
			const float minZ = toeMinZ - a_config.toeOverflowMargin;
			const float maxZ = toeMaxZ + a_config.toeOverflowMargin;
			std::vector<std::uint8_t> insideToeVolume(
				a_stocking.vertices.size(),
				0);
			for (std::size_t index = 0;
			     index < a_stocking.vertices.size();
			     ++index)
			{
				if (!eligible[index])
				{
					continue;
				}
				const auto& vertex = a_stocking.vertices[index];
				if (vertex.x >= minX &&
				    vertex.x <= maxX &&
				    vertex.y >= minY &&
				    vertex.y <= maxY &&
				    vertex.z >= minZ &&
				    vertex.z <= maxZ)
				{
					insideToeVolume[index] = 1;
				}
			}

			std::vector<std::uint32_t> frontier;
			for (std::size_t index = 0;
			     index < hideMask.size();
			     ++index)
			{
				if (toeDirect[index] &&
				    insideToeVolume[index] &&
				    !hideMask[index])
				{
					hideMask[index] = 1;
					toeEdge[index] = 1;
					frontier.push_back(static_cast<std::uint32_t>(index));
					++result.stats.toeExtendedVertices;
				}
				else if (toeDirect[index] &&
				         insideToeVolume[index])
				{
					frontier.push_back(static_cast<std::uint32_t>(index));
				}
			}

			for (std::uint32_t ring = 0;
			     ring < a_config.toeOverflowRings &&
			     !frontier.empty();
			     ++ring)
			{
				std::vector<std::uint32_t> next;
				for (const auto vertex : frontier)
				{
					for (const auto neighbor : stockingAdjacent[vertex])
					{
						if (!insideToeVolume[neighbor] ||
						    hideMask[neighbor])
						{
							continue;
						}
						hideMask[neighbor] = 1;
						toeEdge[neighbor] = 1;
						next.push_back(neighbor);
						++result.stats.toeExtendedVertices;
					}
				}
				frontier = std::move(next);
			}
		}

		if (a_config.surfaceEnabled &&
		    a_config.envelopeOverflowRings > 0 &&
		    std::isfinite(shoeMinX) &&
		    std::isfinite(shoeMaxX) &&
		    std::isfinite(shoeMinY) &&
		    std::isfinite(shoeMaxY) &&
		    std::isfinite(shoeMinZ) &&
		    std::isfinite(shoeMaxZ))
		{
			const float minX = shoeMinX - a_config.envelopeOverflowMargin;
			const float maxX = shoeMaxX + a_config.envelopeOverflowMargin;
			const float minY = shoeMinY - a_config.envelopeOverflowMargin;
			const float maxY = shoeMaxY + a_config.envelopeOverflowMargin;
			const float minZ = shoeMinZ - a_config.envelopeVerticalMargin;
			const float maxZ = shoeMaxZ + a_config.envelopeVerticalMargin;
			std::vector<std::uint8_t> insideEnvelope(
				a_stocking.vertices.size(),
				0);
			for (std::size_t index = 0;
			     index < a_stocking.vertices.size();
			     ++index)
			{
				if (!eligible[index])
				{
					continue;
				}
				const auto& vertex = a_stocking.vertices[index];
				if (vertex.x >= minX &&
				    vertex.x <= maxX &&
				    vertex.y >= minY &&
				    vertex.y <= maxY &&
				    vertex.z >= minZ &&
				    vertex.z <= maxZ)
				{
					insideEnvelope[index] = 1;
				}
			}

			std::vector<std::uint32_t> frontier;
			for (std::size_t index = 0;
			     index < hideMask.size();
			     ++index)
			{
				if (!surfaceDirect[index] || !insideEnvelope[index])
				{
					continue;
				}
				if (!hideMask[index])
				{
					hideMask[index] = 1;
					surfaceEdge[index] = 1;
					++result.stats.envelopeExtendedVertices;
				}
				frontier.push_back(static_cast<std::uint32_t>(index));
			}

			for (std::uint32_t ring = 0;
			     ring < a_config.envelopeOverflowRings &&
			     !frontier.empty();
			     ++ring)
			{
				std::vector<std::uint32_t> next;
				for (const auto vertex : frontier)
				{
					for (const auto neighbor : stockingAdjacent[vertex])
					{
						if (!insideEnvelope[neighbor] ||
						    hideMask[neighbor])
						{
							continue;
						}
						hideMask[neighbor] = 1;
						surfaceEdge[neighbor] = 1;
						next.push_back(neighbor);
						++result.stats.envelopeExtendedVertices;
					}
				}
				frontier = std::move(next);
			}
		}

		if (a_config.surfaceEnabled &&
		    a_config.surfaceOverflowDistance > 0.0F &&
		    a_config.surfaceOverflowRings > 0)
		{
			const float maxDistanceSquared =
				a_config.surfaceOverflowDistance *
				a_config.surfaceOverflowDistance;
			std::vector<std::uint8_t> insideSurfaceBand(
				a_stocking.vertices.size(),
				0);
			for (std::size_t index = 0;
			     index < a_stocking.vertices.size();
			     ++index)
			{
				if (eligible[index] &&
				    surfaceDistanceSquared[index] <= maxDistanceSquared)
				{
					insideSurfaceBand[index] = 1;
				}
			}

			std::vector<Vec3> unitNormals(a_stocking.vertices.size());
			for (std::size_t index = 0; index < unitNormals.size(); ++index)
			{
				if (!Normalize(a_stocking.normals[index], unitNormals[index]))
				{
					unitNormals[index] = { 0.0F, 0.0F, 0.0F };
				}
			}
			const auto continuous = [&](const std::uint32_t a_left,
			                            const std::uint32_t a_right) {
				return DotD(unitNormals[a_left], unitNormals[a_right]) >=
				       a_config.surfaceOverflowMinimumNormalAlignment;
			};

			std::vector<std::uint8_t> seedMask(
				a_stocking.vertices.size(),
				0);
			for (std::size_t index = 0; index < seedMask.size(); ++index)
			{
				seedMask[index] =
					surfaceDirect[index] && insideSurfaceBand[index] ? 1 : 0;
			}
			std::vector<std::uint8_t> seedVisited(
				a_stocking.vertices.size(),
				0);
			std::vector<std::uint8_t> expansionVisited(
				a_stocking.vertices.size(),
				0);
			std::size_t surfaceBudgetUsed = 0;
			for (std::uint32_t seed = 0;
			     seed < seedMask.size();
			     ++seed)
			{
				if (!seedMask[seed] || seedVisited[seed])
				{
					continue;
				}
				std::vector<std::uint32_t> componentSeeds;
				std::vector<std::uint32_t> stack{ seed };
				seedVisited[seed] = 1;
				while (!stack.empty())
				{
					const auto current = stack.back();
					stack.pop_back();
					componentSeeds.push_back(current);
					for (const auto neighbor : stockingAdjacent[current])
					{
						if (seedMask[neighbor] &&
						    !seedVisited[neighbor] &&
						    continuous(current, neighbor))
						{
							seedVisited[neighbor] = 1;
							stack.push_back(neighbor);
						}
					}
				}
				if (componentSeeds.empty())
				{
					continue;
				}
				++result.stats.surfaceSeedComponents;
				result.stats.surfaceSeedVertices +=
					componentSeeds.size();

				for (const auto vertex : componentSeeds)
				{
					expansionVisited[vertex] = 1;
					if (hideMask[vertex])
					{
						continue;
					}
					if (surfaceBudgetUsed <
					    a_config.surfaceOverflowMaxVerticesTotal)
					{
						hideMask[vertex] = 1;
						surfaceEdge[vertex] = 1;
						++surfaceBudgetUsed;
						++result.stats.surfaceExtendedVertices;
					}
					else
					{
						++result.stats.surfaceCapHits;
					}
				}

				const auto proportionalLimit =
					std::max<std::size_t>(
						1,
						componentSeeds.size() *
						    a_config
						        .surfaceOverflowMaxVerticesPerSeedMultiplier);
				const auto localLimit = std::min(
					a_config.surfaceOverflowMaxVerticesPerSeed,
					proportionalLimit);
				std::size_t localUsed = 0;
				auto frontier = componentSeeds;
				for (std::uint32_t ring = 0;
				     ring < a_config.surfaceOverflowRings &&
				     !frontier.empty();
				     ++ring)
				{
					std::vector<std::uint32_t> next;
					bool budgetStopped = false;
					for (const auto vertex : frontier)
					{
						for (const auto neighbor :
							stockingAdjacent[vertex])
						{
							if (!insideSurfaceBand[neighbor] ||
							    surfaceDirect[neighbor] ||
							    hideMask[neighbor] ||
							    expansionVisited[neighbor] ||
							    !continuous(vertex, neighbor))
							{
								continue;
							}
							if (localUsed >= localLimit ||
							    surfaceBudgetUsed >=
							        a_config
							            .surfaceOverflowMaxVerticesTotal)
							{
								++result.stats.surfaceCapHits;
								budgetStopped = true;
								break;
							}
							expansionVisited[neighbor] = 1;
							hideMask[neighbor] = 1;
							surfaceEdge[neighbor] = 1;
							++localUsed;
							++surfaceBudgetUsed;
							++result.stats.surfaceExtendedVertices;
							next.push_back(neighbor);
						}
						if (budgetStopped)
						{
							break;
						}
					}
					if (budgetStopped)
					{
						frontier.clear();
					}
					else
					{
						frontier = std::move(next);
					}
				}
			}
		}

		auto footSoleEligible = eligible;
		if (a_config.toeRegionDepth > 0.0F)
		{
			for (std::size_t index = 0;
			     index < footSoleEligible.size();
			     ++index)
			{
				if (a_stocking.vertices[index].y >= toeThreshold)
				{
					footSoleEligible[index] = 0;
				}
			}
		}
		CleanupDisconnectedIslands(
			a_stocking.vertices,
			footSoleEligible,
			a_stocking.triangles,
			surfaceDistanceSquared,
			a_config.islandCleanupDistance,
			a_config.maxIslandCleanupTriangles,
			hideMask,
			hiddenTriangleMask,
			result.stats);
		CleanupBridgedFootSoleResidue(
			a_stocking.vertices,
			footSoleEligible,
			a_stocking.triangles,
			surfaceDistanceSquared,
			a_config.islandCleanupDistance,
			a_config.maxIslandCleanupTriangles,
			a_config.bridgeCleanupErosionRings,
			toeThreshold,
			shoeMinZ,
			shoeMaxZ,
			hiddenTriangleMask,
			result.stats);

		for (std::uint32_t triangleIndex = 0;
		     triangleIndex < a_stocking.triangles.size();
		     ++triangleIndex)
		{
			const auto& triangle = a_stocking.triangles[triangleIndex];
			const bool surfaceAllDirect =
				surfaceDirect[triangle[0]] &&
				surfaceDirect[triangle[1]] &&
				surfaceDirect[triangle[2]];
			const bool surfaceAll =
				(surfaceDirect[triangle[0]] || surfaceEdge[triangle[0]]) &&
				(surfaceDirect[triangle[1]] || surfaceEdge[triangle[1]]) &&
				(surfaceDirect[triangle[2]] || surfaceEdge[triangle[2]]);
			if (a_config.surfaceEnabled && surfaceAll)
			{
				if (surfaceAllDirect)
				{
					++result.stats.surfaceDirectTriangles;
				}
				else
				{
					++result.stats.surfaceEdgeTriangles;
				}
			}
			const bool toeAllDirect =
				toeDirect[triangle[0]] &&
				toeDirect[triangle[1]] &&
				toeDirect[triangle[2]];
			const bool toeAll =
				(toeDirect[triangle[0]] || toeEdge[triangle[0]]) &&
				(toeDirect[triangle[1]] || toeEdge[triangle[1]]) &&
				(toeDirect[triangle[2]] || toeEdge[triangle[2]]);
			if (a_config.toeEnabled && toeAll)
			{
				if (toeAllDirect)
				{
					++result.stats.toeDirectTriangles;
				}
				else
				{
					++result.stats.toeEdgeTriangles;
				}
			}
		}
		for (std::size_t index = 0; index < surfaceEdge.size(); ++index)
		{
			if (surfaceEdge[index])
			{
				++result.stats.surfaceEdgeVertices;
			}
			if (toeEdge[index])
			{
				++result.stats.toeEdgeVertices;
			}
		}

		for (std::uint32_t triangleIndex = 0;
		     triangleIndex < a_stocking.triangles.size();
		     ++triangleIndex)
		{
			const auto& triangle = a_stocking.triangles[triangleIndex];
			if (hiddenTriangleMask[triangleIndex] ||
			    (hideMask[triangle[0]] &&
			     hideMask[triangle[1]] &&
			     hideMask[triangle[2]]))
			{
				result.hiddenTriangles.push_back(triangleIndex);
			}
		}
		if (result.hiddenTriangles.empty())
		{
			return Finish(
				PlanStatus::noCandidate,
				"no_fully_covered_stocking_triangle",
				std::move(result));
		}
		const double hiddenFraction =
			static_cast<double>(result.hiddenTriangles.size()) /
			std::max<std::size_t>(1, result.stats.eligibleTriangles);
		if (hiddenFraction > a_config.maxHiddenTriangleFraction)
		{
			return Finish(
				PlanStatus::rejectedHideFraction,
				"candidate_exceeds_hidden_triangle_limit",
				std::move(result));
		}

		std::vector<std::uint8_t> hidden(a_stocking.triangles.size(), 0);
		for (const auto index : result.hiddenTriangles)
		{
			hidden[index] = 1;
		}
		result.culledIndices.reserve(a_stocking.triangles.size() * 3);
		for (std::size_t index = 0; index < a_stocking.triangles.size(); ++index)
		{
			const auto& triangle = a_stocking.triangles[index];
			if (hidden[index])
			{
				result.culledIndices.push_back(triangle[0]);
				result.culledIndices.push_back(triangle[0]);
				result.culledIndices.push_back(triangle[0]);
			}
			else
			{
				result.culledIndices.push_back(triangle[0]);
				result.culledIndices.push_back(triangle[1]);
				result.culledIndices.push_back(triangle[2]);
			}
		}
		return Finish(
			PlanStatus::planned,
			"fully_covered_stocking_triangles",
			std::move(result));
	}

	ShapeFitShoePenetrations FindShapeFitShoePenetrations(
		const MeshView& a_originalStocking,
		const MeshView& a_fittedStocking,
		const MeshView& a_shoeSurface,
		const PlannerConfig& a_config)
	{
		if (!ValidConfig(a_config) ||
		    a_originalStocking.vertices.size() !=
		        a_fittedStocking.vertices.size() ||
		    a_originalStocking.triangles.size() !=
		        a_fittedStocking.triangles.size() ||
		    a_originalStocking.normals.size() !=
		        a_originalStocking.vertices.size() ||
		    a_fittedStocking.normals.size() !=
		        a_fittedStocking.vertices.size() ||
		    a_shoeSurface.vertices.empty() ||
		    a_shoeSurface.triangles.empty() ||
		    (!a_fittedStocking.eligibleVertices.empty() &&
		     a_fittedStocking.eligibleVertices.size() !=
		         a_fittedStocking.vertices.size()))
		{
			ShapeFitShoePenetrations invalid;
			invalid.vertices.resize(
				a_fittedStocking.vertices.size());
			std::iota(
				invalid.vertices.begin(),
				invalid.vertices.end(),
				0U);
			return invalid;
		}

		PlanStats shoeStats;
		std::vector<ShoeTriangle> shoes;
		shoes.reserve(a_shoeSurface.triangles.size());
		if (!BuildShoeSurface(a_shoeSurface, a_config, shoes, shoeStats))
		{
			ShapeFitShoePenetrations invalid;
			invalid.vertices.resize(
				a_fittedStocking.vertices.size());
			std::iota(
				invalid.vertices.begin(),
				invalid.vertices.end(),
				0U);
			return invalid;
		}
		Grid grid;
		if (!BuildGrid(shoes, a_config, grid))
		{
			ShapeFitShoePenetrations invalid;
			invalid.vertices.resize(
				a_fittedStocking.vertices.size());
			std::iota(
				invalid.vertices.begin(),
				invalid.vertices.end(),
				0U);
			return invalid;
		}

		float shoeMaxY = std::numeric_limits<float>::lowest();
		for (const auto& triangle : shoes)
		{
			if (triangle.protectedByBoundary)
			{
				continue;
			}
			shoeMaxY = std::max(
				shoeMaxY,
				std::max({ triangle.v0.y, triangle.v1.y, triangle.v2.y }));
		}
		const float toeThreshold =
			a_config.toeRegionDepth > 0.0F ?
			shoeMaxY - a_config.toeRegionDepth :
			std::numeric_limits<float>::infinity();
		float searchRadius = a_config.maxCoverDistance;
		if (a_config.toeRegionDepth > 0.0F)
		{
			searchRadius = std::max(searchRadius, a_config.toeCoverDistance);
		}
		const auto reach = static_cast<std::uint32_t>(
			std::ceil(static_cast<double>(searchRadius) / a_config.cellSize));
		std::vector<std::uint32_t> stamps(shoes.size(), 0);
		std::vector<std::uint32_t> candidates;
		std::uint32_t token = 0;
		ShapeFitShoePenetrations result;
		const auto newlyCoveredAt = [&](const Vec3& a_original,
		                                const Vec3& a_fitted,
		                                const Vec3& a_originalNormalRaw,
		                                const Vec3& a_fittedNormalRaw) {
			if (a_original.x == a_fitted.x &&
			    a_original.y == a_fitted.y &&
			    a_original.z == a_fitted.z)
			{
				return false;
			}
			Vec3 originalNormal;
			Vec3 fittedNormal;
			if (!Normalize(a_originalNormalRaw, originalNormal) ||
			    !Normalize(a_fittedNormalRaw, fittedNormal))
			{
				return true;
			}
			const bool toeVertex =
				a_config.toeRegionDepth > 0.0F &&
				a_fitted.y >= toeThreshold;
			const float coverDistance =
				toeVertex ?
				a_config.toeCoverDistance :
				a_config.maxCoverDistance;
			const float normalAlignment =
				toeVertex ?
				a_config.toeMinimumNormalAlignment :
				a_config.minimumNormalAlignment;
			AppendCandidates(
				grid,
				a_config,
				reach,
				a_fitted,
				shoes,
				stamps,
				candidates,
				token);
			double originalHit =
				std::numeric_limits<double>::infinity();
			double fittedHit =
				std::numeric_limits<double>::infinity();
			for (const auto shoeIndex : candidates)
			{
				const auto& triangle = shoes[shoeIndex];
				originalHit = std::min(
					{ originalHit,
						Intersect(
							a_original,
							originalNormal,
							triangle,
							coverDistance,
							normalAlignment)
							.distance,
						Intersect(
							a_original,
							Negated(originalNormal),
							triangle,
							coverDistance,
							normalAlignment)
							.distance });
				fittedHit = std::min(
					{ fittedHit,
						Intersect(
							a_fitted,
							fittedNormal,
							triangle,
							coverDistance,
							normalAlignment)
							.distance,
						Intersect(
							a_fitted,
							Negated(fittedNormal),
							triangle,
							coverDistance,
							normalAlignment)
							.distance });
			}
			return std::isfinite(fittedHit) && !std::isfinite(originalHit);
		};
		for (std::size_t index = 0;
		     index < a_fittedStocking.vertices.size();
		     ++index)
		{
			if (!a_fittedStocking.eligibleVertices.empty() &&
			    !a_fittedStocking.eligibleVertices[index])
			{
				continue;
			}
			if (newlyCoveredAt(
					a_originalStocking.vertices[index],
					a_fittedStocking.vertices[index],
					a_originalStocking.normals[index],
					a_fittedStocking.normals[index]))
			{
				result.vertices.push_back(index);
			}
		}
		for (std::size_t index = 0;
		     index < a_fittedStocking.triangles.size();
		     ++index)
		{
			const auto& fittedTriangle = a_fittedStocking.triangles[index];
			const auto& originalTriangle =
				a_originalStocking.triangles[index];
			if ((!a_fittedStocking.eligibleVertices.empty() &&
			     (!a_fittedStocking.eligibleVertices[fittedTriangle[0]] ||
			      !a_fittedStocking.eligibleVertices[fittedTriangle[1]] ||
			      !a_fittedStocking.eligibleVertices[fittedTriangle[2]])))
			{
				continue;
			}
			const auto average = [](const Vec3& a,
			                        const Vec3& b,
			                        const Vec3& c) {
				return Vec3{
					(a.x + b.x + c.x) / 3.0F,
					(a.y + b.y + c.y) / 3.0F,
					(a.z + b.z + c.z) / 3.0F
				};
			};
			const auto averageNormal = [](const Vec3& a,
			                              const Vec3& b,
			                              const Vec3& c) {
				return Vec3{
					a.x + b.x + c.x,
					a.y + b.y + c.y,
					a.z + b.z + c.z
				};
			};
			if (newlyCoveredAt(
					average(
						a_originalStocking.vertices[originalTriangle[0]],
						a_originalStocking.vertices[originalTriangle[1]],
						a_originalStocking.vertices[originalTriangle[2]]),
					average(
						a_fittedStocking.vertices[fittedTriangle[0]],
						a_fittedStocking.vertices[fittedTriangle[1]],
						a_fittedStocking.vertices[fittedTriangle[2]]),
					averageNormal(
						a_originalStocking.normals[originalTriangle[0]],
						a_originalStocking.normals[originalTriangle[1]],
						a_originalStocking.normals[originalTriangle[2]]),
					averageNormal(
						a_fittedStocking.normals[fittedTriangle[0]],
						a_fittedStocking.normals[fittedTriangle[1]],
						a_fittedStocking.normals[fittedTriangle[2]])))
			{
				result.triangles.push_back(index);
			}
		}
		return result;
	}

	std::size_t CountShapeFitShoePenetrations(
		const MeshView& a_originalStocking,
		const MeshView& a_fittedStocking,
		const MeshView& a_shoeSurface,
		const PlannerConfig& a_config)
	{
		const auto penetrations = FindShapeFitShoePenetrations(
			a_originalStocking,
			a_fittedStocking,
			a_shoeSurface,
			a_config);
		return penetrations.vertices.size() +
		       penetrations.triangles.size();
	}
}
