#include "UnknownShoeClipping/ClipMaskStore.h"

#include "JsonSupport.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <system_error>

#ifdef _WIN32
#	include <Windows.h>
#endif

namespace CosAdaptive::Clipping
{
	namespace
	{
		constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
		constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

		void Mix(std::uint64_t& a_hash, const std::uint64_t a_value) noexcept
		{
			a_hash ^= a_value;
			a_hash *= kFnvPrime;
		}

		[[nodiscard]] std::string Fold(std::string_view a_value)
		{
			std::string result{a_value};
			std::ranges::transform(
				result,
				result.begin(),
				[](const unsigned char a_character) {
					return static_cast<char>(std::tolower(a_character));
				});
			return result;
		}

		[[nodiscard]] std::optional<std::uint32_t> ParseUint32(
			const std::string_view a_text)
		{
			std::uint32_t value{};
			const auto* begin = a_text.data();
			const auto* end = begin + a_text.size();
			const auto [ptr, ec] = std::from_chars(begin, end, value);
			if (ec != std::errc{} || ptr != end)
			{
				return std::nullopt;
			}
			return value;
		}

		[[nodiscard]] std::optional<std::uint64_t> ParseHexUint64(
			const std::string_view a_text)
		{
			std::uint64_t value{};
			const auto* begin = a_text.data();
			const auto* end = begin + a_text.size();
			const auto [ptr, ec] = std::from_chars(begin, end, value, 16);
			if (ec != std::errc{} || ptr != end)
			{
				return std::nullopt;
			}
			return value;
		}

		[[nodiscard]] bool WriteTextAtomic(
			const std::filesystem::path& a_path,
			const std::string_view a_content,
			std::string& a_error)
		{
			std::error_code ec;
			std::filesystem::create_directories(a_path.parent_path(), ec);
			if (ec)
			{
				a_error = std::format(
					"could not create directory: {}",
					ec.message());
				return false;
			}
			const auto temporary =
				std::filesystem::path{a_path.string() + ".tmp"};
			{
				std::ofstream output{
					temporary,
					std::ios::binary | std::ios::trunc
				};
				if (!output)
				{
					a_error = "could not open temporary mask store";
					return false;
				}
				output.write(
					a_content.data(),
					static_cast<std::streamsize>(a_content.size()));
				output.flush();
				if (!output)
				{
					a_error = "could not fully write temporary mask store";
					std::filesystem::remove(temporary, ec);
					return false;
				}
			}
#ifdef _WIN32
			if (std::filesystem::exists(a_path, ec) && !ec)
			{
				const auto backup =
					std::filesystem::path{a_path.string() + ".bak"};
				if (!::CopyFileW(
						a_path.c_str(),
						backup.c_str(),
						FALSE) &&
					::GetLastError() != ERROR_FILE_NOT_FOUND)
				{
					a_error = "could not back up existing mask store";
					std::filesystem::remove(temporary, ec);
					return false;
				}
			}
			if (!::MoveFileExW(
					temporary.c_str(),
					a_path.c_str(),
					MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
			{
				a_error = std::format(
					"atomic replace failed (Win32={})",
					::GetLastError());
				std::filesystem::remove(temporary, ec);
				return false;
			}
#else
			std::filesystem::rename(temporary, a_path, ec);
			if (ec)
			{
				a_error = ec.message();
				return false;
			}
#endif
			return true;
		}

		[[nodiscard]] std::vector<ClipMaskRecord> ParseRecords(
			const nlohmann::json& a_root,
			const std::uint32_t a_schemaVersion)
		{
			std::vector<ClipMaskRecord> result;
			const auto masks = a_root.find("masks");
			if (masks == a_root.end() || !masks->is_array())
			{
				return result;
			}
			for (const auto& item : *masks)
			{
				if (!item.is_object())
				{
					continue;
				}
				ClipMaskRecord record;
				record.identity.profileId =
					JsonSupport::StringOr(item, "profileId");
				record.identity.stockingKey =
					JsonSupport::StringOr(item, "stockingKey");
				record.identity.shoeKey =
					JsonSupport::StringOr(item, "shoeKey");
				record.identity.shapeName =
					JsonSupport::StringOr(item, "shapeName");
				record.identity.subdivision =
					static_cast<std::uint32_t>(
						JsonSupport::IntOr(
							item,
							"subdivision",
							1));
				record.identity.scope = MaskScope::shoe;
				if (a_schemaVersion >= 4U)
				{
					const auto scope = item.find("scope");
					if (scope == item.end() ||
					    !scope->is_string())
					{
						continue;
					}
					const auto parsedScope =
						ParseMaskScope(scope->get<std::string>());
					if (!parsedScope.has_value())
					{
						continue;
					}
					record.identity.scope = *parsedScope;
					if (*parsedScope == MaskScope::shoe &&
					    record.identity.shoeKey.empty())
					{
						continue;
					}
					if (*parsedScope == MaskScope::appearance)
					{
						record.identity.shoeKey.clear();
					}
				}
				if (record.identity.subdivision != 1U &&
				    record.identity.subdivision != 2U)
				{
					continue;
				}
				const auto topologyText =
					JsonSupport::StringOr(item, "topology");
				if (const auto parsed = ParseHexUint64(topologyText);
					parsed.has_value())
				{
					record.identity.topology = *parsed;
				}
				else
				{
					continue;
				}
				record.hidden = DecodeTriangleRanges(
					JsonSupport::StringOr(item, "hidden"),
					std::numeric_limits<std::size_t>::max());
				record.keepVisible = DecodeTriangleRanges(
					JsonSupport::StringOr(item, "keepVisible"),
					std::numeric_limits<std::size_t>::max());
				record.refinedParents = DecodeTriangleRanges(
					JsonSupport::StringOr(item, "refinedParents"),
					std::numeric_limits<std::size_t>::max());
				NormalizeTriangleRanges(
					record.hidden,
					std::numeric_limits<std::size_t>::max());
				NormalizeTriangleRanges(
					record.keepVisible,
					std::numeric_limits<std::size_t>::max());
				NormalizeTriangleRanges(
					record.refinedParents,
					std::numeric_limits<std::size_t>::max());
				if (record.hidden.empty() &&
				    record.keepVisible.empty())
				{
					continue;
				}
				result.push_back(std::move(record));
			}
			return result;
		}
	}

	std::string_view MaskScopeName(const MaskScope a_scope) noexcept
	{
		switch (a_scope)
		{
			case MaskScope::appearance:
				return "appearance";
			case MaskScope::shoe:
				return "shoe";
			default:
				return "shoe";
		}
	}

	std::optional<MaskScope> ParseMaskScope(
		const std::string_view a_name) noexcept
	{
		if (a_name == "appearance")
		{
			return MaskScope::appearance;
		}
		if (a_name == "shoe")
		{
			return MaskScope::shoe;
		}
		return std::nullopt;
	}

	std::string MaskBaseKey(const MaskIdentity& a_identity)
	{
		if (a_identity.scope == MaskScope::appearance)
		{
			return std::format(
				"{}|{}|appearance|{}",
				Fold(a_identity.profileId),
				Fold(a_identity.stockingKey),
				Fold(a_identity.shapeName));
		}
		return std::format(
			"{}|{}|shoe|{}|{}",
			Fold(a_identity.profileId),
			Fold(a_identity.stockingKey),
			Fold(a_identity.shoeKey),
			Fold(a_identity.shapeName));
	}

	std::uint64_t TopologySignature(
		const std::size_t a_vertexCount,
		const std::span<const std::array<std::uint32_t, 3>> a_triangles) noexcept
	{
		auto hash = kFnvOffset;
		Mix(hash, a_vertexCount);
		Mix(hash, a_triangles.size());
		for (const auto& triangle : a_triangles)
		{
			Mix(hash, triangle[0]);
			Mix(hash, triangle[1]);
			Mix(hash, triangle[2]);
		}
		return hash;
	}

	std::string EncodeTriangleRanges(
		const std::span<const std::uint32_t> a_triangles)
	{
		if (a_triangles.empty())
		{
			return {};
		}
		std::vector<std::uint32_t> sorted{
			a_triangles.begin(),
			a_triangles.end()
		};
		std::ranges::sort(sorted);
		sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
		std::string result;
		for (std::size_t index = 0; index < sorted.size();)
		{
			auto end = index;
			while (end + 1 < sorted.size() &&
			       sorted[end + 1] == sorted[end] + 1)
			{
				++end;
			}
			if (!result.empty())
			{
				result += ',';
			}
			result += std::to_string(sorted[index]);
			if (end > index)
			{
				result += '-';
				result += std::to_string(sorted[end]);
			}
			index = end + 1;
		}
		return result;
	}

	std::vector<std::uint32_t> DecodeTriangleRanges(
		const std::string_view a_text,
		const std::size_t a_triangleCount)
	{
		std::vector<std::uint32_t> result;
		std::size_t start = 0;
		while (start < a_text.size())
		{
			auto comma = a_text.find(',', start);
			if (comma == std::string_view::npos)
			{
				comma = a_text.size();
			}
			const auto token = a_text.substr(start, comma - start);
			const auto dash = token.find('-');
			if (dash == std::string_view::npos)
			{
				if (const auto value = ParseUint32(token);
					value.has_value() &&
					*value < a_triangleCount)
				{
					result.push_back(*value);
				}
			}
			else
			{
				const auto low = ParseUint32(token.substr(0, dash));
				const auto high = ParseUint32(token.substr(dash + 1));
				if (low.has_value() && high.has_value() &&
				    *low <= *high && *low < a_triangleCount)
				{
					const auto boundedHigh = std::min<std::uint64_t>(
						*high,
						a_triangleCount ==
								std::numeric_limits<std::size_t>::max() ?
							*high :
							a_triangleCount - 1U);
					if (boundedHigh - *low > 1'000'000U)
					{
						start = comma == a_text.size() ? comma : comma + 1;
						continue;
					}
					for (auto value = *low;
					     value <= boundedHigh;
					     ++value)
					{
						result.push_back(value);
						if (value == std::numeric_limits<std::uint32_t>::max())
						{
							break;
						}
					}
				}
			}
			start = comma == a_text.size() ? comma : comma + 1;
		}
		NormalizeTriangleRanges(result, a_triangleCount);
		return result;
	}

	void NormalizeTriangleRanges(
		std::vector<std::uint32_t>& a_triangles,
		const std::size_t a_triangleCount)
	{
		if (a_triangleCount != std::numeric_limits<std::size_t>::max())
		{
			std::erase_if(
				a_triangles,
				[a_triangleCount](const std::uint32_t a_value) {
					return a_value >= a_triangleCount;
				});
		}
		std::ranges::sort(a_triangles);
		a_triangles.erase(
			std::unique(a_triangles.begin(), a_triangles.end()),
			a_triangles.end());
	}

	ClipMaskLookup ClipMaskStore::Find(
		const MaskIdentity& a_identity,
		const std::size_t a_triangleCount) const
	{
		(void)a_triangleCount;
		const auto key = MaskBaseKey(a_identity);
		for (const auto& record : records)
		{
			if (MaskBaseKey(record.identity) != key)
			{
				continue;
			}
			return {
				.record = &record,
				.topologyMismatch =
					record.identity.topology != a_identity.topology
			};
		}
		return {};
	}

	bool ClipMaskStore::Upsert(
		ClipMaskRecord a_record,
		const std::size_t a_triangleCount)
	{
		NormalizeTriangleRanges(a_record.hidden, a_triangleCount);
		NormalizeTriangleRanges(a_record.keepVisible, a_triangleCount);
		NormalizeTriangleRanges(a_record.refinedParents, a_triangleCount);
		std::vector<std::uint32_t> overlap;
		std::ranges::set_intersection(
			a_record.hidden,
			a_record.keepVisible,
			std::back_inserter(overlap));
		for (const auto triangle : overlap)
		{
			std::erase(a_record.hidden, triangle);
		}
		const auto key = MaskBaseKey(a_record.identity);
		auto found = std::ranges::find_if(
			records,
			[&key](const ClipMaskRecord& a_recordValue) {
				return MaskBaseKey(a_recordValue.identity) == key;
			});
		if (a_record.hidden.empty() && a_record.keepVisible.empty())
		{
			if (found == records.end())
			{
				return false;
			}
			records.erase(found);
			return true;
		}
		if (found == records.end())
		{
			records.push_back(std::move(a_record));
		}
		else
		{
			*found = std::move(a_record);
		}
		std::ranges::sort(records, [](const auto& a_left, const auto& a_right) {
			return MaskBaseKey(a_left.identity) <
			       MaskBaseKey(a_right.identity);
		});
		return true;
	}

	bool ClipMaskStore::Erase(const MaskIdentity& a_identity)
	{
		const auto key = MaskBaseKey(a_identity);
		return std::erase_if(
				   records,
				   [&key](const ClipMaskRecord& a_record) {
					   return MaskBaseKey(a_record.identity) == key;
				   }) != 0;
	}

	ClipMaskLoadResult ClipMaskStore::Load(
		const std::filesystem::path& a_path)
	{
		records.clear();
		std::error_code ec;
		const auto backup =
			std::filesystem::path{a_path.string() + ".bak"};
		if (!std::filesystem::exists(a_path, ec) &&
		    !std::filesystem::exists(backup, ec))
		{
			return {};
		}
		const auto loaded =
			JsonSupport::LoadFileWithBackup(a_path, backup);
		if (loaded.status ==
		    JsonSupport::FileLoadResult::Status::kFailed)
		{
			return {
				.ok = false,
				.message = std::format(
					"mask store unreadable: {}; backup: {}",
					loaded.primaryError,
					loaded.backupError)
			};
		}
		if (!loaded.value.is_object())
		{
			return {
				.ok = false,
				.message = "unsupported clipping mask schemaVersion"
			};
		}
		const auto schemaVersion =
			JsonSupport::IntOr(
				loaded.value,
				"schemaVersion",
				0);
		if (schemaVersion != 1 && schemaVersion != 2 &&
		    schemaVersion != 3 && schemaVersion != 4)
		{
			return {
				.ok = false,
				.message = "unsupported clipping mask schemaVersion"
			};
		}
		std::size_t legacyShoeRecords = 0;
		std::size_t appearanceRecords = 0;
		std::size_t shoeRecords = 0;
		for (auto& record : ParseRecords(loaded.value, schemaVersion))
		{
			if (schemaVersion <= 2)
			{
				if (schemaVersion == 1)
				{
					record.identity.subdivision = 1;
				}
				record.refinedParents.clear();
			}
			if (record.identity.scope == MaskScope::appearance)
			{
				++appearanceRecords;
			}
			else
			{
				++shoeRecords;
				if (schemaVersion < 4)
				{
					++legacyShoeRecords;
				}
			}
			Upsert(
				std::move(record),
				std::numeric_limits<std::size_t>::max());
		}
		const bool usedBackup =
			loaded.status ==
			JsonSupport::FileLoadResult::Status::kBackupLoaded;
		return {
			.ok = true,
			.usedBackup = usedBackup,
			.message = usedBackup ?
				"primary mask store was corrupt; loaded backup" :
				std::string{},
			.sourceSchemaVersion =
				static_cast<std::uint32_t>(schemaVersion),
			.legacyShoeRecords = legacyShoeRecords,
			.appearanceRecords = appearanceRecords,
			.shoeRecords = shoeRecords
		};
	}

	bool ClipMaskStore::Save(
		const std::filesystem::path& a_path,
		std::string& a_error) const
	{
		nlohmann::json masks = nlohmann::json::array();
		for (const auto& record : records)
		{
			masks.push_back({
				{ "scope", MaskScopeName(record.identity.scope) },
				{ "profileId", record.identity.profileId },
				{ "stockingKey", record.identity.stockingKey },
				{
					"shoeKey",
					record.identity.scope == MaskScope::shoe ?
						record.identity.shoeKey :
						std::string{}
				},
				{ "shapeName", record.identity.shapeName },
				{ "subdivision", record.identity.subdivision },
				{
					"topology",
					std::format(
						"{:016X}",
						record.identity.topology)
				},
				{ "hidden", EncodeTriangleRanges(record.hidden) },
				{
					"keepVisible",
					EncodeTriangleRanges(record.keepVisible)
				},
				{
					"refinedParents",
					EncodeTriangleRanges(record.refinedParents)
				}
			});
		}
		const nlohmann::json root{
			{ "schemaVersion", 4 },
			{ "masks", std::move(masks) }
		};
		std::string output = root.dump(2);
		output += '\n';
		return WriteTextAtomic(a_path, output, a_error);
	}

	ManualMaskMerge MergeManualClipMask(
		const std::size_t a_triangleCount,
		const std::span<const std::uint32_t> a_autoHidden,
		const ClipMaskLookup& a_manual)
	{
		ManualMaskMerge result;
		result.stale =
			a_manual.topologyMismatch &&
			a_manual.record != nullptr;
		std::vector<std::uint8_t> hidden(a_triangleCount, 0);
		for (const auto triangle : a_autoHidden)
		{
			if (triangle < hidden.size())
			{
				hidden[triangle] = 1;
			}
		}
		if (a_manual.record != nullptr &&
		    !a_manual.topologyMismatch)
		{
			for (const auto triangle : a_manual.record->hidden)
			{
				if (triangle < hidden.size())
				{
					hidden[triangle] = 1;
					++result.manualHidden;
				}
			}
			for (const auto triangle : a_manual.record->keepVisible)
			{
				if (triangle < hidden.size())
				{
					if (hidden[triangle])
					{
						++result.manualRestored;
					}
					hidden[triangle] = 0;
				}
			}
		}
		for (std::size_t triangle = 0; triangle < hidden.size(); ++triangle)
		{
			if (hidden[triangle])
			{
				result.hiddenTriangles.push_back(
					static_cast<std::uint32_t>(triangle));
			}
		}
		return result;
	}

	LayeredMaskComposition ComposeManualClipMasks(
		const std::size_t a_triangleCount,
		const std::span<const std::uint32_t> a_appearanceHidden,
		const std::span<const std::uint32_t> a_appearanceKeepVisible,
		const std::span<const std::uint32_t> a_shoeHidden,
		const std::span<const std::uint32_t> a_shoeKeepVisible)
	{
		LayeredMaskComposition result;
		if (a_triangleCount == 0)
		{
			return result;
		}
		std::vector<std::uint8_t> hidden(a_triangleCount, 0);
		std::vector<std::uint8_t> appearanceHidden(a_triangleCount, 0);
		std::vector<std::uint8_t> appearanceProtected(a_triangleCount, 0);
		for (const auto triangle : a_appearanceHidden)
		{
			if (triangle < hidden.size())
			{
				hidden[triangle] = 1;
				appearanceHidden[triangle] = 1;
				++result.appearanceHidden;
			}
		}
		for (const auto triangle : a_appearanceKeepVisible)
		{
			if (triangle < hidden.size())
			{
				hidden[triangle] = 0;
				appearanceProtected[triangle] = 1;
				++result.appearanceRestored;
			}
		}
		for (const auto triangle : a_shoeHidden)
		{
			if (triangle < hidden.size())
			{
				if (!appearanceProtected[triangle])
				{
					hidden[triangle] = 1;
				}
				++result.shoeHidden;
			}
		}
		for (const auto triangle : a_shoeKeepVisible)
		{
			if (triangle < hidden.size())
			{
				if (appearanceHidden[triangle] ||
				    appearanceProtected[triangle])
				{
					result.shoeRestoreBlocked = true;
				}
				else
				{
					hidden[triangle] = 0;
				}
				++result.shoeRestored;
			}
		}
		for (std::size_t triangle = 0;
		     triangle < hidden.size();
		     ++triangle)
		{
			if (hidden[triangle])
			{
				result.hiddenTriangles.push_back(
					static_cast<std::uint32_t>(triangle));
			}
		}
		return result;
	}
}
