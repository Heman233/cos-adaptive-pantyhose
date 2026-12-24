#pragma once

#include "UnknownShoeClipping/ClipPlanner.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace CosAdaptive::Clipping
{
	struct BrushPoint
	{
		float x{};
		float y{};
		float depth{};
	};

	struct OrbitCamera
	{
		Vec3 eye;
		Vec3 right;
		Vec3 up;
		Vec3 forward;
		float focal{};
		float centerX{};
		float centerY{};

		[[nodiscard]] bool Project(
			const Vec3& a_point,
			BrushPoint& a_out) const noexcept;
	};

	struct BrushPickResult
	{
		std::vector<std::uint32_t> triangles;
		bool hadFocus{ false };
		float focusDepth{};
	};

	[[nodiscard]] OrbitCamera MakeOrbitCamera(
		const Vec3& a_center,
		const float a_yaw,
		const float a_pitch,
		const float a_distance,
		const float a_width,
		const float a_height) noexcept;

	[[nodiscard]] float PointSegmentDistance2D(
		const float a_x,
		const float a_y,
		const float a_x0,
		const float a_y0,
		const float a_x1,
		const float a_y1) noexcept;

	[[nodiscard]] bool PointInTriangle2D(
		const float a_x,
		const float a_y,
		const BrushPoint& a_a,
		const BrushPoint& a_b,
		const BrushPoint& a_c) noexcept;

	[[nodiscard]] BrushPickResult PickBrushTriangles(
		std::span<const Vec3> a_vertices,
		std::span<const std::array<std::uint32_t, 3>> a_triangles,
		const OrbitCamera& a_camera,
		const float a_x0,
		const float a_y0,
		const float a_x1,
		const float a_y1,
		const float a_radius,
		const float a_depthTolerance);

	[[nodiscard]] std::vector<std::int32_t> BuildMirrorTriangleMap(
		std::span<const Vec3> a_vertices,
		std::span<const std::array<std::uint32_t, 3>> a_triangles,
		float a_planeX,
		float a_tolerance);

	[[nodiscard]] std::vector<std::uint32_t>
	ExpandMirroredTriangleSelection(
		std::span<const std::uint32_t> a_picked,
		std::span<const std::int32_t> a_mirrorTriangle);

	// Open boundaries and sharp creases form a compact outline set for both
	// meshes. Full triangle wireframes remain available as an explicit option.
	[[nodiscard]] std::vector<std::array<std::uint32_t, 2>> BuildFeatureEdges(
		std::span<const Vec3> a_vertices,
		std::span<const std::array<std::uint32_t, 3>> a_triangles,
		float a_sharpCosine = 0.88F);
}
