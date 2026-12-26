#pragma once

#include "UnknownShoeClipping/ClipPlanner.h"

#include <algorithm>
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

	[[nodiscard]] inline Vec3 NormalizeVector(
		const Vec3 a_value) noexcept
	{
		const float length = std::sqrt(
			a_value.x * a_value.x +
			a_value.y * a_value.y +
			a_value.z * a_value.z);
		if (!std::isfinite(length) || length <= 1.0e-8F)
		{
			return {};
		}
		return {
			a_value.x / length,
			a_value.y / length,
			a_value.z / length
		};
	}

	[[nodiscard]] inline Vec3 DecodePackedDirection(
		const std::uint8_t* a_source) noexcept
	{
		const auto decode = [](const std::uint8_t a_value) {
			return static_cast<float>(
					   static_cast<std::int8_t>(a_value)) /
			       127.0F;
		};
		return NormalizeVector({
			decode(a_source[0]),
			decode(a_source[1]),
			decode(a_source[2])
		});
	}

	inline void EncodePackedDirection(
		std::uint8_t* a_destination,
		const Vec3 a_value) noexcept
	{
		const auto encode = [](const float a_component) {
			const auto value = static_cast<std::int8_t>(
				std::lround(
					std::clamp(a_component, -1.0F, 1.0F) *
					127.0F));
			return static_cast<std::uint8_t>(value);
		};
		a_destination[0] = encode(a_value.x);
		a_destination[1] = encode(a_value.y);
		a_destination[2] = encode(a_value.z);
	}

	[[nodiscard]] inline bool EncodeAndVerifyShadingAttributes(
		std::uint8_t* a_raw,
		const std::span<const Vec3> a_normals,
		const std::uint32_t a_vertexCount,
		const std::uint32_t a_stride,
		const std::uint32_t a_normalOffset,
		const bool a_hasTangent,
		const std::uint32_t a_tangentOffset,
		const std::span<const std::uint8_t> a_updateMask = {})
	{
		if (a_raw == nullptr ||
		    a_vertexCount != a_normals.size() ||
		    a_normalOffset + 4U > a_stride ||
		    (a_hasTangent &&
		     a_tangentOffset + 4U > a_stride) ||
		    (!a_updateMask.empty() &&
		     a_updateMask.size() != a_vertexCount))
		{
			return false;
		}
		for (std::uint32_t index = 0;
		     index < a_vertexCount;
		     ++index)
		{
			if (!a_updateMask.empty() &&
			    a_updateMask[index] == 0)
			{
				continue;
			}
			auto* destination =
				a_raw + static_cast<std::size_t>(index) * a_stride;
			const auto normal = NormalizeVector(a_normals[index]);
			if (normal.x == 0.0F && normal.y == 0.0F &&
			    normal.z == 0.0F)
			{
				return false;
			}
			Vec3 tangent{};
			if (a_hasTangent)
			{
				tangent = DecodePackedDirection(
					destination + a_tangentOffset);
				const float dot =
					tangent.x * normal.x +
					tangent.y * normal.y +
					tangent.z * normal.z;
				tangent = NormalizeVector({
					tangent.x - normal.x * dot,
					tangent.y - normal.y * dot,
					tangent.z - normal.z * dot
				});
				if (tangent.x == 0.0F &&
				    tangent.y == 0.0F &&
				    tangent.z == 0.0F)
				{
					const Vec3 basis =
						std::abs(normal.z) < 0.9F ?
						Vec3{ 0.0F, 0.0F, 1.0F } :
						Vec3{ 1.0F, 0.0F, 0.0F };
					tangent = NormalizeVector({
						normal.y * basis.z -
							normal.z * basis.y,
						normal.z * basis.x -
							normal.x * basis.z,
						normal.x * basis.y -
							normal.y * basis.x
					});
				}
			}
			EncodePackedDirection(
				destination + a_normalOffset,
				normal);
			if (a_hasTangent)
			{
				EncodePackedDirection(
					destination + a_tangentOffset,
					tangent);
			}
		}
		for (std::uint32_t index = 0;
		     index < a_vertexCount;
		     ++index)
		{
			if (!a_updateMask.empty() &&
			    a_updateMask[index] == 0)
			{
				continue;
			}
			const auto* source =
				a_raw + static_cast<std::size_t>(index) * a_stride;
			const auto decodedNormal = DecodePackedDirection(
				source + a_normalOffset);
			if (decodedNormal.x * a_normals[index].x +
				    decodedNormal.y * a_normals[index].y +
				    decodedNormal.z * a_normals[index].z <=
			    0.8F)
			{
				return false;
			}
			if (a_hasTangent)
			{
				const auto decodedTangent =
					DecodePackedDirection(
						source + a_tangentOffset);
				const float alignment =
					decodedTangent.x * decodedNormal.x +
					decodedTangent.y * decodedNormal.y +
					decodedTangent.z * decodedNormal.z;
				if (std::abs(alignment) > 0.08F)
				{
					return false;
				}
			}
		}
		return true;
	}
}
