#pragma once

#include "UnknownShoeClipping/ClipPlanner.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace CosAdaptive::Clipping::VertexCodec
{
	[[nodiscard]] inline std::uint16_t FloatToHalf(
		const float a_value) noexcept
	{
		std::uint32_t bits{};
		std::memcpy(&bits, &a_value, sizeof(bits));
		const std::uint16_t sign =
			static_cast<std::uint16_t>((bits >> 16U) & 0x8000U);
		const std::uint32_t exponent = (bits >> 23U) & 0xFFU;
		std::uint32_t mantissa = bits & 0x007FFFFFU;
		if (exponent == 0xFFU)
		{
			const std::uint16_t payload =
				mantissa == 0 ? 0 : 0x0200U;
			return static_cast<std::uint16_t>(
				sign | 0x7C00U | payload);
		}
		const int halfExponent =
			static_cast<int>(exponent) - 127 + 15;
		if (halfExponent >= 0x1F)
		{
			return static_cast<std::uint16_t>(sign | 0x7C00U);
		}
		if (halfExponent <= 0)
		{
			if (halfExponent < -10)
			{
				return sign;
			}
			mantissa |= 0x00800000U;
			const std::uint32_t shift =
				static_cast<std::uint32_t>(14 - halfExponent);
			std::uint32_t result = mantissa >> shift;
			const std::uint32_t remainder =
				mantissa & ((1U << shift) - 1U);
			const std::uint32_t halfway = 1U << (shift - 1U);
			if (remainder > halfway ||
			    (remainder == halfway && (result & 1U) != 0))
			{
				++result;
			}
			return static_cast<std::uint16_t>(sign | result);
		}
		std::uint32_t result = mantissa >> 13U;
		const std::uint32_t remainder = mantissa & 0x1FFFU;
		if (remainder > 0x1000U ||
		    (remainder == 0x1000U && (result & 1U) != 0))
		{
			++result;
			if (result == 0x0400U)
			{
				result = 0;
				if (halfExponent + 1 >= 0x1F)
				{
					return static_cast<std::uint16_t>(sign | 0x7C00U);
				}
				return static_cast<std::uint16_t>(
					sign |
					(static_cast<std::uint32_t>(halfExponent + 1) << 10U));
			}
		}
		return static_cast<std::uint16_t>(
			sign |
			(static_cast<std::uint32_t>(halfExponent) << 10U) |
			result);
	}

	[[nodiscard]] inline float HalfToFloat(
		const std::uint16_t a_value) noexcept
	{
		const auto sign =
			(static_cast<std::uint32_t>(a_value) & 0x8000U) << 16U;
		auto exponent = (a_value >> 10U) & 0x1FU;
		auto mantissa = static_cast<std::uint32_t>(a_value & 0x03FFU);
		std::uint32_t bits{};
		if (exponent == 0)
		{
			if (mantissa == 0)
			{
				bits = sign;
			}
			else
			{
				exponent = 1;
				while ((mantissa & 0x0400U) == 0)
				{
					mantissa <<= 1U;
					--exponent;
				}
				mantissa &= 0x03FFU;
				bits = sign |
				       ((static_cast<std::uint32_t>(exponent) + 112U) << 23U) |
				       (mantissa << 13U);
			}
		}
		else if (exponent == 0x1FU)
		{
			bits = sign | 0x7F800000U | (mantissa << 13U);
		}
		else
		{
			bits = sign |
			       ((static_cast<std::uint32_t>(exponent) + 112U) << 23U) |
			       (mantissa << 13U);
		}
		float result{};
		std::memcpy(&result, &bits, sizeof(result));
		return result;
	}

	[[nodiscard]] inline std::vector<Vec3> DecodePositions(
		const std::uint8_t* a_raw,
		const std::uint32_t a_vertexCount,
		const std::uint32_t a_stride,
		const bool a_fullPrecision)
	{
		std::vector<Vec3> result;
		result.reserve(a_vertexCount);
		for (std::uint32_t index = 0; index < a_vertexCount; ++index)
		{
			const auto* source =
				a_raw + static_cast<std::size_t>(index) * a_stride;
			if (a_fullPrecision)
			{
				float values[3]{};
				std::memcpy(values, source, sizeof(values));
				result.push_back({ values[0], values[1], values[2] });
			}
			else
			{
				std::uint16_t values[3]{};
				std::memcpy(values, source, sizeof(values));
				result.push_back({
					HalfToFloat(values[0]),
					HalfToFloat(values[1]),
					HalfToFloat(values[2])
				});
			}
		}
		return result;
	}

	[[nodiscard]] inline bool EncodeAndVerifyPositions(
		std::uint8_t* a_raw,
		const std::span<const Vec3> a_vertices,
		const std::uint32_t a_vertexCount,
		const std::uint32_t a_stride,
		const bool a_fullPrecision)
	{
		if (a_raw == nullptr ||
		    a_vertexCount != a_vertices.size() ||
		    a_stride < (a_fullPrecision ? 12U : 6U))
		{
			return false;
		}
		for (std::uint32_t index = 0; index < a_vertexCount; ++index)
		{
			auto* destination =
				a_raw + static_cast<std::size_t>(index) * a_stride;
			const auto& vertex = a_vertices[index];
			if (!std::isfinite(vertex.x) ||
			    !std::isfinite(vertex.y) ||
			    !std::isfinite(vertex.z))
			{
				return false;
			}
			if (a_fullPrecision)
			{
				const float values[3]{
					vertex.x,
					vertex.y,
					vertex.z
				};
				std::memcpy(destination, values, sizeof(values));
			}
			else
			{
				const std::uint16_t values[3]{
					FloatToHalf(vertex.x),
					FloatToHalf(vertex.y),
					FloatToHalf(vertex.z)
				};
				std::memcpy(destination, values, sizeof(values));
			}
		}
		const auto decoded = DecodePositions(
			a_raw,
			a_vertexCount,
			a_stride,
			a_fullPrecision);
		const float tolerance = a_fullPrecision ? 1.0e-4F : 0.02F;
		for (std::size_t index = 0; index < decoded.size(); ++index)
		{
			if (std::abs(decoded[index].x - a_vertices[index].x) > tolerance ||
			    std::abs(decoded[index].y - a_vertices[index].y) > tolerance ||
			    std::abs(decoded[index].z - a_vertices[index].z) > tolerance)
			{
				return false;
			}
		}
		return true;
	}
}
