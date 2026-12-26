#include "UnknownShoeShapeFit/ShapeFitPlanner.h"
#include "UnknownShoeClipping/ClippingRuntime.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>
#include <vector>

using CosAdaptive::Clipping::MeshView;
using CosAdaptive::Clipping::ShouldCaptureFlatFootReference;
using CosAdaptive::Clipping::Vec3;
using CosAdaptive::ShapeFit::ApplyLocalShapeFitConstraints;
using CosAdaptive::ShapeFit::PlanBoundShapeFit;
using CosAdaptive::ShapeFit::PlanReferenceShapeTransfer;
using CosAdaptive::ShapeFit::PlanShapeFit;
using CosAdaptive::ShapeFit::ShapeFitConfig;
using CosAdaptive::ShapeFit::ShapeFitResult;
using CosAdaptive::ShapeFit::ShapeFitStatus;
using CosAdaptive::ShapeFit::StabilizeReferenceShapeFitDisplacement;
using CosAdaptive::ShapeFit::WeightedFootView;

namespace
{
	struct OwnedMesh
	{
		std::vector<Vec3> vertices;
		std::vector<Vec3> normals;
		std::vector<std::array<std::uint32_t, 3>> triangles;
		std::vector<std::uint8_t> eligible;

		[[nodiscard]] MeshView View() const
		{
			return {
				.vertices = vertices,
				.normals = normals,
				.triangles = triangles,
				.eligibleVertices = eligible
			};
		}
	};

	[[noreturn]] void Fail(const std::string_view a_message)
	{
		std::cerr << "FAILED: " << a_message << '\n';
		std::exit(1);
	}

	void Require(const bool a_condition, const std::string_view a_message)
	{
		if (!a_condition)
		{
			Fail(a_message);
		}
	}

	void AddQuad(
		OwnedMesh& a_mesh,
		const float a_minX,
		const float a_maxX,
		const float a_z)
	{
		const auto base = static_cast<std::uint32_t>(a_mesh.vertices.size());
		a_mesh.vertices.push_back({ a_minX, -3.0F, a_z });
		a_mesh.vertices.push_back({ a_maxX, -3.0F, a_z });
		a_mesh.vertices.push_back({ a_maxX, 3.0F, a_z });
		a_mesh.vertices.push_back({ a_minX, 3.0F, a_z });
		a_mesh.triangles.push_back({ base, base + 1U, base + 2U });
		a_mesh.triangles.push_back({ base, base + 2U, base + 3U });
	}

	OwnedMesh BilateralFoot(const float a_leftZ = 0.0F, const float a_rightZ = 0.0F)
	{
		OwnedMesh mesh;
		AddQuad(mesh, -4.0F, -1.0F, a_leftZ);
		AddQuad(mesh, 1.0F, 4.0F, a_rightZ);
		return mesh;
	}

	OwnedMesh Triangle(
		const float a_z = 0.1F,
		const float a_centerX = -2.0F)
	{
		OwnedMesh mesh;
		mesh.vertices = {
			{ a_centerX, -0.2F, a_z },
			{ a_centerX + 0.5F, -0.2F, a_z },
			{ a_centerX, 0.3F, a_z }
		};
		mesh.normals.assign(3, { 0.0F, 0.0F, 1.0F });
		mesh.triangles = { { 0, 1, 2 } };
		mesh.eligible = { 1, 1, 1 };
		return mesh;
	}

	ShapeFitConfig BasicConfig()
	{
		ShapeFitConfig config;
		config.strength = 1.0F;
		config.maxBindDistance = 4.0F;
		config.gridCellSize = 2.0F;
		config.targetClearance = 0.1F;
		config.maxPush = 1.0F;
		config.maxPull = 0.5F;
		config.ankleFadeStart = 0.0F;
		config.ankleFadeEnd = 20.0F;
		config.minimumNormalDot = 0.05F;
		config.maximumEdgeStretch = 2.5F;
		config.smoothingIterations = 1;
		return config;
	}

	WeightedFootView FootView(
		const OwnedMesh& a_mesh,
		std::vector<float>& a_footWeights,
		std::vector<float>& a_toeWeights)
	{
		a_footWeights.assign(a_mesh.vertices.size(), 1.0F);
		a_toeWeights.assign(a_mesh.vertices.size(), 0.0F);
		return {
			.vertices = a_mesh.vertices,
			.triangles = a_mesh.triangles,
			.footWeights = a_footWeights,
			.toeWeights = a_toeWeights
		};
	}

	void TestPushIsBounded()
	{
		auto stocking = Triangle(-0.2F);
		auto target = BilateralFoot();
		auto config = BasicConfig();
		config.maxPush = 0.25F;
		const auto result = PlanShapeFit(stocking.View(), target.View(), config);
		Require(result.status == ShapeFitStatus::planned, "penetrating triangle should plan");
		Require(result.stats.pushedVertices > 0, "push count");
		Require(result.stats.maxPushObserved <= 0.2501F, "push must be bounded");
		Require(result.vertices.size() == stocking.vertices.size(), "vertex count changed");
		Require(result.vertices[0].z > stocking.vertices[0].z, "penetration should push outward");
	}

	void TestPullIsBounded()
	{
		auto stocking = Triangle(2.0F);
		auto target = BilateralFoot();
		auto config = BasicConfig();
		config.maxPull = 0.5F;
		const auto result = PlanShapeFit(stocking.View(), target.View(), config);
		Require(result.status == ShapeFitStatus::planned, "excess gap should plan");
		Require(result.stats.pulledVertices > 0, "pull count");
		Require(result.stats.maxPullObserved <= 0.5001F, "pull must be bounded");
		Require(result.vertices[0].z < stocking.vertices[0].z, "gap should pull inward");
		Require(stocking.vertices[0].z == 2.0F, "input vertices must not mutate");
	}

	void TestAnkleFadeSuppressesHighVertices()
	{
		auto stocking = Triangle(5.0F);
		auto target = BilateralFoot();
		auto config = BasicConfig();
		config.maxBindDistance = 10.0F;
		config.ankleFadeEnd = 4.0F;
		const auto result = PlanShapeFit(stocking.View(), target.View(), config);
		Require(
			result.status == ShapeFitStatus::noCandidate,
			"above-ankle vertices must be suppressed");
		Require(result.stats.boundVertices == 0, "fade-suppressed vertices must not bind");
	}

	void TestSidesDoNotCrossBind()
	{
		auto stocking = Triangle(0.2F, -2.0F);
		auto target = BilateralFoot(0.0F, -2.0F);
		const auto result = PlanShapeFit(stocking.View(), target.View(), BasicConfig());
		Require(result.status == ShapeFitStatus::planned, "left side should plan");
		Require(result.vertices[0].z < 0.2F, "left side must bind the left foot");
		Require(result.vertices[0].z > -1.0F, "left side must not bind the right foot");
	}

	void TestMissingTargetReturnsNoTarget()
	{
		auto stocking = Triangle();
		OwnedMesh target;
		const auto result = PlanShapeFit(stocking.View(), target.View(), BasicConfig());
		Require(result.status == ShapeFitStatus::noTarget, "missing target status");
		Require(result.reason == "target_mesh_empty", "missing target reason");
	}

	void TestZeroStrengthDisablesWithoutPlanning()
	{
		auto stocking = Triangle();
		auto target = BilateralFoot();
		auto config = BasicConfig();
		config.strength = 0.0F;
		const auto result = PlanShapeFit(
			stocking.View(),
			target.View(),
			config);
		Require(
			result.status == ShapeFitStatus::disabled,
			"zero strength must publish an explicit disabled state");
		Require(
			result.reason == "strength_zero",
			"zero strength must use the dedicated disabled reason");
		Require(
			result.vertices.empty(),
			"disabled shape fitting must not expose moved vertices");
	}

	void TestEdgeStretchGateRejects()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ -2.0F, 0.0F, -0.8F },
			{ -1.8F, 0.0F, 0.05F },
			{ -2.0F, 0.3F, 0.05F }
		};
		stocking.normals.assign(3, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = { { 0, 1, 2 } };
		stocking.eligible = { 1, 1, 1 };
		auto target = BilateralFoot();
		auto config = BasicConfig();
		config.maxBindDistance = 4.0F;
		config.maxPush = 1.2F;
		config.maximumEdgeStretch = 2.0F;
		const auto result = PlanShapeFit(stocking.View(), target.View(), config);
		Require(
			result.status == ShapeFitStatus::rejectedStretch,
			"extreme edge stretch must reject");
		Require(result.vertices.empty(), "rejected plan must not expose vertices");
	}

	void TestNormalGateRejects()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ -2.0F, 0.0F, -0.8F },
			{ -1.8F, 0.0F, 0.05F },
			{ -2.0F, 0.3F, 0.05F }
		};
		stocking.normals.assign(3, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = { { 0, 1, 2 } };
		stocking.eligible = { 1, 1, 1 };
		auto target = BilateralFoot();
		auto config = BasicConfig();
		config.maxBindDistance = 4.0F;
		config.maxPush = 1.2F;
		config.maximumEdgeStretch = 100.0F;
		config.minimumNormalDot = 0.999F;
		const auto result = PlanShapeFit(stocking.View(), target.View(), config);
		Require(
			result.status == ShapeFitStatus::rejectedFlips,
			"normal gate must reject excessive orientation change");
	}

	void TestDeterministic()
	{
		auto stocking = Triangle(-0.1F);
		auto target = BilateralFoot();
		const auto first = PlanShapeFit(stocking.View(), target.View(), BasicConfig());
		const auto second = PlanShapeFit(stocking.View(), target.View(), BasicConfig());
		Require(first.status == ShapeFitStatus::planned, "first deterministic plan");
		Require(second.status == ShapeFitStatus::planned, "second deterministic plan");
		Require(first.vertices.size() == second.vertices.size(), "deterministic vertex count");
		for (std::size_t index = 0; index < first.vertices.size(); ++index)
		{
			Require(first.vertices[index].x == second.vertices[index].x, "deterministic x");
			Require(first.vertices[index].y == second.vertices[index].y, "deterministic y");
			Require(first.vertices[index].z == second.vertices[index].z, "deterministic z");
		}
	}

	void TestSourceFeetDisplacementTransfersToStocking()
	{
		auto stocking = Triangle(0.1F);
		auto source = BilateralFoot(0.0F);
		auto target = BilateralFoot(1.0F);
		std::vector<float> sourceFoot;
		std::vector<float> sourceToe;
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto sourceView = FootView(
			source,
			sourceFoot,
			sourceToe);
		auto targetView = FootView(
			target,
			targetFoot,
			targetToe);
		std::vector<float> stockingFoot(3, 1.0F);
		std::vector<float> stockingToe(3, 0.0F);
		auto config = BasicConfig();
		config.maxPush = 2.0F;
		const auto result = PlanBoundShapeFit(
			stocking.View(),
			stockingFoot,
			stockingToe,
			sourceView,
			targetView,
			config);
		Require(
			result.status == ShapeFitStatus::planned,
			"source Feet binding should plan");
		Require(
			result.reason == "weighted_source_to_target_binding",
			"source Feet binding mode");
		Require(
			result.stats.boundVertices > 0,
			"source Feet binding count");
		Require(
			result.vertices[0].z > stocking.vertices[0].z + 0.5F,
			"target Feet displacement should transfer to stocking");
	}

	void TestFootWeightsProvideSourceBaselineWithoutFeetMesh()
	{
		auto stocking = Triangle(-0.5F);
		auto target = BilateralFoot();
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto targetView = FootView(
			target,
			targetFoot,
			targetToe);
		std::vector<float> stockingFoot(3, 1.0F);
		std::vector<float> stockingToe(3, 0.0F);
		WeightedFootView noSourceFeet;
		auto config = BasicConfig();
		config.maxPush = 2.0F;
		const auto result = PlanBoundShapeFit(
			stocking.View(),
			stockingFoot,
			stockingToe,
			noSourceFeet,
			targetView,
			config);
		Require(
			result.status == ShapeFitStatus::planned,
			"Foot/Toe weights should provide a source baseline");
		Require(
			result.reason == "foot_weight_target_projection",
			"weight baseline binding mode");
		Require(
			result.vertices[0].z > stocking.vertices[0].z,
			"weight baseline should move toward target");
	}

	void TestMissingWeightsAreExplicitlyRejected()
	{
		auto stocking = Triangle(-0.5F);
		auto target = BilateralFoot();
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto targetView = FootView(
			target,
			targetFoot,
			targetToe);
		std::vector<float> noFoot(3, 0.0F);
		std::vector<float> noToe(3, 0.0F);
		WeightedFootView noSourceFeet;
		const auto result = PlanBoundShapeFit(
			stocking.View(),
			noFoot,
			noToe,
			noSourceFeet,
			targetView,
			BasicConfig());
		Require(
			result.status == ShapeFitStatus::missingSourceWeights,
			"missing source weights must be explicit");
		Require(
			result.reason == "stocking_foot_toe_weights_unavailable",
			"missing source weights reason");
	}

	void TestLocalStretchFallbackPreservesOtherMotion()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ -3.5F, 0.0F, -0.4F },
			{ -3.0F, 0.0F, -0.4F },
			{ -3.5F, 0.4F, -0.4F },
			{ -2.0F, 0.0F, -0.4F },
			{ -1.96F, 0.0F, -0.4F },
			{ -2.0F, 0.04F, -0.4F }
		};
		stocking.triangles = {
			{ 0, 1, 2 },
			{ 3, 4, 5 }
		};
		// The second triangle has one moving vertex beside two short,
		// unweighted edges. The first triangle must still receive motion.
		std::vector<float> stockingFoot{
			1.0F, 1.0F, 1.0F, 1.0F, 0.0F, 0.0F
		};
		std::vector<float> stockingToe(6, 0.0F);
		auto target = BilateralFoot();
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto targetView = FootView(
			target,
			targetFoot,
			targetToe);
		WeightedFootView noSourceFeet;
		auto config = BasicConfig();
		config.maxPush = 0.5F;
		config.maximumEdgeStretch = 2.5F;
		const auto result = PlanBoundShapeFit(
			stocking.View(),
			stockingFoot,
			stockingToe,
			noSourceFeet,
			targetView,
			config);
		Require(
			result.status == ShapeFitStatus::planned,
			"local stretch fallback should keep the plan usable");
		Require(
			result.stats.localFallbackVertices > 0,
			"local stretch fallback count");
		Require(
			result.stats.flippedTriangles == 0,
			"local fallback must keep zero flips");
		Require(
			result.stats.maximumEdgeRatio <= 2.5001F,
			"local fallback must keep the edge limit");
		Require(
			result.stats.movedVertices > 0,
			"unrelated motion must survive local fallback");
		Require(
			result.vertices[0].z > stocking.vertices[0].z,
			"separate foot vertex should still move");
	}

	void TestPartialFootWeightRemainsUsefulAndBounded()
	{
		auto stocking = Triangle(-0.4F);
		auto target = BilateralFoot();
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto targetView = FootView(
			target,
			targetFoot,
			targetToe);
		std::vector<float> stockingFoot(3, 0.25F);
		std::vector<float> stockingToe(3, 0.0F);
		WeightedFootView noSourceFeet;
		auto config = BasicConfig();
		config.targetClearance = 0.1F;
		config.maxPush = 0.4F;
		const auto result = PlanBoundShapeFit(
			stocking.View(),
			stockingFoot,
			stockingToe,
			noSourceFeet,
			targetView,
			config);
		Require(
			result.status == ShapeFitStatus::planned,
			"partial Foot weight should plan");
		Require(
			result.stats.maxPushObserved > 0.15F,
			"partial Foot weight should retain useful motion");
		Require(
			result.stats.maxPushObserved <= 0.4001F,
			"partial Foot weight must stay inside the hard limit");
		Require(
			result.stats.localFallbackVertices == 0,
			"uniform triangle motion should not need fallback");
	}

	void TestReferenceTransferUsesFullTargetDisplacement()
	{
		auto current = Triangle(0.30F);
		auto flat = Triangle(0.10F);
		auto source = BilateralFoot(0.0F);
		auto target = BilateralFoot(9.20F);
		std::vector<float> sourceFoot;
		std::vector<float> sourceToe;
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto sourceView = FootView(source, sourceFoot, sourceToe);
		auto targetView = FootView(target, targetFoot, targetToe);
		std::vector<float> stockingFoot(3, 1.0F);
		std::vector<float> stockingToe(3, 0.0F);
		auto config = BasicConfig();
		config.maxBindDistance = 4.0F;
		config.maxPush = 12.0F;
		config.maxPull = 12.0F;
		config.maximumEdgeStretch = 3.2F;
		const auto result = PlanReferenceShapeTransfer(
			current.View(),
			flat.View(),
			stockingFoot,
			stockingToe,
			sourceView,
			targetView,
			config);
		Require(
			result.status == ShapeFitStatus::planned,
			"exact reference transfer should plan");
		Require(
			result.reason == "exact_reference_shape_transfer",
			"exact reference transfer reason");
		Require(
			result.vertices[0].z > 9.2F,
			"full target-minus-source displacement should transfer");
		Require(
			result.stats.maxPushObserved > 9.0F,
			"large reference displacement must not be clamped to the legacy range");
	}

	void TestReferenceTransferIgnoresOversizedLiveNoHeel()
	{
		auto current = Triangle(-12.0F);
		auto flat = Triangle(0.0F);
		auto source = BilateralFoot(0.0F);
		auto target = BilateralFoot(9.20F);
		std::vector<float> sourceFoot;
		std::vector<float> sourceToe;
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto sourceView = FootView(source, sourceFoot, sourceToe);
		auto targetView = FootView(target, targetFoot, targetToe);
		std::vector<float> stockingFoot(3, 1.0F);
		std::vector<float> stockingToe(3, 0.0F);
		auto config = BasicConfig();
		config.maxBindDistance = 4.0F;
		config.maxPush = 12.0F;
		config.maxPull = 12.0F;
		config.minimumNormalDot = 0.0F;
		config.maximumEdgeStretch = 4.0F;
		const auto result = PlanReferenceShapeTransfer(
			current.View(),
			flat.View(),
			stockingFoot,
			stockingToe,
			sourceView,
			targetView,
			config);
		Require(
			result.status == ShapeFitStatus::planned,
			"oversized live NoHeel must not poison full-foot reference transfer");
		Require(
			std::abs(result.vertices[0].z - 9.30F) <= 0.001F,
			"full-foot result must be anchored to flat A plus B-C delta");
	}

	void TestReferenceClearancePushesOutwardWithoutReverting()
	{
		auto current = Triangle(-0.20F);
		auto flat = Triangle(0.0F);
		auto source = BilateralFoot(0.0F);
		auto target = BilateralFoot(9.20F);
		std::vector<float> sourceFoot;
		std::vector<float> sourceToe;
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto sourceView = FootView(source, sourceFoot, sourceToe);
		auto targetView = FootView(target, targetFoot, targetToe);
		std::vector<float> stockingFoot(3, 1.0F);
		std::vector<float> stockingToe(3, 0.0F);
		auto config = BasicConfig();
		config.maxBindDistance = 4.0F;
		config.targetClearance = 0.10F;
		config.maxPush = 12.0F;
		config.maxPull = 12.0F;
		config.maximumEdgeStretch = 3.2F;
		const auto result = PlanReferenceShapeTransfer(
			current.View(),
			flat.View(),
			stockingFoot,
			stockingToe,
			sourceView,
			targetView,
			config);
		Require(
			result.status == ShapeFitStatus::planned,
			"clearance candidate should remain usable");
		Require(
			result.stats.clearanceFixes > 0,
			"clearance should record real outward corrections");
		Require(
			result.vertices[0].z > target.vertices[0].z,
			"clearance should retain the transferred shape instead of reverting it");
		Require(
			result.vertices[0].z <= target.vertices[0].z + 0.2501F,
			"reference clearance must remain bounded per vertex");
	}

	void TestFlatReferenceCaptureRequiresVerifiedFlatEndpoint()
	{
		Require(
			!ShouldCaptureFlatFootReference(false, 0.0F),
			"missing NoHeel channel must not capture a flat reference");
		Require(
			!ShouldCaptureFlatFootReference(true, 0.0F),
			"high-heel pose must not capture a flat reference");
		Require(
			!ShouldCaptureFlatFootReference(
				true,
				std::numeric_limits<float>::quiet_NaN()),
			"non-finite NoHeel must not capture a flat reference");
		Require(
			ShouldCaptureFlatFootReference(true, 0.95F),
			"verified flat endpoint should capture a flat reference");
	}

	void TestCachedDeltaUsesSameConstraintContractOnSameInput()
	{
		auto flat = Triangle(0.10F);
		auto source = BilateralFoot(0.0F);
		auto target = BilateralFoot(1.0F);
		std::vector<float> sourceFoot;
		std::vector<float> sourceToe;
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto sourceView = FootView(
			source,
			sourceFoot,
			sourceToe);
		auto targetView = FootView(
			target,
			targetFoot,
			targetToe);
		std::vector<float> stockingFoot(3, 1.0F);
		std::vector<float> stockingToe(3, 0.0F);
		auto config = BasicConfig();
		config.maxPush = 2.0F;
		config.maximumEdgeStretch = 3.2F;
		const auto first = PlanReferenceShapeTransfer(
			flat.View(),
			flat.View(),
			stockingFoot,
			stockingToe,
			sourceView,
			targetView,
			config);
		Require(
			first.status == ShapeFitStatus::planned,
			"first calculation should plan");

		auto reconstructed = flat.vertices;
		for (std::size_t index = 0;
		     index < reconstructed.size();
		     ++index)
		{
			reconstructed[index].x +=
				first.vertices[index].x -
				flat.vertices[index].x;
			reconstructed[index].y +=
				first.vertices[index].y -
				flat.vertices[index].y;
			reconstructed[index].z +=
				first.vertices[index].z -
				flat.vertices[index].z;
		}
		const auto cachedConstraints =
			ApplyLocalShapeFitConstraints(
				flat.View(),
				config,
				reconstructed);
		Require(
			cachedConstraints.valid,
			"cached delta rebuild must pass the same constraints");
		Require(
			cachedConstraints.flippedTriangles == 0,
			"cached delta rebuild must keep zero flips");
	}

	void TestReferenceTransferTapersLowWeightAnkleBoundary()
	{
		auto current = Triangle(0.10F);
		auto flat = Triangle(0.10F);
		auto source = BilateralFoot(0.0F);
		auto target = BilateralFoot(9.20F);
		std::vector<float> sourceFoot;
		std::vector<float> sourceToe;
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto sourceView = FootView(
			source,
			sourceFoot,
			sourceToe);
		auto targetView = FootView(
			target,
			targetFoot,
			targetToe);
		std::vector<float> stockingFoot{
			0.10F,
			0.0F,
			0.0F
		};
		std::vector<float> stockingToe(3, 0.0F);
		auto config = BasicConfig();
		config.maxBindDistance = 6.0F;
		config.maxPush = 12.0F;
		config.maxPull = 12.0F;
		config.minimumNormalDot = 0.0F;
		config.maximumEdgeStretch = 4.0F;
		config.smoothingIterations = 1;
		const auto result = PlanReferenceShapeTransfer(
			current.View(),
			flat.View(),
			stockingFoot,
			stockingToe,
			sourceView,
			targetView,
			config);
		Require(
			result.status == ShapeFitStatus::planned,
			"low-weight ankle boundary should remain usable");
		Require(
			result.vertices[0].z - current.vertices[0].z <
				0.40F,
			"low-weight ankle boundary displacement must taper smoothly");
	}

	void TestLegacyReferenceCacheUsesTheSameBoundaryStabilizer()
	{
		auto flat = Triangle(0.10F);
		std::vector<float> stockingFoot{
			0.10F,
			0.0F,
			0.0F
		};
		std::vector<float> stockingToe(3, 0.0F);
		std::vector<Vec3> displacement(3, Vec3{});
		displacement[0] = { 0.0F, 0.0F, 0.92F };
		auto config = BasicConfig();
		config.maxPush = 12.0F;
		config.maxPull = 12.0F;
		config.smoothingIterations = 1;
		StabilizeReferenceShapeFitDisplacement(
			flat.View(),
			stockingFoot,
			stockingToe,
			config,
			displacement,
			true);
		Require(
			displacement[0].z < 0.40F,
			"legacy cached ankle displacement must use the same tapered stabilizer");
	}

	void TestReferenceTransferRejectsNonIdenticalTargetTopology()
	{
		auto current = Triangle(0.30F);
		auto flat = Triangle(0.10F);
		auto source = BilateralFoot(0.0F);
		auto target = BilateralFoot(9.20F);
		std::ranges::reverse(target.triangles[1]);
		std::vector<float> sourceFoot;
		std::vector<float> sourceToe;
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto sourceView = FootView(source, sourceFoot, sourceToe);
		auto targetView = FootView(target, targetFoot, targetToe);
		std::vector<float> stockingFoot(3, 1.0F);
		std::vector<float> stockingToe(3, 0.0F);
		const auto result = PlanReferenceShapeTransfer(
			current.View(),
			flat.View(),
			stockingFoot,
			stockingToe,
			sourceView,
			targetView,
			BasicConfig());
		Require(
			result.status == ShapeFitStatus::noCandidate,
			"different target topology must be rejected");
		Require(
			result.reason == "reference_foot_topology_mismatch",
			"topology mismatch must not fall back to nearest-surface fitting");
	}
}

int main()
{
	TestPushIsBounded();
	TestPullIsBounded();
	TestAnkleFadeSuppressesHighVertices();
	TestSidesDoNotCrossBind();
	TestMissingTargetReturnsNoTarget();
	TestZeroStrengthDisablesWithoutPlanning();
	TestEdgeStretchGateRejects();
	TestNormalGateRejects();
	TestDeterministic();
	TestSourceFeetDisplacementTransfersToStocking();
	TestFootWeightsProvideSourceBaselineWithoutFeetMesh();
	TestMissingWeightsAreExplicitlyRejected();
	TestLocalStretchFallbackPreservesOtherMotion();
	TestPartialFootWeightRemainsUsefulAndBounded();
	TestReferenceTransferUsesFullTargetDisplacement();
		TestReferenceTransferIgnoresOversizedLiveNoHeel();
	TestReferenceClearancePushesOutwardWithoutReverting();
	TestFlatReferenceCaptureRequiresVerifiedFlatEndpoint();
	TestCachedDeltaUsesSameConstraintContractOnSameInput();
	TestReferenceTransferTapersLowWeightAnkleBoundary();
	TestLegacyReferenceCacheUsesTheSameBoundaryStabilizer();
	TestReferenceTransferRejectsNonIdenticalTargetTopology();
	std::cout << "All unknown-shoe shape-fit planner tests passed\n";
	return 0;
}
