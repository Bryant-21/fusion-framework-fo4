#pragma once
// Lets one renderer with its own land shader draw dense land (docs/dense-land.md). FusionFramework.dll keeps the hooks, the
// file, the heights and the grass; the drawer gets each quadrant. Get it with
//   GetProcAddress(GetModuleHandleW(L"FusionFramework.dll"), "FusionFramework_GetLandDrawerAPI")
// and call that with kLandDrawerVersion: a DLL without the export, or a null answer, cannot be drawn for. Register before
// kGameDataReady, on the main thread; F4SEPlugin_Load is fine.
#include <RE/T/TESObjectLAND.h>

#include <cstddef>
#include <cstdint>

namespace fusionframework::denseland {
struct LandVertex;  // src/terrain/DenseLandCore.h, which a drawer compiles in (fusionframework_use_denseland_core)

// Changes with anything below, LandVertex or the vertex and index order of a quadrant.
inline constexpr std::uint32_t kLandDrawerVersion = 1;

struct DrawerSettings {
    bool land = false;    // the drawer draws; off, the game's shader does when [DenseLand] is on
    bool colors = false;  // the file's vertex colours
    bool grass = false;   // the file's grass; off keeps the ground textures' grass
    float grassDensity = 1.0f;
    float maxDeviation = 16.0f;  // from LAND's heights; negative = no limit
    std::uint32_t cellCache = 64;
};

struct DrawnQuadrant {
    RE::TESObjectLAND::LoadedLandData* land;  // geom[quadrant] still holds the game's own mesh
    std::uint32_t quadrant;
    const void* file;
    bool external;                 // the file has no material bank
    const LandVertex* vertices;    // kQuadVertexCount
    const std::byte* bank;         // the file's material bank; null when external
    std::size_t bankBytes;
    const std::byte* patch;        // the quadrant's raw texture patch; null when external
    std::size_t patchBytes;
};

// Copies the instances (16 halfs each).
using GrassSink = void (*)(void* context, const RE::TESGrass* grass, const std::uint16_t* instances, std::uint32_t count);

// Any thread that loads land, except acceptFile (inside Register).
struct LandDrawer {
    // False leaves the file to the game's shader; a file without a bank (bankBytes 0) is then not used at all.
    bool (*acceptFile)(const void* file, const wchar_t* path, const char* worldspace, const std::byte* bank, std::size_t bankBytes);
    // The four raw patches of a cell; false keeps the game's land and grass there.
    bool (*acceptCell)(std::int32_t x, std::int32_t y, const std::byte* bank, std::size_t bankBytes, const std::byte* patches, std::size_t patchesBytes);
    // Replaces the quadrant's mesh, or leaves it as it is.
    void (*draw)(const DrawnQuadrant& quadrant);
    // The grass of a file without a bank. False keeps the ground textures' grass.
    bool (*grass)(const void* file, std::int32_t x, std::int32_t y, int quadrant, GrassSink sink, void* context);
};

struct LandDrawerAPI {
    // True when Data/Terrain has a file the drawer accepts. The first drawer stays for the session.
    bool (*registerDrawer)(const LandDrawer& drawer);
    // Applies to land and grass built from now on; the caller rebuilds what is loaded.
    void (*configure)(const DrawerSettings& settings);
    // The accepted file of a worldspace, or null; always null when the land hook is not in.
    const void* (*fileOf)(const RE::TESWorldSpace* world);
    bool (*hasCell)(const void* file, std::int32_t x, std::int32_t y);
    bool (*grassHooked)();
};

using GetLandDrawerAPI = const LandDrawerAPI* (*)(std::uint32_t version);
}
