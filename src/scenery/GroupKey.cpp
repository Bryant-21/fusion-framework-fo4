#include "GroupKey.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace fusionframework::scenery
{
	namespace
	{
		constexpr std::array<std::uint32_t, 256> kCrcTable = [] {
			std::array<std::uint32_t, 256> table{};
			for (std::uint32_t index = 0; index < 256; ++index) {
				std::uint32_t value = index;
				for (int bit = 0; bit < 8; ++bit) {
					value = (value >> 1) ^ ((value & 1) ? 0xEDB8'8320u : 0u);
				}
				table[index] = value;
			}
			return table;
		}();

		constexpr int kExteriorColumns = 2;
		constexpr float kExteriorColumnSize = kExteriorCellSize / kExteriorColumns;
		constexpr int kExteriorLevels = 4;
		constexpr float kExteriorLevelSize = 1024.0f;
		constexpr int kExteriorRowStride = 3;

		// CK floors each coordinate and masks it as an unsigned 32-bit value, so
		// negative lattice cells wrap before being hashed as floats.
		float QuantizedCoordinate(float a_value) noexcept
		{
			const auto floored = static_cast<std::int64_t>(std::floor(static_cast<double>(a_value)));
			const auto masked = static_cast<std::uint32_t>(floored) & 0xFFFF'FE00u;
			return static_cast<float>(masked);
		}

		std::optional<std::pair<int, int>> Overlapped(float a_low, float a_high, float a_size, int a_count) noexcept
		{
			const int first = std::max(static_cast<int>(std::floor(a_low / a_size)), 0);
			const int last = std::min(static_cast<int>(std::floor(a_high / a_size)), a_count - 1);
			if (first > last) {
				return std::nullopt;
			}
			return std::pair{ first, last };
		}

		template <std::size_t N>
		std::uint32_t CrcOfWords(const std::array<std::uint32_t, N>& a_words) noexcept
		{
			std::array<std::uint8_t, N * 4> bytes{};
			for (std::size_t index = 0; index < N; ++index) {
				const std::uint32_t word = a_words[index];
				bytes[index * 4 + 0] = static_cast<std::uint8_t>(word);
				bytes[index * 4 + 1] = static_cast<std::uint8_t>(word >> 8);
				bytes[index * 4 + 2] = static_cast<std::uint8_t>(word >> 16);
				bytes[index * 4 + 3] = static_cast<std::uint8_t>(word >> 24);
			}
			return BsCrc32(bytes);
		}
	}

	std::uint32_t BsCrc32(std::span<const std::uint8_t> a_bytes) noexcept
	{
		std::uint32_t crc = 0;
		for (const std::uint8_t byte : a_bytes) {
			crc = kCrcTable[(byte ^ crc) & 0xFF] ^ (crc >> 8);
		}
		return crc;
	}

	std::uint32_t InteriorSpatialKey(const std::array<float, 3>& a_center) noexcept
	{
		std::array<std::uint32_t, 3> words{};
		for (std::size_t axis = 0; axis < 3; ++axis) {
			words[axis] = std::bit_cast<std::uint32_t>(QuantizedCoordinate(a_center[axis]));
		}
		return CrcOfWords(words) >> 2;
	}

	std::uint32_t ExteriorMaskKey(const std::array<float, 3>& a_center, float a_radius, std::int32_t a_gridX,
		std::int32_t a_gridY, std::optional<float> a_floorZ) noexcept
	{
		std::array<std::uint32_t, 5> words{};
		if (a_floorZ) {
			const std::array<float, 3> origin{ static_cast<float>(a_gridX) * kExteriorCellSize,
				static_cast<float>(a_gridY) * kExteriorCellSize, *a_floorZ };
			const auto span = [&](std::size_t a_axis, float a_size, int a_count) {
				return Overlapped(a_center[a_axis] - a_radius - origin[a_axis],
					a_center[a_axis] + a_radius - origin[a_axis], a_size, a_count);
			};
			const auto xs = span(0, kExteriorColumnSize, kExteriorColumns);
			const auto ys = span(1, kExteriorColumnSize, kExteriorColumns);
			const auto levels = span(2, kExteriorLevelSize, kExteriorLevels);
			if (xs && ys && levels) {
				for (int level = levels->first; level <= levels->second; ++level) {
					for (int x = xs->first; x <= xs->second; ++x) {
						for (int y = ys->first; y <= ys->second; ++y) {
							words[static_cast<std::size_t>(level)] |= 1u << (x * kExteriorRowStride + y);
						}
					}
				}
			}
		}
		return CrcOfWords(words) >> 2;
	}

	std::uint32_t GroupKey(const std::array<float, 3>& a_center, float a_radius, bool a_nonOccluder,
		const std::optional<ExteriorSpace>& a_exterior) noexcept
	{
		std::uint32_t key = 0;
		bool isSmall = false;
		if (a_exterior) {
			key = ExteriorMaskKey(a_center, a_radius, a_exterior->gridX, a_exterior->gridY, a_exterior->floorZ);
			isSmall = a_radius < kSmallRadius;
		} else {
			key = InteriorSpatialKey(a_center);
		}
		return key | (isSmall ? kSmallGroupBit : 0u) | (a_nonOccluder ? kNonOccluderGroupBit : 0u);
	}
}
