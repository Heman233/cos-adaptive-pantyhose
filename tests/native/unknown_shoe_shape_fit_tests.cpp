#include "UnknownShoeShapeFit/ShapeFitPlanner.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <vector>

using CosAdaptive::Clipping::MeshView;
using CosAdaptive::Clipping::Vec3;
using CosAdaptive::ShapeFit::PlanShapeFit;
using CosAdaptive::ShapeFit::ShapeFitConfig;
using CosAdaptive::ShapeFit::ShapeFitResult;
using CosAdaptive::ShapeFit::ShapeFitStatus;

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
	std::cout << "All unknown-shoe shape-fit planner tests passed\n";
	return 0;
}
