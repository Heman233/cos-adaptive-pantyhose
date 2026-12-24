#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace CosAdaptive::Clipping
{
	enum class SurfaceCurveVersion : std::uint32_t
	{
		legacy = 1,
		bounded = 2
	};

	[[nodiscard]] constexpr auto ClampOverflowStrength(const int a_strength) noexcept -> int
	{
		return std::clamp(a_strength, 0, 100);
	}

	[[nodiscard]] constexpr auto SurfaceOverflowDistance(
		const int a_strength,
		const SurfaceCurveVersion a_version) noexcept -> float
	{
		const auto strength = ClampOverflowStrength(a_strength);
		if (strength == 0)
		{
			return 0.0F;
		}
		if (a_version == SurfaceCurveVersion::legacy)
		{
			return 2.5F * static_cast<float>(strength) / 50.0F;
		}
		if (strength == 1)
		{
			return 0.0F;
		}

		struct Node
		{
			int strength;
			float distance;
		};
		constexpr std::array kNodes{
			Node{ 1, 0.0F },
			Node{ 10, 0.25F },
			Node{ 25, 0.50F },
			Node{ 50, 1.00F },
			Node{ 75, 1.75F },
			Node{ 100, 2.50F }
		};
		for (std::size_t index = 1; index < kNodes.size(); ++index)
		{
			if (strength > kNodes[index].strength)
			{
				continue;
			}
			const auto& low = kNodes[index - 1];
			const auto& high = kNodes[index];
			const auto fraction =
				static_cast<float>(strength - low.strength) /
				static_cast<float>(high.strength - low.strength);
			return low.distance +
			       (high.distance - low.distance) * fraction;
		}
		return kNodes.back().distance;
	}

	[[nodiscard]] constexpr auto SurfaceOverflowRings(
		const int a_strength,
		const SurfaceCurveVersion a_version) noexcept -> std::uint32_t
	{
		const auto strength = ClampOverflowStrength(a_strength);
		if (strength == 0)
		{
			return 0;
		}
		if (a_version == SurfaceCurveVersion::legacy)
		{
			return 2;
		}
		return strength > 1 ? 2U : 0U;
	}

	[[nodiscard]] constexpr auto ToeOverflowDistance(const int a_strength) noexcept -> float
	{
		return 2.5F *
		       static_cast<float>(ClampOverflowStrength(a_strength)) /
		       50.0F;
	}

	[[nodiscard]] constexpr auto ToeOverflowRings(const int a_strength) noexcept -> std::uint32_t
	{
		const auto strength = static_cast<std::uint32_t>(
			ClampOverflowStrength(a_strength));
		return (12U * strength + 25U) / 50U;
	}
}
