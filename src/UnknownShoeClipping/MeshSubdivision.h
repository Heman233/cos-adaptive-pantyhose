#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace CosAdaptive::Clipping::MeshSubdivision
{
	struct TopologyResult
	{
		std::uint32_t originalVertexCount{};
		std::vector<std::array<std::uint32_t, 2>> midpointEdges;
		std::vector<std::array<std::uint32_t, 3>> triangles;
		std::vector<std::uint32_t> parentTriangle;
		std::vector<std::uint8_t> childSlot;
		std::vector<std::uint32_t> refinedParents;

		[[nodiscard]] std::uint32_t VertexCount() const noexcept
		{
			return originalVertexCount +
			       static_cast<std::uint32_t>(midpointEdges.size());
		}
	};

	[[nodiscard]] bool BuildMidpointTopology(
		std::uint32_t a_originalVertexCount,
		std::span<const std::array<std::uint32_t, 3>> a_triangles,
		TopologyResult& a_out,
		std::string& a_reason,
		std::uint32_t a_maxVertices = 65535,
		std::uint32_t a_maxTriangles = 65535);

	[[nodiscard]] bool BuildAdaptiveMidpointTopology(
		std::uint32_t a_originalVertexCount,
		std::span<const std::array<std::uint32_t, 3>> a_triangles,
		std::span<const std::uint32_t> a_refinedParents,
		TopologyResult& a_out,
		std::string& a_reason,
		std::uint32_t a_maxVertices = 65535,
		std::uint32_t a_maxTriangles = 65535);

	[[nodiscard]] std::vector<std::uint8_t> MapParentFlagsToChildren(
		std::span<const std::uint8_t> a_parentFlags,
		std::span<const std::uint32_t> a_parentTriangle);

	[[nodiscard]] std::vector<std::uint32_t>
	ExpandParentRangesToChildren(
		std::span<const std::uint32_t> a_parentRanges,
		std::span<const std::uint32_t> a_parentTriangle,
		std::size_t a_childTriangleCount);

	[[nodiscard]] std::vector<std::uint32_t>
	CollapseChildRangesToParents(
		std::span<const std::uint32_t> a_childRanges,
		std::size_t a_parentTriangleCount,
		bool a_requireAllChildren);

	[[nodiscard]] std::vector<std::uint32_t>
	RemapFullSubdivisionRangesToAdaptive(
		std::span<const std::uint32_t> a_fullChildRanges,
		std::span<const std::uint32_t> a_parentTriangle,
		std::span<const std::uint8_t> a_childSlot);

	[[nodiscard]] std::vector<std::uint32_t>
	CollapseMappedChildRangesToParents(
		std::span<const std::uint32_t> a_childRanges,
		std::span<const std::uint32_t> a_parentTriangle,
		std::size_t a_parentTriangleCount,
		bool a_requireAllChildren);
}
