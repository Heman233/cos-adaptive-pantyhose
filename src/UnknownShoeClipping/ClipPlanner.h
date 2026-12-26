#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace CosAdaptive::Clipping
{
	struct Vec3
	{
		float x{ 0.0F };
		float y{ 0.0F };
		float z{ 0.0F };
	};

	struct MeshView
	{
		std::span<const Vec3> vertices;
		std::span<const Vec3> normals;
		std::span<const std::array<std::uint32_t, 3>> triangles;
		std::span<const std::uint8_t> eligibleVertices;
	};

	struct PlannerConfig
	{
		bool surfaceEnabled{ true };
		bool toeEnabled{ true };
		float maxCoverDistance{ 1.0F };
		float cellSize{ 1.0F };
		float minimumNormalAlignment{ 0.5F };
		std::uint32_t shoeBoundaryRings{ 0 };
		std::uint32_t stockingEdgeRings{ 1 };
		float maxHiddenTriangleFraction{ 0.85F };
		float toeRegionDepth{ 0.0F };
		float toeCoverDistance{ 1.0F };
		float toeMinimumNormalAlignment{ 0.5F };
		bool relaxToeBoundary{ false };
		float toeOverflowDistance{ 0.0F };
		float toeOverflowMargin{ 0.0F };
		std::uint32_t toeOverflowRings{ 0 };
		float envelopeOverflowMargin{ 0.0F };
		float envelopeVerticalMargin{ 0.0F };
		std::uint32_t envelopeOverflowRings{ 0 };
		float surfaceOverflowDistance{ 0.0F };
		std::uint32_t surfaceOverflowRings{ 0 };
		float surfaceOverflowMinimumNormalAlignment{ 0.75F };
		std::size_t surfaceOverflowMaxVerticesPerSeed{ 12 };
		std::size_t surfaceOverflowMaxVerticesPerSeedMultiplier{ 2 };
		std::size_t surfaceOverflowMaxVerticesTotal{ 64 };
		float islandCleanupDistance{ 0.0F };
		std::uint32_t maxIslandCleanupTriangles{ 0 };
		std::uint32_t bridgeCleanupErosionRings{ 2 };
	};

	enum class PlanStatus : std::uint8_t
	{
		planned,
		noCandidate,
		noEligibleVertices,
		noShoeSurface,
		rejectedHideFraction,
		invalidInput
	};

	struct PlanStats
	{
		std::size_t inputVertices{};
		std::size_t inputTriangles{};
		std::size_t eligibleVertices{};
		std::size_t coveredVertices{};
		std::size_t safeCoveredVertices{};
		std::size_t eligibleTriangles{};
		std::size_t shoeTriangles{};
		std::size_t protectedShoeTriangles{};
		std::size_t toeExtendedVertices{};
		std::size_t envelopeExtendedVertices{};
		std::size_t surfaceExtendedVertices{};
		std::size_t surfaceSeedComponents{};
		std::size_t surfaceSeedVertices{};
		std::size_t surfaceCapHits{};
		std::size_t surfaceDirectVertices{};
		std::size_t surfaceEdgeVertices{};
		std::size_t surfaceDirectTriangles{};
		std::size_t surfaceEdgeTriangles{};
		std::size_t toeDirectVertices{};
		std::size_t toeEdgeVertices{};
		std::size_t toeDirectTriangles{};
		std::size_t toeEdgeTriangles{};
		std::size_t islandCleanupVertices{};
		std::size_t islandCleanupTriangles{};
		std::size_t bridgeCleanupVertices{};
		std::size_t bridgeCleanupTriangles{};
	};

	struct PlanResult
	{
		PlanStatus status{ PlanStatus::invalidInput };
		std::string_view reason;
		PlanStats stats;
		std::vector<std::uint32_t> hiddenTriangles;
		std::vector<std::uint32_t> culledIndices;
	};

	struct ShapeFitShoePenetrations
	{
		std::vector<std::size_t> vertices;
		std::vector<std::size_t> triangles;
	};

	[[nodiscard]] const char* StatusName(PlanStatus a_status) noexcept;
	[[nodiscard]] bool ConvertIndicesToUint16(
		std::span<const std::uint32_t> a_source,
		std::vector<std::uint16_t>& a_destination);
	[[nodiscard]] PlanResult PlanClipping(
		const MeshView& a_stocking,
		const MeshView& a_shoeSurface,
		const PlannerConfig& a_config = {});
	[[nodiscard]] std::size_t CountShapeFitShoePenetrations(
		const MeshView& a_originalStocking,
		const MeshView& a_fittedStocking,
		const MeshView& a_shoeSurface,
		const PlannerConfig& a_config = {});
	[[nodiscard]] ShapeFitShoePenetrations FindShapeFitShoePenetrations(
		const MeshView& a_originalStocking,
		const MeshView& a_fittedStocking,
		const MeshView& a_shoeSurface,
		const PlannerConfig& a_config = {});
}
