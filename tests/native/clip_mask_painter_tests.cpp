#include "UnknownShoeClipping/ClipMaskStore.h"
#include "UnknownShoeClipping/MaskPainterMath.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <vector>

using CosAdaptive::Clipping::BrushPoint;
using CosAdaptive::Clipping::BuildFeatureEdges;
using CosAdaptive::Clipping::ClipMaskRecord;
using CosAdaptive::Clipping::ClipMaskStore;
using CosAdaptive::Clipping::DecodeTriangleRanges;
using CosAdaptive::Clipping::EncodeTriangleRanges;
using CosAdaptive::Clipping::MakeOrbitCamera;
using CosAdaptive::Clipping::MaskIdentity;
using CosAdaptive::Clipping::MergeManualClipMask;
using CosAdaptive::Clipping::PickBrushTriangles;
using CosAdaptive::Clipping::PointInTriangle2D;
using CosAdaptive::Clipping::TopologySignature;
using CosAdaptive::Clipping::Vec3;

namespace
{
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

	MaskIdentity Identity()
	{
		return {
			.profileId = "cos-caenarvon",
			.stockingKey = "[caenarvon] cosplay.esp|000B67",
			.shoeKey = "[coco] shoes.esp|000123",
			.shapeName = "foot",
			.topology = 0x1234ULL
		};
	}

	void TestTriangleRangeCodec()
	{
		const std::vector<std::uint32_t> source{
			3, 4, 5, 9, 12, 13, 5
		};
		const auto text = EncodeTriangleRanges(source);
		Require(
			text == "3-5,9,12-13",
			"triangle ranges must be compact and deterministic");
		const auto decoded = DecodeTriangleRanges(text, 20);
		Require(
			decoded ==
				std::vector<std::uint32_t>{ 3, 4, 5, 9, 12, 13 },
			"range decode must restore the sorted unique set");
		const auto bounded =
			DecodeTriangleRanges("1-4,99,8-9", 6);
		Require(
			bounded == std::vector<std::uint32_t>{ 1, 2, 3, 4 },
			"decoder must discard out-of-range triangles");
	}

	void TestTopologySignatureUsesTopologyOnly()
	{
		const std::array<std::array<std::uint32_t, 3>, 2> first{{
			{ 0, 1, 2 },
			{ 2, 3, 0 }
		}};
		const std::array<std::array<std::uint32_t, 3>, 2> same = first;
		const std::array<std::array<std::uint32_t, 3>, 2> changed{{
			{ 0, 1, 2 },
			{ 1, 3, 0 }
		}};
		Require(
			TopologySignature(4, first) ==
				TopologySignature(4, same),
			"same topology must have the same signature");
		Require(
			TopologySignature(4, first) !=
				TopologySignature(4, changed),
			"changed indices must change the topology signature");
		Require(
			TopologySignature(4, first) !=
				TopologySignature(5, first),
			"vertex count must participate in topology identity");
	}

	void TestManualMaskMergeAndTopologyMismatch()
	{
		ClipMaskRecord record;
		record.identity = Identity();
		record.hidden = { 2, 3 };
		record.keepVisible = { 1 };
		const std::array<std::uint32_t, 2> automatic{ 0, 1 };
		const auto merge = MergeManualClipMask(
			8,
			automatic,
			{ .record = &record, .topologyMismatch = false });
		Require(
			merge.hiddenTriangles ==
				std::vector<std::uint32_t>{ 0, 2, 3 },
			"manual hidden must extend auto and keep-visible must win");
		Require(
			merge.manualHidden == 2 &&
				merge.manualRestored == 1,
			"merge counts must report manual edits");

		const auto stale = MergeManualClipMask(
			8,
			automatic,
			{ .record = &record, .topologyMismatch = true });
		Require(
			stale.hiddenTriangles ==
				std::vector<std::uint32_t>{ 0, 1 },
			"topology mismatch must leave only automatic results");
		Require(stale.stale, "topology mismatch must be reported");
	}

	void TestStoreRoundTripAndReplace()
	{
		ClipMaskStore store;
		ClipMaskRecord record;
		record.identity = Identity();
		record.hidden = { 2, 3, 3 };
		record.keepVisible = { 4 };
		Require(store.Upsert(record, 10), "first record should change store");
		auto lookup = store.Find(Identity(), 10);
		Require(
			lookup.record != nullptr &&
				!lookup.topologyMismatch,
			"stored mask should match identity and topology");

		const auto stamp =
			std::chrono::steady_clock::now().time_since_epoch().count();
		const auto directory =
			std::filesystem::temp_directory_path() /
			std::format("cos-adaptive-mask-test-{}", stamp);
		const auto path = directory / "clipping-masks.json";
		std::string error;
		Require(store.Save(path, error), "mask store save should succeed");
		ClipMaskStore loaded;
		const auto result = loaded.Load(path);
		Require(result.ok, "mask store load should succeed");
		const auto found = loaded.Find(Identity(), 10);
		Require(
			found.record != nullptr &&
				found.record->hidden ==
					std::vector<std::uint32_t>{ 2, 3 } &&
				found.record->keepVisible ==
					std::vector<std::uint32_t>{ 4 },
			"mask store round-trip must preserve ranges");

		ClipMaskRecord changed;
		changed.identity = Identity();
		changed.identity.topology = 0x5678ULL;
		Require(
			loaded.Upsert(changed, 10),
			"empty record should remove an existing mask");
		Require(
			loaded.Records().empty(),
			"empty upsert must erase the base identity");
		std::error_code ec;
		std::filesystem::remove_all(directory, ec);
	}

	void TestOrbitProjectionAndBrushPick()
	{
		const auto camera = MakeOrbitCamera(
			Vec3{ 0.0F, 0.0F, 0.0F },
			0.0F,
			0.0F,
			100.0F,
			800.0F,
			600.0F);
		BrushPoint center;
		Require(
			camera.Project({ 0.0F, 0.0F, 0.0F }, center),
			"camera must project its target");
		Require(
			std::abs(center.x - 400.0F) < 0.01F &&
				std::abs(center.y - 300.0F) < 0.01F,
			"camera target must project to viewport center");

		const std::vector<Vec3> vertices{
			{ -10.0F, 0.0F, -10.0F },
			{ 10.0F, 0.0F, -10.0F },
			{ 0.0F, 0.0F, 10.0F },
			{ 0.0F, 50.0F, 0.0F },
			{ 10.0F, 50.0F, 0.0F },
			{ 0.0F, 50.0F, 10.0F }
		};
		const std::array<std::array<std::uint32_t, 3>, 2> triangles{{
			{ 0, 1, 2 },
			{ 3, 4, 5 }
		}};
		const auto picked = PickBrushTriangles(
			vertices,
			triangles,
			camera,
			center.x,
			center.y,
			center.x,
			center.y,
			12.0F,
			5.0F);
		Require(
			picked.hadFocus &&
				picked.triangles ==
					std::vector<std::uint32_t>{ 0 },
			"brush pick must return the front triangle only");
		Require(
			PointInTriangle2D(
				center.x,
				center.y,
				center,
				BrushPoint{ 500.0F, 300.0F, 100.0F },
				BrushPoint{ 400.0F, 200.0F, 100.0F }),
			"cursor at triangle center must be inside");
	}

	void TestFeatureEdgesKeepBoundariesAndSharpCreases()
	{
		const std::vector<Vec3> flatVertices{
			{ 0.0F, 0.0F, 0.0F },
			{ 1.0F, 0.0F, 0.0F },
			{ 0.0F, 1.0F, 0.0F },
			{ 1.0F, 1.0F, 0.0F }
		};
		const std::array<std::array<std::uint32_t, 3>, 2> flat{{
			{ 0, 1, 2 },
			{ 1, 3, 2 }
		}};
		const auto flatEdges =
			BuildFeatureEdges(flatVertices, flat);
		Require(
			flatEdges.size() == 4,
			"coplanar shared edges must not be treated as sharp edges");

		const std::vector<Vec3> foldedVertices{
			{ 0.0F, 0.0F, 0.0F },
			{ 1.0F, 0.0F, 0.0F },
			{ 0.0F, 1.0F, 0.0F },
			{ 0.0F, 0.0F, 1.0F }
		};
		const std::array<std::array<std::uint32_t, 3>, 2> folded{{
			{ 0, 1, 2 },
			{ 0, 1, 3 }
		}};
		const auto foldedEdges =
			BuildFeatureEdges(foldedVertices, folded);
		Require(
			foldedEdges.size() == 5,
			"shared edge between perpendicular faces must remain visible");
	}
}

int main()
{
	TestTriangleRangeCodec();
	TestTopologySignatureUsesTopologyOnly();
	TestManualMaskMergeAndTopologyMismatch();
	TestStoreRoundTripAndReplace();
	TestOrbitProjectionAndBrushPick();
	TestFeatureEdgesKeepBoundariesAndSharpCreases();
	std::cout << "All clip mask painter tests passed\n";
	return 0;
}
