#pragma once

#include "UnknownShoeShapeFit/ShapeFitPlanner.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CosAdaptive::ShapeFit
{
	inline constexpr std::uint32_t kProductionAlgorithmVersion = 4;
	inline constexpr std::string_view kProductionCoordinateSpace =
		"shape-local-v1";

	enum class GeometrySource : std::uint8_t
	{
		firstTakeover,
		restoredExact,
		restoredAdopted,
		replacedUnverified,
		retry,
		abandoned
	};

	[[nodiscard]] const char* GeometrySourceName(
		GeometrySource a_source) noexcept;
	[[nodiscard]] std::optional<GeometrySource>
	ParseGeometrySource(std::string_view a_name) noexcept;
	[[nodiscard]] bool AllowsShapeFitInput(
		GeometrySource a_source) noexcept;
	[[nodiscard]] bool IsSupportedCacheAlgorithm(
		std::uint32_t a_algorithmVersion) noexcept;
	[[nodiscard]] bool HasCurrentProductionIdentity(
		std::uint32_t a_algorithmVersion,
		std::string_view a_coordinateSpace,
		std::string_view a_productionContextKey) noexcept;
	[[nodiscard]] bool MatchesProductionIdentity(
		std::uint32_t a_algorithmVersion,
		std::string_view a_coordinateSpace,
		std::string_view a_productionContextKey,
		std::string_view a_expectedContextKey) noexcept;

	struct InputProof
	{
		std::string contextKey;
		std::string profileId;
		std::string stockingKey;
		std::string shoeKey;
		std::string shapeName;
		std::uint64_t topology{};
		std::size_t inputVertices{};
		std::size_t inputTriangles{};
		std::uint64_t inputVertexFingerprint{};
		std::uint64_t flatReferenceFingerprint{};
		int strength{};
		std::uint32_t algorithmVersion{
			kProductionAlgorithmVersion
		};
		std::string coordinateSpace{
			kProductionCoordinateSpace
		};
		GeometrySource source{ GeometrySource::firstTakeover };

		[[nodiscard]] bool operator==(
			const InputProof&) const noexcept = default;
	};

	[[nodiscard]] std::uint64_t FingerprintVertices(
		std::span<const Vec3> a_vertices) noexcept;

	struct OutputValidation
	{
		bool valid{};
		std::string reason;
		std::uint64_t outputVertexFingerprint{};
		ShapeFitStats stats;
		std::vector<Vec3> finalVertices;
		std::vector<Vec3> finalNormals;
		bool repairedGeometry{};
		std::size_t residualShoePenetrationVertices{};
		std::size_t residualShoePenetrationTriangles{};
	};

	[[nodiscard]] OutputValidation ValidateOutput(
		const InputProof& a_expectedProof,
		const InputProof& a_resultProof,
		std::uint64_t a_recordedOutputFingerprint,
		const ShapeFitResult& a_result,
		std::span<const Vec3> a_inputVertices,
		std::span<const std::array<std::uint32_t, 3>> a_inputTriangles,
		std::span<const Vec3> a_flatVertices,
		const ShapeFitConfig& a_config,
		const MeshView* a_shoeSurface = nullptr,
		const Clipping::PlannerConfig* a_shoeConfig = nullptr,
		// Exact reference plans constrain against flat vertices. Use the same
		// baseline for final validation instead of re-constraining the live pose.
		const bool a_useFlatConstraintBaseline = false,
		// Legacy sparse absolute results may skip live boundary revalidation.
		// Saved vertex displacements must keep this enabled against the new
		// input pose and regenerate normals from the reconstructed output.
		const bool a_revalidateGeometry = true,
		// Saved format-4 displacements can be replayed without the flat
		// reference. Geometry, displacement and shoe validation stay active;
		// only the flat-baseline proof is replaced by the current base.
		const bool a_allowMissingFlatReference = false);
}
