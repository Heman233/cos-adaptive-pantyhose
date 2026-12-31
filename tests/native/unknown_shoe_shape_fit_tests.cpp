#include "UnknownShoeShapeFit/ShapeFitPlanner.h"
#include "UnknownShoeShapeFit/ShapeFitTrust.h"
#include "SKEEModelUpdateBatch.h"
#include "UnknownShoeClipping/ClippingRuntime.h"
#include "UnknownShoeClipping/StockingMeshRefreshTransaction.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>
#include <vector>

using CosAdaptive::Clipping::MeshView;
using CosAdaptive::Clipping::PlannerConfig;
using CosAdaptive::Clipping::ShouldCaptureFlatFootReference;
using CosAdaptive::Clipping::DeferredStockingMeshBaseDecision;
using CosAdaptive::Clipping::DeferredStockingMeshBasePhase;
using CosAdaptive::Clipping::DeferredStockingMeshBaseRequest;
using CosAdaptive::Clipping::CanAcceptKnownMorphRebuildForDeferredActivation;
using CosAdaptive::Clipping::CanAcceptKnownMorphRebuildForDeferredRollback;
using CosAdaptive::Clipping::ManualPristineRecoveryDecision;
using CosAdaptive::Clipping::ResolveManualPristineRecovery;
using CosAdaptive::Clipping::ResolveDeferredStockingMeshBaseDecision;
using CosAdaptive::Clipping::StockingMeshRefreshShape;
using CosAdaptive::Clipping::StockingMeshRefreshShapeStatus;
using CosAdaptive::Clipping::TopologySignature;
using CosAdaptive::Clipping::Vec3;
using CosAdaptive::Clipping::HasTrustedStockingMeshBaseline;
using CosAdaptive::Clipping::NeedsFlatReferenceCaptureForAutoCalibration;
using CosAdaptive::ShapeFit::ApplyLocalShapeFitConstraints;
using CosAdaptive::ShapeFit::PlanBoundShapeFit;
using CosAdaptive::ShapeFit::PlanReferenceShapeTransfer;
using CosAdaptive::ShapeFit::PlanShapeFit;
using CosAdaptive::ShapeFit::ProductionShapeFitResultAbiIdentity;
using CosAdaptive::ShapeFit::ShapeFitConfig;
using CosAdaptive::ShapeFit::ShapeFitResult;
using CosAdaptive::ShapeFit::ShapeFitStatus;
using CosAdaptive::ShapeFit::StabilizeReferenceShapeFitDisplacement;
using CosAdaptive::ShapeFit::WeightedFootView;
using CosAdaptive::SKEEPendingModelUpdate;
using CosAdaptive::SKEEPendingModelUpdateAction;
using CosAdaptive::VisitPendingModelUpdateActions;

namespace ShapeFit = CosAdaptive::ShapeFit;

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

	void TestExactReferenceValidationUsesPlanConstraintBaseline()
	{
		const auto flat = Triangle(0.10F);
		auto current = flat;
		float centerX = 0.0F;
		float centerY = 0.0F;
		for (const auto& vertex : current.vertices)
		{
			centerX += vertex.x;
			centerY += vertex.y;
		}
		centerX /= static_cast<float>(current.vertices.size());
		centerY /= static_cast<float>(current.vertices.size());
		for (auto& vertex : current.vertices)
		{
			vertex.x =
				centerX + (vertex.x - centerX) * 0.35F;
			vertex.y =
				centerY + (vertex.y - centerY) * 0.35F;
		}

		auto source = BilateralFoot(0.0F);
		auto target = BilateralFoot(0.80F);
		std::vector<float> sourceFoot;
		std::vector<float> sourceToe;
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		const auto sourceView =
			FootView(source, sourceFoot, sourceToe);
		const auto targetView =
			FootView(target, targetFoot, targetToe);
		std::vector<float> stockingFoot(3, 1.0F);
		std::vector<float> stockingToe(3, 0.0F);
		auto config = BasicConfig();
		config.maxBindDistance = 4.0F;
		config.maxPush = 12.0F;
		config.maxPull = 12.0F;
		config.minimumNormalDot = 0.0F;
		config.maximumEdgeStretch = 2.5F;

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
			"exact reference fixture must plan");
		ShapeFit::InputProof proof;
		proof.contextKey = "context";
		proof.profileId = "profile";
		proof.stockingKey = "stocking";
		proof.shoeKey = "shoe";
		proof.shapeName = "shape";
		proof.topology =
			TopologySignature(
				current.vertices.size(),
				current.triangles);
		proof.inputVertices = current.vertices.size();
		proof.inputTriangles = current.triangles.size();
		proof.inputVertexFingerprint =
			ShapeFit::FingerprintVertices(
				current.vertices);
		proof.flatReferenceFingerprint =
			ShapeFit::FingerprintVertices(
				flat.vertices);
		proof.strength = 50;
		proof.source =
			ShapeFit::GeometrySource::firstTakeover;
		const auto fingerprint =
			ShapeFit::FingerprintVertices(result.vertices);

		const auto currentValidation =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				fingerprint,
				result,
				current.vertices,
				current.triangles,
				flat.vertices,
				config);
		Require(
			currentValidation.valid &&
				currentValidation.repairedGeometry,
			"validated against the live pose, the exact result should be unnecessarily repaired");

		const auto flatValidation =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				fingerprint,
				result,
				current.vertices,
				current.triangles,
				flat.vertices,
				config,
				nullptr,
				nullptr,
				true);
		Require(
			flatValidation.valid,
			"exact reference validation must use the planner flat baseline");
		Require(
			!flatValidation.repairedGeometry,
			"validation must not repair the exact result against a different geometry");
		Require(
			flatValidation.stats.maximumEdgeRatio <=
				config.maximumEdgeStretch + 0.0001F,
			"flat-baseline validation must preserve the planner edge contract");

		const auto savedSparseValidation =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				fingerprint,
				result,
				current.vertices,
				current.triangles,
				flat.vertices,
				config,
				nullptr,
				nullptr,
				false,
				false);
		Require(
			savedSparseValidation.valid &&
				!savedSparseValidation.repairedGeometry,
			"trusted saved sparse results must survive a changed live boundary without a second repair");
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
		Require(
			ShouldCaptureFlatFootReference(true, 0.95F) &&
				ShapeFit::AllowsShapeFitInput(
					ShapeFit::GeometrySource::firstTakeover),
			"trusted flat geometry should be eligible for reference capture");
		Require(
			!ShapeFit::AllowsShapeFitInput(
				ShapeFit::GeometrySource::replacedUnverified),
			"replaced runtime geometry must never enter the flat reference cache");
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
			"exact reference planning must not silently approximate");
	}

	ShapeFit::InputProof MakeInputProof(
		const OwnedMesh& a_input,
		const OwnedMesh& a_flat,
		const ShapeFit::GeometrySource a_source,
		const std::string_view a_shapeName,
		const std::string_view a_contextKey)
	{
		ShapeFit::InputProof proof;
		proof.contextKey = a_contextKey;
		proof.profileId = "profile";
		proof.stockingKey = "stocking";
		proof.shoeKey = "shoe";
		proof.shapeName = a_shapeName;
		proof.topology = TopologySignature(
			a_input.vertices.size(),
			a_input.triangles);
		proof.inputVertices = a_input.vertices.size();
		proof.inputTriangles = a_input.triangles.size();
		proof.inputVertexFingerprint =
			ShapeFit::FingerprintVertices(a_input.vertices);
		proof.flatReferenceFingerprint =
			ShapeFit::FingerprintVertices(a_flat.vertices);
		proof.strength = 50;
		proof.source = a_source;
		return proof;
	}

	void TestTopologyMismatchUsesValidatedBoundFallback()
	{
		auto current = Triangle(0.30F);
		const auto flat = Triangle(0.10F);
		auto source = BilateralFoot(0.0F);
		auto target = BilateralFoot(2.0F);
		target.vertices.push_back({ -2.5F, 0.0F, 2.0F });
		target.triangles[0] = { 0, 1, 8 };
		target.triangles[1] = { 1, 2, 8 };
		target.triangles.push_back({ 2, 3, 8 });
		target.triangles.push_back({ 3, 0, 8 });
		std::vector<float> sourceFoot;
		std::vector<float> sourceToe;
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		const auto sourceView =
			FootView(source, sourceFoot, sourceToe);
		const auto targetView =
			FootView(target, targetFoot, targetToe);
		std::vector<float> stockingFoot(3, 1.0F);
		std::vector<float> stockingToe(3, 0.0F);
		auto config = BasicConfig();
		config.maxPush = 12.0F;
		config.maxPull = 12.0F;

		const auto exact = PlanReferenceShapeTransfer(
			current.View(),
			flat.View(),
			stockingFoot,
			stockingToe,
			sourceView,
			targetView,
			config);
		Require(
			exact.status == ShapeFitStatus::noCandidate &&
				exact.reason ==
					"reference_foot_topology_mismatch",
			"non-identical target topology must still stop the exact path");

		const auto fallback = PlanBoundShapeFit(
			current.View(),
			stockingFoot,
			stockingToe,
			sourceView,
			targetView,
			config);
		Require(
			fallback.status == ShapeFitStatus::planned &&
				fallback.reason ==
					"weighted_source_to_target_binding",
			"topology mismatch should be eligible for bounded compatibility fitting");
		Require(
			fallback.stats.boundVertices > 0 &&
				fallback.stats.movedVertices > 0,
			"compatibility fit must bind and move stocking vertices");

		const auto proof = MakeInputProof(
			current,
			flat,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"context");
		const auto validation =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				ShapeFit::FingerprintVertices(
					fallback.vertices),
				fallback,
				current.vertices,
				current.triangles,
				flat.vertices,
				config);
		Require(
			validation.valid,
			"compatibility output must still pass the production output gate");
	}

	void TestRepeatedShapeFitHasStableFingerprints()
	{
		const auto stocking = Triangle(-0.2F);
		const auto target = BilateralFoot();
		const auto inputFingerprint =
			ShapeFit::FingerprintVertices(
				stocking.vertices);
		const auto first =
			PlanShapeFit(
				stocking.View(),
				target.View(),
				BasicConfig());
		const auto second =
			PlanShapeFit(
				stocking.View(),
				target.View(),
				BasicConfig());
		Require(
			first.status == ShapeFitStatus::planned &&
				second.status == ShapeFitStatus::planned,
			"repeated shape fit must plan");
		Require(
			ShapeFit::FingerprintVertices(
				stocking.vertices) ==
				inputFingerprint,
			"shape fit must not mutate its input");
		Require(
			ShapeFit::FingerprintVertices(
				first.vertices) ==
				ShapeFit::FingerprintVertices(
					second.vertices),
			"repeated calculation must have a stable output fingerprint");
	}

	void TestCachedDisplacementAppliesToMovedInput()
	{
		const auto original = Triangle(-0.2F);
		const auto target = BilateralFoot();
		const auto originalPlan =
			PlanShapeFit(
				original.View(),
				target.View(),
				BasicConfig());
		Require(
			originalPlan.status == ShapeFitStatus::planned,
			"displacement fixture must produce a planned fit");

		constexpr Vec3 translation{ 0.05F, -0.02F, 0.01F };
		auto moved = original;
		for (auto& vertex : moved.vertices)
		{
			vertex.x += translation.x;
			vertex.y += translation.y;
			vertex.z += translation.z;
		}
		auto reconstructed = moved.vertices;
		for (std::size_t index = 0;
		     index < original.vertices.size();
		     ++index)
		{
			const auto& planned =
				originalPlan.vertices[index];
			const auto& source =
				original.vertices[index];
			const Vec3 displacement{
				planned.x - source.x,
				planned.y - source.y,
				planned.z - source.z
			};
			reconstructed[index] = {
				moved.vertices[index].x + displacement.x,
				moved.vertices[index].y + displacement.y,
				moved.vertices[index].z + displacement.z
			};
			const Vec3 expected{
				planned.x + translation.x,
				planned.y + translation.y,
				planned.z + translation.z
			};
			const auto difference = Vec3{
				reconstructed[index].x - expected.x,
				reconstructed[index].y - expected.y,
				reconstructed[index].z - expected.z
			};
			Require(
				difference.x * difference.x +
						difference.y * difference.y +
						difference.z * difference.z <=
					1.0e-10F,
				"cached displacement must translate with a uniformly moved input");
		}

		const auto proof = MakeInputProof(
			moved,
			moved,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"moved-input");
		auto result = originalPlan;
		result.vertices = reconstructed;
		const auto validation =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				ShapeFit::FingerprintVertices(
					result.vertices),
				result,
				moved.vertices,
				moved.triangles,
				moved.vertices,
				BasicConfig());
		Require(
			validation.valid &&
				validation.finalVertices.size() ==
					moved.vertices.size() &&
				validation.finalNormals.size() ==
					moved.vertices.size(),
			"reapplying a displacement to a compatible moved input must regenerate normals and pass validation");
	}

	void TestCachedDisplacementReplaysWithoutFlatReference()
	{
		const auto original = Triangle(-0.2F);
		const auto target = BilateralFoot();
		const auto originalPlan =
			PlanShapeFit(
				original.View(),
				target.View(),
				BasicConfig());
		Require(
			originalPlan.status == ShapeFitStatus::planned,
			"displacement fixture must produce a planned fit");
		constexpr Vec3 translation{ 0.05F, -0.02F, 0.01F };
		auto moved = original;
		for (auto& vertex : moved.vertices)
		{
			vertex.x += translation.x;
			vertex.y += translation.y;
			vertex.z += translation.z;
		}
		auto reconstructed = moved.vertices;
		for (std::size_t index = 0;
		     index < original.vertices.size();
		     ++index)
		{
			const auto& planned = originalPlan.vertices[index];
			const auto& source = original.vertices[index];
			reconstructed[index] = {
				moved.vertices[index].x + planned.x - source.x,
				moved.vertices[index].y + planned.y - source.y,
				moved.vertices[index].z + planned.z - source.z
			};
		}
		auto proof = MakeInputProof(
			moved,
			moved,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"moved-input");
		proof.flatReferenceFingerprint = 0;
		auto result = originalPlan;
		result.vertices = reconstructed;
		const auto fingerprint =
			ShapeFit::FingerprintVertices(result.vertices);
		const auto replay =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				fingerprint,
				result,
				moved.vertices,
				moved.triangles,
				std::span<const Vec3>{},
				BasicConfig(),
				nullptr,
				nullptr,
				false,
				true,
				true);
		Require(
			replay.valid &&
				replay.finalVertices.size() ==
					moved.vertices.size(),
			"format-4 displacement replay must validate without A_flat while keeping geometry constraints");
		const auto missingFlatRejected =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				fingerprint,
				result,
				moved.vertices,
				moved.triangles,
				std::span<const Vec3>{},
				BasicConfig(),
				nullptr,
				nullptr,
				true,
				true,
				true);
		Require(
			!missingFlatRejected.valid &&
				missingFlatRejected.reason ==
					"shape_fit_flat_reference_missing",
			"missing A_flat must not silently use an empty flat constraint baseline");
		const auto normalRequired =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				fingerprint,
				result,
				moved.vertices,
				moved.triangles,
				std::span<const Vec3>{},
				BasicConfig());
		Require(
			!normalRequired.valid,
			"ordinary Shape Fit validation must still require A_flat");
		auto unsafe = result;
		unsafe.vertices[0].z += 5.0F;
		const auto unsafeCheck =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				ShapeFit::FingerprintVertices(unsafe.vertices),
				unsafe,
				moved.vertices,
				moved.triangles,
				std::span<const Vec3>{},
				BasicConfig(),
				nullptr,
				nullptr,
				false,
				true,
				true);
		Require(
			!unsafeCheck.valid &&
				unsafeCheck.reason ==
					"shape_fit_output_displacement_exceeds_limit",
			"missing A_flat must not lower displacement safety gates");
	}

	void TestShapeFitResultAbiIdentityMatchesHeader()
	{
		const auto expected =
			(static_cast<std::uint64_t>(
				 ShapeFit::kShapeFitResultAbiVersion) <<
			 32U) |
			sizeof(ShapeFitResult);
		Require(
			ProductionShapeFitResultAbiIdentity() ==
				expected,
			"planner and runtime must agree on ShapeFitResult ABI");
	}

	void TestRestoreTrustIsPerShape()
	{
		Require(
			ShapeFit::AllowsShapeFitInput(
				ShapeFit::GeometrySource::firstTakeover),
			"first takeover should be trusted");
		Require(
			ShapeFit::AllowsShapeFitInput(
				ShapeFit::GeometrySource::restoredExact),
			"exact restore should be trusted");
		Require(
			ShapeFit::AllowsShapeFitInput(
				ShapeFit::GeometrySource::restoredAdopted),
			"proved adopted restore should be trusted");
		Require(
			!ShapeFit::AllowsShapeFitInput(
				ShapeFit::GeometrySource::replacedUnverified),
			"replacement must not become a shape-fit input");
		Require(
			!ShapeFit::AllowsShapeFitInput(
				ShapeFit::GeometrySource::retry),
			"retry must not become a shape-fit input");
		Require(
			!ShapeFit::AllowsShapeFitInput(
				ShapeFit::GeometrySource::abandoned),
			"abandoned restore must not become a shape-fit input");
	}

	void TestSameTopologyDifferentVerticesMissesCache()
	{
		const auto original = Triangle();
		auto changed = Triangle();
		changed.vertices[0].x += 0.5F;
		const auto originalFingerprint =
			ShapeFit::FingerprintVertices(
				original.vertices);
		const auto changedFingerprint =
			ShapeFit::FingerprintVertices(
				changed.vertices);
		Require(
			TopologySignature(
				original.vertices.size(),
				original.triangles) ==
				TopologySignature(
					changed.vertices.size(),
					changed.triangles),
			"fixture must keep identical topology");
		Require(
			originalFingerprint !=
				changedFingerprint,
			"changed vertex must change the input fingerprint");
		const auto originalProof = MakeInputProof(
			original,
			original,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"context-a");
		const auto changedProof = MakeInputProof(
			changed,
			changed,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"context-b");
		Require(
			originalProof.inputVertexFingerprint !=
				changedProof.inputVertexFingerprint,
			"proof must bind vertex positions, not just topology");
		Require(
			!ShapeFit::MatchesProductionIdentity(
				4,
				ShapeFit::kProductionCoordinateSpace,
				"context-a",
				"context-b"),
			"different production context must miss");
	}

	void TestLegacyCacheParsesButCannotHit()
	{
		Require(
			ShapeFit::IsSupportedCacheAlgorithm(3),
			"algorithm version 3 remains parseable");
		Require(
			ShapeFit::IsSupportedCacheAlgorithm(4),
			"current algorithm version is supported");
		Require(
			!ShapeFit::HasCurrentProductionIdentity(
				3,
				ShapeFit::kProductionCoordinateSpace,
				"legacy-key"),
			"legacy cache lacks production proof");
		Require(
			!ShapeFit::MatchesProductionIdentity(
				3,
				ShapeFit::kProductionCoordinateSpace,
				"legacy-key",
				"legacy-key"),
			"legacy cache must never hit trusted runtime");
		Require(
			ShapeFit::MatchesProductionIdentity(
				4,
				ShapeFit::kProductionCoordinateSpace,
				"production-key",
				"production-key"),
			"matching version 4 identity should be eligible");
	}

	void TestOutputValidationRejectsUnsafeResults()
	{
		const auto input = Triangle();
		auto flat = Triangle();
		flat.vertices[0].z = 0.0F;
		const auto proof = MakeInputProof(
			input,
			flat,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"context");
		ShapeFitResult valid;
		valid.status = ShapeFitStatus::planned;
		valid.reason = "fixture";
		valid.vertices = input.vertices;
		for (auto& vertex : valid.vertices)
		{
			vertex.z += 0.25F;
		}
		const auto validFingerprint =
			ShapeFit::FingerprintVertices(
				valid.vertices);
		const auto validation = ShapeFit::ValidateOutput(
			proof,
			proof,
			validFingerprint,
			valid,
			input.vertices,
			input.triangles,
			flat.vertices,
			BasicConfig());
		Require(
			validation.valid,
			"bounded output fixture must pass the gate");

		auto nonFiniteInput = input;
		nonFiniteInput.vertices[0].x =
			std::numeric_limits<float>::quiet_NaN();
		const auto nonFiniteProof = MakeInputProof(
			nonFiniteInput,
			nonFiniteInput,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"context");
		const auto nonFiniteInputCheck =
			ShapeFit::ValidateOutput(
				nonFiniteProof,
				nonFiniteProof,
				ShapeFit::FingerprintVertices(
					nonFiniteInput.vertices),
				valid,
				nonFiniteInput.vertices,
				nonFiniteInput.triangles,
				nonFiniteInput.vertices,
				BasicConfig());
		Require(
			!nonFiniteInputCheck.valid &&
				nonFiniteInputCheck.reason ==
					"shape_fit_input_non_finite",
			"non-finite Shape Fit input must stop before calculation");

		auto invalidIndexInput = input;
		invalidIndexInput.triangles[0][0] = 99;
		const auto invalidIndexProof = MakeInputProof(
			invalidIndexInput,
			invalidIndexInput,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"context");
		const auto invalidIndexCheck =
			ShapeFit::ValidateOutput(
				invalidIndexProof,
				invalidIndexProof,
				ShapeFit::FingerprintVertices(
					invalidIndexInput.vertices),
				valid,
				invalidIndexInput.vertices,
				invalidIndexInput.triangles,
				invalidIndexInput.vertices,
				BasicConfig());
		Require(
			!invalidIndexCheck.valid &&
				invalidIndexCheck.reason ==
					"shape_fit_input_triangle_out_of_range",
			"out-of-range Shape Fit input must stop before indexing");

		const auto rejected = [&](ShapeFitResult a_result,
		                          ShapeFit::InputProof a_resultProof,
		                          const std::uint64_t a_fingerprint) {
			const auto check = ShapeFit::ValidateOutput(
				proof,
				a_resultProof,
				a_fingerprint,
				a_result,
				input.vertices,
				input.triangles,
				flat.vertices,
				BasicConfig());
			Require(
				!check.valid && !check.reason.empty(),
				"unsafe output must be rejected with a reason");
		};

		auto nanResult = valid;
		nanResult.vertices[0].x =
			std::numeric_limits<float>::quiet_NaN();
		rejected(
			nanResult,
			proof,
			validFingerprint);

		auto infiniteResult = valid;
		infiniteResult.vertices[0].y =
			std::numeric_limits<float>::infinity();
		rejected(
			infiniteResult,
			proof,
			validFingerprint);

		auto oversized = valid;
		oversized.vertices[0].z += 20.0F;
		rejected(
			oversized,
			proof,
			ShapeFit::FingerprintVertices(
				oversized.vertices));

		auto noMovement = valid;
		noMovement.vertices = input.vertices;
		rejected(
			noMovement,
			proof,
			ShapeFit::FingerprintVertices(
				noMovement.vertices));

		auto wrongCount = valid;
		wrongCount.vertices.pop_back();
		rejected(
			wrongCount,
			proof,
			validFingerprint);

		auto wrongTopologyProof = proof;
		wrongTopologyProof.topology ^= 1U;
		rejected(
			valid,
			wrongTopologyProof,
			validFingerprint);

		rejected(
			valid,
			proof,
			validFingerprint ^ 1U);
	}

	void TestOutputValidationRepairsRecoverableConstraints()
	{
		const auto input = Triangle();
		const auto flat = input;
		const auto proof = MakeInputProof(
			input,
			flat,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"context");
		ShapeFitResult result;
		result.status = ShapeFitStatus::planned;
		result.vertices = input.vertices;
		result.vertices[0].x -= 0.9F;

		auto validation = ShapeFit::ValidateOutput(
			proof,
			proof,
			ShapeFit::FingerprintVertices(
				result.vertices),
			result,
			input.vertices,
			input.triangles,
			flat.vertices,
			BasicConfig());
		Require(
			validation.valid &&
				validation.repairedGeometry,
			"bounded local edge stretch should be repaired instead of rejecting the whole shape");
		Require(
			validation.finalVertices.size() ==
				result.vertices.size(),
			"constraint repair must keep the vertex count");
		Require(
			validation.finalVertices[0].x >
				result.vertices[0].x,
			"constraint repair must reduce the violating displacement");
		Require(
			validation.stats.localFallbackVertices != 0,
			"constraint repair must remain visible in the reduced-fit statistics");
		Require(
			validation.outputVertexFingerprint ==
				ShapeFit::FingerprintVertices(
					validation.finalVertices),
			"validated repair must return the fingerprint of the final vertices");
		Require(
			validation.stats.flippedTriangles == 0 &&
				validation.stats.minimumEdgeRatio >=
					1.0F /
						BasicConfig().maximumEdgeStretch &&
				validation.stats.maximumEdgeRatio <=
					BasicConfig().maximumEdgeStretch,
			"repaired output must still satisfy the hard geometry constraints");
	}

	void TestOneUntrustedShapeDoesNotRejectTrustedShape()
	{
		const auto input = Triangle();
		const auto flat = Triangle();
		const auto trustedProof = MakeInputProof(
			input,
			flat,
			ShapeFit::GeometrySource::firstTakeover,
			"trusted",
			"context");
		const auto untrustedProof = MakeInputProof(
			input,
			flat,
			ShapeFit::GeometrySource::replacedUnverified,
			"replaced",
			"context");
		ShapeFitResult result;
		result.status = ShapeFitStatus::planned;
		result.reason = "fixture";
		result.vertices = input.vertices;
		for (auto& vertex : result.vertices)
		{
			vertex.z += 0.25F;
		}
		const auto fingerprint =
			ShapeFit::FingerprintVertices(
				result.vertices);
		const auto trusted = ShapeFit::ValidateOutput(
			trustedProof,
			trustedProof,
			fingerprint,
			result,
			input.vertices,
			input.triangles,
			flat.vertices,
			BasicConfig());
		const auto untrusted = ShapeFit::ValidateOutput(
			untrustedProof,
			untrustedProof,
			fingerprint,
			result,
			input.vertices,
			input.triangles,
			flat.vertices,
			BasicConfig());
		Require(
			trusted.valid,
			"trusted shape should remain eligible");
		Require(
			!untrusted.valid,
			"untrusted shape must be rejected independently");
	}

	void TestTrustedBaselineShapesRemainIndependent()
	{
		const std::array partial{
			StockingMeshRefreshShape{
				"valid",
				StockingMeshRefreshShapeStatus::trusted,
				{}
			},
			StockingMeshRefreshShape{
				"missing-reference",
				StockingMeshRefreshShapeStatus::skipped,
				"flat_reference_missing"
			},
			StockingMeshRefreshShape{
				"untrusted",
				StockingMeshRefreshShapeStatus::skipped,
				"input_source_untrusted:replaced_unverified"
			}
		};
		Require(
			HasTrustedStockingMeshBaseline(partial),
			"one trusted Shape must allow calibration without accepting skipped Shapes");

		const std::array allSkipped{
			StockingMeshRefreshShape{
				"missing-reference",
				StockingMeshRefreshShapeStatus::skipped,
				"flat_reference_missing"
			},
			StockingMeshRefreshShape{
				"untrusted",
				StockingMeshRefreshShapeStatus::skipped,
				"input_source_untrusted:replaced_unverified"
			},
			StockingMeshRefreshShape{
				"no-foot-weights",
				StockingMeshRefreshShapeStatus::notApplicable,
				"foot_weights_unavailable"
			}
		};
		Require(
			!HasTrustedStockingMeshBaseline(allSkipped),
			"all missing or untrusted Shapes must fail the global preflight");
	}

	void TestFlatCaptureOnlyRepairsMissingReferenceBaseline()
	{
		const std::array missingOnly{
			StockingMeshRefreshShape{
				"missing-reference",
				StockingMeshRefreshShapeStatus::skipped,
				"flat_reference_missing"
			},
			StockingMeshRefreshShape{
				"untrusted",
				StockingMeshRefreshShapeStatus::skipped,
				"input_source_untrusted:replaced_unverified"
			}
		};
		Require(
			NeedsFlatReferenceCaptureForAutoCalibration(
				missingOnly),
			"a missing flat reference should schedule one preflight capture");

		const std::array bindingMismatch{
			StockingMeshRefreshShape{
				"mismatch",
				StockingMeshRefreshShapeStatus::skipped,
				"flat_reference_binding_mismatch"
			}
		};
		Require(
			NeedsFlatReferenceCaptureForAutoCalibration(
				bindingMismatch),
			"a binding mismatch should allow recapturing the same verified Shape");

		const std::array partial{
			StockingMeshRefreshShape{
				"trusted",
				StockingMeshRefreshShapeStatus::trusted,
				{}
			},
			StockingMeshRefreshShape{
				"missing",
				StockingMeshRefreshShapeStatus::skipped,
				"flat_reference_missing"
			}
		};
		Require(
			!NeedsFlatReferenceCaptureForAutoCalibration(partial),
			"a usable trusted Shape must keep the existing per-Shape path");

		const std::array untrustedOnly{
			StockingMeshRefreshShape{
				"untrusted",
				StockingMeshRefreshShapeStatus::skipped,
				"input_source_untrusted:replaced_unverified"
			},
			StockingMeshRefreshShape{
				"topology",
				StockingMeshRefreshShapeStatus::skipped,
				"foot_reference_topology_invalid"
			}
		};
		Require(
			!NeedsFlatReferenceCaptureForAutoCalibration(
				untrustedOnly),
			"flat capture must not bypass untrusted or invalid topology inputs");
	}

	void TestPlannerOutputPassesProductionValidationWithShoeContext()
	{
		auto current = Triangle(0.30F);
		auto flat = Triangle(0.10F);
		auto source = BilateralFoot(0.0F);
		auto target = BilateralFoot(0.30F);
		std::vector<float> sourceFoot;
		std::vector<float> sourceToe;
		std::vector<float> targetFoot;
		std::vector<float> targetToe;
		auto sourceView =
			FootView(source, sourceFoot, sourceToe);
		auto targetView =
			FootView(target, targetFoot, targetToe);
		std::vector<float> stockingFoot(3, 1.0F);
		std::vector<float> stockingToe(3, 0.0F);
		const auto config = BasicConfig();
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
			"real Planner fixture must produce a planned result");

		const auto proof = MakeInputProof(
			current,
			flat,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"context");
		OwnedMesh shoe;
		AddQuad(shoe, -3.0F, 3.0F, 100.0F);
		PlannerConfig shoeConfig;
		shoeConfig.maxCoverDistance = 1.0F;
		shoeConfig.cellSize = 1.0F;
		shoeConfig.minimumNormalAlignment = 0.5F;
		shoeConfig.maxHiddenTriangleFraction = 1.0F;
		const auto shoeView = shoe.View();
		const auto validation =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				ShapeFit::FingerprintVertices(
					result.vertices),
				result,
				current.vertices,
				current.triangles,
				flat.vertices,
				config,
				&shoeView,
				&shoeConfig);
		Require(
			validation.valid,
			"real Planner output must pass the production gate when the shoe shell adds no new coverage");
	}

	void TestDeferredStockingRefreshKeepsPerShapeRollbackIdentity()
	{
		struct FakeShape
		{
			std::uintptr_t current{};
			std::uintptr_t staged{};
			std::uintptr_t refreshedBase{};
			std::uintptr_t rollbackOriginal{};
			DeferredStockingMeshBasePhase phase{
				DeferredStockingMeshBasePhase::staged
			};
		};

		FakeShape shapeA{
			0x2001,
			0x2001,
			0x2002,
			0x2000,
			DeferredStockingMeshBasePhase::staged
		};
		FakeShape shapeB{
			0x3000,
			0x0,
			0x3002,
			0x3000,
			DeferredStockingMeshBasePhase::staged
		};
		Require(
			ResolveDeferredStockingMeshBaseDecision(
				DeferredStockingMeshBaseRequest::rollback,
				shapeA.phase,
				shapeA.current,
				shapeA.staged,
				shapeA.refreshedBase,
				shapeA.rollbackOriginal) ==
				DeferredStockingMeshBaseDecision::rollbackOriginal,
			"a partially refreshed Shape must roll back to its pre-refresh partition");
		shapeA.current = shapeA.rollbackOriginal;
		Require(
			ResolveDeferredStockingMeshBaseDecision(
				DeferredStockingMeshBaseRequest::rollback,
				shapeB.phase,
				shapeB.current,
				shapeB.staged,
				shapeB.refreshedBase,
				shapeB.rollbackOriginal) ==
				DeferredStockingMeshBaseDecision::rollbackOriginal,
			"a Shape that failed before staging must remain at its original partition");
		Require(
			shapeA.current == 0x2000 &&
				shapeB.current == 0x3000,
			"partial refresh rollback must restore every Shape independently");

		shapeA = FakeShape{
			0x2002,
			0x2001,
			0x2002,
			0x2000,
			DeferredStockingMeshBasePhase::activated
		};
		shapeB = FakeShape{
			0x3002,
			0x3001,
			0x3002,
			0x3000,
			DeferredStockingMeshBasePhase::activated
		};
		for (auto* shape : { &shapeA, &shapeB })
		{
			Require(
				ResolveDeferredStockingMeshBaseDecision(
					DeferredStockingMeshBaseRequest::rollback,
					shape->phase,
					shape->current,
					shape->staged,
					shape->refreshedBase,
					shape->rollbackOriginal) ==
					DeferredStockingMeshBaseDecision::
						rollbackOriginal,
				"an activated Shape must still roll back after Morph cleanup fails");
			shape->current = shape->rollbackOriginal;
		}
		Require(
			shapeA.current == shapeA.rollbackOriginal &&
				shapeB.current == shapeB.rollbackOriginal,
			"all activated Shapes must restore the pre-refresh geometry");

		shapeA = FakeShape{
			0x2001,
			0x2001,
			0x2002,
			0x2000,
			DeferredStockingMeshBasePhase::staged
		};
		Require(
			ResolveDeferredStockingMeshBaseDecision(
				DeferredStockingMeshBaseRequest::activate,
				shapeA.phase,
				shapeA.current,
				shapeA.staged,
				shapeA.refreshedBase,
				shapeA.rollbackOriginal) ==
				DeferredStockingMeshBaseDecision::activateRefreshed,
			"a staged base may activate only from the exact staged partition");
		shapeA.phase =
			DeferredStockingMeshBasePhase::activated;
		shapeA.current = shapeA.refreshedBase;
		Require(
			ResolveDeferredStockingMeshBaseDecision(
				DeferredStockingMeshBaseRequest::commit,
				shapeA.phase,
				shapeA.current,
				shapeA.staged,
				shapeA.refreshedBase,
				shapeA.rollbackOriginal) ==
				DeferredStockingMeshBaseDecision::commitRefreshed,
			"the refreshed baseline must remain rollback-capable until commit");

		shapeA.current = 0x2FFF;
		Require(
			ResolveDeferredStockingMeshBaseDecision(
				DeferredStockingMeshBaseRequest::rollback,
				shapeA.phase,
				shapeA.current,
				shapeA.staged,
				shapeA.refreshedBase,
				shapeA.rollbackOriginal) ==
				DeferredStockingMeshBaseDecision::invalid,
			"an unknown replacement partition must fail rollback explicitly");
		Require(
			CanAcceptKnownMorphRebuildForDeferredRollback(
				DeferredStockingMeshBasePhase::activated,
				true,
				true,
				true,
				true),
			"a known Morph rebuild may roll back only after activation with matching identity and layout");
		Require(
			CanAcceptKnownMorphRebuildForDeferredRollback(
				DeferredStockingMeshBasePhase::staged,
				true,
				true,
				true,
				true),
			"a staged transaction may roll back a known Morph rebuild with matching identity and layout");
		Require(
			CanAcceptKnownMorphRebuildForDeferredActivation(
				DeferredStockingMeshBasePhase::staged,
				true,
				true,
				true,
				true),
			"a staged transaction may activate after a known Morph rebuild");
		Require(
			!CanAcceptKnownMorphRebuildForDeferredActivation(
				DeferredStockingMeshBasePhase::activated,
				true,
				true,
				true,
				true),
			"activation must not reuse the already activated state");
		Require(
			!CanAcceptKnownMorphRebuildForDeferredActivation(
				DeferredStockingMeshBasePhase::staged,
				true,
				true,
				false,
				true),
			"activation must reject a topology-changing Morph replacement");
		Require(
			!CanAcceptKnownMorphRebuildForDeferredRollback(
				DeferredStockingMeshBasePhase::activated,
				true,
				true,
				false,
				true),
			"a topology-changing replacement must still fail rollback");
		Require(
			!CanAcceptKnownMorphRebuildForDeferredRollback(
				DeferredStockingMeshBasePhase::activated,
				true,
				true,
				true,
				false),
			"an unknown replacement must not be accepted without a known Morph update");

		Require(
			ResolveManualPristineRecovery(
				true,
				true,
				false,
				true) ==
				ManualPristineRecoveryDecision::restore,
			"manual refresh may restore a verified same-layout replaced Shape");
		Require(
			ResolveManualPristineRecovery(
				true,
				false,
				false,
				true) ==
				ManualPristineRecoveryDecision::
					skinIdentityMismatch,
			"manual pristine recovery must reject a replacement NiSkinInstance");
		Require(
			ResolveManualPristineRecovery(
				true,
				true,
				false,
				false) ==
				ManualPristineRecoveryDecision::layoutMismatch,
			"manual pristine recovery must reject an incompatible topology");
		Require(
			ResolveManualPristineRecovery(
				false,
				true,
				true,
				true) ==
				ManualPristineRecoveryDecision::
					ownershipIncomplete,
			"manual pristine recovery must require complete original ownership");
	}

	void TestPendingModelUpdateActionsMerge()
	{
		SKEEPendingModelUpdate pending;
		pending.Merge(true, false, 5, false, 11);
		pending.Merge(false, true, 0, true, 13);
		Require(
			pending.refreshCanvasAfterMorph &&
				pending.requestRuntimeAfterMorph &&
				pending.reapplySavedShapeFitAfterMorph &&
				pending.autoCalibrationTransaction == 5 &&
				pending.autoCalibrationFlatCaptureRequest == 13,
			"coalesced model updates must preserve every pending action");
		pending.Merge(false, false, 7, false, 17);
		Require(
			pending.refreshCanvasAfterMorph &&
				pending.requestRuntimeAfterMorph &&
				pending.reapplySavedShapeFitAfterMorph &&
				pending.autoCalibrationTransaction == 7 &&
				pending.autoCalibrationFlatCaptureRequest == 17,
			"a later coalesced calibration must carry the latest transaction without losing other actions");

		std::vector<SKEEPendingModelUpdateAction> actions;
		VisitPendingModelUpdateActions(
			pending,
			[&](const SKEEPendingModelUpdateAction a_action) {
				actions.push_back(a_action);
			});
		const std::vector<SKEEPendingModelUpdateAction> expected{
			SKEEPendingModelUpdateAction::kCaptureFlatReference,
			SKEEPendingModelUpdateAction::kRefreshCanvas,
			SKEEPendingModelUpdateAction::kContinueAutoCalibration,
			SKEEPendingModelUpdateAction::kRequestRuntimeEvaluation,
		};
		Require(
			actions == expected,
			"a merged SKEE task must execute capture, canvas refresh, transaction continuation, and runtime evaluation exactly once in deterministic order");

		SKEEPendingModelUpdate captureWithRuntime;
		captureWithRuntime.Merge(
			false,
			true,
			0,
			false,
			23);
		actions.clear();
		VisitPendingModelUpdateActions(
			captureWithRuntime,
			[&](const SKEEPendingModelUpdateAction a_action) {
				actions.push_back(a_action);
			});
		const std::vector<SKEEPendingModelUpdateAction>
			expectedCaptureWithRuntime{
				SKEEPendingModelUpdateAction::
					kCaptureFlatReference,
				SKEEPendingModelUpdateAction::
					kRequestRuntimeEvaluation,
			};
		Require(
			actions == expectedCaptureWithRuntime,
			"a flat-reference capture must not suppress a coalesced ordinary runtime evaluation");
	}

	void TestOutputValidationWarnsResidualShoeCoverage()
	{
		const auto input = Triangle(0.0F);
		const auto flat = input;
		const auto proof = MakeInputProof(
			input,
			flat,
			ShapeFit::GeometrySource::firstTakeover,
			"shape",
			"context");
		ShapeFitResult result;
		result.status = ShapeFitStatus::planned;
		result.reason = "fixture";
		result.vertices = input.vertices;
		for (auto& vertex : result.vertices)
		{
			vertex.z = 1.0F;
		}
		OwnedMesh shoe;
		AddQuad(shoe, -3.0F, 3.0F, 1.5F);
		const auto fingerprint =
			ShapeFit::FingerprintVertices(
				result.vertices);
		PlannerConfig shoeConfig;
		shoeConfig.maxCoverDistance = 1.0F;
		shoeConfig.cellSize = 1.0F;
		shoeConfig.minimumNormalAlignment = 0.5F;
		shoeConfig.maxHiddenTriangleFraction = 1.0F;
		const auto shoeView = shoe.View();
		const auto validation =
			ShapeFit::ValidateOutput(
				proof,
				proof,
				fingerprint,
				result,
				input.vertices,
				input.triangles,
				flat.vertices,
				BasicConfig(),
				&shoeView,
				&shoeConfig);
		Require(
			validation.valid &&
				validation.reason ==
					"shape_fit_applied_with_residual_shoe_clearance" &&
				validation.residualShoePenetrationVertices != 0 &&
				validation.residualShoePenetrationTriangles != 0,
			"residual visual shoe coverage must be retained as an explicit warning while geometry constraints remain valid");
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
	TestExactReferenceValidationUsesPlanConstraintBaseline();
		TestReferenceTransferIgnoresOversizedLiveNoHeel();
	TestReferenceClearancePushesOutwardWithoutReverting();
	TestFlatReferenceCaptureRequiresVerifiedFlatEndpoint();
	TestCachedDeltaUsesSameConstraintContractOnSameInput();
	TestReferenceTransferTapersLowWeightAnkleBoundary();
	TestLegacyReferenceCacheUsesTheSameBoundaryStabilizer();
	TestReferenceTransferRejectsNonIdenticalTargetTopology();
	TestRepeatedShapeFitHasStableFingerprints();
	TestCachedDisplacementAppliesToMovedInput();
	TestCachedDisplacementReplaysWithoutFlatReference();
	TestShapeFitResultAbiIdentityMatchesHeader();
	TestRestoreTrustIsPerShape();
	TestSameTopologyDifferentVerticesMissesCache();
	TestLegacyCacheParsesButCannotHit();
	TestTopologyMismatchUsesValidatedBoundFallback();
	TestOutputValidationRejectsUnsafeResults();
	TestOutputValidationRepairsRecoverableConstraints();
	TestOneUntrustedShapeDoesNotRejectTrustedShape();
	TestTrustedBaselineShapesRemainIndependent();
	TestFlatCaptureOnlyRepairsMissingReferenceBaseline();
	TestPlannerOutputPassesProductionValidationWithShoeContext();
	TestDeferredStockingRefreshKeepsPerShapeRollbackIdentity();
	TestPendingModelUpdateActionsMerge();
	TestOutputValidationWarnsResidualShoeCoverage();
	std::cout << "All unknown-shoe shape-fit planner tests passed\n";
	return 0;
}
