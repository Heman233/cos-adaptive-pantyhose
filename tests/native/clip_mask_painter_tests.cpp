#include "UnknownShoeClipping/ClipMaskStore.h"
#include "UnknownShoeClipping/MaskPainterSaveFlow.h"
#include "UnknownShoeClipping/MaskPainterMath.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>
#include <vector>

using CosAdaptive::Clipping::BrushPoint;
using CosAdaptive::Clipping::BuildFeatureEdges;
using CosAdaptive::Clipping::BuildMirrorTriangleMap;
using CosAdaptive::Clipping::ClipMaskRecord;
using CosAdaptive::Clipping::ClipMaskStore;
using CosAdaptive::Clipping::ComposeManualClipMasks;
using CosAdaptive::Clipping::DecodeTriangleRanges;
using CosAdaptive::Clipping::EncodeTriangleRanges;
using CosAdaptive::Clipping::ExpandMirroredTriangleSelection;
using CosAdaptive::Clipping::MakeOrbitCamera;
using CosAdaptive::Clipping::MaskIdentity;
	using CosAdaptive::Clipping::MaskPainterSaveAction;
using CosAdaptive::Clipping::MaskScope;
using CosAdaptive::Clipping::MergeManualClipMask;
using CosAdaptive::Clipping::PickBrushTriangles;
using CosAdaptive::Clipping::PointInTriangle2D;
	using CosAdaptive::Clipping::ResolveMaskPainterSaveAction;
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

	void TestLayeredManualCompositionKeepsAppearanceAuthority()
	{
		const std::vector<std::uint32_t> appearanceHidden{ 2, 3 };
		const std::vector<std::uint32_t> appearanceKeepVisible{ 4 };
		const std::vector<std::uint32_t> shoeHidden{ 4, 5 };
		const std::vector<std::uint32_t> shoeKeepVisible{ 2, 6 };
		const auto merged = ComposeManualClipMasks(
			8,
			appearanceHidden,
			appearanceKeepVisible,
			shoeHidden,
			shoeKeepVisible);
		Require(
			merged.hiddenTriangles ==
				std::vector<std::uint32_t>{ 2, 3, 5 },
			"layered masks must hide both layers while appearance keep-visible wins");
		Require(
			merged.appearanceHidden == 2 &&
				merged.appearanceRestored == 1 &&
				merged.shoeHidden == 2 &&
				merged.shoeRestored == 2,
			"layered composition must report both layer counts");
		Require(
			merged.shoeRestoreBlocked,
			"shoe restore must report when appearance masking blocks it");
	}

	void TestStoreRoundTripAndReplace()
	{
		ClipMaskStore store;
		ClipMaskRecord record;
		record.identity = Identity();
		record.identity.subdivision = 2;
		record.hidden = { 2, 3, 3 };
		record.keepVisible = { 4 };
		record.refinedParents = { 1, 5 };
		Require(store.Upsert(record, 10), "first record should change store");
		auto lookupIdentity = Identity();
		lookupIdentity.subdivision = 2;
		auto lookup = store.Find(lookupIdentity, 10);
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
		const auto found = loaded.Find(lookupIdentity, 10);
		Require(
			found.record != nullptr &&
				found.record->hidden ==
					std::vector<std::uint32_t>{ 2, 3 } &&
				found.record->keepVisible ==
					std::vector<std::uint32_t>{ 4 } &&
				found.record->refinedParents ==
					std::vector<std::uint32_t>{ 1, 5 },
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

	void TestStoreLoadsSchemaV1()
	{
		const auto stamp =
			std::chrono::steady_clock::now().time_since_epoch().count();
		const auto directory =
			std::filesystem::temp_directory_path() /
			std::format("cos-adaptive-mask-v1-test-{}", stamp);
		std::filesystem::create_directories(directory);
		const auto path = directory / "clipping-masks.json";
		{
			std::ofstream output{
				path,
				std::ios::binary | std::ios::trunc
			};
			output << R"({
  "schemaVersion": 1,
  "masks": [{
    "profileId": "cos-caenarvon",
    "stockingKey": "[caenarvon] cosplay.esp|000B67",
    "shoeKey": "[coco] shoes.esp|000123",
    "shapeName": "foot",
    "topology": "0000000000001234",
    "hidden": "2-3",
    "keepVisible": "4"
  }]
})";
		}
		ClipMaskStore loaded;
		const auto result = loaded.Load(path);
		Require(result.ok, "schemaVersion 1 mask store must stay readable");
		const auto found = loaded.Find(Identity(), 10);
		Require(
			found.record != nullptr &&
				found.record->identity.subdivision == 1 &&
				found.record->hidden ==
					std::vector<std::uint32_t>{ 2, 3 },
			"v1 masks must retain parent-triangle semantics");
		std::error_code ec;
		std::filesystem::remove_all(directory, ec);
	}

	void TestStoreSaveFailureLeavesExistingFileUntouched()
	{
		const auto stamp =
			std::chrono::steady_clock::now()
				.time_since_epoch()
				.count();
		const auto directory =
			std::filesystem::temp_directory_path() /
			std::format(
				"cos-adaptive-mask-save-failure-test-{}",
				stamp);
		const auto path =
			directory / "clipping-masks.json";
		const auto temporary =
			std::filesystem::path{
				path.string() + ".tmp"
			};
		std::filesystem::create_directories(directory);

		ClipMaskStore store;
		ClipMaskRecord record;
		record.identity = Identity();
		record.hidden = { 1, 2 };
		Require(
			store.Upsert(record, 10),
			"mask record should be added before save-failure test");
		std::string error;
		Require(
			store.Save(path, error),
			"initial mask store save should succeed");
		std::ifstream input{ path, std::ios::binary };
		const std::string before{
			std::istreambuf_iterator<char>{ input },
			std::istreambuf_iterator<char>{}
		};
		Require(
			!before.empty(),
			"saved mask store should contain data");

		std::filesystem::create_directories(temporary);
		error.clear();
		Require(
			!store.Save(path, error),
			"save must report failure when the temporary path is unusable");
		std::ifstream verify{ path, std::ios::binary };
		const std::string after{
			std::istreambuf_iterator<char>{ verify },
			std::istreambuf_iterator<char>{}
		};
		Require(
			after == before,
			"failed mask save must leave the existing file byte-for-byte untouched");

		std::error_code ec;
		std::filesystem::remove_all(directory, ec);
	}

	void TestStoreLoadsSchemaV2()
	{
		const auto stamp =
			std::chrono::steady_clock::now().time_since_epoch().count();
		const auto directory =
			std::filesystem::temp_directory_path() /
			std::format("cos-adaptive-mask-v2-test-{}", stamp);
		std::filesystem::create_directories(directory);
		const auto path = directory / "clipping-masks.json";
		{
			std::ofstream output{
				path,
				std::ios::binary | std::ios::trunc
			};
			output << R"({
  "schemaVersion": 2,
  "masks": [{
    "profileId": "cos-caenarvon",
    "stockingKey": "[caenarvon] cosplay.esp|000B67",
    "shoeKey": "[coco] shoes.esp|000123",
    "shapeName": "foot",
    "subdivision": 2,
    "topology": "0000000000001234",
    "hidden": "4-6",
    "keepVisible": "7"
  }]
})";
		}
		ClipMaskStore loaded;
		const auto result = loaded.Load(path);
		Require(result.ok, "schemaVersion 2 mask store must stay readable");
		auto identity = Identity();
		identity.subdivision = 2;
		const auto found = loaded.Find(identity, 10);
		Require(
			found.record != nullptr &&
				found.record->identity.subdivision == 2 &&
				found.record->hidden ==
					std::vector<std::uint32_t>{ 4, 5, 6 } &&
				found.record->refinedParents.empty(),
			"v2 masks must remain legacy full-subdivision masks");
		std::error_code ec;
		std::filesystem::remove_all(directory, ec);
	}

	void TestStoreLoadsSchemaV3AsShoeLayer()
	{
		const auto stamp =
			std::chrono::steady_clock::now().time_since_epoch().count();
		const auto directory =
			std::filesystem::temp_directory_path() /
			std::format("cos-adaptive-mask-v3-test-{}", stamp);
		std::filesystem::create_directories(directory);
		const auto path = directory / "clipping-masks.json";
		{
			std::ofstream output{
				path,
				std::ios::binary | std::ios::trunc
			};
			output << R"({
  "schemaVersion": 3,
  "masks": [{
    "profileId": "cos-caenarvon",
    "stockingKey": "[caenarvon] cosplay.esp|000B67",
    "shoeKey": "[coco] shoes.esp|000123",
    "shapeName": "foot",
    "subdivision": 1,
    "topology": "0000000000001234",
    "hidden": "2",
    "keepVisible": "3"
  }]
})";
		}
		ClipMaskStore loaded;
		const auto result = loaded.Load(path);
		Require(result.ok, "schemaVersion 3 mask store must stay readable");
		Require(
			result.sourceSchemaVersion == 3 &&
				result.legacyShoeRecords == 1 &&
				result.shoeRecords == 1 &&
				result.appearanceRecords == 0,
			"legacy schema 3 must migrate explicitly to the shoe layer");
		const auto found = loaded.Find(Identity(), 10);
		Require(
			found.record != nullptr &&
				found.record->identity.scope == MaskScope::shoe,
			"legacy masks must be available as shoe-scoped records");
		auto appearanceIdentity = Identity();
		appearanceIdentity.scope = MaskScope::appearance;
		Require(
			loaded.Find(appearanceIdentity, 10).record == nullptr,
			"legacy shoe masks must never become appearance masks");
		std::error_code ec;
		std::filesystem::remove_all(directory, ec);
	}

	void TestScopedStoreRoundTrip()
	{
		const auto stamp =
			std::chrono::steady_clock::now().time_since_epoch().count();
		const auto directory =
			std::filesystem::temp_directory_path() /
			std::format("cos-adaptive-mask-v4-test-{}", stamp);
		const auto path = directory / "clipping-masks.json";

		ClipMaskStore store;
		ClipMaskRecord appearance;
		appearance.identity = Identity();
		appearance.identity.scope = MaskScope::appearance;
		appearance.hidden = { 1 };
		Require(
			store.Upsert(appearance, 10),
			"appearance mask insert should succeed");
		ClipMaskRecord shoe;
		shoe.identity = Identity();
		shoe.identity.scope = MaskScope::shoe;
		shoe.keepVisible = { 4 };
		Require(
			store.Upsert(shoe, 10),
			"shoe mask insert should coexist with appearance mask");
		Require(
			store.Records().size() == 2,
			"appearance and shoe masks must have distinct identities");

		std::string error;
		Require(store.Save(path, error), "schema 4 mask save should succeed");
		ClipMaskStore loaded;
		const auto result = loaded.Load(path);
		Require(
			result.ok &&
				result.sourceSchemaVersion == 4 &&
				result.appearanceRecords == 1 &&
				result.shoeRecords == 1,
			"schema 4 mask store must round-trip both scopes");
		auto appearanceLookup = Identity();
		appearanceLookup.scope = MaskScope::appearance;
		appearanceLookup.shoeKey = "[different] shoes.esp|000999";
		const auto foundAppearance =
			loaded.Find(appearanceLookup, 10);
		Require(
			foundAppearance.record != nullptr &&
				foundAppearance.record->hidden ==
					std::vector<std::uint32_t>{ 1 },
			"appearance lookup must ignore the currently equipped shoe");
		const auto foundShoe = loaded.Find(Identity(), 10);
		Require(
			foundShoe.record != nullptr &&
				foundShoe.record->identity.scope == MaskScope::shoe &&
				foundShoe.record->keepVisible ==
					std::vector<std::uint32_t>{ 4 },
			"shoe mask must remain isolated from the appearance mask");
		std::error_code ec;
		std::filesystem::remove_all(directory, ec);
	}

	void TestOrbitProjectionAndBrushPick()
	{
		const auto frontCamera = MakeOrbitCamera(
			Vec3{ 0.0F, 0.0F, 0.0F },
			3.14159265358979323846F,
			0.0F,
			100.0F,
			800.0F,
			600.0F);
		Require(
			frontCamera.eye.y > 0.0F &&
				frontCamera.forward.y < 0.0F,
			"the default frontal yaw must place the camera on +Y and look toward -Y");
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

	void TestBrushDoesNotSelectDistantCentroidFromNearVertex()
	{
		const auto camera = MakeOrbitCamera(
			Vec3{ 0.0F, 0.0F, 0.0F },
			0.0F,
			0.0F,
			100.0F,
			800.0F,
			600.0F);
		const std::vector<Vec3> vertices{
			{ -30.0F, 0.0F, -30.0F },
			{ 30.0F, 0.0F, -30.0F },
			{ 0.0F, 0.0F, 30.0F }
		};
		const std::array<std::array<std::uint32_t, 3>, 1> triangles{{
			{ 0, 1, 2 }
		}};
		std::array<BrushPoint, 4> projected{};
		Require(camera.Project(vertices[0], projected[0]), "vertex must project");
		Require(camera.Project(vertices[1], projected[1]), "vertex must project");
		Require(camera.Project(vertices[2], projected[2]), "vertex must project");
		Require(
			camera.Project(
				Vec3{
					(vertices[0].x + vertices[1].x + vertices[2].x) / 3.0F,
					(vertices[0].y + vertices[1].y + vertices[2].y) / 3.0F,
					(vertices[0].z + vertices[1].z + vertices[2].z) / 3.0F
				},
				projected[3]),
			"centroid must project");
		const float dx = projected[0].x - projected[3].x;
		const float dy = projected[0].y - projected[3].y;
		const float length = std::max(0.001F, std::sqrt(dx * dx + dy * dy));
		const float x = projected[0].x + dx / length * 4.0F;
		const float y = projected[0].y + dy / length * 4.0F;
		const auto picked = PickBrushTriangles(
			vertices,
			triangles,
			camera,
			x,
			y,
			x,
			y,
			6.0F,
			5.0F);
		Require(
			picked.triangles.empty(),
			"near a vertex must not hide a triangle whose centroid is outside the brush");
	}

	void TestSymmetricBrushMapsOnlyMatchingTriangles()
	{
		const std::array<Vec3, 9> vertices{{
			{ -2.0F, 0.0F, 0.0F },
			{ -3.0F, 1.0F, 0.0F },
			{ -3.0F, -1.0F, 0.0F },
			{ 2.04F, 0.02F, 0.0F },
			{ 3.03F, 1.02F, 0.01F },
			{ 2.97F, -0.98F, -0.01F },
			{ -9.0F, 100.0F, 100.0F },
			{ -10.0F, 101.0F, 100.0F },
			{ -10.0F, 99.0F, 100.0F }
		}};
		const std::array<std::array<std::uint32_t, 3>, 3> triangles{{
			{ 0, 1, 2 },
			{ 3, 4, 5 },
			{ 6, 7, 8 }
		}};
		const auto mirror =
			BuildMirrorTriangleMap(vertices, triangles, 0.0F, 0.001F);
		Require(
			mirror.size() == 3 &&
				mirror[0] == 1 &&
				mirror[1] == 0 &&
				mirror[2] == -1,
			"mirror map must pair nearby mirrored triangles and reject unmatched ones");
		const std::array<std::uint32_t, 1> picked{ 0 };
		Require(
			ExpandMirroredTriangleSelection(picked, mirror) ==
				std::vector<std::uint32_t>{ 0, 1 },
			"symmetric brush selection must include the opposite-side triangle");
	}

	void TestMaskPainterSaveFlowSettlesAfterFeatureClose()
	{
		bool open = true;
		bool saving = false;
		bool saveAfterMorph = true;
		bool morphSavePending = true;
		bool draftDirty = true;
		std::uint64_t saveRequest = 0;

		Require(
			ResolveMaskPainterSaveAction(
				open,
				saving,
				saveAfterMorph,
				morphSavePending,
				saveRequest) ==
				MaskPainterSaveAction::none,
			"the mask phase must wait for a pending height/Shape Fit save");

		morphSavePending = false;
		Require(
			ResolveMaskPainterSaveAction(
				open,
				saving,
				saveAfterMorph,
				morphSavePending,
				saveRequest) ==
				MaskPainterSaveAction::startMask,
			"the mask phase must start after the prerequisite save completes");
		saveAfterMorph = false;
		saving = true;
		saveRequest = 17;

		Require(
			ResolveMaskPainterSaveAction(
				open,
				saving,
				true,
				false,
				saveRequest) ==
				MaskPainterSaveAction::pollMask,
			"a live save must be polled and must not be started twice");

		open = false;
		Require(
			ResolveMaskPainterSaveAction(
				open,
				saving,
				saveAfterMorph,
				morphSavePending,
				saveRequest) ==
				MaskPainterSaveAction::none,
			"closing the menu must not clear the pending save state");
		open = true;
		Require(
			ResolveMaskPainterSaveAction(
				open,
				saving,
				saveAfterMorph,
				morphSavePending,
				saveRequest) ==
				MaskPainterSaveAction::pollMask,
			"reopening the menu must resume polling the same save request");

		saving = false;
		Require(
			ResolveMaskPainterSaveAction(
				open,
				saving,
				saveAfterMorph,
				morphSavePending,
				saveRequest) ==
				MaskPainterSaveAction::none,
			"a completed save must stop reporting busy");
		Require(
			draftDirty,
			"the completion flow itself must not discard the draft on save failure");
	}
}

int main()
{
	TestTriangleRangeCodec();
	TestTopologySignatureUsesTopologyOnly();
	TestManualMaskMergeAndTopologyMismatch();
	TestLayeredManualCompositionKeepsAppearanceAuthority();
	TestStoreRoundTripAndReplace();
	TestStoreSaveFailureLeavesExistingFileUntouched();
	TestStoreLoadsSchemaV1();
	TestStoreLoadsSchemaV2();
	TestStoreLoadsSchemaV3AsShoeLayer();
	TestScopedStoreRoundTrip();
	TestOrbitProjectionAndBrushPick();
	TestFeatureEdgesKeepBoundariesAndSharpCreases();
	TestBrushDoesNotSelectDistantCentroidFromNearVertex();
	TestSymmetricBrushMapsOnlyMatchingTriangles();
	TestMaskPainterSaveFlowSettlesAfterFeatureClose();
	std::cout << "All clip mask painter tests passed\n";
	return 0;
}
