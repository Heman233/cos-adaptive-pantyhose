#pragma once

#include "UnknownShoeClipping/ClipPlanner.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CosAdaptive::Clipping
{
	enum class MaskScope : std::uint8_t
	{
		appearance,
		shoe
	};

	struct MaskIdentity
	{
		std::string profileId;
		std::string stockingKey;
		std::string shoeKey;
		std::string shapeName;
		std::uint64_t topology{};
		std::uint32_t subdivision{ 1 };
		MaskScope scope{ MaskScope::shoe };
	};

	struct ClipMaskRecord
	{
		MaskIdentity identity;
		std::vector<std::uint32_t> hidden;
		std::vector<std::uint32_t> keepVisible;
		std::vector<std::uint32_t> refinedParents;
	};

	struct ClipMaskLookup
	{
		const ClipMaskRecord* record{};
		bool topologyMismatch{ false };
	};

	struct ManualMaskMerge
	{
		std::vector<std::uint32_t> hiddenTriangles;
		std::size_t manualHidden{};
		std::size_t manualRestored{};
		bool stale{ false };
	};

	struct LayeredMaskComposition
	{
		std::vector<std::uint32_t> hiddenTriangles;
		std::size_t appearanceHidden{};
		std::size_t appearanceRestored{};
		std::size_t shoeHidden{};
		std::size_t shoeRestored{};
		bool shoeRestoreBlocked{ false };
	};

	struct ClipMaskLoadResult
	{
		bool ok{ true };
		bool usedBackup{ false };
		std::string message;
		std::uint32_t sourceSchemaVersion{};
		std::size_t legacyShoeRecords{};
		std::size_t appearanceRecords{};
		std::size_t shoeRecords{};
	};

	[[nodiscard]] std::string_view MaskScopeName(MaskScope a_scope) noexcept;
	[[nodiscard]] std::optional<MaskScope> ParseMaskScope(
		std::string_view a_name) noexcept;
	[[nodiscard]] std::string MaskBaseKey(
		const MaskIdentity& a_identity);
	[[nodiscard]] std::uint64_t TopologySignature(
		std::size_t a_vertexCount,
		std::span<const std::array<std::uint32_t, 3>> a_triangles) noexcept;
	[[nodiscard]] std::string EncodeTriangleRanges(
		std::span<const std::uint32_t> a_triangles);
	[[nodiscard]] std::vector<std::uint32_t> DecodeTriangleRanges(
		std::string_view a_text,
		std::size_t a_triangleCount);
	void NormalizeTriangleRanges(
		std::vector<std::uint32_t>& a_triangles,
		std::size_t a_triangleCount);

	class ClipMaskStore final
	{
	public:
		[[nodiscard]] ClipMaskLookup Find(
			const MaskIdentity& a_identity,
			std::size_t a_triangleCount) const;
		bool Upsert(ClipMaskRecord a_record, std::size_t a_triangleCount);
		bool Erase(const MaskIdentity& a_identity);
		[[nodiscard]] const std::vector<ClipMaskRecord>& Records() const noexcept
		{
			return records;
		}

		[[nodiscard]] ClipMaskLoadResult Load(
			const std::filesystem::path& a_path);
		[[nodiscard]] bool Save(
			const std::filesystem::path& a_path,
			std::string& a_error) const;

	private:
		std::vector<ClipMaskRecord> records;
	};

	[[nodiscard]] ManualMaskMerge MergeManualClipMask(
		std::size_t a_triangleCount,
		std::span<const std::uint32_t> a_autoHidden,
		const ClipMaskLookup& a_manual);
	[[nodiscard]] LayeredMaskComposition ComposeManualClipMasks(
		std::size_t a_triangleCount,
		std::span<const std::uint32_t> a_appearanceHidden,
		std::span<const std::uint32_t> a_appearanceKeepVisible,
		std::span<const std::uint32_t> a_shoeHidden,
		std::span<const std::uint32_t> a_shoeKeepVisible);
}
