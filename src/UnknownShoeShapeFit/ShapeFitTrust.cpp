#include "UnknownShoeShapeFit/ShapeFitTrust.h"

#include "UnknownShoeClipping/ClipMaskStore.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace CosAdaptive::ShapeFit
{
	namespace
	{
		constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
		constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
		constexpr float kEpsilon = 1.0e-8F;

		[[nodiscard]] std::uint64_t HashValue(
			std::uint64_t a_hash,
			const std::uint64_t a_value) noexcept
		{
			a_hash ^= a_value;
			return a_hash * kFnvPrime;
		}

		[[nodiscard]] std::uint64_t HashFloat(
			std::uint64_t a_hash,
			const float a_value) noexcept
		{
			return HashValue(
				a_hash,
				std::bit_cast<std::uint32_t>(a_value));
		}

		[[nodiscard]] bool Finite(const Vec3 a_value) noexcept
		{
			return std::isfinite(a_value.x) &&
			       std::isfinite(a_value.y) &&
			       std::isfinite(a_value.z);
		}

		[[nodiscard]] Vec3 Subtract(
			const Vec3 a_lhs,
			const Vec3 a_rhs) noexcept
		{
			return {
				a_lhs.x - a_rhs.x,
				a_lhs.y - a_rhs.y,
				a_lhs.z - a_rhs.z
			};
		}

		[[nodiscard]] Vec3 Cross(
			const Vec3 a_lhs,
			const Vec3 a_rhs) noexcept
		{
			return {
				a_lhs.y * a_rhs.z - a_lhs.z * a_rhs.y,
				a_lhs.z * a_rhs.x - a_lhs.x * a_rhs.z,
				a_lhs.x * a_rhs.y - a_lhs.y * a_rhs.x
			};
		}

		[[nodiscard]] float Length(const Vec3 a_value) noexcept
		{
			return std::sqrt(
				a_value.x * a_value.x +
				a_value.y * a_value.y +
				a_value.z * a_value.z);
		}

		[[nodiscard]] Vec3 Normalize(const Vec3 a_value) noexcept
		{
			const float length = Length(a_value);
			if (length <= kEpsilon)
			{
				return {};
			}
			return {
				a_value.x / length,
				a_value.y / length,
				a_value.z / length
			};
		}

		[[nodiscard]] std::vector<Vec3> BuildSmoothNormals(
			const std::span<const Vec3> a_vertices,
			const std::span<const std::array<std::uint32_t, 3>>
				a_triangles)
		{
			std::vector<Vec3> normals(a_vertices.size());
			for (const auto& triangle : a_triangles)
			{
				const Vec3 normal = Cross(
					Subtract(
						a_vertices[triangle[1]],
						a_vertices[triangle[0]]),
					Subtract(
						a_vertices[triangle[2]],
						a_vertices[triangle[0]]));
				for (const auto vertex : triangle)
				{
					normals[vertex].x += normal.x;
					normals[vertex].y += normal.y;
					normals[vertex].z += normal.z;
				}
			}
			for (auto& normal : normals)
			{
				normal = Normalize(normal);
			}
			return normals;
		}

		[[nodiscard]] OutputValidation Reject(
			const std::string_view a_reason)
		{
			OutputValidation result;
			result.reason = std::string{ a_reason };
			return result;
		}

		[[nodiscard]] bool SameVertices(
			const std::span<const Vec3> a_lhs,
			const std::span<const Vec3> a_rhs) noexcept
		{
			if (a_lhs.size() != a_rhs.size())
			{
				return false;
			}
			for (std::size_t index = 0;
			     index < a_lhs.size();
			     ++index)
			{
				if (a_lhs[index].x != a_rhs[index].x ||
				    a_lhs[index].y != a_rhs[index].y ||
				    a_lhs[index].z != a_rhs[index].z)
				{
					return false;
				}
			}
			return true;
		}
	}

	const char* GeometrySourceName(
		const GeometrySource a_source) noexcept
	{
		switch (a_source)
		{
		case GeometrySource::firstTakeover:
			return "first_takeover";
		case GeometrySource::restoredExact:
			return "restored_exact";
		case GeometrySource::restoredAdopted:
			return "restored_adopted";
		case GeometrySource::replacedUnverified:
			return "replaced_unverified";
		case GeometrySource::retry:
			return "retry";
		case GeometrySource::abandoned:
			return "abandoned";
		}
		return "abandoned";
	}

	std::optional<GeometrySource> ParseGeometrySource(
		const std::string_view a_name) noexcept
	{
		if (a_name == "first_takeover")
		{
			return GeometrySource::firstTakeover;
		}
		if (a_name == "restored_exact")
		{
			return GeometrySource::restoredExact;
		}
		if (a_name == "restored_adopted")
		{
			return GeometrySource::restoredAdopted;
		}
		if (a_name == "replaced_unverified")
		{
			return GeometrySource::replacedUnverified;
		}
		if (a_name == "retry")
		{
			return GeometrySource::retry;
		}
		if (a_name == "abandoned")
		{
			return GeometrySource::abandoned;
		}
		return std::nullopt;
	}

	bool AllowsShapeFitInput(const GeometrySource a_source) noexcept
	{
		return a_source == GeometrySource::firstTakeover ||
		       a_source == GeometrySource::restoredExact ||
		       a_source == GeometrySource::restoredAdopted;
	}

	bool IsSupportedCacheAlgorithm(
		const std::uint32_t a_algorithmVersion) noexcept
	{
		return a_algorithmVersion == 3 ||
		       a_algorithmVersion ==
			       kProductionAlgorithmVersion;
	}

	bool HasCurrentProductionIdentity(
		const std::uint32_t a_algorithmVersion,
		const std::string_view a_coordinateSpace,
		const std::string_view a_productionContextKey) noexcept
	{
		return a_algorithmVersion ==
			       kProductionAlgorithmVersion &&
		       a_coordinateSpace ==
			       kProductionCoordinateSpace &&
		       !a_productionContextKey.empty();
	}

	bool MatchesProductionIdentity(
		const std::uint32_t a_algorithmVersion,
		const std::string_view a_coordinateSpace,
		const std::string_view a_productionContextKey,
		const std::string_view a_expectedContextKey) noexcept
	{
		return HasCurrentProductionIdentity(
			       a_algorithmVersion,
			       a_coordinateSpace,
			       a_productionContextKey) &&
		       a_productionContextKey ==
			       a_expectedContextKey;
	}

	std::uint64_t FingerprintVertices(
		const std::span<const Vec3> a_vertices) noexcept
	{
		auto hash = HashValue(
			kFnvOffset,
			a_vertices.size());
		for (const auto& vertex : a_vertices)
		{
			hash = HashFloat(hash, vertex.x);
			hash = HashFloat(hash, vertex.y);
			hash = HashFloat(hash, vertex.z);
		}
		return hash;
	}

	OutputValidation ValidateOutput(
		const InputProof& a_expectedProof,
		const InputProof& a_resultProof,
		const std::uint64_t a_recordedOutputFingerprint,
		const ShapeFitResult& a_result,
		const std::span<const Vec3> a_inputVertices,
		const std::span<
			const std::array<std::uint32_t, 3>> a_inputTriangles,
		const std::span<const Vec3> a_flatVertices,
		const ShapeFitConfig& a_config,
		const MeshView* const a_shoeSurface,
		const Clipping::PlannerConfig* const a_shoeConfig,
		const bool a_useFlatConstraintBaseline,
		const bool a_revalidateGeometry,
		const bool a_allowMissingFlatReference)
	{
		const bool missingFlatAllowed =
			a_allowMissingFlatReference && a_flatVertices.empty();
		if (!AllowsShapeFitInput(a_expectedProof.source))
		{
			return Reject("shape_fit_input_source_untrusted");
		}
		if (a_expectedProof != a_resultProof)
		{
			return Reject("shape_fit_result_identity_mismatch");
		}
		if (a_expectedProof.contextKey.empty() ||
		    a_expectedProof.profileId.empty() ||
		    a_expectedProof.stockingKey.empty() ||
		    a_expectedProof.shoeKey.empty() ||
		    a_expectedProof.shapeName.empty() ||
		    a_expectedProof.coordinateSpace !=
			    kProductionCoordinateSpace ||
		    a_expectedProof.algorithmVersion !=
			    kProductionAlgorithmVersion ||
		    a_expectedProof.strength <= 0 ||
		    a_expectedProof.strength > 100)
		{
			return Reject("shape_fit_input_proof_incomplete");
		}
		if (a_inputVertices.empty() ||
		    a_inputTriangles.empty() ||
		    (!missingFlatAllowed &&
		     a_flatVertices.size() != a_inputVertices.size()) ||
		    a_expectedProof.inputVertices !=
			    a_inputVertices.size() ||
		    a_expectedProof.inputTriangles !=
			    a_inputTriangles.size())
		{
			return Reject("shape_fit_input_proof_mismatch");
		}
		if (missingFlatAllowed && a_useFlatConstraintBaseline)
		{
			return Reject("shape_fit_flat_reference_missing");
		}
		for (const auto& vertex : a_inputVertices)
		{
			if (!Finite(vertex))
			{
				return Reject(
					"shape_fit_input_non_finite");
			}
		}
		if (!missingFlatAllowed)
		{
			for (const auto& vertex : a_flatVertices)
			{
				if (!Finite(vertex))
				{
					return Reject(
						"shape_fit_flat_reference_non_finite");
				}
			}
		}
		for (const auto& triangle : a_inputTriangles)
		{
			if (triangle[0] >= a_inputVertices.size() ||
			    triangle[1] >= a_inputVertices.size() ||
			    triangle[2] >= a_inputVertices.size())
			{
				return Reject(
					"shape_fit_input_triangle_out_of_range");
			}
		}
		const bool flatReferenceMatches =
			missingFlatAllowed ?
				a_expectedProof.flatReferenceFingerprint == 0 &&
					a_resultProof.flatReferenceFingerprint == 0 :
				a_expectedProof.flatReferenceFingerprint ==
					FingerprintVertices(a_flatVertices);
		if (a_expectedProof.topology !=
			    Clipping::TopologySignature(
				    a_inputVertices.size(),
				    a_inputTriangles) ||
		    a_expectedProof.inputVertexFingerprint !=
			    FingerprintVertices(a_inputVertices) ||
		    !flatReferenceMatches)
		{
			return Reject("shape_fit_input_proof_mismatch");
		}
		if (a_result.status != ShapeFitStatus::planned ||
		    a_result.vertices.size() != a_inputVertices.size())
		{
			return Reject("shape_fit_result_shape_mismatch");
		}
		if (!std::isfinite(a_config.maxPush) ||
		    !std::isfinite(a_config.maxPull) ||
		    !std::isfinite(a_config.maximumEdgeStretch) ||
		    a_config.maxPush < 0.0F ||
		    a_config.maxPull < 0.0F ||
		    a_config.maximumEdgeStretch <= 1.0F)
		{
			return Reject("shape_fit_output_config_invalid");
		}

		const auto recordedOutputFingerprint =
			FingerprintVertices(a_result.vertices);
		if (a_recordedOutputFingerprint == 0 ||
		    recordedOutputFingerprint !=
			    a_recordedOutputFingerprint)
		{
			return Reject("shape_fit_output_fingerprint_mismatch");
		}

		const auto originalNormals = BuildSmoothNormals(
			a_inputVertices,
			a_inputTriangles);
		const auto maximumAllowed =
			std::max(a_config.maxPush, a_config.maxPull);
		for (std::size_t index = 0;
		     index < a_result.vertices.size();
		     ++index)
		{
			if (!Finite(a_result.vertices[index]))
			{
				return Reject("shape_fit_output_non_finite");
			}
			const Vec3 delta = Subtract(
				a_result.vertices[index],
				a_inputVertices[index]);
			const float magnitude = Length(delta);
			if (!std::isfinite(magnitude) ||
			    magnitude > maximumAllowed + 1.0e-4F)
			{
				return Reject(
					"shape_fit_output_displacement_exceeds_limit");
			}
		}

		const MeshView stockingView{
			.vertices =
				a_useFlatConstraintBaseline ?
					a_flatVertices :
					a_inputVertices,
			.normals = {},
			.triangles = a_inputTriangles,
			.eligibleVertices = {}
		};
		std::vector<Vec3> constrained = a_result.vertices;
		ShapeFitConstraintResult constraints;
		if (a_revalidateGeometry)
		{
			constraints =
				ApplyLocalShapeFitConstraints(
					stockingView,
					a_config,
					constrained);
			if (!constraints.valid ||
			    constraints.flippedTriangles != 0 ||
			    constraints.minimumEdgeRatio <
				    1.0F / a_config.maximumEdgeStretch ||
			    constraints.maximumEdgeRatio >
				    a_config.maximumEdgeStretch)
			{
				return Reject(
					"shape_fit_output_geometry_constraints_rejected");
			}
		}

		ShapeFitStats recomputed = a_result.stats;
		recomputed.inputVertices = a_inputVertices.size();
		recomputed.inputTriangles = a_inputTriangles.size();
		recomputed.movedVertices = 0;
		recomputed.pushedVertices = 0;
		recomputed.pulledVertices = 0;
		recomputed.maxPushObserved = 0.0F;
		recomputed.maxPullObserved = 0.0F;
		if (a_revalidateGeometry)
		{
			recomputed.localFallbackVertices +=
				constraints.localFallbackVertices;
		}
		for (std::size_t index = 0;
		     index < constrained.size();
		     ++index)
		{
			if (!Finite(constrained[index]))
			{
				return Reject("shape_fit_output_non_finite");
			}
			const Vec3 delta = Subtract(
				constrained[index],
				a_inputVertices[index]);
			const float magnitude = Length(delta);
			if (!std::isfinite(magnitude) ||
			    magnitude > maximumAllowed + 1.0e-4F)
			{
				return Reject(
					"shape_fit_output_displacement_exceeds_limit");
			}
			if (magnitude <= 1.0e-5F)
			{
				continue;
			}
			++recomputed.movedVertices;
			const auto& normal = originalNormals[index];
			if (delta.x * normal.x +
				    delta.y * normal.y +
				    delta.z * normal.z >=
			    0.0F)
			{
				++recomputed.pushedVertices;
				recomputed.maxPushObserved = std::max(
					recomputed.maxPushObserved,
					magnitude);
			}
			else
			{
				++recomputed.pulledVertices;
				recomputed.maxPullObserved = std::max(
					recomputed.maxPullObserved,
					magnitude);
			}
		}
		if (a_revalidateGeometry)
		{
			recomputed.flippedTriangles =
				constraints.flippedTriangles;
			recomputed.minimumEdgeRatio =
				constraints.minimumEdgeRatio;
			recomputed.maximumEdgeRatio =
				constraints.maximumEdgeRatio;
		}
		const auto repairedGeometry =
			!SameVertices(constrained, a_result.vertices);
		if (a_revalidateGeometry &&
		    recomputed.movedVertices == 0)
		{
			return Reject(
				"shape_fit_output_geometry_constraints_rejected");
		}
		const auto fittedNormals = BuildSmoothNormals(
			constrained,
			a_inputTriangles);
		const auto outputFingerprint =
			FingerprintVertices(constrained);

		std::size_t residualShoePenetrationVertices = 0;
		std::size_t residualShoePenetrationTriangles = 0;
		if (a_revalidateGeometry &&
		    a_shoeSurface != nullptr &&
		    (!a_shoeSurface->vertices.empty() ||
		     !a_shoeSurface->triangles.empty()))
		{
			if (a_shoeConfig == nullptr ||
			    a_shoeSurface->vertices.empty() ||
			    a_shoeSurface->triangles.empty())
			{
				return Reject(
					"shape_fit_output_shoe_context_invalid");
			}
			const MeshView originalView{
				.vertices = a_inputVertices,
				.normals = originalNormals,
				.triangles = a_inputTriangles,
				.eligibleVertices = {}
			};
			const MeshView fittedView{
				.vertices = constrained,
				.normals = fittedNormals,
				.triangles = a_inputTriangles,
				.eligibleVertices = {}
			};
			const auto penetrations =
				Clipping::FindShapeFitShoePenetrations(
					originalView,
					fittedView,
					*a_shoeSurface,
					*a_shoeConfig);
			residualShoePenetrationVertices =
				penetrations.vertices.size();
			residualShoePenetrationTriangles =
				penetrations.triangles.size();
		}

		OutputValidation validation;
		validation.valid = true;
		if (residualShoePenetrationVertices != 0 ||
		    residualShoePenetrationTriangles != 0)
		{
			validation.reason =
				"shape_fit_applied_with_residual_shoe_clearance";
		}
		else if (repairedGeometry)
		{
			validation.reason =
				"shape_fit_applied_with_constraint_repair";
		}
		validation.outputVertexFingerprint =
			outputFingerprint;
		validation.stats = recomputed;
		validation.finalVertices = std::move(constrained);
		validation.finalNormals = fittedNormals;
		validation.repairedGeometry = repairedGeometry;
		validation.residualShoePenetrationVertices =
			residualShoePenetrationVertices;
		validation.residualShoePenetrationTriangles =
			residualShoePenetrationTriangles;
		return validation;
	}
}
