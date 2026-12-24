#pragma once

#include "UnknownShoeClipping/ClipPlanner.h"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace CosAdaptive::ShapeFit
{
	using Clipping::MeshView;
	using Clipping::Vec3;

	struct ShapeFitConfig
	{
		float strength{ 0.5F };
		float maxBindDistance{ 4.0F };
		float gridCellSize{ 2.0F };
		float targetClearance{ 0.10F };
		float maxPush{ 1.2F };
		float maxPull{ 0.8F };
		float ankleFadeStart{ 0.0F };
		float ankleFadeEnd{ 4.0F };
		float minimumNormalDot{ 0.05F };
		float maximumEdgeStretch{ 2.5F };
		std::uint32_t smoothingIterations{ 1 };
	};

	enum class ShapeFitStatus : std::uint8_t
	{
		disabled,
		planned,
		noCandidate,
		noTarget,
		invalidInput,
		rejectedFlips,
		rejectedStretch
	};

	struct ShapeFitStats
	{
		std::size_t inputVertices{};
		std::size_t inputTriangles{};
		std::size_t targetVertices{};
		std::size_t targetTriangles{};
		std::size_t eligibleVertices{};
		std::size_t boundVertices{};
		std::size_t movedVertices{};
		std::size_t pushedVertices{};
		std::size_t pulledVertices{};
		float maxPushObserved{};
		float maxPullObserved{};
		std::size_t flippedTriangles{};
		float minimumEdgeRatio{ 1.0F };
		float maximumEdgeRatio{ 1.0F };
	};

	struct ShapeFitResult
	{
		ShapeFitStatus status{ ShapeFitStatus::invalidInput };
		std::string_view reason;
		ShapeFitStats stats;
		std::vector<Vec3> vertices;
		std::vector<Vec3> normals;
	};

	[[nodiscard]] const char* StatusName(ShapeFitStatus a_status) noexcept;
	[[nodiscard]] ShapeFitResult PlanShapeFit(
		const MeshView& a_stocking,
		const MeshView& a_targetFeet,
		const ShapeFitConfig& a_config = {});
}
