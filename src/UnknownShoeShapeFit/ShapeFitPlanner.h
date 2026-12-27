#pragma once

#include "UnknownShoeClipping/ClipPlanner.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace CosAdaptive::ShapeFit
{
	inline constexpr std::uint32_t kShapeFitResultAbiVersion = 2;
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

	struct WeightedFootView
	{
		std::span<const Vec3> vertices;
		std::span<const std::array<std::uint32_t, 3>> triangles;
		std::span<const float> footWeights;
		std::span<const float> toeWeights;
	};

	enum class ShapeFitStatus : std::uint8_t
	{
		disabled,
		planned,
		noCandidate,
		noTarget,
		missingSourceWeights,
		missingTargetWeights,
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
		std::size_t sourceVertices{};
		std::size_t sourceTriangles{};
		std::size_t weightedSourceVertices{};
		std::size_t weightedTargetVertices{};
		std::size_t eligibleVertices{};
		std::size_t boundVertices{};
		std::size_t movedVertices{};
		std::size_t pushedVertices{};
		std::size_t pulledVertices{};
		std::size_t clearanceFixes{};
		std::size_t localFallbackVertices{};
		float maxPushObserved{};
		float maxPullObserved{};
		std::size_t flippedTriangles{};
		float minimumEdgeRatio{ 1.0F };
		float maximumEdgeRatio{ 1.0F };
	};

	struct ShapeFitResult
	{
		ShapeFitStatus status{ ShapeFitStatus::invalidInput };
		std::string reason;
		ShapeFitStats stats;
		std::vector<Vec3> vertices;
		std::vector<Vec3> normals;
	};

	[[nodiscard]] std::uint64_t
	ProductionShapeFitResultAbiIdentity() noexcept;

	[[nodiscard]] const char* StatusName(ShapeFitStatus a_status) noexcept;
	struct ShapeFitConstraintResult
	{
		std::size_t flippedTriangles{};
		float minimumEdgeRatio{ 1.0F };
		float maximumEdgeRatio{ 1.0F };
		std::size_t localFallbackVertices{};
		bool valid{ true };
	};

	// Reduce or reset only triangles that violate the normal or edge gates.
	// The input is the pristine stocking and the candidate is repaired in place.
	[[nodiscard]] ShapeFitConstraintResult ApplyLocalShapeFitConstraints(
		const MeshView& a_stocking,
		const ShapeFitConfig& a_config,
		std::vector<Vec3>& a_candidate);
	void StabilizeReferenceShapeFitDisplacement(
		const MeshView& a_stocking,
		std::span<const float> a_footWeights,
		std::span<const float> a_toeWeights,
		const ShapeFitConfig& a_config,
		std::vector<Vec3>& a_displacement,
		bool a_compensateLegacyLinearConfidence = false);
	[[nodiscard]] ShapeFitResult PlanShapeFit(
		const MeshView& a_stocking,
		const MeshView& a_targetFeet,
		const ShapeFitConfig& a_config = {});

	// When a_sourceReference has vertices, it is the source Feet surface and
	// the stocking vertices bind to it before receiving its displacement field.
	// When it has no vertices, footWeights/toeWeights must align with the
	// stocking and are used as the source Foot/Toe baseline.
	[[nodiscard]] ShapeFitResult PlanBoundShapeFit(
		const MeshView& a_stocking,
		std::span<const float> a_stockingFootWeights,
		std::span<const float> a_stockingToeWeights,
		const WeightedFootView& a_sourceReference,
		const WeightedFootView& a_targetFeet,
		const ShapeFitConfig& a_config = {});

	// Exact reference-shape transfer used by the runtime foot fit.
	//
	// a_flatStocking is the stocking evaluated at its verified flat-foot
	// endpoint, while a_currentStocking contains the morphology currently
	// displayed by the game. sourceReference and targetFeet must share the
	// same indexed topology; their per-vertex difference is transferred
	// through the stocking vertices bound to sourceReference. Only the foot
	// region is replaced and bounded clearance is applied against targetFeet.
	[[nodiscard]] ShapeFitResult PlanReferenceShapeTransfer(
		const MeshView& a_currentStocking,
		const MeshView& a_flatStocking,
		std::span<const float> a_stockingFootWeights,
		std::span<const float> a_stockingToeWeights,
		const WeightedFootView& a_sourceReference,
		const WeightedFootView& a_targetFeet,
		const ShapeFitConfig& a_config = {});
}
