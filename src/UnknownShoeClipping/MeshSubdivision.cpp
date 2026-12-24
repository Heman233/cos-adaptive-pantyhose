#include "UnknownShoeClipping/MeshSubdivision.h"

#include <algorithm>
#include <limits>
#include <unordered_map>

namespace CosAdaptive::Clipping::MeshSubdivision
{
	namespace
	{
		[[nodiscard]] std::uint64_t EdgeKey(
			const std::uint32_t a_first,
			const std::uint32_t a_second) noexcept
		{
			const auto low = std::min(a_first, a_second);
			const auto high = std::max(a_first, a_second);
			return (static_cast<std::uint64_t>(low) << 32U) |
			       static_cast<std::uint64_t>(high);
		}
	}

	bool BuildMidpointTopology(
		const std::uint32_t a_originalVertexCount,
		const std::span<const std::array<std::uint32_t, 3>> a_triangles,
		TopologyResult& a_out,
		std::string& a_reason,
		const std::uint32_t a_maxVertices,
		const std::uint32_t a_maxTriangles)
	{
		std::vector<std::uint32_t> allParents;
		allParents.reserve(a_triangles.size());
		for (std::size_t parent = 0;
		     parent < a_triangles.size();
		     ++parent)
		{
			allParents.push_back(
				static_cast<std::uint32_t>(parent));
		}
		return BuildAdaptiveMidpointTopology(
			a_originalVertexCount,
			a_triangles,
			allParents,
			a_out,
			a_reason,
			a_maxVertices,
			a_maxTriangles);
	}

	bool BuildAdaptiveMidpointTopology(
		const std::uint32_t a_originalVertexCount,
		const std::span<const std::array<std::uint32_t, 3>> a_triangles,
		const std::span<const std::uint32_t> a_refinedParents,
		TopologyResult& a_out,
		std::string& a_reason,
		const std::uint32_t a_maxVertices,
		const std::uint32_t a_maxTriangles)
	{
		a_out = {};
		a_reason.clear();
		if (a_originalVertexCount == 0 ||
		    a_originalVertexCount > a_maxVertices ||
		    a_originalVertexCount > 65535U)
		{
			a_reason = "subdivision_vertex_limit";
			return false;
		}
		if (a_triangles.empty() ||
		    a_triangles.size() > 65535U ||
		    a_triangles.size() > a_maxTriangles)
		{
			a_reason = "subdivision_triangle_limit";
			return false;
		}
		for (const auto& triangle : a_triangles)
		{
			if (triangle[0] >= a_originalVertexCount ||
			    triangle[1] >= a_originalVertexCount ||
			    triangle[2] >= a_originalVertexCount)
			{
				a_reason = "subdivision_invalid_index";
				return false;
			}
		}

		std::vector<std::uint8_t> refinedFlags(
			a_triangles.size(),
			0);
		for (const auto parent : a_refinedParents)
		{
			if (parent >= refinedFlags.size())
			{
				a_reason = "subdivision_invalid_parent";
				return false;
			}
			refinedFlags[parent] = 1;
		}
		std::size_t refinedCount = 0;
		for (const auto flag : refinedFlags)
		{
			refinedCount += flag != 0 ? 1U : 0U;
		}
		const auto outputTriangleCount =
			a_triangles.size() + refinedCount * 3U;
		if (refinedCount >
		        (std::numeric_limits<std::uint32_t>::max() / 3U) ||
		    outputTriangleCount > a_maxTriangles ||
		    outputTriangleCount > 65535U)
		{
			a_reason = "subdivision_triangle_limit";
			return false;
		}

		TopologyResult result;
		result.originalVertexCount = a_originalVertexCount;
		result.triangles.reserve(outputTriangleCount);
		result.parentTriangle.reserve(outputTriangleCount);
		result.childSlot.reserve(outputTriangleCount);
		result.refinedParents.reserve(refinedCount);
		std::unordered_map<std::uint64_t, std::uint32_t> midpoints;
		midpoints.reserve(refinedCount * 2U);

		const auto midpoint =
			[&](const std::uint32_t a_first,
			    const std::uint32_t a_second,
			    std::uint32_t& a_index) {
				const auto key = EdgeKey(a_first, a_second);
				const auto found = midpoints.find(key);
				if (found != midpoints.end())
				{
					a_index = found->second;
					return true;
				}
				const auto next =
					a_originalVertexCount +
					static_cast<std::uint32_t>(
						result.midpointEdges.size());
				if (next >= a_maxVertices ||
				    next >= 65535U)
				{
					return false;
				}
				result.midpointEdges.push_back({
					std::min(a_first, a_second),
					std::max(a_first, a_second)
				});
				midpoints.emplace(key, next);
				a_index = next;
				return true;
			};

		for (std::size_t parentIndex = 0;
		     parentIndex < a_triangles.size();
		     ++parentIndex)
		{
			const auto parent =
				static_cast<std::uint32_t>(parentIndex);
			const auto& triangle = a_triangles[parent];
			if (!refinedFlags[parent])
			{
				result.triangles.push_back(triangle);
				result.parentTriangle.push_back(parent);
				result.childSlot.push_back(0);
				continue;
			}
			result.refinedParents.push_back(parent);
			std::uint32_t ab{};
			std::uint32_t bc{};
			std::uint32_t ca{};
			if (!midpoint(triangle[0], triangle[1], ab) ||
			    !midpoint(triangle[1], triangle[2], bc) ||
			    !midpoint(triangle[2], triangle[0], ca))
			{
				a_reason = "subdivision_vertex_limit";
				return false;
			}
			result.triangles.push_back({
				triangle[0],
				ab,
				ca
			});
			result.triangles.push_back({
				ab,
				triangle[1],
				bc
			});
			result.triangles.push_back({
				ca,
				bc,
				triangle[2]
			});
			result.triangles.push_back({
				ab,
				bc,
				ca
			});
			for (auto child = 0; child < 4; ++child)
			{
				result.parentTriangle.push_back(parent);
				result.childSlot.push_back(
					static_cast<std::uint8_t>(child));
			}
		}

		a_out = std::move(result);
		return true;
	}

	std::vector<std::uint8_t> MapParentFlagsToChildren(
		const std::span<const std::uint8_t> a_parentFlags,
		const std::span<const std::uint32_t> a_parentTriangle)
	{
		std::vector<std::uint8_t> result(
			a_parentTriangle.size(),
			0);
		for (std::size_t child = 0;
		     child < a_parentTriangle.size();
		     ++child)
		{
			const auto parent = a_parentTriangle[child];
			if (parent < a_parentFlags.size())
			{
				result[child] = a_parentFlags[parent];
			}
		}
		return result;
	}

	std::vector<std::uint32_t> ExpandParentRangesToChildren(
		const std::span<const std::uint32_t> a_parentRanges,
		const std::span<const std::uint32_t> a_parentTriangle,
		const std::size_t a_childTriangleCount)
	{
		std::vector<std::uint8_t> parentFlags(
			a_parentTriangle.empty() ?
				0 :
				static_cast<std::size_t>(
					*std::ranges::max_element(a_parentTriangle)) +
					1U,
			0);
		for (const auto parent : a_parentRanges)
		{
			if (parent < parentFlags.size())
			{
				parentFlags[parent] = 1;
			}
		}
		std::vector<std::uint32_t> result;
		const auto expanded = MapParentFlagsToChildren(
			parentFlags,
			a_parentTriangle);
		for (std::size_t child = 0;
		     child < expanded.size() &&
		     child < a_childTriangleCount;
		     ++child)
		{
			if (expanded[child])
			{
				result.push_back(
					static_cast<std::uint32_t>(child));
			}
		}
		return result;
	}

	std::vector<std::uint32_t> CollapseChildRangesToParents(
		const std::span<const std::uint32_t> a_childRanges,
		const std::size_t a_parentTriangleCount,
		const bool a_requireAllChildren)
	{
		std::vector<std::uint8_t> childFlags(
			a_parentTriangleCount * 4U,
			0);
		for (const auto child : a_childRanges)
		{
			if (child < childFlags.size())
			{
				childFlags[child] = 1;
			}
		}
		std::vector<std::uint32_t> result;
		for (std::size_t parent = 0;
		     parent < a_parentTriangleCount;
		     ++parent)
		{
			const auto base = parent * 4U;
			const auto count =
				childFlags[base] +
				childFlags[base + 1U] +
				childFlags[base + 2U] +
				childFlags[base + 3U];
			const bool selected =
				a_requireAllChildren ?
					count == 4U :
					count != 0U;
			if (selected)
			{
				result.push_back(
					static_cast<std::uint32_t>(parent));
			}
		}
		return result;
	}

	std::vector<std::uint32_t> RemapFullSubdivisionRangesToAdaptive(
		const std::span<const std::uint32_t> a_fullChildRanges,
		const std::span<const std::uint32_t> a_parentTriangle,
		const std::span<const std::uint8_t> a_childSlot)
	{
		const auto childCount =
			std::min(a_parentTriangle.size(), a_childSlot.size());
		std::vector<std::uint32_t> childrenPerParent;
		for (std::size_t child = 0;
		     child < childCount;
		     ++child)
		{
			const auto parent = a_parentTriangle[child];
			if (childrenPerParent.size() <= parent)
			{
				childrenPerParent.resize(
					static_cast<std::size_t>(parent) + 1U,
					0);
			}
			++childrenPerParent[parent];
		}
		std::vector<std::uint8_t> flags(
			childrenPerParent.size() * 4U,
			0);
		for (const auto legacyChild : a_fullChildRanges)
		{
			if (legacyChild < flags.size())
			{
				flags[legacyChild] = 1;
			}
		}
		std::vector<std::uint32_t> result;
		for (std::size_t child = 0;
		     child < childCount;
		     ++child)
		{
			const auto parent = a_parentTriangle[child];
			if (parent >= childrenPerParent.size() ||
			    childrenPerParent[parent] != 4U)
			{
				continue;
			}
			const auto legacyChild =
				static_cast<std::size_t>(parent) * 4U +
				a_childSlot[child];
			if (legacyChild < flags.size() &&
			    flags[legacyChild])
			{
				result.push_back(
					static_cast<std::uint32_t>(child));
			}
		}
		return result;
	}

	std::vector<std::uint32_t> CollapseMappedChildRangesToParents(
		const std::span<const std::uint32_t> a_childRanges,
		const std::span<const std::uint32_t> a_parentTriangle,
		const std::size_t a_parentTriangleCount,
		const bool a_requireAllChildren)
	{
		std::vector<std::uint32_t> totalChildren(
			a_parentTriangleCount,
			0);
		std::vector<std::uint32_t> selectedChildren(
			a_parentTriangleCount,
			0);
		for (const auto parent : a_parentTriangle)
		{
			if (parent < totalChildren.size())
			{
				++totalChildren[parent];
			}
		}
		for (const auto child : a_childRanges)
		{
			if (child >= a_parentTriangle.size())
			{
				continue;
			}
			const auto parent = a_parentTriangle[child];
			if (parent < selectedChildren.size())
			{
				++selectedChildren[parent];
			}
		}
		std::vector<std::uint32_t> result;
		for (std::size_t parent = 0;
		     parent < a_parentTriangleCount;
		     ++parent)
		{
			const bool selected =
				totalChildren[parent] != 0 &&
				(a_requireAllChildren ?
				     selectedChildren[parent] ==
				         totalChildren[parent] :
				     selectedChildren[parent] != 0);
			if (selected)
			{
				result.push_back(
					static_cast<std::uint32_t>(parent));
			}
		}
		return result;
	}
}
