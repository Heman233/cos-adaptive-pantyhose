#include "UnknownShoeClipping/ClipPlanner.h"
#include "UnknownShoeClipping/TuningCurve.h"
#include "UnknownShoeClipping/VertexCodec.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <span>
#include <string_view>
#include <vector>

using CosAdaptive::Clipping::MeshView;
using CosAdaptive::Clipping::CountShapeFitShoePenetrations;
using CosAdaptive::Clipping::FindShapeFitShoePenetrations;
using CosAdaptive::Clipping::PlanClipping;
using CosAdaptive::Clipping::PlannerConfig;
using CosAdaptive::Clipping::PlanStatus;
using CosAdaptive::Clipping::SurfaceCurveVersion;
using CosAdaptive::Clipping::SurfaceOverflowDistance;
using CosAdaptive::Clipping::SurfaceOverflowRings;
using CosAdaptive::Clipping::Vec3;
using CosAdaptive::Clipping::VertexCodec::DecodePositions;
using CosAdaptive::Clipping::VertexCodec::DecodePackedDirection;
using CosAdaptive::Clipping::VertexCodec::EncodeAndVerifyPositions;
using CosAdaptive::Clipping::VertexCodec::EncodeAndVerifyShadingAttributes;

namespace
{
	struct OwnedMesh
	{
		std::vector<Vec3> vertices;
		std::vector<Vec3> normals;
		std::vector<std::array<std::uint32_t, 3>> triangles;
		std::vector<std::uint8_t> eligible;

		MeshView View()
		{
			return {
				.vertices = vertices,
				.normals = normals,
				.triangles = triangles,
				.eligibleVertices = eligible
			};
		}
	};

	[[noreturn]] void Fail(std::string_view a_message)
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

	void AddShoeGrid(
		OwnedMesh& a_mesh,
		const int a_min,
		const int a_max,
		const float a_z,
		const bool a_reverse = false)
	{
		const auto width = static_cast<std::uint32_t>(a_max - a_min + 1);
		const auto base = static_cast<std::uint32_t>(a_mesh.vertices.size());
		for (int y = a_min; y <= a_max; ++y)
		{
			for (int x = a_min; x <= a_max; ++x)
			{
				a_mesh.vertices.push_back({
					static_cast<float>(x),
					static_cast<float>(y),
					a_z
				});
			}
		}
		for (std::uint32_t y = 0; y + 1 < width; ++y)
		{
			for (std::uint32_t x = 0; x + 1 < width; ++x)
			{
				const auto a = base + y * width + x;
				const auto b = a + 1;
				const auto c = a + width;
				const auto d = c + 1;
				if (a_reverse)
				{
					a_mesh.triangles.push_back({ a, c, b });
					a_mesh.triangles.push_back({ b, c, d });
				}
				else
				{
					a_mesh.triangles.push_back({ a, b, c });
					a_mesh.triangles.push_back({ b, d, c });
				}
			}
		}
	}

	OwnedMesh SingleStockingTriangle(
		const float a_x = 0.0F,
		const float a_y = 0.0F,
		const Vec3 a_normal = { 0.0F, 0.0F, 1.0F })
	{
		OwnedMesh mesh;
		mesh.vertices = {
			{ a_x, a_y, 0.0F },
			{ a_x + 0.5F, a_y, 0.0F },
			{ a_x, a_y + 0.5F, 0.0F }
		};
		mesh.normals = { a_normal, a_normal, a_normal };
		mesh.triangles = { { 0, 1, 2 } };
		mesh.eligible = { 1, 1, 1 };
		return mesh;
	}

	PlannerConfig BasicConfig()
	{
		PlannerConfig config;
		config.maxCoverDistance = 1.0F;
		config.cellSize = 1.0F;
		config.minimumNormalAlignment = 0.5F;
		config.shoeBoundaryRings = 0;
		config.stockingEdgeRings = 0;
		config.maxHiddenTriangleFraction = 1.0F;
		return config;
	}

	void TestPlansCoveredTriangle()
	{
		auto stocking = SingleStockingTriangle();
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);
		const auto result = PlanClipping(stocking.View(), shoe.View(), BasicConfig());
		Require(result.status == PlanStatus::planned, "covered triangle should plan");
		Require(result.hiddenTriangles == std::vector<std::uint32_t>{ 0 }, "triangle 0 should hide");
		Require(result.culledIndices.size() == 3, "culled index count");
		Require(
			result.culledIndices[0] == result.culledIndices[1] &&
				result.culledIndices[1] == result.culledIndices[2],
			"hidden triangle should become degenerate");
		Require(stocking.triangles[0] == std::array<std::uint32_t, 3>{ 0, 1, 2 }, "input mutation");
	}

	void TestReversedWindingStillMatches()
	{
		auto stocking = SingleStockingTriangle();
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F, true);
		const auto result = PlanClipping(stocking.View(), shoe.View(), BasicConfig());
		Require(result.status == PlanStatus::planned, "reversed shoe winding should still plan");
	}

	void TestDistanceAndNormalMisalignmentReject()
	{
		auto stocking = SingleStockingTriangle();
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);

		auto tooShort = BasicConfig();
		tooShort.maxCoverDistance = 0.25F;
		const auto shortResult = PlanClipping(stocking.View(), shoe.View(), tooShort);
		Require(shortResult.status == PlanStatus::noCandidate, "distance limit should reject");

		auto sideways = SingleStockingTriangle(
			0.0F,
			0.0F,
			{ 1.0F, 0.0F, 0.0F });
		const auto parallelResult = PlanClipping(sideways.View(), shoe.View(), BasicConfig());
		Require(parallelResult.status == PlanStatus::noCandidate, "normal misalignment should reject");
	}

	void TestStockingEdgeMarginErodesCoveredRegion()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ 0.0F, 0.0F, 0.0F },
			{ 0.5F, 0.0F, 0.0F },
			{ 0.0F, 0.5F, 0.0F },
			{ 10.0F, 10.0F, 0.0F }
		};
		stocking.normals.assign(4, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = { { 0, 1, 2 }, { 1, 2, 3 } };
		stocking.eligible = { 1, 1, 1, 1 };
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);

		const auto withoutMargin = PlanClipping(stocking.View(), shoe.View(), BasicConfig());
		Require(withoutMargin.status == PlanStatus::planned, "covered center triangle without margin");
		Require(
			withoutMargin.hiddenTriangles == std::vector<std::uint32_t>{ 0 },
			"only the covered triangle should be hidden");
		Require(withoutMargin.culledIndices.size() == 6, "two triangles should produce six indices");
		Require(
			withoutMargin.culledIndices[3] == 1 &&
				withoutMargin.culledIndices[4] == 2 &&
				withoutMargin.culledIndices[5] == 3,
			"non-hidden triangle indices should remain unchanged");

		auto withMarginConfig = BasicConfig();
		withMarginConfig.stockingEdgeRings = 1;
		const auto withMargin = PlanClipping(stocking.View(), shoe.View(), withMarginConfig);
		Require(
			withMargin.status == PlanStatus::noCandidate,
			"one stocking edge ring should preserve the covered triangle");
	}

	void TestShoeBoundaryRingsProtectNearbySurface()
	{
		auto stocking = SingleStockingTriangle(-2.8F, 0.0F);
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);

		auto noBoundaryRing = BasicConfig();
		noBoundaryRing.shoeBoundaryRings = 0;
		const auto boundaryOnly = PlanClipping(stocking.View(), shoe.View(), noBoundaryRing);
		Require(boundaryOnly.status == PlanStatus::planned, "surface away from exact boundary should plan");

		auto oneRing = BasicConfig();
		oneRing.shoeBoundaryRings = 1;
		const auto protectedResult = PlanClipping(stocking.View(), shoe.View(), oneRing);
		Require(
			protectedResult.status == PlanStatus::noCandidate,
			"one shoe boundary ring should protect adjacent surface");
	}

	void TestHideFractionSafetyGate()
	{
		auto stocking = SingleStockingTriangle();
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);
		auto config = BasicConfig();
		config.maxHiddenTriangleFraction = 0.5F;
		const auto result = PlanClipping(stocking.View(), shoe.View(), config);
		Require(
			result.status == PlanStatus::rejectedHideFraction,
			"hidden fraction gate should reject a whole-mesh candidate");
		Require(result.culledIndices.empty(), "rejected plan should not emit culled indices");
	}

	void TestEmptyAndInvalidInputs()
	{
		auto stocking = SingleStockingTriangle();
		OwnedMesh emptyShoe;
		const auto noShoe = PlanClipping(stocking.View(), emptyShoe.View(), BasicConfig());
		Require(noShoe.status == PlanStatus::noShoeSurface, "empty shoe should fail closed");

		stocking.eligible = { 0, 0, 0 };
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);
		const auto noEligible = PlanClipping(stocking.View(), shoe.View(), BasicConfig());
		Require(
			noEligible.status == PlanStatus::noEligibleVertices,
			"empty eligible mask should be reported");

		stocking.eligible = { 1, 1 };
		const auto mismatch = PlanClipping(stocking.View(), shoe.View(), BasicConfig());
		Require(mismatch.status == PlanStatus::invalidInput, "mask size mismatch should fail");
	}

	void TestIndexNarrowingIsExact()
	{
		const std::vector<std::uint32_t> source{ 0, 1, 65535, 7, 7, 7 };
		std::vector<std::uint16_t> destination;
		Require(
			CosAdaptive::Clipping::ConvertIndicesToUint16(source, destination),
			"uint16-safe indices should convert");
		Require(
			destination ==
				std::vector<std::uint16_t>{ 0, 1, 65535, 7, 7, 7 },
			"uint16 conversion must preserve every index");

		const std::vector<std::uint32_t> invalid{ 0, 65536, 2 };
		Require(
			!CosAdaptive::Clipping::ConvertIndicesToUint16(invalid, destination),
			"out-of-range uint16 index must fail");
		Require(destination.empty(), "failed conversion must not leave partial output");
	}

	void TestToeUsesExtendedCoverage()
	{
		auto stocking = SingleStockingTriangle(0.0F, 2.0F);
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 1.25F);
		const auto normalResult = PlanClipping(stocking.View(), shoe.View(), BasicConfig());
		Require(
			normalResult.status == PlanStatus::noCandidate,
			"normal threshold should reject the distant toe surface");

		auto toeConfig = BasicConfig();
		toeConfig.toeRegionDepth = 3.5F;
		toeConfig.toeCoverDistance = 1.5F;
		const auto toeResult = PlanClipping(stocking.View(), shoe.View(), toeConfig);
		Require(
			toeResult.status == PlanStatus::planned,
			"toe region should use its extended cover distance");
	}

	void TestToeBoundaryRelaxation()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ 0.0F, 2.0F, 0.0F },
			{ 0.5F, 2.0F, 0.0F },
			{ 0.0F, 2.5F, 0.0F },
			{ 10.0F, 10.0F, 0.0F }
		};
		stocking.normals.assign(4, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = { { 0, 1, 2 }, { 1, 2, 3 } };
		stocking.eligible = { 1, 1, 1, 1 };
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);

		auto config = BasicConfig();
		config.stockingEdgeRings = 1;
		config.toeRegionDepth = 1.0F;
		const auto protectedResult = PlanClipping(stocking.View(), shoe.View(), config);
		Require(
			protectedResult.status == PlanStatus::noCandidate,
			"toe boundary should remain protected until relaxation is enabled");

		config.relaxToeBoundary = true;
		const auto relaxedResult = PlanClipping(stocking.View(), shoe.View(), config);
		Require(
			relaxedResult.status == PlanStatus::planned,
			"toe boundary relaxation should keep strongly covered toe triangles");
	}

	void TestToeOverflowExpandsThroughConnectedMesh()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ 0.0F, 0.0F, 0.0F },
			{ 0.5F, 0.0F, 0.0F },
			{ 0.0F, 0.5F, 0.0F },
			{ 2.0F, 4.0F, 0.0F }
		};
		stocking.normals.assign(4, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = { { 0, 1, 2 }, { 1, 2, 3 } };
		stocking.eligible = { 1, 1, 1, 1 };
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);

		auto config = BasicConfig();
		config.toeRegionDepth = 3.5F;
		const auto before = PlanClipping(stocking.View(), shoe.View(), config);
		Require(
			before.hiddenTriangles == std::vector<std::uint32_t>{ 0 },
			"overflow triangle should remain without toe expansion");

		config.toeOverflowDistance = 2.5F;
		config.toeOverflowMargin = 2.5F;
		config.toeOverflowRings = 1;
		const auto after = PlanClipping(stocking.View(), shoe.View(), config);
		Require(
			after.status == PlanStatus::planned,
			"toe overflow expansion should still produce a safe plan");
		Require(
			after.hiddenTriangles == std::vector<std::uint32_t>{ 0, 1 },
			"connected overflow outside shoe toe should be hidden with the toe");
		Require(
			after.stats.toeExtendedVertices == 1,
			"one connected overflow vertex should be recorded");
	}

	void TestFullEnvelopeExpandsButStopsAtShoeHeight()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ 0.0F, 0.0F, 0.0F },
			{ 0.5F, 0.0F, 0.0F },
			{ 0.0F, 0.5F, 0.0F },
			{ -2.0F, -2.0F, -1.5F },
			{ -2.0F, -2.0F, 3.0F }
		};
		stocking.normals.assign(5, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = {
			{ 0, 1, 2 },
			{ 1, 2, 3 },
			{ 2, 3, 4 }
		};
		stocking.eligible = { 1, 1, 1, 1, 1 };
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);

		auto config = BasicConfig();
		const auto before = PlanClipping(stocking.View(), shoe.View(), config);
		Require(
			before.hiddenTriangles == std::vector<std::uint32_t>{ 0 },
			"only the directly covered triangle should hide before envelope cleanup");

		config.envelopeOverflowMargin = 0.5F;
		config.envelopeVerticalMargin = 2.0F;
		config.envelopeOverflowRings = 2;
		const auto after = PlanClipping(stocking.View(), shoe.View(), config);
		Require(
			after.hiddenTriangles == std::vector<std::uint32_t>{ 0, 1 },
			"connected mesh inside the shoe envelope should hide");
		Require(
			after.stats.envelopeExtendedVertices == 1,
			"only the in-envelope connected vertex should extend");
	}

	void TestSurfaceBandExpandsWithoutOpenGapFlooding()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ 0.0F, 0.0F, 0.0F },
			{ 0.5F, 0.0F, 0.0F },
			{ 0.0F, 0.5F, 0.0F },
			{ -2.0F, -2.0F, -1.0F },
			{ -2.0F, -2.0F, -3.0F }
		};
		stocking.normals.assign(5, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = {
			{ 0, 1, 2 },
			{ 1, 2, 3 },
			{ 2, 3, 4 }
		};
		stocking.eligible = { 1, 1, 1, 1, 1 };
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);

		auto config = BasicConfig();
		config.surfaceOverflowDistance = 2.5F;
		config.surfaceOverflowRings = 2;
		const auto result = PlanClipping(stocking.View(), shoe.View(), config);
		Require(
			result.hiddenTriangles == std::vector<std::uint32_t>{ 0, 1 },
			"surface band should hide connected nearby overflow only");
		Require(
			result.stats.surfaceExtendedVertices == 1,
			"far open-gap vertex must remain outside the surface band");
	}

	void TestDisconnectedNearShoeIslandIsCleanedWithoutConnectedSeed()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ 0.0F, 0.0F, 0.0F },
			{ 0.5F, 0.0F, 0.0F },
			{ 0.0F, 0.5F, 0.0F },
			{ 4.0F, 4.0F, 12.0F },
			{ -2.0F, -2.0F, 3.0F },
			{ -1.0F, -2.0F, 3.0F },
			{ -2.0F, -1.0F, 3.0F },
			{ -2.0F, -2.0F, 12.0F },
			{ -1.0F, -2.0F, 12.0F },
			{ -2.0F, -1.0F, 12.0F }
		};
		stocking.normals.assign(10, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = {
			{ 0, 1, 2 },
			{ 1, 2, 3 },
			{ 4, 5, 6 },
			{ 7, 8, 9 }
		};
		stocking.eligible.assign(10, 1);
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);

		auto config = BasicConfig();
		const auto before = PlanClipping(stocking.View(), shoe.View(), config);
		Require(
			before.hiddenTriangles == std::vector<std::uint32_t>{ 0 },
			"near-shoe disconnected island should remain without island cleanup");

		config.islandCleanupDistance = 2.5F;
		config.maxIslandCleanupTriangles = 2;
		const auto after = PlanClipping(stocking.View(), shoe.View(), config);
		Require(
			after.hiddenTriangles == std::vector<std::uint32_t>{ 0, 2 },
			"near-shoe disconnected island should hide without a connected coverage seed");
		Require(
			after.stats.islandCleanupTriangles == 1 &&
				after.stats.islandCleanupVertices == 3,
			"island cleanup should report one removed three-vertex triangle");
		Require(
			!std::ranges::contains(after.hiddenTriangles, 1U) &&
				!std::ranges::contains(after.hiddenTriangles, 3U),
			"largest visible body and far disconnected stocking mesh must remain");
	}

	void TestSurfaceBandUsesHardLocalBudget()
	{
		OwnedMesh stocking;
		std::uint32_t width = 9;
		for (int y = -4; y <= 4; ++y)
		{
			for (int x = -4; x <= 4; ++x)
			{
				stocking.vertices.push_back({
					static_cast<float>(x),
					static_cast<float>(y),
					0.0F
				});
			}
		}
		stocking.normals.assign(stocking.vertices.size(), { 0.0F, 0.0F, 1.0F });
		for (std::uint32_t y = 0; y + 1 < width; ++y)
		{
			for (std::uint32_t x = 0; x + 1 < width; ++x)
			{
				const auto a = y * width + x;
				const auto b = a + 1;
				const auto c = a + width;
				const auto d = c + 1;
				stocking.triangles.push_back({ a, b, c });
				stocking.triangles.push_back({ b, d, c });
			}
		}
		stocking.eligible.assign(stocking.vertices.size(), 1);
		OwnedMesh shoe;
		AddShoeGrid(shoe, -1, 1, 0.5F);

		auto config = BasicConfig();
		config.surfaceOverflowDistance = 3.0F;
		config.surfaceOverflowRings = 10;
		config.surfaceOverflowMaxVerticesPerSeed = 2;
		config.surfaceOverflowMaxVerticesTotal = 3;
		const auto result = PlanClipping(
			stocking.View(),
			shoe.View(),
			config);
		Require(
			result.status == PlanStatus::planned,
			"small surface contact should still produce a local cleanup plan");
		Require(
			result.stats.surfaceExtendedVertices <= 3,
			"surface cleanup must obey the whole-shape hard budget");
		Require(
			result.stats.surfaceCapHits != 0,
			"surface cleanup should report a budget hit instead of flooding");
		Require(
			result.hiddenTriangles.size() < stocking.triangles.size() / 4,
			"a small shoe-surface patch must not clean most of the stocking");
	}

	void TestDisabledModesDoNotLeakDirectCoverage()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ 0.0F, 2.5F, 0.0F },
			{ 0.5F, 2.5F, 0.0F },
			{ 0.0F, 3.0F, 0.0F },
			{ 0.0F, 0.0F, 0.0F },
			{ 0.5F, 0.0F, 0.0F },
			{ 0.0F, 0.5F, 0.0F }
		};
		stocking.normals.assign(6, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = { { 0, 1, 2 }, { 3, 4, 5 } };
		stocking.eligible.assign(6, 1);
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);

		auto config = BasicConfig();
		config.toeRegionDepth = 1.0F;
		config.toeCoverDistance = 1.5F;
		config.surfaceEnabled = false;
		config.toeEnabled = false;
		const auto disabled = PlanClipping(
			stocking.View(),
			shoe.View(),
			config);
		Require(
			disabled.status == PlanStatus::noCandidate &&
				disabled.hiddenTriangles.empty(),
			"both disabled modes must produce no hidden triangles");

		config.toeEnabled = true;
		const auto toeOnly = PlanClipping(
			stocking.View(),
			shoe.View(),
			config);
		Require(
			toeOnly.hiddenTriangles == std::vector<std::uint32_t>{ 0 },
			"surface 0 percent must not leak into the toe region");
		Require(
			toeOnly.stats.surfaceDirectTriangles == 0 &&
				toeOnly.stats.toeDirectTriangles == 1,
			"source counts must keep toe and surface ownership separate");

		config.surfaceEnabled = true;
		config.toeEnabled = false;
		const auto surfaceOnly = PlanClipping(
			stocking.View(),
			shoe.View(),
			config);
		Require(
			surfaceOnly.hiddenTriangles == std::vector<std::uint32_t>{ 1 },
			"toe 0 percent must not leak into the surface region");
		Require(
			surfaceOnly.stats.surfaceDirectTriangles == 1 &&
				surfaceOnly.stats.toeDirectTriangles == 0,
			"surface source count must not include disabled toe coverage");
	}

	void TestFootSoleCleanupRemainsIndependentOfStrengthModes()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ 0.0F, 0.0F, 0.0F },
			{ 0.5F, 0.0F, 0.0F },
			{ 0.0F, 0.5F, 0.0F },
			{ 4.0F, 4.0F, 12.0F },
			{ -2.0F, -2.0F, 3.0F },
			{ -1.0F, -2.0F, 3.0F },
			{ -2.0F, -1.0F, 3.0F },
			{ -2.0F, -2.0F, 12.0F },
			{ -1.0F, -2.0F, 12.0F },
			{ -2.0F, -1.0F, 12.0F }
		};
		stocking.normals.assign(10, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = {
			{ 0, 1, 2 },
			{ 1, 2, 3 },
			{ 4, 5, 6 },
			{ 7, 8, 9 }
		};
		stocking.eligible.assign(10, 1);
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 0.5F);

		auto config = BasicConfig();
		config.surfaceEnabled = false;
		config.toeEnabled = false;
		config.islandCleanupDistance = 2.5F;
		config.maxIslandCleanupTriangles = 2;
		const auto result = PlanClipping(
			stocking.View(),
			shoe.View(),
			config);
		Require(
			result.status == PlanStatus::planned &&
				result.hiddenTriangles == std::vector<std::uint32_t>{ 2 },
			"foot-sole cleanup must run without either strength mode");
		Require(
			result.stats.surfaceDirectTriangles == 0 &&
				result.stats.toeDirectTriangles == 0 &&
				result.stats.islandCleanupTriangles == 1,
			"foot-sole cleanup must be attributed to its own source");
	}

	void TestBoundedSurfaceCurveNodes()
	{
		Require(
			SurfaceOverflowDistance(
				0,
				SurfaceCurveVersion::bounded) == 0.0F,
			"new surface curve must disable at 0 percent");
		Require(
			SurfaceOverflowRings(0, SurfaceCurveVersion::bounded) == 0,
			"disabled surface mode must not allocate expansion rings");
		Require(
			SurfaceOverflowDistance(
				1,
				SurfaceCurveVersion::bounded) == 0.0F &&
				SurfaceOverflowRings(
					1,
					SurfaceCurveVersion::bounded) == 0,
			"1 percent must be direct coverage only");

		const std::array<std::pair<int, float>, 5> nodes{{
			{ 10, 0.25F },
			{ 25, 0.50F },
			{ 50, 1.00F },
			{ 75, 1.75F },
			{ 100, 2.50F }
		}};
		for (const auto& [strength, expected] : nodes)
		{
			const auto actual = SurfaceOverflowDistance(
				strength,
				SurfaceCurveVersion::bounded);
			Require(
				std::abs(actual - expected) <= 0.0001F,
				"bounded surface curve node mismatch");
		}
		Require(
			std::abs(
				SurfaceOverflowDistance(
					50,
					SurfaceCurveVersion::legacy) -
				2.5F) <= 0.0001F,
			"legacy 50 percent must retain the legacy 2.5 distance");
		Require(
			SurfaceOverflowRings(
				2,
				SurfaceCurveVersion::bounded) == 2,
			"nonzero bounded surface mode must enable bounded expansion");
	}

	void TestBridgedFootSoleResidueIsCleanedByTriangle()
	{
		OwnedMesh stocking;
		stocking.vertices = {
			{ 0.0F, 0.0F, 0.0F },
			{ 0.0F, 1.0F, 0.0F },
			{ 0.5F, 0.0F, 3.0F },
			{ 2.0F, 0.0F, 0.0F },
			{ 3.0F, 0.0F, 0.0F },
			{ 3.0F, 1.0F, 0.0F }
		};
		stocking.normals.assign(6, { 0.0F, 0.0F, 1.0F });
		stocking.triangles = {
			{ 0, 1, 2 },
			{ 1, 0, 3 },
			{ 3, 0, 4 },
			{ 3, 4, 5 }
		};
		stocking.eligible.assign(6, 1);
		OwnedMesh shoe;
		AddShoeGrid(shoe, -1, 1, 0.5F);
		const auto raised = static_cast<std::uint32_t>(shoe.vertices.size());
		shoe.vertices.push_back({ -4.0F, 0.0F, 0.5F });
		shoe.vertices.push_back({ -3.0F, 0.0F, 0.5F });
		shoe.vertices.push_back({ -4.0F, 0.0F, 2.0F });
		shoe.triangles.push_back({ raised, raised + 1, raised + 2 });

		auto config = BasicConfig();
		config.islandCleanupDistance = 2.5F;
		config.maxIslandCleanupTriangles = 10;
		config.bridgeCleanupErosionRings = 2;
		const auto result = PlanClipping(
			stocking.View(),
			shoe.View(),
			config);
		Require(
			result.hiddenTriangles ==
				std::vector<std::uint32_t>{ 2, 3 },
			"fine bridge cleanup should hide only the separated sole residue");
		Require(
			result.stats.bridgeCleanupTriangles == 2,
			"bridge cleanup should be reported separately from disconnected islands");
		Require(
			!std::ranges::contains(result.hiddenTriangles, 1U),
			"the narrow connecting bridge must remain with the protected body");
	}

	void TestShapeFitValidationDetectsNewShoeCoverage()
	{
		auto original = SingleStockingTriangle();
		auto fitted = original;
		for (auto& vertex : fitted.vertices)
		{
			vertex.z = 1.0F;
		}
		OwnedMesh shoe;
		AddShoeGrid(shoe, -3, 3, 1.5F);
		auto config = BasicConfig();
		config.maxCoverDistance = 1.0F;
		Require(
			CountShapeFitShoePenetrations(
				original.View(),
				fitted.View(),
				shoe.View(),
				config) != 0,
			"shape-fit validation must detect newly covered vertices or faces");
		Require(
			CountShapeFitShoePenetrations(
				original.View(),
				original.View(),
				shoe.View(),
				config) == 0,
			"unchanged original hosiery must not be reported as a new penetration");
		auto coveredBefore = original;
		for (auto& vertex : coveredBefore.vertices)
		{
			vertex.z = 1.0F;
		}
		auto coveredAfter = coveredBefore;
		for (auto& vertex : coveredAfter.vertices)
		{
			vertex.z = 1.05F;
		}
		Require(
			CountShapeFitShoePenetrations(
				coveredBefore.View(),
				coveredAfter.View(),
				shoe.View(),
				config) == 0,
			"pre-existing coverage within the allowed shell band must not be reclassified as newly introduced");
		const auto penetrations = FindShapeFitShoePenetrations(
			original.View(),
			fitted.View(),
			shoe.View(),
			config);
		Require(
			!penetrations.vertices.empty() ||
				!penetrations.triangles.empty(),
			"local clearance needs concrete penetration locations");
		Require(
			penetrations.vertices.size() +
					penetrations.triangles.size() ==
				CountShapeFitShoePenetrations(
					original.View(),
					fitted.View(),
					shoe.View(),
					config),
			"local locations and total count must use the same predicate");
	}

	void TestVertexPositionCodecPreservesOtherAttributes()
	{
		const std::vector<Vec3> positions{
			{ -2.25F, 3.5F, 0.125F },
			{ 1.75F, -0.5F, 9.875F },
			{ 17.0F, -11.0F, -8.0F }
		};
		for (const bool fullPrecision : { true, false })
		{
			const auto stride = static_cast<std::uint32_t>(
				fullPrecision ? 16 : 8);
			const auto positionBytes = static_cast<std::size_t>(
				fullPrecision ? 12 : 6);
			std::vector<std::uint8_t> raw(
				positions.size() * stride,
				0xAA);
			Require(
				EncodeAndVerifyPositions(
					raw.data(),
					positions,
					static_cast<std::uint32_t>(positions.size()),
					stride,
					fullPrecision),
				"vertex position codec must round-trip");
			for (std::size_t index = 0; index < positions.size(); ++index)
			{
				const auto* start = raw.data() + index * stride;
				for (std::size_t byte = positionBytes; byte < stride; ++byte)
				{
					Require(
						start[byte] == 0xAA,
						"vertex codec must preserve non-position attributes");
				}
			}
			const auto decoded = DecodePositions(
				raw.data(),
				static_cast<std::uint32_t>(positions.size()),
				stride,
				fullPrecision);
			const float tolerance = fullPrecision ? 1.0e-5F : 0.02F;
			for (std::size_t index = 0; index < positions.size(); ++index)
			{
				Require(
					std::abs(decoded[index].x - positions[index].x) <= tolerance &&
						std::abs(decoded[index].y - positions[index].y) <= tolerance &&
						std::abs(decoded[index].z - positions[index].z) <= tolerance,
					"decoded vertex positions must match encoded values");
			}
		}
		Require(
			!EncodeAndVerifyPositions(
				nullptr,
				positions,
				static_cast<std::uint32_t>(positions.size()),
				16,
				true),
			"codec must reject null storage");
	}

	void TestShapeFitShadingCodecUpdatesNormalAndKeepsTangentOrthogonal()
	{
		constexpr std::uint32_t stride = 24;
		std::array<std::uint8_t, stride * 2> raw{};
		raw[16] = 127;
		raw[17] = 0;
		raw[18] = 0;
		raw[19] = 3;
		raw[stride + 16] = 0;
		raw[stride + 17] = 0;
		raw[stride + 18] = 127;
		raw[stride + 19] = 1;
		const std::array normals{
			Vec3{ 0.0F, 0.0F, 1.0F },
			Vec3{ 1.0F, 0.0F, 0.0F }
		};
		Require(
			EncodeAndVerifyShadingAttributes(
				raw.data(),
				normals,
				2,
				stride,
				12,
				true,
				16),
			"shading codec should encode legal packed normals and tangents");
		const auto normal0 = DecodePackedDirection(raw.data() + 12);
		const auto tangent0 = DecodePackedDirection(raw.data() + 16);
		Require(
			normal0.z > 0.9F,
			"normal should follow the newly deformed surface");
		Require(
			std::abs(
				normal0.x * tangent0.x +
				normal0.y * tangent0.y +
				normal0.z * tangent0.z) < 0.08F,
			"tangent should remain orthogonal after normal update");
		Require(
			raw[19] == 3 && raw[stride + 19] == 1,
			"packed bitangent sign byte must be preserved");

		std::array<std::uint8_t, stride> untouchedSecond{};
		std::memcpy(
			untouchedSecond.data(),
			raw.data() + stride,
			stride);
		const std::array<std::uint8_t, 2> updateMask{ 1, 0 };
		const std::array maskedNormals{
			Vec3{ 1.0F, 0.0F, 0.0F },
			Vec3{ 0.0F, 0.0F, -1.0F }
		};
		Require(
			EncodeAndVerifyShadingAttributes(
				raw.data(),
				maskedNormals,
				2,
				stride,
				12,
				true,
				16,
				updateMask),
			"masked shading codec should update only affected foot vertices");
		Require(
			std::memcmp(
				untouchedSecond.data(),
				raw.data() + stride,
				stride) == 0,
			"unmoved stocking vertices must keep original shading attributes");
	}
}

int main()
{
	TestPlansCoveredTriangle();
	TestReversedWindingStillMatches();
	TestDistanceAndNormalMisalignmentReject();
	TestStockingEdgeMarginErodesCoveredRegion();
	TestShoeBoundaryRingsProtectNearbySurface();
	TestHideFractionSafetyGate();
	TestEmptyAndInvalidInputs();
	TestIndexNarrowingIsExact();
	TestToeUsesExtendedCoverage();
	TestToeBoundaryRelaxation();
	TestToeOverflowExpandsThroughConnectedMesh();
	TestFullEnvelopeExpandsButStopsAtShoeHeight();
	TestSurfaceBandExpandsWithoutOpenGapFlooding();
	TestDisconnectedNearShoeIslandIsCleanedWithoutConnectedSeed();
	TestSurfaceBandUsesHardLocalBudget();
	TestDisabledModesDoNotLeakDirectCoverage();
	TestFootSoleCleanupRemainsIndependentOfStrengthModes();
	TestBoundedSurfaceCurveNodes();
	TestBridgedFootSoleResidueIsCleanedByTriangle();
	TestShapeFitValidationDetectsNewShoeCoverage();
	TestVertexPositionCodecPreservesOtherAttributes();
	TestShapeFitShadingCodecUpdatesNormalAndKeepsTangentOrthogonal();
	std::cout << "All unknown-shoe clipping planner tests passed\n";
	return 0;
}
