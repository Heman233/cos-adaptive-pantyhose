#include "UnknownShoeClipping/ClipPlanner.h"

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
using CosAdaptive::Clipping::PlanClipping;
using CosAdaptive::Clipping::PlannerConfig;
using CosAdaptive::Clipping::PlanStatus;
using CosAdaptive::Clipping::Vec3;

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
	std::cout << "All unknown-shoe clipping planner tests passed\n";
	return 0;
}
