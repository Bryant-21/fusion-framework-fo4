#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace fusionfixes::brokenfiles {
    // The game refreshes the position of an object without bones in its recorded draw: 64 bytes, and 64 more for the last
    // frame's in the G-buffer pass. An object marked as skinned is recorded without that room, so without bones it must not
    // be recorded at all.
    inline constexpr std::uint32_t kPositionRegisters = 4;
    inline constexpr std::int32_t kGBufferShader = 4;

    constexpr bool CanRecordDraw(bool a_markedSkinned, std::uint32_t a_bones, std::uint32_t a_constantRegisters, std::int32_t a_shader)
    {
        const auto needed = a_shader == kGBufferShader ? kPositionRegisters * 2 : kPositionRegisters;
        return a_bones != 0 || (!a_markedSkinned && a_constantRegisters >= needed);
    }

    inline constexpr std::uint32_t kNoName = 0xFFFFFFFF;
    enum class NameIndex { kNone, kValid, kOutside };

    constexpr NameIndex CheckName(std::uint32_t a_index, std::uint32_t a_count)
    {
        return a_index == kNoName ? NameIndex::kNone : a_index < a_count ? NameIndex::kValid : NameIndex::kOutside;
    }

    namespace detail {
        class MaterialWalk {
        public:
            explicit MaterialWalk(std::span<const std::uint8_t> a_file) : _left(a_file) {}

            std::uint32_t U32()
            {
                std::uint32_t value = 0;
                const auto at = Skip(sizeof(value));
                if (at)
                    std::memcpy(&value, at, sizeof(value));
                return value;
            }

            const std::uint8_t* Skip(std::size_t a_bytes)
            {
                if (a_bytes > _left.size()) {
                    _inside = false;
                    _left = {};
                    return nullptr;
                }
                const auto at = _left.data();
                _left = _left.subspan(a_bytes);
                return at;
            }

            // The game takes the text up to its zero byte, not up to its length.
            void Texts(int a_count)
            {
                while (a_count-- > 0) {
                    const auto length = U32();
                    if (length && !std::memchr(_left.data(), 0, _left.size()))
                        _inside = false;
                    Skip(length);
                }
            }

            [[nodiscard]] bool Inside() const { return _inside; }

        private:
            std::span<const std::uint8_t> _left;
            bool _inside = true;
        };
    }

    inline constexpr std::uint32_t kNewestMaterial = 2;

    // The game skips the signature, reads every version as version 2 and never looks where the file ends.
    inline bool IsGameMaterial(std::span<const std::uint8_t> a_file)
    {
        detail::MaterialWalk walk{ a_file };
        const auto* signature = walk.Skip(4);
        return signature && (std::memcmp(signature, "BGSM", 4) == 0 || std::memcmp(signature, "BGEM", 4) == 0) &&
               walk.U32() <= kNewestMaterial && walk.Inside();
    }

    // a_effect is the layout the game picks from the file's extension, whatever the signature says.
    inline bool FitsMaterialLayout(std::span<const std::uint8_t> a_file, bool a_effect)
    {
        detail::MaterialWalk walk{ a_file };
        walk.Skip(4);
        const auto version = walk.U32();
        walk.Skip(55);
        if (a_effect) {
            walk.Texts(5);
            walk.Skip(47);
            return walk.Inside();
        }
        walk.Texts(9);
        walk.Skip(64);
        walk.Texts(1);
        walk.Skip(1);
        if (const auto* emits = walk.Skip(1); emits && *emits)
            walk.Skip(12);
        walk.Skip(4 + 12 + 12 + 4 + 20 + 4 + (version ? 1 : 0));
        return walk.Inside();
    }

    // imul r8d, ecx; div r8d; test edx, edx; jne: a thunder starts when a random number divides by sounds * frequency.
    inline constexpr std::array<std::uint8_t, 11> kThunderChance{ 0x44, 0x0F, 0xAF, 0xC1, 0x41, 0xF7, 0xF0, 0x85, 0xD2, 0x0F, 0x85 };
    inline constexpr std::size_t kThunderPatch = 7;

    // Takes the place of the imul and the div. A frequency of zero leaves a remainder: no thunder now.
    inline std::vector<std::uint8_t> ThunderStub(std::uintptr_t a_back)
    {
        std::vector<std::uint8_t> code{
            0x44, 0x0F, 0xAF, 0xC1,        // imul r8d, ecx
            0x45, 0x85, 0xC0,              // test r8d, r8d
            0x74, 0x05,                    // jz never
            0x41, 0xF7, 0xF0,              // div r8d
            0xEB, 0x05,                    // jmp back
            0xBA, 0x01, 0x00, 0x00, 0x00,  // never: mov edx, 1
            0xFF, 0x25, 0x00, 0x00, 0x00, 0x00,  // back: jmp a_back
        };
        const auto at = code.size();
        code.resize(at + sizeof(a_back));
        std::memcpy(code.data() + at, &a_back, sizeof(a_back));
        return code;
    }
}
