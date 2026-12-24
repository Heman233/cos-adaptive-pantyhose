#include "UnknownShoeClipping/MaskPainterMath.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace CosAdaptive::Clipping
{
	namespace
	{
		[[nodiscard]] float Dot(const Vec3& a_left, const Vec3& a_right) noexcept
		{
			return a_left.x * a_right.x +
			       a_left.y * a_right.y +
			       a_left.z * a_right.z;
		}

		[[nodiscard]] Vec3 Subtract(
			const Vec3& a_left,
			const Vec3& a_right) noexcept
		{
			return {
				a_left.x - a_right.x,
				a_left.y - a_right.y,
				a_left.z - a_right.z
			};
		}

		[[nodiscard]] Vec3 Cross(const Vec3& a_left, const Vec3& a_right) noexcept
		{
			return {
				a_left.y * a_right.z - a_left.z * a_right.y,
				a_left.z * a_right.x - a_left.x * a_right.z,
				a_left.x * a_right.y - a_left.y * a_right.x
			};
		}

		[[nodiscard]] bool Normalize(Vec3& a_value) noexcept
		{
			const auto lengthSquared = Dot(a_value, a_value);
			if (!std::isfinite(lengthSquared) || lengthSquared <= 1.0E-12F)
			{
				return false;
			}
			const auto inverse = 1.0F / std::sqrt(lengthSquared);
			a_value.x *= inverse;
			a_value.y *= inverse;
			a_value.z *= inverse;
			return true;
		}

		[[nodiscard]] float SignedArea(
			const BrushPoint& a_a,
			const BrushPoint& a_b,
			const BrushPoint& a_c) noexcept
		{
			return (a_a.x - a_c.x) * (a_b.y - a_c.y) -
			       (a_b.x - a_c.x) * (a_a.y - a_c.y);
		}
	}

	bool OrbitCamera::Project(
		const Vec3& a_point,
		BrushPoint& a_out) const noexcept
	{
		const auto relative = Subtract(a_point, eye);
		const auto depth = Dot(relative, forward);
		if (!std::isfinite(depth) || depth <= 1.0F)
		{
			return false;
		}
		a_out = {
			centerX + Dot(relative, right) / depth * focal,
			centerY - Dot(relative, up) / depth * focal,
			depth
		};
		return std::isfinite(a_out.x) &&
		       std::isfinite(a_out.y) &&
		       std::isfinite(a_out.depth);
	}

	OrbitCamera MakeOrbitCamera(
		const Vec3& a_center,
		const float a_yaw,
		const float a_pitch,
		const float a_distance,
		const float a_width,
		const float a_height) noexcept
	{
		OrbitCamera camera;
		const auto cosinePitch = std::cos(a_pitch);
		const auto offset = Vec3{
			std::sin(a_yaw) * cosinePitch * a_distance,
			-std::cos(a_yaw) * cosinePitch * a_distance,
			std::sin(a_pitch) * a_distance
		};
		camera.eye = {
			a_center.x + offset.x,
			a_center.y + offset.y,
			a_center.z + offset.z
		};
		camera.forward = Subtract(a_center, camera.eye);
		if (!Normalize(camera.forward))
		{
			camera.forward = { 0.0F, 1.0F, 0.0F };
		}
		camera.right = Cross(camera.forward, Vec3{ 0.0F, 0.0F, 1.0F });
		if (!Normalize(camera.right))
		{
			camera.right = Cross(camera.forward, Vec3{ 0.0F, 1.0F, 0.0F });
			if (!Normalize(camera.right))
			{
				camera.right = { 1.0F, 0.0F, 0.0F };
			}
		}
		camera.up = Cross(camera.right, camera.forward);
		(void)Normalize(camera.up);
		camera.focal =
			0.5F * a_height / std::tan(0.5F * 0.96F);
		camera.centerX = 0.5F * a_width;
		camera.centerY = 0.5F * a_height;
		return camera;
	}

	float PointSegmentDistance2D(
		const float a_x,
		const float a_y,
		const float a_x0,
		const float a_y0,
		const float a_x1,
		const float a_y1) noexcept
	{
		const auto dx = a_x1 - a_x0;
		const auto dy = a_y1 - a_y0;
		const auto lengthSquared = dx * dx + dy * dy;
		if (lengthSquared <= 1.0E-8F)
		{
			return std::hypot(a_x - a_x0, a_y - a_y0);
		}
		const auto amount = std::clamp(
			((a_x - a_x0) * dx + (a_y - a_y0) * dy) /
				lengthSquared,
			0.0F,
			1.0F);
		return std::hypot(
			a_x - (a_x0 + dx * amount),
			a_y - (a_y0 + dy * amount));
	}

	bool PointInTriangle2D(
		const float a_x,
		const float a_y,
		const BrushPoint& a_a,
		const BrushPoint& a_b,
		const BrushPoint& a_c) noexcept
	{
		const BrushPoint point{ a_x, a_y, 0.0F };
		const auto d1 = SignedArea(point, a_a, a_b);
		const auto d2 = SignedArea(point, a_b, a_c);
		const auto d3 = SignedArea(point, a_c, a_a);
		const bool hasNegative =
			d1 < 0.0F || d2 < 0.0F || d3 < 0.0F;
		const bool hasPositive =
			d1 > 0.0F || d2 > 0.0F || d3 > 0.0F;
		return !(hasNegative && hasPositive);
	}

	BrushPickResult PickBrushTriangles(
		const std::span<const Vec3> a_vertices,
		const std::span<const std::array<std::uint32_t, 3>> a_triangles,
		const OrbitCamera& a_camera,
		const float a_x0,
		const float a_y0,
		const float a_x1,
		const float a_y1,
		const float a_radius,
		const float a_depthTolerance)
	{
		BrushPickResult result;
		struct Candidate
		{
			std::uint32_t triangle{};
			BrushPoint a;
			BrushPoint b;
			BrushPoint c;
		};
		std::vector<Candidate> candidates;
		candidates.reserve(a_triangles.size());
		auto focusDepth = std::numeric_limits<float>::infinity();
		for (std::uint32_t index = 0;
		     index < static_cast<std::uint32_t>(a_triangles.size());
		     ++index)
		{
			const auto& triangle = a_triangles[index];
			if (triangle[0] >= a_vertices.size() ||
			    triangle[1] >= a_vertices.size() ||
			    triangle[2] >= a_vertices.size())
			{
				continue;
			}
			Candidate candidate{ index };
			if (!a_camera.Project(a_vertices[triangle[0]], candidate.a) ||
			    !a_camera.Project(a_vertices[triangle[1]], candidate.b) ||
			    !a_camera.Project(a_vertices[triangle[2]], candidate.c))
			{
				continue;
			}
			candidates.push_back(candidate);
			if (PointInTriangle2D(
					a_x1,
					a_y1,
					candidate.a,
					candidate.b,
					candidate.c))
			{
				focusDepth = std::min(
					focusDepth,
					(candidate.a.depth +
					 candidate.b.depth +
					 candidate.c.depth) /
						3.0F);
			}
		}
		if (!std::isfinite(focusDepth))
		{
			for (const auto& candidate : candidates)
			{
				const auto centroidX =
					(candidate.a.x + candidate.b.x + candidate.c.x) /
					3.0F;
				const auto centroidY =
					(candidate.a.y + candidate.b.y + candidate.c.y) /
					3.0F;
				if (PointSegmentDistance2D(
						centroidX,
						centroidY,
						a_x0,
						a_y0,
						a_x1,
						a_y1) <= a_radius)
				{
					focusDepth = std::min(
						focusDepth,
						(candidate.a.depth +
						 candidate.b.depth +
						 candidate.c.depth) /
							3.0F);
				}
			}
		}
		result.hadFocus = std::isfinite(focusDepth);
		result.focusDepth = focusDepth;
		const auto tolerance = std::max(a_depthTolerance, 1.0F);
		for (const auto& candidate : candidates)
		{
			const auto centroidX =
				(candidate.a.x + candidate.b.x + candidate.c.x) / 3.0F;
			const auto centroidY =
				(candidate.a.y + candidate.b.y + candidate.c.y) / 3.0F;
			const auto depth =
				(candidate.a.depth +
				 candidate.b.depth +
				 candidate.c.depth) /
				3.0F;
			if (result.hadFocus && depth > focusDepth + tolerance)
			{
				continue;
			}
			const auto near =
				PointSegmentDistance2D(
					centroidX,
					centroidY,
					a_x0,
					a_y0,
					a_x1,
					a_y1) <= a_radius;
			const auto containsCursor = PointInTriangle2D(
				a_x1,
				a_y1,
				candidate.a,
				candidate.b,
				candidate.c);
			if (near || containsCursor)
			{
				result.triangles.push_back(candidate.triangle);
			}
		}
		return result;
	}

	std::vector<std::int32_t> BuildMirrorTriangleMap(
		const std::span<const Vec3> a_vertices,
		const std::span<const std::array<std::uint32_t, 3>> a_triangles,
		const float a_planeX,
		const float a_tolerance)
	{
		std::vector<std::int32_t> result(
			a_triangles.size(),
			-1);
		if (a_vertices.empty() ||
		    a_triangles.empty() ||
		    !std::isfinite(a_planeX) ||
		    !std::isfinite(a_tolerance) ||
		    a_tolerance <= 0.0F)
		{
			return result;
		}

		std::vector<Vec3> centroids;
		centroids.reserve(a_triangles.size());
		double totalEdgeLength = 0.0;
		std::size_t edgeCount = 0;
		for (const auto& triangle : a_triangles)
		{
			if (triangle[0] >= a_vertices.size() ||
			    triangle[1] >= a_vertices.size() ||
			    triangle[2] >= a_vertices.size())
			{
				centroids.push_back({});
				continue;
			}
			const auto& first = a_vertices[triangle[0]];
			const auto& second = a_vertices[triangle[1]];
			const auto& third = a_vertices[triangle[2]];
			centroids.push_back({
				(first.x + second.x + third.x) / 3.0F,
				(first.y + second.y + third.y) / 3.0F,
				(first.z + second.z + third.z) / 3.0F
			});
			const auto addEdge = [&](const Vec3& a_left,
			                         const Vec3& a_right) {
				const float dx = a_left.x - a_right.x;
				const float dy = a_left.y - a_right.y;
				const float dz = a_left.z - a_right.z;
				totalEdgeLength +=
					std::sqrt(dx * dx + dy * dy + dz * dz);
				++edgeCount;
			};
			addEdge(first, second);
			addEdge(second, third);
			addEdge(third, first);
		}
		const auto averageEdge =
			edgeCount == 0 ?
				a_tolerance :
				static_cast<float>(totalEdgeLength /
				                   static_cast<double>(edgeCount));
		const auto matchTolerance =
			std::max(a_tolerance, averageEdge * 2.5F);
		struct Cell
		{
			std::int64_t y{};
			std::int64_t z{};

			bool operator==(const Cell&) const noexcept = default;
		};
		struct CellHash
		{
			std::size_t operator()(const Cell& a_cell) const noexcept
			{
				const auto y = static_cast<std::uint64_t>(
					static_cast<std::uint32_t>(a_cell.y) ^
					static_cast<std::uint32_t>(
						static_cast<std::uint64_t>(a_cell.y) >>
						32U));
				const auto z = static_cast<std::uint64_t>(
					static_cast<std::uint32_t>(a_cell.z) ^
					static_cast<std::uint32_t>(
						static_cast<std::uint64_t>(a_cell.z) >>
						32U));
				return static_cast<std::size_t>(
					y ^ (z + 0x9e3779b97f4a7c15ULL +
					     (y << 6U) + (y >> 2U)));
			}
		};
		const auto cellSize = std::max(matchTolerance, 0.0001F);
		const auto cell = [cellSize](const Vec3& a_point) {
			return Cell{
				static_cast<std::int64_t>(
					std::floor(a_point.y / cellSize)),
				static_cast<std::int64_t>(
					std::floor(a_point.z / cellSize))
			};
		};
		std::unordered_map<Cell, std::vector<std::uint32_t>, CellHash>
			spatial;
		spatial.reserve(a_triangles.size());
		for (std::size_t triangle = 0;
		     triangle < centroids.size();
		     ++triangle)
		{
			spatial[cell(centroids[triangle])].push_back(
				static_cast<std::uint32_t>(triangle));
		}

		for (std::size_t triangle = 0;
		     triangle < a_triangles.size();
		     ++triangle)
		{
			const auto& source = centroids[triangle];
			const auto target = Vec3{
				2.0F * a_planeX - source.x,
				source.y,
				source.z
			};
			const auto targetCell = cell(target);
			float bestDistance =
				std::numeric_limits<float>::max();
			std::int32_t best = -1;
			for (auto dy = -1; dy <= 1; ++dy)
			{
				for (auto dz = -1; dz <= 1; ++dz)
				{
					const auto found = spatial.find(Cell{
						targetCell.y + dy,
						targetCell.z + dz
					});
					if (found == spatial.end())
					{
						continue;
					}
					for (const auto candidate : found->second)
					{
						const auto& point = centroids[candidate];
						const float sourceSide =
							source.x - a_planeX;
						const float candidateSide =
							point.x - a_planeX;
						if (std::abs(sourceSide) >
							    matchTolerance &&
						    sourceSide * candidateSide > 0.0F)
						{
							continue;
						}
						const float dx = point.x - target.x;
						const float dyPoint = point.y - target.y;
						const float dzPoint = point.z - target.z;
						const float distance =
							dx * dx +
							dyPoint * dyPoint +
							dzPoint * dzPoint;
						if (distance < bestDistance)
						{
							bestDistance = distance;
							best = static_cast<std::int32_t>(
								candidate);
						}
					}
				}
			}
			result[triangle] = best;
		}
		return result;
	}

	std::vector<std::uint32_t> ExpandMirroredTriangleSelection(
		const std::span<const std::uint32_t> a_picked,
		const std::span<const std::int32_t> a_mirrorTriangle)
	{
		std::vector<std::uint8_t> selected(
			a_mirrorTriangle.size(),
			0);
		for (const auto triangle : a_picked)
		{
			if (triangle >= selected.size())
			{
				continue;
			}
			selected[triangle] = 1;
			const auto mirror = a_mirrorTriangle[triangle];
			if (mirror >= 0 &&
			    static_cast<std::size_t>(mirror) < selected.size())
			{
				selected[static_cast<std::size_t>(mirror)] = 1;
			}
		}
		std::vector<std::uint32_t> result;
		for (std::size_t triangle = 0;
		     triangle < selected.size();
		     ++triangle)
		{
			if (selected[triangle])
			{
				result.push_back(
					static_cast<std::uint32_t>(triangle));
			}
		}
		return result;
	}

	auto BuildFeatureEdges(
		const std::span<const Vec3> a_vertices,
		const std::span<const std::array<std::uint32_t, 3>> a_triangles,
		const float a_sharpCosine)
		-> std::vector<std::array<std::uint32_t, 2>>
	{
		struct EdgeUse
		{
			std::uint32_t firstFace{};
			std::uint32_t secondFace{};
			std::uint8_t uses{};
		};

		std::vector<Vec3> faceNormals;
		faceNormals.reserve(a_triangles.size());
		for (const auto& triangle : a_triangles)
		{
			Vec3 normal{};
			if (triangle[0] < a_vertices.size() &&
			    triangle[1] < a_vertices.size() &&
			    triangle[2] < a_vertices.size())
			{
				const auto& a = a_vertices[triangle[0]];
				const auto& b = a_vertices[triangle[1]];
				const auto& c = a_vertices[triangle[2]];
				normal = Cross(Subtract(b, a), Subtract(c, a));
				(void)Normalize(normal);
			}
			faceNormals.push_back(normal);
		}

		std::unordered_map<std::uint64_t, EdgeUse> uses;
		uses.reserve(a_triangles.size() * 2U);
		const auto addEdge =
			[&uses](
				const std::uint32_t a_a,
				const std::uint32_t a_b,
				const std::uint32_t a_face) {
				const auto low = std::min(a_a, a_b);
				const auto high = std::max(a_a, a_b);
				const auto key =
					(static_cast<std::uint64_t>(low) << 32U) |
					static_cast<std::uint64_t>(high);
				auto& use = uses[key];
				if (use.uses == 0)
				{
					use.firstFace = a_face;
				}
				else if (use.uses == 1)
				{
					use.secondFace = a_face;
				}
				if (use.uses < 255)
				{
					++use.uses;
				}
			};
		for (std::uint32_t face = 0;
		     face < static_cast<std::uint32_t>(a_triangles.size());
		     ++face)
		{
			const auto& triangle = a_triangles[face];
			addEdge(triangle[0], triangle[1], face);
			addEdge(triangle[1], triangle[2], face);
			addEdge(triangle[2], triangle[0], face);
		}

		std::vector<std::array<std::uint32_t, 2>> result;
		result.reserve(uses.size());
		for (const auto& [key, use] : uses)
		{
			bool feature = use.uses == 1;
			if (use.uses >= 2)
			{
				const auto& first = faceNormals[use.firstFace];
				const auto& second = faceNormals[use.secondFace];
				const auto firstLength = Dot(first, first);
				const auto secondLength = Dot(second, second);
				feature =
					firstLength <= 1.0E-8F ||
					secondLength <= 1.0E-8F ||
					Dot(first, second) <
						std::clamp(a_sharpCosine, -1.0F, 1.0F);
			}
			if (feature)
			{
				result.push_back({
					static_cast<std::uint32_t>(key >> 32U),
					static_cast<std::uint32_t>(key & 0xFFFFFFFFULL)
				});
			}
		}
		std::ranges::sort(result);
		return result;
	}
}
