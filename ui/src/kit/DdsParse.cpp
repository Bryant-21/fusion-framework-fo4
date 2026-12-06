#include "kit/DdsParse.h"

#include <algorithm>
#include <cstring>

namespace fusionui::kit {
    namespace {
        std::uint32_t Read(std::span<const std::byte> b, std::size_t at) {
            std::uint32_t v{};
            std::memcpy(&v, b.data() + at, 4);
            return v;
        }
        constexpr std::uint32_t FourCC(char a, char b, char c, char d) {
            return static_cast<std::uint32_t>(a) | (static_cast<std::uint32_t>(b) << 8) |
                   (static_cast<std::uint32_t>(c) << 16) | (static_cast<std::uint32_t>(d) << 24);
        }
        // Bytes per 4x4 block for block-compressed formats; 0 for everything else.
        std::uint32_t BlockBytes(std::uint32_t format) {
            switch (format) {
            case 71: case 72: case 80: case 81: return 8;
            case 74: case 75: case 77: case 78: case 83: case 84: case 95: case 96: case 98: case 99: return 16;
            default: return 0;
            }
        }
        std::uint32_t PixelBytes(std::uint32_t format) {
            switch (format) {
            case 86: return 2;
            case 28: case 29: case 87: case 88: case 91: case 93: return 4;
            default: return 0;
            }
        }
    }

    std::optional<DdsImage> ParseDds(std::span<const std::byte> bytes) {
        if (bytes.size() < 128 || Read(bytes, 0) != 0x20534444 || Read(bytes, 4) != 124) return std::nullopt;
        DdsImage image;
        image.height = Read(bytes, 12);
        image.width = Read(bytes, 16);
        // Some writers leave a stale count without DDSD_MIPMAPCOUNT; the file then holds the top level only.
        image.mipCount = (Read(bytes, 8) & 0x20000) ? std::max<std::uint32_t>(1, Read(bytes, 28)) : 1;
        const auto pfFlags = Read(bytes, 80), fourcc = Read(bytes, 84), bits = Read(bytes, 88);
        std::size_t offset = 128;
        if ((pfFlags & 0x4) && fourcc == FourCC('D', 'X', '1', '0')) {
            if (bytes.size() < 148) return std::nullopt;
            image.dxgiFormat = Read(bytes, 128);
            offset = 148;
        } else if (pfFlags & 0x4) {
            switch (fourcc) {
            case FourCC('D', 'X', 'T', '1'): image.dxgiFormat = 71; break;
            case FourCC('D', 'X', 'T', '2'): case FourCC('D', 'X', 'T', '3'): image.dxgiFormat = 74; break;
            case FourCC('D', 'X', 'T', '4'): case FourCC('D', 'X', 'T', '5'): image.dxgiFormat = 77; break;
            case FourCC('A', 'T', 'I', '1'): case FourCC('B', 'C', '4', 'U'): image.dxgiFormat = 80; break;
            case FourCC('B', 'C', '4', 'S'): image.dxgiFormat = 81; break;
            case FourCC('A', 'T', 'I', '2'): case FourCC('B', 'C', '5', 'U'): image.dxgiFormat = 83; break;
            case FourCC('B', 'C', '5', 'S'): image.dxgiFormat = 84; break;
            default: return std::nullopt;
            }
        } else if ((pfFlags & 0x40) && bits == 32) {
            // DDPF_ALPHAPIXELS clear: the fourth byte is padding (BGRX); an RGB-ordered one keeps RGBA's layout.
            const bool rgbOrder = Read(bytes, 92) == 0x000000FF;
            image.dxgiFormat = rgbOrder ? 28u : (pfFlags & 0x1) ? 87u : 88u;
        } else if ((pfFlags & 0x40) && bits == 16 && Read(bytes, 92) == 0x7C00 &&
                   Read(bytes, 96) == 0x03E0 && Read(bytes, 100) == 0x001F &&
                   (Read(bytes, 104) == 0 || Read(bytes, 104) == 0x8000)) {
            image.dxgiFormat = 86;
            image.opaque16 = Read(bytes, 104) == 0;
        } else {
            return std::nullopt;
        }
        const auto block = BlockBytes(image.dxgiFormat);
        const auto pixel = PixelBytes(image.dxgiFormat);
        if (!block && !pixel) return std::nullopt;
        if (!image.width || !image.height) return std::nullopt;
        std::uint32_t w = image.width, h = image.height;
        for (std::uint32_t level = 0; level < image.mipCount; ++level) {
            DdsSubresource mip{offset, 0, 0, w, h};
            if (block) {
                mip.rowPitch = std::max(1u, (w + 3) / 4) * block;
                mip.slicePitch = mip.rowPitch * std::max(1u, (h + 3) / 4);
            } else {
                mip.rowPitch = w * pixel;
                mip.slicePitch = mip.rowPitch * h;
            }
            offset += mip.slicePitch;
            if (offset > bytes.size()) return std::nullopt;
            image.mips.push_back(mip);
            w = std::max(1u, w / 2);
            h = std::max(1u, h / 2);
        }
        return image;
    }
}
