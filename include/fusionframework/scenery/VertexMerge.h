#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>

// Fallout 4 packed-vertex rewriting for combined shapes. A source vertex is
// moved into the combined shape's space and widened to full-precision
// positions -- the same descriptor change CK makes (group.rs
// `combined_descriptor`), derived here from the layout rule instead of a table.
namespace fusionframework::scenery
{
	namespace vertex
	{
		inline constexpr std::uint64_t kFlagVertex = 1u << 0;
		inline constexpr std::uint64_t kFlagUV = 1u << 1;
		inline constexpr std::uint64_t kFlagUV2 = 1u << 2;
		inline constexpr std::uint64_t kFlagNormal = 1u << 3;
		inline constexpr std::uint64_t kFlagTangent = 1u << 4;
		inline constexpr std::uint64_t kFlagColors = 1u << 5;
		inline constexpr std::uint64_t kFlagFullPrecision = 1u << 10;
		inline constexpr std::uint64_t kSupportedFlags =
			kFlagVertex | kFlagUV | kFlagUV2 | kFlagNormal | kFlagTangent | kFlagColors | kFlagFullPrecision;

		[[nodiscard]] constexpr std::uint64_t Flags(std::uint64_t a_desc) noexcept { return a_desc >> 44; }
		[[nodiscard]] constexpr std::uint32_t Stride(std::uint64_t a_desc) noexcept
		{
			return static_cast<std::uint32_t>(a_desc & 0xF) * 4;
		}
		// Attribute 0 position, 1 uv, 2 uv2, 3 normal, 4 tangent, 5 colour.
		[[nodiscard]] constexpr std::uint32_t Offset(std::uint64_t a_desc, std::uint32_t a_attribute) noexcept
		{
			return static_cast<std::uint32_t>((a_desc >> (4 * a_attribute + 4)) & 0xF) * 4;
		}
	}

	// p' = rotation * (scale * p) + translation, rotation[row][column].
	struct Affine
	{
		std::array<std::array<float, 3>, 3> rotation{ { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
		std::array<float, 3> translation{};
		float scale = 1.0f;
	};

	[[nodiscard]] Affine Compose(const Affine& a_outer, const Affine& a_inner) noexcept;
	[[nodiscard]] Affine Inverse(const Affine& a_transform) noexcept;
	[[nodiscard]] std::array<float, 3> Apply(const Affine& a_transform, const std::array<float, 3>& a_point) noexcept;

	// The full-precision descriptor a combined shape uses for this source, or
	// nothing for layouts outside the supported set (skinned, land, eye data).
	[[nodiscard]] std::optional<std::uint64_t> CombinedVertexDesc(std::uint64_t a_source) noexcept;

	struct Aabb
	{
		std::array<float, 3> min{ 3.4e38f, 3.4e38f, 3.4e38f };
		std::array<float, 3> max{ -3.4e38f, -3.4e38f, -3.4e38f };
	};

	// Writes a_count vertices of a_destDesc to a_dest (a_count * stride bytes)
	// and grows a_bounds by the moved positions.
	void TransformVertices(const std::uint8_t* a_source, std::uint64_t a_sourceDesc, std::uint32_t a_count,
		const Affine& a_transform, std::uint8_t* a_dest, std::uint64_t a_destDesc, Aabb& a_bounds) noexcept;

	// The position of the vertex at a_vertex, half or full precision per a_desc.
	[[nodiscard]] std::array<float, 3> ReadPosition(const std::uint8_t* a_vertex, std::uint64_t a_desc) noexcept;
	[[nodiscard]] float VertexRadius(const std::uint8_t* vertices, std::uint32_t stride, std::uint32_t count,
		const std::array<float, 3>& center) noexcept;

	[[nodiscard]] float HalfToFloat(std::uint16_t a_half) noexcept;
	[[nodiscard]] std::uint16_t FloatToHalf(float a_value) noexcept;

	namespace detail
	{
		constexpr std::uint32_t kAttributeCount = 6;
		constexpr std::array<std::uint32_t, kAttributeCount> kAttributeSize{ 0, 4, 4, 4, 4, 4 };

		inline std::array<float, 3> Rotate(const Affine& a_transform, const std::array<float, 3>& a_vector) noexcept
		{
			const auto& r = a_transform.rotation;
			return {
				r[0][0] * a_vector[0] + r[0][1] * a_vector[1] + r[0][2] * a_vector[2],
				r[1][0] * a_vector[0] + r[1][1] * a_vector[1] + r[1][2] * a_vector[2],
				r[2][0] * a_vector[0] + r[2][1] * a_vector[1] + r[2][2] * a_vector[2],
			};
		}

		inline float UnpackUnit(std::uint8_t a_byte) noexcept
		{
			return static_cast<float>(a_byte) / 255.0f * 2.0f - 1.0f;
		}

		inline std::uint8_t PackUnit(float a_value) noexcept
		{
			const float scaled = (std::clamp(a_value, -1.0f, 1.0f) + 1.0f) * 127.5f;
			return static_cast<std::uint8_t>(std::lround(scaled));
		}

		inline float ReadFloat(const std::uint8_t* a_bytes) noexcept
		{
			float value;
			std::memcpy(&value, a_bytes, sizeof(value));
			return value;
		}

		inline void WriteFloat(std::uint8_t* a_bytes, float a_value) noexcept
		{
			std::memcpy(a_bytes, &a_value, sizeof(a_value));
		}

		inline std::uint16_t ReadHalf(const std::uint8_t* a_bytes) noexcept
		{
			std::uint16_t value;
			std::memcpy(&value, a_bytes, sizeof(value));
			return value;
		}

		inline bool Has(std::uint64_t a_desc, std::uint64_t a_flag) noexcept
		{
			return (vertex::Flags(a_desc) & a_flag) != 0;
		}

		inline std::uint64_t AttributeFlag(std::uint32_t a_attribute) noexcept
		{
			return std::uint64_t{ 1 } << a_attribute;
		}
	}

	inline Affine Compose(const Affine& a_outer, const Affine& a_inner) noexcept
	{
		Affine result;
		for (int row = 0; row < 3; ++row) {
			for (int column = 0; column < 3; ++column) {
				result.rotation[row][column] = a_outer.rotation[row][0] * a_inner.rotation[0][column] +
				                               a_outer.rotation[row][1] * a_inner.rotation[1][column] +
				                               a_outer.rotation[row][2] * a_inner.rotation[2][column];
			}
		}
		result.scale = a_outer.scale * a_inner.scale;
		result.translation = Apply(a_outer, a_inner.translation);
		return result;
	}

	inline Affine Inverse(const Affine& a_transform) noexcept
	{
		Affine result;
		for (int row = 0; row < 3; ++row) {
			for (int column = 0; column < 3; ++column) {
				result.rotation[row][column] = a_transform.rotation[column][row];
			}
		}
		result.scale = a_transform.scale != 0.0f ? 1.0f / a_transform.scale : 0.0f;
		const auto rotated = detail::Rotate(result, a_transform.translation);
		for (int axis = 0; axis < 3; ++axis) {
			result.translation[axis] = -rotated[axis] * result.scale;
		}
		return result;
	}

	inline std::array<float, 3> Apply(const Affine& a_transform, const std::array<float, 3>& a_point) noexcept
	{
		const std::array<float, 3> scaled{ a_point[0] * a_transform.scale, a_point[1] * a_transform.scale,
			a_point[2] * a_transform.scale };
		auto rotated = detail::Rotate(a_transform, scaled);
		for (int axis = 0; axis < 3; ++axis) {
			rotated[axis] += a_transform.translation[axis];
		}
		return rotated;
	}

	inline std::optional<std::uint64_t> CombinedVertexDesc(std::uint64_t a_source) noexcept
	{
		const std::uint64_t flags = vertex::Flags(a_source);
		if ((flags & vertex::kFlagVertex) == 0 || (flags & ~vertex::kSupportedFlags) != 0) {
			return std::nullopt;
		}
		std::uint32_t offset = 16;
		std::uint64_t desc = (flags | vertex::kFlagFullPrecision) << 44;
		for (std::uint32_t attribute = 1; attribute < detail::kAttributeCount; ++attribute) {
			if ((flags & detail::AttributeFlag(attribute)) == 0) {
				continue;
			}
			desc |= static_cast<std::uint64_t>(offset / 4) << (4 * attribute + 4);
			offset += detail::kAttributeSize[attribute];
		}
		return desc | (offset / 4);
	}

	inline void TransformVertices(const std::uint8_t* a_source, std::uint64_t a_sourceDesc, std::uint32_t a_count,
		const Affine& a_transform, std::uint8_t* a_dest, std::uint64_t a_destDesc, Aabb& a_bounds) noexcept
	{
		const std::uint32_t sourceStride = vertex::Stride(a_sourceDesc);
		const std::uint32_t destStride = vertex::Stride(a_destDesc);
		const bool sourceFull = detail::Has(a_sourceDesc, vertex::kFlagFullPrecision);
		const bool hasNormal = detail::Has(a_sourceDesc, vertex::kFlagNormal);
		const bool hasTangent = detail::Has(a_sourceDesc, vertex::kFlagTangent);
		const std::uint32_t sourceNormal = vertex::Offset(a_sourceDesc, 3);
		const std::uint32_t sourceTangent = vertex::Offset(a_sourceDesc, 4);

		for (std::uint32_t index = 0; index < a_count; ++index) {
			const std::uint8_t* in = a_source + static_cast<std::size_t>(index) * sourceStride;
			std::uint8_t* out = a_dest + static_cast<std::size_t>(index) * destStride;

			std::array<float, 4> position{};
			if (sourceFull) {
				for (int axis = 0; axis < 4; ++axis) {
					position[axis] = detail::ReadFloat(in + axis * 4);
				}
			} else {
				for (int axis = 0; axis < 4; ++axis) {
					position[axis] = HalfToFloat(detail::ReadHalf(in + axis * 2));
				}
			}
			const auto moved = Apply(a_transform, { position[0], position[1], position[2] });
			for (int axis = 0; axis < 3; ++axis) {
				detail::WriteFloat(out + axis * 4, moved[axis]);
				a_bounds.min[axis] = std::min(a_bounds.min[axis], moved[axis]);
				a_bounds.max[axis] = std::max(a_bounds.max[axis], moved[axis]);
			}

			for (std::uint32_t attribute = 1; attribute < detail::kAttributeCount; ++attribute) {
				if (!detail::Has(a_sourceDesc, detail::AttributeFlag(attribute))) {
					continue;
				}
				std::memcpy(out + vertex::Offset(a_destDesc, attribute), in + vertex::Offset(a_sourceDesc, attribute),
					detail::kAttributeSize[attribute]);
			}

			// The bitangent is split across the three w lanes: position, normal, tangent.
			float bitangentX = position[3];
			if (hasNormal) {
				const std::uint8_t* n = in + sourceNormal;
				const auto normal = detail::Rotate(a_transform, { detail::UnpackUnit(n[0]), detail::UnpackUnit(n[1]), detail::UnpackUnit(n[2]) });
				std::uint8_t* dn = out + vertex::Offset(a_destDesc, 3);
				dn[0] = detail::PackUnit(normal[0]);
				dn[1] = detail::PackUnit(normal[1]);
				dn[2] = detail::PackUnit(normal[2]);
			}
			if (hasTangent) {
				const std::uint8_t* t = in + sourceTangent;
				const auto tangent = detail::Rotate(a_transform, { detail::UnpackUnit(t[0]), detail::UnpackUnit(t[1]), detail::UnpackUnit(t[2]) });
				std::uint8_t* dt = out + vertex::Offset(a_destDesc, 4);
				dt[0] = detail::PackUnit(tangent[0]);
				dt[1] = detail::PackUnit(tangent[1]);
				dt[2] = detail::PackUnit(tangent[2]);
				if (hasNormal) {
					const std::uint8_t* n = in + sourceNormal;
					const auto bitangent = detail::Rotate(a_transform, { position[3], detail::UnpackUnit(n[3]), detail::UnpackUnit(t[3]) });
					bitangentX = bitangent[0];
					out[vertex::Offset(a_destDesc, 3) + 3] = detail::PackUnit(bitangent[1]);
					dt[3] = detail::PackUnit(bitangent[2]);
				}
			}
			detail::WriteFloat(out + 12, bitangentX);
		}
	}

	inline std::array<float, 3> ReadPosition(const std::uint8_t* a_vertex, std::uint64_t a_desc) noexcept
	{
		if (detail::Has(a_desc, vertex::kFlagFullPrecision)) {
			return { detail::ReadFloat(a_vertex), detail::ReadFloat(a_vertex + 4), detail::ReadFloat(a_vertex + 8) };
		}
		return { HalfToFloat(detail::ReadHalf(a_vertex)), HalfToFloat(detail::ReadHalf(a_vertex + 2)), HalfToFloat(detail::ReadHalf(a_vertex + 4)) };
	}

	inline float VertexRadius(const std::uint8_t* vertices, std::uint32_t stride, std::uint32_t count,
		const std::array<float, 3>& center) noexcept
	{
		// Combined positions are full precision. Include all of them plus a small transform tolerance.
		double farthest = 0;
		for (std::uint32_t i = 0; i < count; ++i, vertices += stride) {
			const double x = double(detail::ReadFloat(vertices)) - center[0];
			const double y = double(detail::ReadFloat(vertices + 4)) - center[1];
			const double z = double(detail::ReadFloat(vertices + 8)) - center[2];
			farthest = std::max(farthest, x * x + y * y + z * z);
		}
		return static_cast<float>(std::sqrt(farthest)) + 0.125f;
	}

	inline float HalfToFloat(std::uint16_t a_half) noexcept
	{
		const std::uint32_t sign = static_cast<std::uint32_t>(a_half & 0x8000) << 16;
		const std::uint32_t exponent = (a_half >> 10) & 0x1F;
		std::uint32_t mantissa = a_half & 0x3FF;
		std::uint32_t bits;
		if (exponent == 0) {
			if (mantissa == 0) {
				bits = sign;
			} else {
				int shift = 0;
				while ((mantissa & 0x400) == 0) {
					mantissa <<= 1;
					++shift;
				}
				mantissa &= 0x3FF;
				bits = sign | (static_cast<std::uint32_t>(127 - 15 - shift + 1) << 23) | (mantissa << 13);
			}
		} else if (exponent == 0x1F) {
			bits = sign | 0x7F80'0000u | (mantissa << 13);
		} else {
			bits = sign | ((exponent + 127 - 15) << 23) | (mantissa << 13);
		}
		return std::bit_cast<float>(bits);
	}

	inline std::uint16_t FloatToHalf(float a_value) noexcept
	{
		const std::uint32_t bits = std::bit_cast<std::uint32_t>(a_value);
		const std::uint16_t sign = static_cast<std::uint16_t>((bits >> 16) & 0x8000);
		const int exponent = static_cast<int>((bits >> 23) & 0xFF) - 127 + 15;
		std::uint32_t mantissa = bits & 0x7F'FFFF;
		if (((bits >> 23) & 0xFF) == 0xFF) {
			return static_cast<std::uint16_t>(sign | 0x7C00 | (mantissa ? 0x200 : 0));
		}
		if (exponent >= 0x1F) {
			return static_cast<std::uint16_t>(sign | 0x7C00);
		}
		if (exponent <= 0) {
			if (exponent < -10) {
				return sign;
			}
			mantissa |= 0x80'0000;
			const int shift = 14 - exponent;
			std::uint32_t half = mantissa >> shift;
			if ((mantissa >> (shift - 1)) & 1) {
				++half;
			}
			return static_cast<std::uint16_t>(sign | half);
		}
		std::uint32_t half = (static_cast<std::uint32_t>(exponent) << 10) | (mantissa >> 13);
		if (mantissa & 0x1000) {
			++half;
		}
		return static_cast<std::uint16_t>(sign | half);
	}
}
