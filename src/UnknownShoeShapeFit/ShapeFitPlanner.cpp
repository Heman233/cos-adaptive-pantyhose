#include "UnknownShoeShapeFit/ShapeFitPlanner.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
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
			std::string_view& a_reason)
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
			std::string_view& a_reason)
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
			std::string_view& a_reason)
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
			const std::vector<Vec3>& a_vertices,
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
		case ShapeFitStatus::invalidInput:
			return "invalid_input";
		case ShapeFitStatus::rejectedFlips:
			return "rejected_flips";
		case ShapeFitStatus::rejectedStretch:
			return "rejected_stretch";
		}
		return "invalid_input";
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
}
