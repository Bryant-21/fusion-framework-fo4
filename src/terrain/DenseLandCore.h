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

// Engine-free half of dense land: the BTD4 sidecar reader, dense quadrant geometry and texture
// weights, the coarse-surface compatibility clamp and grass-point placement. The engine adapter
// (DenseLand.cpp) only reads LoadedLandData and applies these results.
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

    // --- GRSP: precomputed source ground-cover points ----------------------------------------
    // Format: BTD4 GRSP channel.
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

    /// The source game's raw GRAS DNAM values (not the converted FO4 GRAS fields).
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

    // Inflated GRSP payload; false (with a_error) on any bound or ordering violation.
    [[nodiscard]] bool ParseGrassPoints(std::span<const std::uint8_t> a_raw, std::size_t a_pluginCount, GrassPoints& a_out, std::string& a_error);

    struct CellData {
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::vector<std::uint16_t> heights;  // kCellVertexCount
        std::vector<std::uint8_t> colors;    // kCellVertexCount * 3, or empty
        std::vector<std::uint8_t> alphas;    // [quad][overlay][65*65] coverage, or empty
        std::vector<FormRef> layers;         // [quad][kLayersPerQuad] LTEX, or empty; never empty when alphas is not
        std::vector<std::byte> rawTerrain;   // [quad][kRawPatchBytes], or empty
        // The cell's complete grass (empty = the source places none).
        GrassPoints grassPoints;
    };

    // BTD4 reader that keeps only the header and cell index resident. Each Read() seeks
    // and inflates one cell, so a multi-GB Appalachia sidecar costs a few MB of RAM.
    class Btd4File {
    public:
        // A file without a material bank needs a drawer that brings its own materials: a_allowExternalMaterials.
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

    // A sidecar belongs to a live worldspace only when both its EditorID and its defining
    // plugin match; a same-named worldspace from another mod never picks it up.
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

    // Coarse LAND vertex (x,y) in 0..32 from the quadrant-major vanilla height array.
    [[nodiscard]] float VanillaHeight(const float* a_vanilla, int a_x, int a_y) noexcept;

    // The engine's vanilla vertex z is LoadedLandData::heights, relative to LoadedLandData::baseHeight, and dense
    // heights use that same origin. A fit to (dense - vanilla) would carry LAND's 8-unit height rounding onto the
    // whole cell: a flat source pad 0.2 under a building rounds up to it, and the fit lifts the cell onto the building.
    // A residual above a_maxResidual means the sidecar and the loaded LAND disagree (stale or foreign file).
    [[nodiscard]] ZOrigin LandZOrigin(const Btd4File& a_file, const CellData& a_cell, const float* a_vanilla, float a_baseHeight, float a_maxResidual);

    // Height of the vanilla rendered surface at dense sample (x,y), using the engine's
    // checkerboard triangulation. This is the surface vanilla collision was built to match.
    [[nodiscard]] float CoarseSurfaceHeight(const float* a_vanilla, int a_x, int a_y) noexcept;

    // Dense heights in the vanilla vertex frame, including a one-sample apron from the
    // neighbouring cells for continuous normals: (kCellVerts + 2)^2, index (y+1)*131 + (x+1).
    // Neighbours may be null (edge samples are extended). A non-negative a_maxDeviation clamps
    // this cell's samples to the coarse surface +- a_maxDeviation.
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
    // a_base and a_overlays are the texture sets of LAND's base and overlay slots (null = empty slot), a_layers those of
    // the LAYR slots. Follows the engine's merge: overlays equal to the base or an earlier overlay take no slot of their
    // own. Empty when a texture the material draws is not in the sidecar (another mod painted this quadrant).
    [[nodiscard]] std::optional<LayerSlots> MatchLayers(const void* a_base, std::span<const void* const> a_overlays, std::span<const void* const, kLayersPerQuad> a_layers);

    struct QuadrantInputs {
        const std::vector<float>* apron = nullptr;       // BuildHeightApron result
        const std::uint8_t* colors = nullptr;            // kCellVertexCount*3 or null (keep vanilla)
        // The cell's alphas, or null to keep LAND's own blend.
        const std::uint8_t* alphas = nullptr;
        LayerSlots slots{};
    };

    // 65x65 dense grid plus four 65-vertex skirts. x/y/uv and the packed tangent frame are
    // bilinear in the engine's own 17x17 vertices (all linear or engine-derived); z, normal,
    // colour and texture weights come from the sidecar.
    [[nodiscard]] std::vector<LandVertex> BuildQuadrantVertices(int a_quadrant, const std::array<LandVertex, kCoarseQuadVertexCount>& a_coarse, const QuadrantInputs& a_inputs);

    // Index list matching the engine's checkerboard winding, extended to 65x65, plus
    // double-sided skirts.
    [[nodiscard]] std::vector<std::uint16_t> BuildQuadrantIndices(bool a_fixedDiagonal = false);

    struct Bounds {
        std::array<float, 3> center{};
        float radius = 0.0f;
    };
    [[nodiscard]] Bounds ComputeBounds(std::span<const LandVertex> a_vertices);

    // --- Source grass points (GRSP) -> FO4 grass instances -----------------------------------

    // The source BSRandom float-by-seed: a 2048-entry MT19937(1) table, TBL[seed & 0x7FF]. FO4's own
    // BSRandom table has 512 entries, so this cannot call the engine.
    [[nodiscard]] float SourceRandom(std::int32_t a_seed) noexcept;

    // Cosine of a whole-degree slope bound via the shared 512-entry table, (int)(deg*512/360) & 0x1FF.
    [[nodiscard]] float SlopeCosine(std::uint8_t a_degrees) noexcept;

    [[nodiscard]] float HalfRound(float a_value) noexcept;

    // Cell-local position of a point: block * 256 + value / 16.
    [[nodiscard]] std::array<float, 2> GrassPointLocal(const GrassPointRun& a_run, GrassPoint a_point) noexcept;

    // Ground-cover §5 step 2; a_waterHeight is -FLT_MAX when the cell has no water.
    [[nodiscard]] bool SourceWaterKeeps(const GrassPointGrass& a_grass, float a_z, float a_waterHeight) noexcept;
    // Ground-cover §5 step 3: cos(maxSlope) <= normal.z <= cos(minSlope).
    [[nodiscard]] bool SourceSlopeKeeps(const GrassPointGrass& a_grass, float a_normalZ) noexcept;

    // Kept points only: rotation about Z first, then the scale offset, each one draw.
    struct GrassDraw {
        float angle = 0.0f;
        float scaleOffset = 0.0f;
    };
    [[nodiscard]] GrassDraw DrawGrassInstance(std::int32_t& a_seed, float a_heightRange) noexcept;

    using Matrix3 = std::array<std::array<float, 3>, 3>;  // rows
    // FO4's Rz rows [[s, c, 0], [-c, s, 0], [0, 0, 1]] with s = cos a, c = sin a (the source draws a
    // full turn); with FitToSlope, Rz * B where B's rows are (t x n, t, n).
    [[nodiscard]] Matrix3 GrassRotation(float a_angle, bool a_fitToSlope, const std::array<float, 3>& a_normal) noexcept;

    // BSMultiStreamInstanceTriShape layout, OG and AE.
    inline constexpr std::size_t kHalfsPerInstanceOffset = 0x1A4;
    inline constexpr std::size_t kGrassInstanceHalfs = 16;
    // FO4 store order: x, y, z, colour, M00, M10, M20, M12, M01, M11, M21, M22, M02, scale, 0, 0.
    [[nodiscard]] std::array<std::uint16_t, kGrassInstanceHalfs> PackGrassInstance(float a_x, float a_y, float a_z, float a_colour, const Matrix3& a_rotation, float a_scaleOffset) noexcept;

    // Height (BuildHeightApron frame) and face normal of the dense surface at cell-local units,
    // on the triangle the rendered quadrant mesh uses there. Clamped to the apron.
    struct SurfaceSample {
        float z = 0.0f;
        std::array<float, 3> normal{ 0.0f, 0.0f, 1.0f };
    };
    [[nodiscard]] SurfaceSample SampleApronSurface(const std::vector<float>& a_apron, float a_x, float a_y) noexcept;

    // FO4 vanilla colour ceiling: CreateGrass clamps its colour term to 0.99 and the source has none.
    inline constexpr float kGrassInstanceColour = 0.99f;

    struct GrassPlacementFrame {
        std::int32_t cellX = 0;
        std::int32_t cellY = 0;
        const std::vector<float>* apron = nullptr;  // BuildHeightApron result
        float baseHeight = 0.0f;                    // world z = apron + baseHeight
        float waterHeight = 0.0f;
        float colour = kGrassInstanceColour;
        float density = 1.0f;  // fraction of points kept
    };

    // Whether a point survives thinning: a stable hash of (cell, point index in the cell's GRSP, grass index) below
    // a_density. 1 keeps every point; a lower density keeps a subset of every higher one's.
    [[nodiscard]] bool KeepGrassPoint(std::int32_t a_cellX, std::int32_t a_cellY, std::uint32_t a_point, std::uint8_t a_grass, float a_density) noexcept;

    // Engine's 12x12-cell grass group origin (truncating division, as AddCellGrass does).
    [[nodiscard]] std::int32_t GrassGroupOrigin(std::int32_t a_cell) noexcept;

    // Ground-cover §5 for one run: appends 16 halfs per kept point to a_out and returns the kept count.
    // Positions are relative to the 12x12-cell group, z is absolute.
    std::size_t PlaceGrassRun(const GrassPointGrass& a_grass, const GrassPointRun& a_run, std::span<const GrassPoint> a_points, const GrassPlacementFrame& a_frame, std::vector<std::uint16_t>& a_out);

    // BSMultiStreamInstanceTriShape::AddInstances keeps strictly under 0x40000 bytes and drops a
    // whole batch that would not fit: how many more instances still fit.
    [[nodiscard]] std::uint32_t InstanceRoom(std::uint32_t a_current, std::uint32_t a_halfsPerInstance) noexcept;
}
