#pragma once

#include <cstdint>

namespace fusionfixes::drawpackets {
    // The start of a recorded draw. The bone matrices follow at 0x88, then the vertex constants, then the textures and buffers.
    struct PacketHeader {
        std::uint32_t constantBytes;  // 00
        std::uint32_t drawInfo;       // 04
        std::uint32_t boneBytes;      // 08
    };

    // Both shaders that record draws leave the shape's matrix out of the constants when this bit is set.
    inline constexpr std::uint32_t kSkinnedTechnique = 4;
    inline constexpr std::int32_t kGBufferShader = 4;
    inline constexpr std::uint32_t kMatrixBytes = 64;

    // A shape with bones but no bone weights in its vertices can only be drawn as a rigid one, so it is not marked as skinned here.
    constexpr bool WronglyMarked(bool a_marked, bool a_bones, bool a_weights)
    {
        return a_bones ? !a_marked && a_weights : a_marked;
    }

    // With no bones the game writes the shape's matrix, and for the G-buffer also the last frame's, over the constants
    // without asking for their size.
    constexpr bool RoomForMatrices(const PacketHeader& a_packet, bool a_moved, std::int32_t a_shader)
    {
        return a_packet.boneBytes != 0 || !a_moved || a_packet.constantBytes >= (a_shader == kGBufferShader ? 2 * kMatrixBytes : kMatrixBytes);
    }

    // The replay picks the bone buffer by size for a whole group: a skinned draw without bones asks for one that does not exist.
    constexpr bool BonesForTechnique(const PacketHeader& a_packet, std::uint32_t a_technique)
    {
        return a_packet.boneBytes != 0 || (a_technique & kSkinnedTechnique) == 0;
    }
}
