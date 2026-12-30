#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// The engine-free half of dense land; DenseLand.cpp is the engine side.
namespace fusionframework::denseland {
    inline constexpr int kCellVerts = 129;
    inline constexpr std::size_t kCellVertexCount = kCellVerts * kCellVerts;
    inline constexpr int kQuadVerts = 65;
    inline constexpr std::size_t kQuadGridVertexCount = kQuadVerts * kQuadVerts;
    inline constexpr std::size_t kQuadVertexCount = kQuadGridVertexCount + 4 * kQuadVerts;
    inline constexpr std::size_t kQuadTriangleCount = 64 * 64 * 2 + 4 * 64 * 4;
    inline constexpr int kCoarseQuadVerts = 17;
    inline constexpr std::size_t kCoarseQuadVertexCount = kCoarseQuadVerts * kCoarseQuadVerts;
    inline constexpr int kCoarseCellVerts = 33;
    inline constexpr std::uint8_t kEmptyPlugin = 0xFF;
    inline constexpr float kSkirtDepth = 32.0f;
    // LoadedLandData::heights is quadrant-major: [quad][17*17].
    inline constexpr std::size_t kVanillaHeightCount = 4 * kCoarseQuadVertexCount;

    // ALPH / LAYR: up to eight textures a quadrant, the base first; ALPH holds the seven overlays' coverage.
    inline constexpr std::size_t kLayersPerQuad = 8;
    inline constexpr std::size_t kOverlaysPerQuad = 7;
    // What the stock landscape material binds: a base and three overlays.
    inline constexpr std::size_t kDrawnLayers = 4;
    // RAWT: a quadrant's texture patch for a renderer with its own land shader.
    inline constexpr std::size_t kRawPatchBytes = 9788;

    // What a cell's texture data is read for: the game's shader (ALPH/LAYR) or a drawer (RAWT).
    enum class TextureData { kLayers, kRaw };

    struct FormRef {
        std::uint8_t plugin = kEmptyPlugin;
        std::uint32_t objectId = 0;
        [[nodiscard]] bool Empty() const noexcept { return plugin == kEmptyPlugin && objectId == 0; }
    };

    inline constexpr int kGrassBlocksPerAxis = 16;
    inline constexpr int kGrassBlockUnits = 256;
    inline constexpr int kGrassParamsPerBlock = 24;
    inline constexpr std::size_t kMaxGrassRuns = kGrassBlocksPerAxis * kGrassBlocksPerAxis * kGrassParamsPerBlock;
    inline constexpr std::size_t kMaxGrassRunPoints = 4096;
    inline constexpr std::size_t kMaxCellGrassPoints = 1u << 20;
    inline constexpr std::int16_t kGrassPointMin = -512;
    inline constexpr std::int16_t kGrassPointMax = 4096;
    inline constexpr float kGrassPointUnits = 16.0f;
    inline constexpr std::uint16_t kNoWaterDistance = 0xFFFF;
    inline constexpr std::uint8_t kGrassFitToSlope = 0x04;
    inline constexpr std::uint8_t kGrassInvertWater = 0x08;

    /// The file's own GRAS DNAM values, not those of the converted plugin.
    struct GrassPointGrass {
        FormRef form;
        std::uint8_t density = 0;
        std::uint8_t minSlope = 0;
        std::uint8_t maxSlope = 0;
        std::uint8_t flags = 0;
        std::uint16_t waterAbove = kNoWaterDistance;
        std::uint16_t waterBelow = kNoWaterDistance;
        float heightRange = 0.0f;
        float colorRange = 0.0f;
        float wavePeriod = 0.0f;
        float freqBase = 0.0f;
        float sharp = 0.0f;
        float cover = 0.0f;
        float lodBlend = 0.0f;
    };

    struct GrassPoint {
        std::int16_t x = 0;  // block-local, 1/16 unit
        std::int16_t y = 0;
    };

    struct GrassPointRun {
        std::uint8_t blockX = 0;
        std::uint8_t blockY = 0;
        std::uint8_t paramIndex = 0;
        std::uint8_t grass = 0;
        std::int32_t seedAfter = 0;
        std::uint32_t firstPoint = 0;  // into GrassPoints::points
        std::uint16_t pointCount = 0;
        [[nodiscard]] int Quadrant() const noexcept { return (blockX >= 8 ? 1 : 0) | (blockY >= 8 ? 2 : 0); }
    };

    struct GrassPoints {
        std::vector<GrassPointGrass> grasses;
        std::vector<GrassPointRun> runs;  // source order: block x, block y, param
        std::vector<GrassPoint> points;
    };

    [[nodiscard]] bool ParseGrassPoints(std::span<const std::uint8_t> a_raw, std::size_t a_pluginCount, GrassPoints& a_out, std::string& a_error);

    struct CellData {
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::vector<std::uint16_t> heights;  // kCellVertexCount
        std::vector<std::uint8_t> colors;    // kCellVertexCount * 3, or empty
        std::vector<std::uint8_t> alphas;    // [quad][overlay][65*65] coverage, or empty
        std::vector<FormRef> layers;         // [quad][kLayersPerQuad] LTEX, or empty; never empty when alphas is not
        std::vector<std::byte> rawTerrain;   // [quad][kRawPatchBytes], or empty
        // Empty means no grass, not missing data.
        GrassPoints grassPoints;
    };

    // Keeps only the header and cell index in memory: files reach several GB.
    class Btd4File {
    public:
        // A file without a material bank needs a drawer with its own materials.
        static std::unique_ptr<Btd4File> Open(const std::filesystem::path& a_path, std::string& a_error, bool a_allowExternalMaterials = false);

        [[nodiscard]] const std::string& WorldspaceEditorId() const noexcept { return worldspace_; }
        [[nodiscard]] const std::vector<std::string>& PluginNames() const noexcept { return plugins_; }
        [[nodiscard]] std::span<const std::byte> RawMaterialBank() const noexcept { return rawMaterialBank_; }
        [[nodiscard]] bool UsesExternalMaterials() const noexcept { return rawMaterialBank_.empty(); }
        // Every cell has RAWT.
        [[nodiscard]] bool HasRawTerrain() const noexcept { return hasRawTerrain_; }
        [[nodiscard]] float HeightMin() const noexcept { return heightMin_; }
        [[nodiscard]] float HeightScale() const noexcept { return heightScale_; }
        [[nodiscard]] std::size_t CellCount() const noexcept { return index_.size(); }
        [[nodiscard]] bool Has(std::int32_t a_x, std::int32_t a_y) const;
        [[nodiscard]] float WorldHeight(std::uint16_t a_raw) const noexcept { return heightMin_ + static_cast<float>(a_raw) * heightScale_; }

        // Thread-safe; nullptr (with a_error set) for an absent or corrupt cell.
        [[nodiscard]] std::shared_ptr<const CellData> Read(std::int32_t a_x, std::int32_t a_y, std::string& a_error, TextureData a_textures = TextureData::kLayers) const;

    private:
        struct Channel {
            std::uint64_t offset = 0;
            std::uint64_t length = 0;
        };
        struct Entry {
            std::array<Channel, 7> channels{};
        };

        [[nodiscard]] bool Inflate(const Channel& a_channel, std::size_t a_maxSize, std::vector<std::uint8_t>& a_out, std::string& a_error) const;

        mutable std::mutex fileLock_;
        mutable std::ifstream file_;
        std::uint64_t fileSize_ = 0;
        std::string worldspace_;
        std::vector<std::string> plugins_;
        std::vector<std::byte> rawMaterialBank_;
        bool hasRawTerrain_ = true;
        float heightMin_ = 0.0f;
        float heightScale_ = 1.0f;
        std::unordered_map<std::uint64_t, Entry> index_;
    };

    [[nodiscard]] std::uint64_t CellKey(std::int32_t a_x, std::int32_t a_y) noexcept;

    // Both must match: a same-named worldspace from another mod must not pick the file up.
    [[nodiscard]] bool SidecarMatchesWorldspace(const Btd4File& a_file, std::string_view a_editorId, std::string_view a_definingPlugin);

    [[nodiscard]] std::uint16_t FloatToHalf(float a_value) noexcept;
    [[nodiscard]] float HalfToFloat(std::uint16_t a_half) noexcept;

#pragma pack(push, 1)
    // The 32-byte FO4 land vertex (desc 0x000BB00605430208), per the engine's
    // TESObjectLAND::CreateGeometry writes.
    struct LandVertex {
        std::array<std::uint16_t, 4> position;  // half x,y,z + packed tangent term
        std::array<std::uint16_t, 2> uv;        // half
        std::array<std::uint8_t, 4> normal;     // xyz unorm8 (+0x80 bias), w part of tangent frame
        std::array<std::uint8_t, 4> tangent;
        std::array<std::uint8_t, 4> color;
        std::array<std::uint8_t, 8> land;       // weights after the engine merges equal textures, base first; only four are drawn
    };
#pragma pack(pop)
    static_assert(sizeof(LandVertex) == 32);

    struct ZOrigin {
        float origin = 0.0f;
        float residual = 0.0f;
        std::size_t outliers = 0;
        bool ok = false;
    };

    // VHGT cannot encode deltas past +-127 steps, so imported cliffs leave a handful of LAND
    // vertices far from the BTD; a stale sidecar disagrees across the cell (~2% of 33x33).
    inline constexpr std::size_t kMaxHeightOutliers = 21;

    [[nodiscard]] float VanillaHeight(const float* a_vanilla, int a_x, int a_y) noexcept;

    // Dense heights use LoadedLandData::baseHeight as their origin, as vanilla z does. A fit to LAND would carry its 8-unit
    // rounding onto the whole cell. A residual above a_maxResidual means a stale or foreign file.
    [[nodiscard]] ZOrigin LandZOrigin(const Btd4File& a_file, const CellData& a_cell, const float* a_vanilla, float a_baseHeight, float a_maxResidual);

    // On the engine's checkerboard triangles, which vanilla collision matches.
    [[nodiscard]] float CoarseSurfaceHeight(const float* a_vanilla, int a_x, int a_y) noexcept;

    // In the vanilla vertex frame, (kCellVerts + 2)^2 with a one-sample apron from the neighbours (null: edges extended) for
    // continuous normals. A non-negative a_maxDeviation clamps to the coarse surface.
    inline constexpr int kApronVerts = kCellVerts + 2;
    struct NeighbourCells {
        const CellData* west = nullptr;
        const CellData* east = nullptr;
        const CellData* south = nullptr;
        const CellData* north = nullptr;
    };
    [[nodiscard]] std::vector<float> BuildHeightApron(const Btd4File& a_file, const CellData& a_cell, const NeighbourCells& a_neighbours, const float* a_vanilla, float a_origin, float a_maxDeviation);

    // For each LAYR slot of a quadrant, the vertex weight that draws its texture, or -1 when the material binds none.
    using LayerSlots = std::array<std::int8_t, kLayersPerQuad>;
    // Texture sets of LAND's base and overlay slots (null: empty) and of the LAYR slots. Overlays equal to the base or an
    // earlier one take no slot, as in the engine's merge. Empty when another mod painted the quadrant.
    [[nodiscard]] std::optional<LayerSlots> MatchLayers(const void* a_base, std::span<const void* const> a_overlays, std::span<const void* const, kLayersPerQuad> a_layers);

    struct QuadrantInputs {
        const std::vector<float>* apron = nullptr;       // BuildHeightApron result
        const std::uint8_t* colors = nullptr;            // kCellVertexCount*3 or null (keep vanilla)
        // The cell's alphas, or null to keep LAND's own blend.
        const std::uint8_t* alphas = nullptr;
        LayerSlots slots{};
    };

    // The engine's 17x17 vertices of a quadrant. A terrain mod may have subdivided the mesh while the engine built it, keeping
    // every original point at an even step: 33, 65 or 129 vertices a side. Empty for any other mesh.
    [[nodiscard]] std::optional<std::array<LandVertex, kCoarseQuadVertexCount>> CoarseVertices(std::span<const LandVertex> a_mesh);

    // x, y, uv and the tangent frame are interpolated from the engine's 17x17 vertices.
    [[nodiscard]] std::vector<LandVertex> BuildQuadrantVertices(int a_quadrant, const std::array<LandVertex, kCoarseQuadVertexCount>& a_coarse, const QuadrantInputs& a_inputs);

    [[nodiscard]] std::vector<std::uint16_t> BuildQuadrantIndices(bool a_fixedDiagonal = false);

    struct Bounds {
        std::array<float, 3> center{};
        float radius = 0.0f;
    };
    [[nodiscard]] Bounds ComputeBounds(std::span<const LandVertex> a_vertices);

    // A 2048-entry MT19937(1) table. FO4's BSRandom table has 512 entries, so the engine's cannot be used.
    [[nodiscard]] float SourceRandom(std::int32_t a_seed) noexcept;

    // Cosine of a whole-degree slope bound via the shared 512-entry table, (int)(deg*512/360) & 0x1FF.
    [[nodiscard]] float SlopeCosine(std::uint8_t a_degrees) noexcept;

    [[nodiscard]] float HalfRound(float a_value) noexcept;

    [[nodiscard]] std::array<float, 2> GrassPointLocal(const GrassPointRun& a_run, GrassPoint a_point) noexcept;

    // a_waterHeight is -FLT_MAX when the cell has no water.
    [[nodiscard]] bool SourceWaterKeeps(const GrassPointGrass& a_grass, float a_z, float a_waterHeight) noexcept;
    [[nodiscard]] bool SourceSlopeKeeps(const GrassPointGrass& a_grass, float a_normalZ) noexcept;

    // The rotation is drawn before the scale.
    struct GrassDraw {
        float angle = 0.0f;
        float scaleOffset = 0.0f;
    };
    [[nodiscard]] GrassDraw DrawGrassInstance(std::int32_t& a_seed, float a_heightRange) noexcept;

    using Matrix3 = std::array<std::array<float, 3>, 3>;  // rows
    // Rz rows [[s, c, 0], [-c, s, 0], [0, 0, 1]] with s = cos a, c = sin a; a_fitToSlope gives Rz * B, B's rows (t x n, t, n).
    [[nodiscard]] Matrix3 GrassRotation(float a_angle, bool a_fitToSlope, const std::array<float, 3>& a_normal) noexcept;

    // BSMultiStreamInstanceTriShape layout, OG and AE.
    inline constexpr std::size_t kHalfsPerInstanceOffset = 0x1A4;
    inline constexpr std::size_t kGrassInstanceHalfs = 16;
    // FO4 store order: x, y, z, colour, M00, M10, M20, M12, M01, M11, M21, M22, M02, scale, 0, 0.
    [[nodiscard]] std::array<std::uint16_t, kGrassInstanceHalfs> PackGrassInstance(float a_x, float a_y, float a_z, float a_colour, const Matrix3& a_rotation, float a_scaleOffset) noexcept;

    // On the triangle the rendered mesh uses at that cell-local position, clamped to the apron.
    struct SurfaceSample {
        float z = 0.0f;
        std::array<float, 3> normal{ 0.0f, 0.0f, 1.0f };
    };
    [[nodiscard]] SurfaceSample SampleApronSurface(const std::vector<float>& a_apron, float a_x, float a_y) noexcept;

    // CreateGrass clamps its colour term to this.
    inline constexpr float kGrassInstanceColour = 0.99f;

    struct GrassPlacementFrame {
        std::int32_t cellX = 0;
        std::int32_t cellY = 0;
        const std::vector<float>* apron = nullptr;  // BuildHeightApron result
        float baseHeight = 0.0f;                    // world z = apron + baseHeight
        float waterHeight = 0.0f;
        float colour = kGrassInstanceColour;
        float density = 1.0f;  // fraction of points kept
        std::span<bool (*const)(float, float)> masks{};
    };

    // A stable hash, so a lower density keeps a subset of every higher one's points.
    [[nodiscard]] bool KeepGrassPoint(std::int32_t a_cellX, std::int32_t a_cellY, std::uint32_t a_point, std::uint8_t a_grass, float a_density) noexcept;

    // Engine's 12x12-cell grass group origin (truncating division, as AddCellGrass does).
    [[nodiscard]] std::int32_t GrassGroupOrigin(std::int32_t a_cell) noexcept;

    // Appends kGrassInstanceHalfs per kept point and returns the kept count. x and y are relative to the 12x12-cell group,
    // z is absolute.
    std::size_t PlaceGrassRun(const GrassPointGrass& a_grass, const GrassPointRun& a_run, std::span<const GrassPoint> a_points, const GrassPlacementFrame& a_frame, std::vector<std::uint16_t>& a_out);

    // AddInstances drops a whole batch that would reach 0x40000 bytes.
    [[nodiscard]] std::uint32_t InstanceRoom(std::uint32_t a_current, std::uint32_t a_halfsPerInstance) noexcept;
}
