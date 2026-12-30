#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace fusionfixes::crashguards {
    // hkbHandIkControlsModifier::modifyInternal: cmp [bone count], bone; jle skip. A bone number read from the wrong place
    // can be negative, which the signed test lets through; as jbe the same jump leaves that hand out.
    struct HandPose {
        std::ptrdiff_t test;
        std::array<std::uint8_t, 10> bytes;
    };
    inline constexpr std::size_t kHandPoseCondition = 5;
    inline constexpr std::uint8_t kUnsignedSkip = 0x86;
    inline constexpr HandPose kHandPoseOg{ 0x3E, { 0x41, 0x39, 0x42, 0x04, 0x0F, 0x8E, 0xB0, 0x00, 0x00, 0x00 } };
    inline constexpr HandPose kHandPoseNg{ 0x4B, { 0x41, 0x39, 0x4A, 0x04, 0x0F, 0x8E, 0xB0, 0x00, 0x00, 0x00 } };

    // BSResource's listing of loose files: "." and ".." leave the folder branch for the file test (test edx, 2A0h), which
    // takes a folder that has the archive attribute for a file. The jump to the next entry sits right before that test,
    // so both jumps end two bytes earlier. The offsets are from the start of the function.
    struct FolderListing {
        std::ptrdiff_t dot;  // je rel32
        std::array<std::uint8_t, 6> dotBytes;
        std::ptrdiff_t dotDot;  // je rel8
        std::array<std::uint8_t, 2> dotDotBytes;
        std::ptrdiff_t next;  // jmp next entry; test edx, 2A0h
        std::array<std::uint8_t, 8> nextBytes;
    };
    inline constexpr std::size_t kDotDistance = 2;
    inline constexpr std::size_t kDotDotDistance = 1;
    inline constexpr FolderListing kFolderListingOg{ 0xBB, { 0x0F, 0x84, 0x9B, 0x00, 0x00, 0x00 }, 0xDF, { 0x74, 0x7B },
        0x15A, { 0xEB, 0x3A, 0xF7, 0xC2, 0xA0, 0x02, 0x00, 0x00 } };
    inline constexpr FolderListing kFolderListingNg{ 0xCA, { 0x0F, 0x84, 0x87, 0x00, 0x00, 0x00 }, 0xEE, { 0x74, 0x67 },
        0x155, { 0xEB, 0x35, 0xF7, 0xC2, 0xA0, 0x02, 0x00, 0x00 } };

    constexpr std::uint8_t DotDistance(const FolderListing& a_listing)
    {
        return static_cast<std::uint8_t>(a_listing.next - (a_listing.dot + static_cast<std::ptrdiff_t>(a_listing.dotBytes.size())));
    }

    constexpr std::uint8_t DotDotDistance(const FolderListing& a_listing)
    {
        return static_cast<std::uint8_t>(a_listing.next - (a_listing.dotDot + static_cast<std::ptrdiff_t>(a_listing.dotDotBytes.size())));
    }
}
