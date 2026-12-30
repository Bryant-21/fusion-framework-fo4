#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

// The spatial half of the Creation Kit's precombine group key, transcribed from
// py_creation_lib/native/previs/src/crc.rs + precombine.rs (the native
// precombine maker, which reproduces CK output). Pure: the host suite pins the
// same CK-traced vectors the Rust tests do.
namespace fusionframework::scenery
{
	inline constexpr std::uint32_t kNonOccluderGroupBit = 0x8000'0000u;
	inline constexpr std::uint32_t kSmallGroupBit = 0x4000'0000u;
	// CK splits off exterior references whose bound radius is under this.
	inline constexpr float kSmallRadius = 100.0f;
	inline constexpr float kExteriorCellSize = 4096.0f;

	// Bethesda's reflected CRC-32 with no final XOR.
	[[nodiscard]] std::uint32_t BsCrc32(std::span<const std::uint8_t> a_bytes) noexcept;

	// Interior: CRC of the bound centre snapped to a 512-unit lattice.
	[[nodiscard]] std::uint32_t InteriorSpatialKey(const std::array<float, 3>& a_center) noexcept;

	// Exterior: CRC of the mask of 2x2 columns x 4 levels (1024 units, from the
	// cell's floor) that the bound's box overlaps. No floor = the empty mask.
	[[nodiscard]] std::uint32_t ExteriorMaskKey(const std::array<float, 3>& a_center, float a_radius,
		std::int32_t a_gridX, std::int32_t a_gridY, std::optional<float> a_floorZ) noexcept;

	struct ExteriorSpace
	{
		std::int32_t gridX = 0;
		std::int32_t gridY = 0;
		std::optional<float> floorZ;
	};

	// Interior when a_exterior is empty.
	[[nodiscard]] std::uint32_t GroupKey(const std::array<float, 3>& a_center, float a_radius, bool a_nonOccluder,
		const std::optional<ExteriorSpace>& a_exterior) noexcept;
}
