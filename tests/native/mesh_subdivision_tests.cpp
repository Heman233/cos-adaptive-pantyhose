#include "UnknownShoeClipping/MeshSubdivision.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using CosAdaptive::Clipping::MeshSubdivision::BuildMidpointTopology;
using CosAdaptive::Clipping::MeshSubdivision::BuildAdaptiveMidpointTopology;
using CosAdaptive::Clipping::MeshSubdivision::CollapseMappedChildRangesToParents;
using CosAdaptive::Clipping::MeshSubdivision::CollapseChildRangesToParents;
using CosAdaptive::Clipping::MeshSubdivision::ExpandParentRangesToChildren;
using CosAdaptive::Clipping::MeshSubdivision::MapParentFlagsToChildren;
using CosAdaptive::Clipping::MeshSubdivision::RemapFullSubdivisionRangesToAdaptive;
using CosAdaptive::Clipping::MeshSubdivision::TopologyResult;

namespace
{
	[[noreturn]] void Fail(const char* a_message)
	{
		std::cerr << "FAILED: " << a_message << '\n';
		std::exit(1);
	}

	void Require(const bool a_condition, const char* a_message)
	{
		if (!a_condition)
		{
			Fail(a_message);
		}
	}

	void TestSingleTriangleBecomesFour()
	{
		const std::array<std::array<std::uint32_t, 3>, 1> triangles{{
			{ 0, 1, 2 }
		}};
		TopologyResult result;
		std::string reason;
		Require(
			BuildMidpointTopology(3, triangles, result, reason),
			"single triangle must subdivide");
		Require(
			result.midpointEdges.size() == 3 &&
				result.VertexCount() == 6 &&
				result.triangles.size() == 4,
			"single triangle must create three midpoints and four children");
		Require(
			result.parentTriangle ==
				std::vector<std::uint32_t>{ 0, 0, 0, 0 },
			"all children must map to parent zero");
	}

	void TestSharedEdgeCreatesOneMidpoint()
	{
		const std::array<std::array<std::uint32_t, 3>, 2> triangles{{
			{ 0, 1, 2 },
			{ 0, 1, 3 }
		}};
		TopologyResult result;
		std::string reason;
		Require(
			BuildMidpointTopology(4, triangles, result, reason),
			"shared-edge mesh must subdivide");
		Require(
			result.midpointEdges.size() == 5 &&
				result.VertexCount() == 9 &&
				result.triangles.size() == 8,
			"shared edge must reuse one midpoint");
		Require(
			result.parentTriangle ==
				std::vector<std::uint32_t>{ 0, 0, 0, 0, 1, 1, 1, 1 },
			"child-to-parent mapping must be deterministic");
	}

	void TestParentFlagsMapToFourChildren()
	{
		const std::array<std::uint8_t, 2> parents{ 0, 1 };
		const std::array<std::uint32_t, 8> mapping{
			0, 0, 0, 0, 1, 1, 1, 1
		};
		const auto children =
			MapParentFlagsToChildren(parents, mapping);
		Require(
			children ==
				std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 1, 1, 1 },
			"parent mask must expand to all four children");
		const std::array<std::uint32_t, 1> parentRanges{ 1 };
		const auto expanded =
			ExpandParentRangesToChildren(
				parentRanges,
				mapping,
				8);
		Require(
			expanded ==
				std::vector<std::uint32_t>{ 4, 5, 6, 7 },
			"parent range must expand to its four children");
		const std::array<std::uint32_t, 3> partialChildren{
			0, 1, 4
		};
		Require(
			CollapseChildRangesToParents(
				partialChildren,
				2,
				true).empty(),
			"partial child mask must not collapse to a whole hidden parent");
		Require(
			CollapseChildRangesToParents(
				partialChildren,
				2,
				false) ==
				std::vector<std::uint32_t>{ 0, 1 },
			"restore protection must collapse any protected child");
		const std::array<std::uint32_t, 4> completeChildren{
			0, 1, 2, 3
		};
		Require(
			CollapseChildRangesToParents(
				completeChildren,
				2,
				true) ==
				std::vector<std::uint32_t>{ 0 },
			"only a complete four-child hide may collapse to a parent triangle");
	}

	void TestTriangleLimitFallsBack()
	{
		std::vector<std::array<std::uint32_t, 3>> triangles(
			16384,
			std::array<std::uint32_t, 3>{ 0, 1, 2 });
		TopologyResult result;
		std::string reason;
		Require(
			!BuildMidpointTopology(
				3,
				triangles,
				result,
				reason),
			"subdivision beyond uint16 triangle limit must fail");
		Require(
			reason == "subdivision_triangle_limit",
			"triangle limit failure must be explicit");
	}

	void TestInvalidIndexFallsBack()
	{
		const std::array<std::array<std::uint32_t, 3>, 1> triangles{{
			{ 0, 1, 3 }
		}};
		TopologyResult result;
		std::string reason;
		Require(
			!BuildMidpointTopology(3, triangles, result, reason),
			"invalid index must reject subdivision");
		Require(
			reason == "subdivision_invalid_index",
			"invalid index reason must be explicit");
	}

	void TestAdaptiveRefinementKeepsUntouchedParents()
	{
		const std::array<std::array<std::uint32_t, 3>, 2> triangles{{
			{ 0, 1, 2 },
			{ 2, 3, 0 }
		}};
		const std::array<std::uint32_t, 1> refined{ 1 };
		TopologyResult result;
		std::string reason;
		Require(
			BuildAdaptiveMidpointTopology(
				4,
				triangles,
				refined,
				result,
				reason),
			"one parent triangle must refine without expanding the other");
		Require(
			result.VertexCount() == 7 &&
				result.triangles.size() == 5 &&
				result.refinedParents ==
					std::vector<std::uint32_t>{ 1 },
			"adaptive refinement must add exactly one four-way parent");
		Require(
			result.parentTriangle ==
				std::vector<std::uint32_t>{ 0, 1, 1, 1, 1 } &&
				result.childSlot ==
					std::vector<std::uint8_t>{ 0, 0, 1, 2, 3 },
			"adaptive children must retain parent and slot mapping");

		const std::array<std::uint32_t, 2> legacyChildren{ 4, 7 };
		Require(
			RemapFullSubdivisionRangesToAdaptive(
				legacyChildren,
				result.parentTriangle,
				result.childSlot) ==
				std::vector<std::uint32_t>{ 1, 4 },
			"legacy full child indices must remap to the adaptive children");

		const std::array<std::uint32_t, 3> partial{ 1, 2, 3 };
		Require(
			CollapseMappedChildRangesToParents(
				partial,
				result.parentTriangle,
				2,
				true).empty(),
			"partial adaptive children must not hide their parent");
		Require(
			CollapseMappedChildRangesToParents(
				partial,
				result.parentTriangle,
				2,
				false) ==
				std::vector<std::uint32_t>{ 1 },
			"runtime fallback may expand any hidden child to its parent");
		const std::array<std::uint32_t, 4> complete{ 1, 2, 3, 4 };
		Require(
			CollapseMappedChildRangesToParents(
				complete,
				result.parentTriangle,
				2,
				true) ==
				std::vector<std::uint32_t>{ 1 },
			"all four adaptive children must collapse to their parent");
	}

	void TestHighDensityMeshRefinesOnlyWithinBudget()
	{
		const std::vector<std::array<std::uint32_t, 3>> triangles(
			20'000,
			std::array<std::uint32_t, 3>{ 0, 1, 2 });
		std::vector<std::uint32_t> refined(15'178);
		for (std::size_t parent = 0;
		     parent < refined.size();
		     ++parent)
		{
			refined[parent] =
				static_cast<std::uint32_t>(parent);
		}
		TopologyResult result;
		std::string reason;
		Require(
			BuildAdaptiveMidpointTopology(
				3,
				triangles,
				refined,
				result,
				reason),
			"a high-density Shape must refine a local parent subset");
		Require(
			result.triangles.size() == 65'534 &&
				result.refinedParents.size() == 15'178,
			"local refinement must remain below the uint16 triangle ceiling");
	}
}

int main()
{
	TestSingleTriangleBecomesFour();
	TestSharedEdgeCreatesOneMidpoint();
	TestParentFlagsMapToFourChildren();
	TestTriangleLimitFallsBack();
	TestInvalidIndexFallsBack();
	TestAdaptiveRefinementKeepsUntouchedParents();
	TestHighDensityMeshRefinesOnlyWithinBudget();
	std::cout << "All mesh subdivision tests passed\n";
	return 0;
}
