#pragma once

#include <cstdint>

namespace CosAdaptive::Clipping
{
	enum class MaskPainterSaveAction : std::uint8_t
	{
		none,
		startMask,
		pollMask
	};

	[[nodiscard]] constexpr auto ResolveMaskPainterSaveAction(
		const bool a_open,
		const bool a_saving,
		const bool a_saveAfterMorph,
		const bool a_morphSavePending,
		const std::uint64_t a_saveRequest) noexcept
		-> MaskPainterSaveAction
	{
		if (!a_open)
		{
			return MaskPainterSaveAction::none;
		}
		if (a_saving)
		{
			return a_saveRequest != 0 ?
			           MaskPainterSaveAction::pollMask :
			           MaskPainterSaveAction::none;
		}
		if (a_saveAfterMorph &&
		    !a_morphSavePending)
		{
			return MaskPainterSaveAction::startMask;
		}
		return MaskPainterSaveAction::none;
	}
}
