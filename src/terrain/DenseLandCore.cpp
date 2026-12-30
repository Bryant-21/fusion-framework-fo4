#include "DenseLandCore.h"

#include <libdeflate.h>

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <random>

namespace fusionframework::denseland {
    namespace {
        constexpr std::size_t kHeightBytes = kCellVertexCount * 2;
        constexpr std::size_t kColorBytes = kCellVertexCount * 3;
        constexpr std::size_t kQuadAlphaBytes = kOverlaysPerQuad * kQuadGridVertexCount;
        constexpr std::size_t kAlphaBytes = 1 + 4 * kQuadAlphaBytes;
        constexpr std::size_t kLayerBytes = 1 + 4 * kLayersPerQuad * 6;
        constexpr std::uint32_t kMaxBankBytes = 112 * 1024;
        constexpr float kSampleSpacing = 32.0f;
        constexpr std::size_t kGrassPointGrassBytes = 41;
        constexpr std::size_t kGrassRunHeaderBytes = 10;
        constexpr std::size_t kMaxGrassPointBytes = 1 + 255 * kGrassPointGrassBytes + 2 + kMaxGrassRuns * kGrassRunHeaderBytes + 4 * kMaxCellGrassPoints;

        class HeadReader {
        public:
            explicit HeadReader(std::ifstream& a_stream) : stream_(a_stream) {}

            template <class T>
            bool Value(T& a_out)
            {
                std::array<unsigned char, sizeof(T)> bytes{};
                if (!stream_.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) return false;
                std::conditional_t<sizeof(T) == 8, std::uint64_t, std::conditional_t<sizeof(T) == 4, std::uint32_t, std::uint16_t>> raw = 0;
                for (std::size_t i = 0; i < sizeof(T); ++i) raw |= static_cast<decltype(raw)>(bytes[i]) << (8 * i);
                std::memcpy(&a_out, &raw, sizeof(T));
                return true;
            }

            bool String(std::string& a_out)
            {
                std::uint16_t length = 0;
                if (!Value(length)) return false;
                a_out.resize(length);
                return length == 0 || static_cast<bool>(stream_.read(a_out.data(), length));
            }

        private:
            std::ifstream& stream_;
        };

        std::uint32_t ReadU32(const std::uint8_t* a_bytes) noexcept
        {
            return static_cast<std::uint32_t>(a_bytes[0]) | (static_cast<std::uint32_t>(a_bytes[1]) << 8) |
                   (static_cast<std::uint32_t>(a_bytes[2]) << 16) | (static_cast<std::uint32_t>(a_bytes[3]) << 24);
        }

        std::string Lower(std::string_view a_text)
        {
            std::string out(a_text);
            std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        std::uint8_t NormalByte(float a_value) noexcept
        {
            // The engine writes CHAR_NORM (signed, x127) biased by +0x80.
            const auto scaled = std::lround(std::clamp(a_value, -1.0f, 1.0f) * 127.0f) + 0x80;
            return static_cast<std::uint8_t>(std::clamp<long>(scaled, 0, 255));
        }

        template <std::size_t N>
        std::array<std::uint8_t, N> LerpBytes(const std::array<std::uint8_t, N>& a00, const std::array<std::uint8_t, N>& a10, const std::array<std::uint8_t, N>& a01, const std::array<std::uint8_t, N>& a11, float a_fx, float a_fy)
        {
            std::array<std::uint8_t, N> out{};
            for (std::size_t i = 0; i < N; ++i) {
                const float bottom = a00[i] + (a10[i] - a00[i]) * a_fx;
                const float top = a01[i] + (a11[i] - a01[i]) * a_fx;
                out[i] = static_cast<std::uint8_t>(std::clamp(std::lround(bottom + (top - bottom) * a_fy), 0L, 255L));
            }
            return out;
        }

        // Tangent bytes and normal.w are snorm8; interpolating them as unsigned would wrap
        // through 0x80 wherever a component changes sign.
        std::uint8_t LerpSigned(std::uint8_t a00, std::uint8_t a10, std::uint8_t a01, std::uint8_t a11, float a_fx, float a_fy)
        {
            const auto s = [](std::uint8_t a_value) { return static_cast<float>(static_cast<std::int8_t>(a_value)); };
            const float bottom = s(a00) + (s(a10) - s(a00)) * a_fx;
            const float top = s(a01) + (s(a11) - s(a01)) * a_fx;
            return static_cast<std::uint8_t>(static_cast<std::int8_t>(std::clamp(std::lround(bottom + (top - bottom) * a_fy), -128L, 127L)));
        }

        // a_weights in proportion as bytes that total exactly 255: the stock land shader sums four weights and never
        // normalises, so a short total darkens the ground.
        std::array<std::uint8_t, 8> PackWeights(const std::array<std::uint32_t, kDrawnLayers>& a_weights)
        {
            std::array<std::uint8_t, 8> out{};
            const std::uint32_t sum = a_weights[0] + a_weights[1] + a_weights[2] + a_weights[3];
            if (sum == 0) {
                out[0] = 255;
                return out;
            }
            std::array<std::uint32_t, kDrawnLayers> remainders{};
            unsigned packed = 0;
            for (std::size_t i = 0; i < kDrawnLayers; ++i) {
                const auto numerator = a_weights[i] * 255u;
                out[i] = static_cast<std::uint8_t>(numerator / sum);
                remainders[i] = numerator % sum;
                packed += out[i];
            }
            for (; packed < 255; ++packed) {
                const auto largest = static_cast<std::size_t>(std::ranges::max_element(remainders) - remainders.begin());
                ++out[largest];
                remainders[largest] = 0;
            }
            return out;
        }

        // Coverage the material cannot draw falls back to LAND's blend there.
        std::array<std::uint8_t, 8> DenseWeights(const std::uint8_t* a_quadAlphas, std::size_t a_sample, const LayerSlots& a_slots, const std::array<std::uint8_t, 8>& a_coarse)
        {
            std::array<std::uint32_t, kLayersPerQuad> coverage{};
            std::uint32_t overlays = 0;
            for (std::size_t i = 0; i < kOverlaysPerQuad; ++i) {
                coverage[i + 1] = a_quadAlphas[i * kQuadGridVertexCount + a_sample];
                overlays += coverage[i + 1];
            }
            coverage[0] = overlays < 255 ? 255 - overlays : 0;
            std::array<std::uint32_t, kDrawnLayers> drawn{};
            std::uint32_t undrawn = 0;
            for (std::size_t i = 0; i < kLayersPerQuad; ++i) {
                if (a_slots[i] >= 0)
                    drawn[static_cast<std::size_t>(a_slots[i])] += coverage[i] * 255u;
                else
                    undrawn += coverage[i];
            }
            for (std::size_t i = 0; i < kDrawnLayers; ++i) drawn[i] += undrawn * a_coarse[i];
            return PackWeights(drawn);
        }

        std::uint16_t LerpHalf(std::uint16_t a00, std::uint16_t a10, std::uint16_t a01, std::uint16_t a11, float a_fx, float a_fy)
        {
            const float bottom = HalfToFloat(a00) + (HalfToFloat(a10) - HalfToFloat(a00)) * a_fx;
            const float top = HalfToFloat(a01) + (HalfToFloat(a11) - HalfToFloat(a01)) * a_fx;
            return FloatToHalf(bottom + (top - bottom) * a_fy);
        }
    }

    std::uint64_t CellKey(std::int32_t a_x, std::int32_t a_y) noexcept
    {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(a_y)) << 32) | static_cast<std::uint32_t>(a_x);
    }

    std::unique_ptr<Btd4File> Btd4File::Open(const std::filesystem::path& a_path, std::string& a_error, bool a_allowExternalMaterials)
    {
        auto file = std::unique_ptr<Btd4File>(new Btd4File());
        file->file_.open(a_path, std::ios::binary);
        std::error_code sizeError;
        file->fileSize_ = std::filesystem::file_size(a_path, sizeError);
        if (!file->file_ || sizeError) {
            a_error = "cannot open file";
            return nullptr;
        }

        HeadReader reader(file->file_);
        char magic[4]{};
        std::uint32_t density = 0;
        if (!file->file_.read(magic, 4) || std::memcmp(magic, "BTD4", 4) != 0) {
            a_error = "not a BTD4 file";
            return nullptr;
        }
        if (!reader.Value(density) || density != 128 || !reader.Value(file->heightMin_) || !reader.Value(file->heightScale_) ||
            !std::isfinite(file->heightMin_) || !std::isfinite(file->heightScale_) || file->heightScale_ <= 0.0f ||
            !reader.String(file->worldspace_) || file->worldspace_.empty()) {
            a_error = "unsupported BTD4 header";
            return nullptr;
        }
        std::uint16_t pluginCount = 0;
        if (!reader.Value(pluginCount) || pluginCount == 0) {
            a_error = "empty plugin table";
            return nullptr;
        }
        file->plugins_.resize(pluginCount);
        for (auto& name : file->plugins_) {
            if (!reader.String(name) || name.empty()) {
                a_error = "bad plugin table";
                return nullptr;
            }
        }
        std::int32_t minX = 0, minY = 0, maxX = 0, maxY = 0;
        std::uint32_t cellCount = 0;
        if (!reader.Value(minX) || !reader.Value(minY) || !reader.Value(maxX) || !reader.Value(maxY) || minX > maxX ||
            minY > maxY || !reader.Value(cellCount) || cellCount > 1'000'000) {
            a_error = "bad cell bounds";
            return nullptr;
        }
        std::uint32_t bankLength = 0;
        if (!reader.Value(bankLength) || bankLength > kMaxBankBytes || (bankLength == 0 && !a_allowExternalMaterials)) {
            a_error = "no material bank";
            return nullptr;
        }
        file->rawMaterialBank_.resize(bankLength);
        if (bankLength != 0 && !file->file_.read(reinterpret_cast<char*>(file->rawMaterialBank_.data()), bankLength)) {
            a_error = "truncated material bank";
            return nullptr;
        }
        file->index_.reserve(cellCount);
        for (std::uint32_t i = 0; i < cellCount; ++i) {
            std::int32_t x = 0, y = 0;
            Entry entry;
            if (!reader.Value(x) || !reader.Value(y) || x < minX || x > maxX || y < minY || y > maxY) {
                a_error = "bad cell index";
                return nullptr;
            }
            for (auto& channel : entry.channels) {
                if (!reader.Value(channel.offset) || !reader.Value(channel.length) || (channel.length == 0 && channel.offset != 0) ||
                    (channel.length != 0 && (channel.offset > file->fileSize_ || channel.length > file->fileSize_ - channel.offset))) {
                    a_error = "channel outside file";
                    return nullptr;
                }
            }
            if (bankLength == 0) {
                for (const auto channel : { 1, 2, 3, 5, 6 }) {
                    if (entry.channels[channel].length != 0) {
                        a_error = "external terrain contains legacy material or grass channels";
                        return nullptr;
                    }
                }
            }
            if (entry.channels[5].length == 0) file->hasRawTerrain_ = false;
            if (entry.channels[0].length == 0 || !file->index_.emplace(CellKey(x, y), entry).second) {
                a_error = "missing heights or duplicate cell";
                return nullptr;
            }
        }
        return file;
    }

    bool Btd4File::Has(std::int32_t a_x, std::int32_t a_y) const
    {
        return index_.contains(CellKey(a_x, a_y));
    }

    bool Btd4File::Inflate(const Channel& a_channel, std::size_t a_maxSize, std::vector<std::uint8_t>& a_out, std::string& a_error) const
    {
        // zlib's compressBound: the largest stream the writer can emit for a_maxSize bytes.
        const std::uint64_t writerBound = a_maxSize + (a_maxSize >> 12) + (a_maxSize >> 14) + (a_maxSize >> 25) + 13;
        if (a_channel.length == 0 || a_channel.length > writerBound) {
            a_error = "compressed channel exceeds writer bound";
            return false;
        }
        std::vector<std::uint8_t> compressed(static_cast<std::size_t>(a_channel.length));
        {
            const std::lock_guard lock(fileLock_);
            file_.clear();
            file_.seekg(static_cast<std::streamoff>(a_channel.offset));
            if (!file_.read(reinterpret_cast<char*>(compressed.data()), static_cast<std::streamsize>(compressed.size()))) {
                a_error = "short read";
                return false;
            }
        }
        // Kept per reading thread: GRSP's bound is about 4 MB, too much to allocate and zero again for every grass cell.
        thread_local const std::unique_ptr<libdeflate_decompressor, decltype(&libdeflate_free_decompressor)> inflater(
            libdeflate_alloc_decompressor(), &libdeflate_free_decompressor);
        thread_local std::vector<std::uint8_t> scratch;
        if (!inflater) {
            a_error = "inflater allocation";
            return false;
        }
        if (scratch.size() < a_maxSize) scratch.resize(a_maxSize);
        std::size_t consumed = 0;
        std::size_t produced = 0;
        const auto status = libdeflate_zlib_decompress_ex(inflater.get(), compressed.data(), compressed.size(),
            scratch.data(), a_maxSize, &consumed, &produced);
        if (status != LIBDEFLATE_SUCCESS || consumed != compressed.size()) {
            a_out.clear();
            a_error = "corrupt compressed channel";
            return false;
        }
        a_out.assign(scratch.begin(), scratch.begin() + static_cast<std::ptrdiff_t>(produced));
        return true;
    }

    std::shared_ptr<const CellData> Btd4File::Read(std::int32_t a_x, std::int32_t a_y, std::string& a_error, TextureData a_textures) const
    {
        const auto found = index_.find(CellKey(a_x, a_y));
        if (found == index_.end()) {
            a_error = "cell not in sidecar";
            return nullptr;
        }
        const auto& channels = found->second.channels;
        auto cell = std::make_shared<CellData>();
        cell->x = a_x;
        cell->y = a_y;
        std::vector<std::uint8_t> raw;

        if (!Inflate(channels[0], kHeightBytes, raw, a_error) || raw.size() != kHeightBytes) {
            a_error = "HGTS: " + a_error;
            return nullptr;
        }
        cell->heights.resize(kCellVertexCount);
        for (std::size_t i = 0; i < kCellVertexCount; ++i)
            cell->heights[i] = static_cast<std::uint16_t>(raw[i * 2] | (raw[i * 2 + 1] << 8));

        if (a_textures == TextureData::kLayers && channels[1].length != 0) {
            if (!Inflate(channels[1], kAlphaBytes, raw, a_error) || raw.size() != kAlphaBytes || raw[0] != 4 * kOverlaysPerQuad) {
                a_error = "ALPH invalid";
                return nullptr;
            }
            cell->alphas.assign(raw.begin() + 1, raw.end());
            if (!Inflate(channels[2], kLayerBytes, raw, a_error) || raw.size() != kLayerBytes || raw[0] != 4 * kLayersPerQuad) {
                a_error = "LAYR invalid";
                return nullptr;
            }
            cell->layers.resize(4 * kLayersPerQuad);
            for (std::size_t i = 0; i < cell->layers.size(); ++i) cell->layers[i] = { raw[1 + i * 6], ReadU32(raw.data() + 2 + i * 6) };
        }
        if (a_textures == TextureData::kRaw && !UsesExternalMaterials()) {
            if (!Inflate(channels[5], 4 * kRawPatchBytes, raw, a_error) || raw.size() != 4 * kRawPatchBytes) {
                a_error = "RAWT invalid";
                return nullptr;
            }
            cell->rawTerrain.resize(raw.size());
            std::memcpy(cell->rawTerrain.data(), raw.data(), raw.size());
        }
        if (channels[4].length != 0) {
            if (!Inflate(channels[4], kColorBytes, raw, a_error) || raw.size() != kColorBytes) {
                a_error = "CLRS invalid";
                return nullptr;
            }
            cell->colors = std::move(raw);
        }
        if (channels[6].length != 0) {
            if (!Inflate(channels[6], kMaxGrassPointBytes, raw, a_error) || !ParseGrassPoints(raw, plugins_.size(), cell->grassPoints, a_error)) {
                a_error = "GRSP invalid: " + a_error;
                return nullptr;
            }
        }
        return cell;
    }

    bool SidecarMatchesWorldspace(const Btd4File& a_file, std::string_view a_editorId, std::string_view a_definingPlugin)
    {
        if (a_editorId.empty() || Lower(a_editorId) != Lower(a_file.WorldspaceEditorId())) return false;
        const auto plugin = Lower(a_definingPlugin);
        return std::ranges::any_of(a_file.PluginNames(), [&](const std::string& a_name) { return Lower(a_name) == plugin; });
    }

    std::uint16_t FloatToHalf(float a_value) noexcept
    {
        const auto bits = std::bit_cast<std::uint32_t>(a_value);
        const auto sign = static_cast<std::uint16_t>((bits >> 16) & 0x8000u);
        const auto magnitude = bits & 0x7FFFFFFFu;
        if (magnitude >= 0x7F800000u) return static_cast<std::uint16_t>(sign | (magnitude > 0x7F800000u ? 0x7E00u : 0x7C00u));
        if (magnitude >= 0x477FF000u) return static_cast<std::uint16_t>(sign | 0x7C00u);  // rounds past 65504
        if (magnitude < 0x33000001u) return sign;                                         // below half subnormal
        std::uint32_t mantissa = (magnitude & 0x007FFFFFu) | 0x00800000u;
        auto exponent = static_cast<std::int32_t>(magnitude >> 23) - 127 + 15;
        std::uint32_t shift = 13;
        if (exponent <= 0) {
            shift += static_cast<std::uint32_t>(1 - exponent);
            exponent = 0;
        } else {
            mantissa &= 0x007FFFFFu;
        }
        // Round half to even on the dropped bits.
        const std::uint32_t half = 1u << (shift - 1);
        const std::uint32_t dropped = mantissa & ((1u << shift) - 1);
        std::uint32_t result = (static_cast<std::uint32_t>(exponent) << 10) + (mantissa >> shift);
        if (dropped > half || (dropped == half && (result & 1u))) ++result;
        return static_cast<std::uint16_t>(sign | result);
    }

    float HalfToFloat(std::uint16_t a_half) noexcept
    {
        const std::uint32_t sign = static_cast<std::uint32_t>(a_half & 0x8000u) << 16;
        std::uint32_t exponent = (a_half >> 10) & 0x1Fu;
        std::uint32_t mantissa = a_half & 0x3FFu;
        if (exponent == 0x1F) return std::bit_cast<float>(sign | 0x7F800000u | (mantissa << 13));
        if (exponent == 0) {
            if (mantissa == 0) return std::bit_cast<float>(sign);
            exponent = 1;
            while ((mantissa & 0x400u) == 0) {
                mantissa <<= 1;
                --exponent;
            }
            mantissa &= 0x3FFu;
            return std::bit_cast<float>(sign | ((exponent + 112u) << 23) | (mantissa << 13));
        }
        return std::bit_cast<float>(sign | ((exponent + 112u) << 23) | (mantissa << 13));
    }

    float VanillaHeight(const float* a_vanilla, int a_x, int a_y) noexcept
    {
        const int qx = a_x >= 16 ? 1 : 0;
        const int qy = a_y >= 16 ? 1 : 0;
        return a_vanilla[(qy * 2 + qx) * kCoarseQuadVertexCount + (a_y - qy * 16) * kCoarseQuadVerts + (a_x - qx * 16)];
    }

    ZOrigin LandZOrigin(const Btd4File& a_file, const CellData& a_cell, const float* a_vanilla, float a_baseHeight, float a_maxResidual)
    {
        ZOrigin result;
        result.origin = a_baseHeight;
        for (int y = 0; y < kCoarseCellVerts; ++y)
            for (int x = 0; x < kCoarseCellVerts; ++x) {
                const float offset = a_file.WorldHeight(a_cell.heights[static_cast<std::size_t>(y * 4) * kCellVerts + x * 4]) - VanillaHeight(a_vanilla, x, y);
                const float residual = std::fabs(offset - a_baseHeight);
                result.residual = std::max(result.residual, residual);
                if (residual > a_maxResidual) ++result.outliers;
            }
        result.ok = std::isfinite(a_baseHeight) && result.outliers <= kMaxHeightOutliers;
        return result;
    }

    float CoarseSurfaceHeight(const float* a_vanilla, int a_x, int a_y) noexcept
    {
        int cx = a_x / 4;
        int cy = a_y / 4;
        float fx = static_cast<float>(a_x % 4) / 4.0f;
        float fy = static_cast<float>(a_y % 4) / 4.0f;
        if (cx == 32) {
            cx = 31;
            fx = 1.0f;
        }
        if (cy == 32) {
            cy = 31;
            fy = 1.0f;
        }
        const float ll = VanillaHeight(a_vanilla, cx, cy);
        const float lr = VanillaHeight(a_vanilla, cx + 1, cy);
        const float ul = VanillaHeight(a_vanilla, cx, cy + 1);
        const float ur = VanillaHeight(a_vanilla, cx + 1, cy + 1);
        if (((cx ^ cy) & 1) == 0) {
            // Diagonal LL-UR: triangles (UR,UL,LL) and (LL,LR,UR).
            return fx >= fy ? ll + fx * (lr - ll) + fy * (ur - lr) : ll + fy * (ul - ll) + fx * (ur - ul);
        }
        // Diagonal UL-LR: triangles (UL,LL,LR) and (LR,UR,UL).
        return fx + fy <= 1.0f ? ll + fx * (lr - ll) + fy * (ul - ll) : ur + (1.0f - fx) * (ul - ur) + (1.0f - fy) * (lr - ur);
    }

    std::vector<float> BuildHeightApron(const Btd4File& a_file, const CellData& a_cell, const NeighbourCells& a_neighbours, const float* a_vanilla, float a_origin, float a_maxDeviation)
    {
        std::vector<float> apron(static_cast<std::size_t>(kApronVerts) * kApronVerts, 0.0f);
        const auto at = [&](int a_x, int a_y) -> float& { return apron[static_cast<std::size_t>(a_y + 1) * kApronVerts + (a_x + 1)]; };
        const auto rel = [&](const CellData& a_data, int a_x, int a_y) {
            return a_file.WorldHeight(a_data.heights[static_cast<std::size_t>(a_y) * kCellVerts + a_x]) - a_origin;
        };
        for (int y = 0; y < kCellVerts; ++y) {
            for (int x = 0; x < kCellVerts; ++x) {
                float value = rel(a_cell, x, y);
                if (a_maxDeviation >= 0.0f) {
                    const float coarse = CoarseSurfaceHeight(a_vanilla, x, y);
                    value = std::clamp(value, coarse - a_maxDeviation, coarse + a_maxDeviation);
                }
                at(x, y) = value;
            }
        }
        for (int i = 0; i < kCellVerts; ++i) {
            at(-1, i) = a_neighbours.west ? rel(*a_neighbours.west, kCellVerts - 2, i) : 2.0f * at(0, i) - at(1, i);
            at(kCellVerts, i) = a_neighbours.east ? rel(*a_neighbours.east, 1, i) : 2.0f * at(kCellVerts - 1, i) - at(kCellVerts - 2, i);
            at(i, -1) = a_neighbours.south ? rel(*a_neighbours.south, i, kCellVerts - 2) : 2.0f * at(i, 0) - at(i, 1);
            at(i, kCellVerts) = a_neighbours.north ? rel(*a_neighbours.north, i, 1) : 2.0f * at(i, kCellVerts - 1) - at(i, kCellVerts - 2);
        }
        at(-1, -1) = at(-1, 0) + at(0, -1) - at(0, 0);
        at(kCellVerts, -1) = at(kCellVerts, 0) + at(kCellVerts - 1, -1) - at(kCellVerts - 1, 0);
        at(-1, kCellVerts) = at(-1, kCellVerts - 1) + at(0, kCellVerts) - at(0, kCellVerts - 1);
        at(kCellVerts, kCellVerts) = at(kCellVerts, kCellVerts - 1) + at(kCellVerts - 1, kCellVerts) - at(kCellVerts - 1, kCellVerts - 1);
        return apron;
    }

    std::optional<LayerSlots> MatchLayers(const void* a_base, std::span<const void* const> a_overlays, std::span<const void* const, kLayersPerQuad> a_layers)
    {
        if (!a_base) return std::nullopt;
        std::array<const void*, kDrawnLayers> drawn{ a_base };
        std::size_t count = 1;
        for (const auto* overlay : a_overlays) {
            if (!overlay || std::find(drawn.begin(), drawn.begin() + count, overlay) != drawn.begin() + count) continue;
            if (count == kDrawnLayers) break;
            drawn[count++] = overlay;
        }
        LayerSlots slots{};
        for (std::size_t i = 0; i < kLayersPerQuad; ++i) {
            const auto found = std::find(drawn.begin(), drawn.begin() + count, a_layers[i]);
            slots[i] = a_layers[i] && found != drawn.begin() + count ? static_cast<std::int8_t>(found - drawn.begin()) : std::int8_t{ -1 };
        }
        for (std::size_t i = 0; i < count; ++i)
            if (std::ranges::find(slots, static_cast<std::int8_t>(i)) == slots.end()) return std::nullopt;
        return slots;
    }

    std::optional<std::array<LandVertex, kCoarseQuadVertexCount>> CoarseVertices(std::span<const LandVertex> a_mesh)
    {
        for (std::size_t step = 1; step <= 8; step *= 2) {
            const std::size_t side = (kCoarseQuadVerts - 1) * step + 1;
            if (a_mesh.size() != side * side) continue;
            std::array<LandVertex, kCoarseQuadVertexCount> coarse{};
            for (std::size_t i = 0; i < coarse.size(); ++i)
                coarse[i] = a_mesh[i / kCoarseQuadVerts * step * side + i % kCoarseQuadVerts * step];
            return coarse;
        }
        return std::nullopt;
    }

    std::vector<LandVertex> BuildQuadrantVertices(int a_quadrant, const std::array<LandVertex, kCoarseQuadVertexCount>& a_coarse, const QuadrantInputs& a_inputs)
    {
        const auto& apron = *a_inputs.apron;
        const auto height = [&](int a_x, int a_y) { return apron[static_cast<std::size_t>(a_y + 1) * kApronVerts + (a_x + 1)]; };
        const int qx = a_quadrant & 1;
        const int qy = a_quadrant >> 1;

        std::vector<LandVertex> vertices;
        vertices.reserve(kQuadVertexCount);
        for (int row = 0; row < kQuadVerts; ++row) {
            for (int column = 0; column < kQuadVerts; ++column) {
                const int cx = column / 4;
                const int cy = row / 4;
                const int nx = std::min(cx + 1, kCoarseQuadVerts - 1);
                const int ny = std::min(cy + 1, kCoarseQuadVerts - 1);
                const float fx = static_cast<float>(column % 4) * 0.25f;
                const float fy = static_cast<float>(row % 4) * 0.25f;
                const auto& c00 = a_coarse[cy * kCoarseQuadVerts + cx];
                const auto& c10 = a_coarse[cy * kCoarseQuadVerts + nx];
                const auto& c01 = a_coarse[ny * kCoarseQuadVerts + cx];
                const auto& c11 = a_coarse[ny * kCoarseQuadVerts + nx];

                LandVertex vertex{};
                for (std::size_t i = 0; i < 4; ++i)
                    vertex.position[i] = LerpHalf(c00.position[i], c10.position[i], c01.position[i], c11.position[i], fx, fy);
                for (std::size_t i = 0; i < 2; ++i)
                    vertex.uv[i] = LerpHalf(c00.uv[i], c10.uv[i], c01.uv[i], c11.uv[i], fx, fy);
                vertex.normal[3] = LerpSigned(c00.normal[3], c10.normal[3], c01.normal[3], c11.normal[3], fx, fy);
                for (std::size_t i = 0; i < 4; ++i)
                    vertex.tangent[i] = LerpSigned(c00.tangent[i], c10.tangent[i], c01.tangent[i], c11.tangent[i], fx, fy);
                vertex.color = LerpBytes(c00.color, c10.color, c01.color, c11.color, fx, fy);
                vertex.land = LerpBytes(c00.land, c10.land, c01.land, c11.land, fx, fy);
                vertex.land = PackWeights({ vertex.land[0], vertex.land[1], vertex.land[2], vertex.land[3] });
                if (a_inputs.alphas)
                    vertex.land = DenseWeights(a_inputs.alphas + static_cast<std::size_t>(a_quadrant) * kQuadAlphaBytes,
                        static_cast<std::size_t>(row) * kQuadVerts + column, a_inputs.slots, vertex.land);

                const int gx = qx * 64 + column;
                const int gy = qy * 64 + row;
                vertex.position[2] = FloatToHalf(height(gx, gy));
                const float dzdx = (height(gx + 1, gy) - height(gx - 1, gy)) / (2.0f * kSampleSpacing);
                const float dzdy = (height(gx, gy + 1) - height(gx, gy - 1)) / (2.0f * kSampleSpacing);
                const float length = std::sqrt(dzdx * dzdx + dzdy * dzdy + 1.0f);
                vertex.normal[0] = NormalByte(-dzdx / length);
                vertex.normal[1] = NormalByte(-dzdy / length);
                vertex.normal[2] = NormalByte(1.0f / length);

                if (a_inputs.colors) {
                    const auto* rgb = a_inputs.colors + (static_cast<std::size_t>(gy) * kCellVerts + gx) * 3;
                    vertex.color = { rgb[0], rgb[1], rgb[2], 0xFF };
                }
                vertices.push_back(vertex);
            }
        }

        const auto appendSkirt = [&](auto a_index) {
            for (int i = 0; i < kQuadVerts; ++i) {
                auto vertex = vertices[static_cast<std::size_t>(a_index(i))];
                vertex.position[2] = FloatToHalf(HalfToFloat(vertex.position[2]) - kSkirtDepth);
                vertices.push_back(vertex);
            }
        };
        appendSkirt([](int i) { return i * kQuadVerts; });                    // west
        appendSkirt([](int i) { return i * kQuadVerts + kQuadVerts - 1; });   // east
        appendSkirt([](int i) { return i; });                                 // south
        appendSkirt([](int i) { return (kQuadVerts - 1) * kQuadVerts + i; });  // north
        return vertices;
    }

    std::vector<std::uint16_t> BuildQuadrantIndices(bool a_fixedDiagonal)
    {
        std::vector<std::uint16_t> indices;
        indices.reserve(kQuadTriangleCount * 3);
        for (int row = 0; row < kQuadVerts - 1; ++row) {
            for (int column = 0; column < kQuadVerts - 1; ++column) {
                const auto ll = static_cast<std::uint16_t>(row * kQuadVerts + column);
                const auto lr = static_cast<std::uint16_t>(ll + 1);
                const auto ul = static_cast<std::uint16_t>(ll + kQuadVerts);
                const auto ur = static_cast<std::uint16_t>(ul + 1);
                // Same emission order as the engine's 17x17 generator.
                if (a_fixedDiagonal || ((row ^ column) & 1) == 0)
                    indices.insert(indices.end(), { ur, ul, ll, ll, lr, ur });
                else
                    indices.insert(indices.end(), { ul, ll, lr, lr, ur, ul });
            }
        }
        const auto appendSkirt = [&](std::size_t a_skirt, auto a_top) {
            const auto base = static_cast<std::uint16_t>(kQuadGridVertexCount + a_skirt * kQuadVerts);
            for (int i = 0; i < kQuadVerts - 1; ++i) {
                const auto t0 = static_cast<std::uint16_t>(a_top(i));
                const auto t1 = static_cast<std::uint16_t>(a_top(i + 1));
                const auto b0 = static_cast<std::uint16_t>(base + i);
                const auto b1 = static_cast<std::uint16_t>(base + i + 1);
                indices.insert(indices.end(), { t0, t1, b1, t0, b1, b0, t0, b1, t1, t0, b0, b1 });
            }
        };
        appendSkirt(0, [](int i) { return i * kQuadVerts; });
        appendSkirt(1, [](int i) { return i * kQuadVerts + kQuadVerts - 1; });
        appendSkirt(2, [](int i) { return i; });
        appendSkirt(3, [](int i) { return (kQuadVerts - 1) * kQuadVerts + i; });
        return indices;
    }

    Bounds ComputeBounds(std::span<const LandVertex> a_vertices)
    {
        std::array<float, 3> low{ std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
        std::array<float, 3> high{ std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() };
        for (const auto& vertex : a_vertices)
            for (std::size_t i = 0; i < 3; ++i) {
                const float value = HalfToFloat(vertex.position[i]);
                low[i] = std::min(low[i], value);
                high[i] = std::max(high[i], value);
            }
        Bounds bounds;
        for (std::size_t i = 0; i < 3; ++i) bounds.center[i] = (low[i] + high[i]) * 0.5f;
        float radiusSquared = 0.0f;
        for (const auto& vertex : a_vertices) {
            float distance = 0.0f;
            for (std::size_t i = 0; i < 3; ++i) {
                const float delta = HalfToFloat(vertex.position[i]) - bounds.center[i];
                distance += delta * delta;
            }
            radiusSquared = std::max(radiusSquared, distance);
        }
        bounds.radius = std::sqrt(radiusSquared);
        return bounds;
    }

    bool ParseGrassPoints(std::span<const std::uint8_t> a_raw, std::size_t a_pluginCount, GrassPoints& a_out, std::string& a_error)
    {
        a_out = {};
        std::size_t position = 0;
        const auto take = [&](std::size_t a_count) -> const std::uint8_t* {
            if (a_raw.size() - position < a_count) return nullptr;
            const auto* bytes = a_raw.data() + position;
            position += a_count;
            return bytes;
        };
        const auto u16 = [](const std::uint8_t* a_bytes) { return static_cast<std::uint16_t>(a_bytes[0] | (a_bytes[1] << 8)); };
        const auto f32 = [](const std::uint8_t* a_bytes) { return std::bit_cast<float>(ReadU32(a_bytes)); };

        const auto* head = take(1);
        if (!head || *head == 0) {
            a_error = "empty grass table";
            return false;
        }
        a_out.grasses.resize(*head);
        for (auto& grass : a_out.grasses) {
            const auto* row = take(kGrassPointGrassBytes);
            if (!row) {
                a_error = "truncated grass table";
                return false;
            }
            grass.form = { row[0], ReadU32(row + 1) };
            if (grass.form.plugin >= a_pluginCount || grass.form.objectId == 0) {
                a_error = "grass reference invalid";
                return false;
            }
            grass.density = row[5];
            grass.minSlope = row[6];
            grass.maxSlope = row[7];
            grass.flags = row[8];
            grass.waterAbove = u16(row + 9);
            grass.waterBelow = u16(row + 11);
            grass.heightRange = f32(row + 13);
            grass.colorRange = f32(row + 17);
            grass.wavePeriod = f32(row + 21);
            grass.freqBase = f32(row + 25);
            grass.sharp = f32(row + 29);
            grass.cover = f32(row + 33);
            grass.lodBlend = f32(row + 37);
        }
        const auto* countBytes = take(2);
        if (!countBytes || u16(countBytes) > kMaxGrassRuns) {
            a_error = "run count invalid";
            return false;
        }
        a_out.runs.resize(u16(countBytes));
        std::optional<std::array<std::uint8_t, 3>> previous;
        for (auto& run : a_out.runs) {
            const auto* header = take(kGrassRunHeaderBytes);
            if (!header) {
                a_error = "truncated run";
                return false;
            }
            run.blockX = header[0];
            run.blockY = header[1];
            run.paramIndex = header[2];
            run.grass = header[3];
            run.seedAfter = static_cast<std::int32_t>(ReadU32(header + 4));
            run.pointCount = u16(header + 8);
            run.firstPoint = static_cast<std::uint32_t>(a_out.points.size());
            const std::array key{ run.blockX, run.blockY, run.paramIndex };
            if (previous && *previous >= key) {
                a_error = "runs not strictly ascending";
                return false;
            }
            previous = key;
            if (run.blockX >= kGrassBlocksPerAxis || run.blockY >= kGrassBlocksPerAxis || run.paramIndex >= kGrassParamsPerBlock ||
                run.grass >= a_out.grasses.size() || run.pointCount == 0 || run.pointCount > kMaxGrassRunPoints) {
                a_error = "run header out of range";
                return false;
            }
            if (a_out.points.size() + run.pointCount > kMaxCellGrassPoints) {
                a_error = "too many points";
                return false;
            }
            const auto* bytes = take(static_cast<std::size_t>(run.pointCount) * 4);
            if (!bytes) {
                a_error = "truncated points";
                return false;
            }
            for (std::size_t i = 0; i < run.pointCount; ++i) {
                const GrassPoint point{ static_cast<std::int16_t>(u16(bytes + i * 4)), static_cast<std::int16_t>(u16(bytes + i * 4 + 2)) };
                if (point.x < kGrassPointMin || point.x > kGrassPointMax || point.y < kGrassPointMin || point.y > kGrassPointMax) {
                    a_error = "point outside its block window";
                    return false;
                }
                a_out.points.push_back(point);
            }
        }
        if (position != a_raw.size()) {
            a_error = "trailing bytes";
            return false;
        }
        return true;
    }

    float SourceRandom(std::int32_t a_seed) noexcept
    {
        // generate_canonical<float, 24> over one 32-bit draw, scaled to [0, 0.99999).
        static const auto table = [] {
            std::array<float, 2048> values{};
            std::mt19937 generator(1);
            for (auto& value : values) value = static_cast<float>(generator()) / 4294967296.0f * 0.99999f;
            return values;
        }();
        return table[static_cast<std::uint32_t>(a_seed) & 0x7FFu];
    }

    float SlopeCosine(std::uint8_t a_degrees) noexcept
    {
        constexpr double kStep = 6.283185307179586 / 512.0;
        const int index = static_cast<int>(static_cast<float>(a_degrees) * (512.0f / 360.0f)) & 0x1FF;
        return static_cast<float>(std::cos(index * kStep));
    }

    float HalfRound(float a_value) noexcept
    {
        return HalfToFloat(FloatToHalf(a_value));
    }

    std::array<float, 2> GrassPointLocal(const GrassPointRun& a_run, GrassPoint a_point) noexcept
    {
        return { static_cast<float>(a_run.blockX * kGrassBlockUnits) + static_cast<float>(a_point.x) / kGrassPointUnits,
                 static_cast<float>(a_run.blockY * kGrassBlockUnits) + static_cast<float>(a_point.y) / kGrassPointUnits };
    }

    bool SourceWaterKeeps(const GrassPointGrass& a_grass, float a_z, float a_waterHeight) noexcept
    {
        const bool noAbove = a_grass.waterAbove == kNoWaterDistance;
        const bool noBelow = a_grass.waterBelow == kNoWaterDistance;
        const float above = noAbove ? std::numeric_limits<float>::max() : a_waterHeight + static_cast<float>(a_grass.waterAbove);
        // FLT_MIN rather than -FLT_MAX on purpose: without a lower bound, nothing at or below zero is kept.
        const float below = noBelow ? std::numeric_limits<float>::min() : a_waterHeight - static_cast<float>(a_grass.waterBelow);
        if (a_grass.flags & kGrassInvertWater) return below <= a_z && a_z <= above;
        return (noAbove || a_z < a_waterHeight || a_z > above) && (noBelow || a_z < below || a_z > a_waterHeight);
    }

    bool SourceSlopeKeeps(const GrassPointGrass& a_grass, float a_normalZ) noexcept
    {
        return SlopeCosine(a_grass.maxSlope) <= a_normalZ && a_normalZ <= SlopeCosine(a_grass.minSlope);
    }

    GrassDraw DrawGrassInstance(std::int32_t& a_seed, float a_heightRange) noexcept
    {
        const auto next = [&] {
            const float value = SourceRandom(a_seed);
            a_seed = static_cast<std::int32_t>(static_cast<std::uint32_t>(a_seed) + 1u);
            return value;
        };
        GrassDraw draw;
        draw.angle = next() * 6.2831855f;
        draw.scaleOffset = (2.0f * next() - 1.0f) * a_heightRange;
        return draw;
    }

    Matrix3 GrassRotation(float a_angle, bool a_fitToSlope, const std::array<float, 3>& a_normal) noexcept
    {
        const float s = std::cos(a_angle);
        const float c = std::sin(a_angle);
        const Matrix3 rz{ { { s, c, 0.0f }, { -c, s, 0.0f }, { 0.0f, 0.0f, 1.0f } } };
        if (!a_fitToSlope) return rz;
        const auto& n = a_normal;
        const float ax = std::fabs(n[0]);
        const float ay = std::fabs(n[1]);
        const float az = std::fabs(n[2]);
        std::array<float, 3> t{};
        if (ax <= ay && ax <= az)
            t = { 0.0f, -n[2], n[1] };
        else if (ay <= az)
            t = { -n[2], 0.0f, n[0] };
        else
            t = { -n[1], n[0], 0.0f };
        const float length = std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
        for (auto& value : t) value = length > 1e-6f ? value / length : 0.0f;
        const std::array<float, 3> cross{ t[1] * n[2] - n[1] * t[2], n[0] * t[2] - t[0] * n[2], n[1] * t[0] - n[0] * t[1] };
        const Matrix3 basis{ cross, t, n };
        Matrix3 out{};
        for (std::size_t row = 0; row < 3; ++row)
            for (std::size_t column = 0; column < 3; ++column)
                for (std::size_t k = 0; k < 3; ++k) out[row][column] += rz[row][k] * basis[k][column];
        return out;
    }

    std::array<std::uint16_t, kGrassInstanceHalfs> PackGrassInstance(float a_x, float a_y, float a_z, float a_colour, const Matrix3& a_rotation, float a_scaleOffset) noexcept
    {
        const auto& m = a_rotation;
        const std::array<float, kGrassInstanceHalfs> values{ a_x, a_y, a_z, a_colour, m[0][0], m[1][0], m[2][0], m[1][2],
            m[0][1], m[1][1], m[2][1], m[2][2], m[0][2], a_scaleOffset, 0.0f, 0.0f };
        std::array<std::uint16_t, kGrassInstanceHalfs> out{};
        for (std::size_t i = 0; i < out.size(); ++i) out[i] = FloatToHalf(values[i]);
        return out;
    }

    SurfaceSample SampleApronSurface(const std::vector<float>& a_apron, float a_x, float a_y) noexcept
    {
        SurfaceSample sample;
        if (a_apron.size() != static_cast<std::size_t>(kApronVerts) * kApronVerts || !std::isfinite(a_x) || !std::isfinite(a_y)) return sample;
        const float gx = std::clamp(a_x / kSampleSpacing, -1.0f, static_cast<float>(kCellVerts));
        const float gy = std::clamp(a_y / kSampleSpacing, -1.0f, static_cast<float>(kCellVerts));
        const int ix = std::clamp(static_cast<int>(std::floor(gx)), -1, kCellVerts - 1);
        const int iy = std::clamp(static_cast<int>(std::floor(gy)), -1, kCellVerts - 1);
        const float fx = gx - static_cast<float>(ix);
        const float fy = gy - static_cast<float>(iy);
        const auto h = [&](int a_column, int a_row) { return a_apron[static_cast<std::size_t>(a_row + 1) * kApronVerts + (a_column + 1)]; };
        const float ll = h(ix, iy);
        const float lr = h(ix + 1, iy);
        const float ul = h(ix, iy + 1);
        const float ur = h(ix + 1, iy + 1);
        float dx = 0.0f;
        float dy = 0.0f;
        // Same checkerboard as BuildQuadrantIndices (quadrants start on even samples).
        if (((ix ^ iy) & 1) == 0) {
            if (fx >= fy) {
                sample.z = ll + fx * (lr - ll) + fy * (ur - lr);
                dx = lr - ll;
                dy = ur - lr;
            } else {
                sample.z = ll + fy * (ul - ll) + fx * (ur - ul);
                dx = ur - ul;
                dy = ul - ll;
            }
        } else if (fx + fy <= 1.0f) {
            sample.z = ll + fx * (lr - ll) + fy * (ul - ll);
            dx = lr - ll;
            dy = ul - ll;
        } else {
            sample.z = ur + (1.0f - fx) * (ul - ur) + (1.0f - fy) * (lr - ur);
            dx = ur - ul;
            dy = ur - lr;
        }
        dx /= kSampleSpacing;
        dy /= kSampleSpacing;
        const float length = std::sqrt(dx * dx + dy * dy + 1.0f);
        sample.normal = { -dx / length, -dy / length, 1.0f / length };
        return sample;
    }

    std::int32_t GrassGroupOrigin(std::int32_t a_cell) noexcept
    {
        return 12 * (a_cell / 12);
    }

    std::size_t PlaceGrassRun(const GrassPointGrass& a_grass, const GrassPointRun& a_run, std::span<const GrassPoint> a_points, const GrassPlacementFrame& a_frame, std::vector<std::uint16_t>& a_out)
    {
        if (!a_frame.apron) return 0;
        const auto& apron = *a_frame.apron;
        const float heightRange = std::isfinite(a_grass.heightRange) ? a_grass.heightRange : 0.0f;
        const bool fitToSlope = (a_grass.flags & kGrassFitToSlope) != 0;
        const float groupX = static_cast<float>(a_frame.cellX - GrassGroupOrigin(a_frame.cellX)) * 4096.0f;
        const float groupY = static_cast<float>(a_frame.cellY - GrassGroupOrigin(a_frame.cellY)) * 4096.0f;
        std::int32_t seed = a_run.seedAfter;
        std::size_t kept = 0;
        for (std::size_t index = 0; index < a_points.size(); ++index) {
            const auto point = a_points[index];
            const auto local = GrassPointLocal(a_run, point);
            const float qx = HalfRound(local[0]);
            const float qy = HalfRound(local[1]);
            const auto test = SampleApronSurface(apron, qx, qy);
            const float z = test.z + a_frame.baseHeight;
            if (!SourceWaterKeeps(a_grass, z, a_frame.waterHeight) || !SourceSlopeKeeps(a_grass, test.normal[2])) continue;
            const auto draw = DrawGrassInstance(seed, heightRange);
            // Thinned after the draw, so the points that stay keep their full-density rotation and scale.
            if (!KeepGrassPoint(a_frame.cellX, a_frame.cellY, a_run.firstPoint + static_cast<std::uint32_t>(index), a_run.grass, a_frame.density)) continue;
            // The instance position is quantized again relative to the 12x12-cell group; z
            // follows the ground under that quantized position.
            const float x = HalfRound(groupX + qx);
            const float y = HalfRound(groupY + qy);
            if (std::ranges::any_of(a_frame.masks, [&](auto mask) {
                return mask(a_frame.cellX * 4096.f + (x - groupX), a_frame.cellY * 4096.f + (y - groupY));
            })) continue;
            const float instanceZ = SampleApronSurface(apron, x - groupX, y - groupY).z + a_frame.baseHeight;
            const auto packed = PackGrassInstance(x, y, instanceZ, a_frame.colour, GrassRotation(draw.angle, fitToSlope, test.normal), draw.scaleOffset);
            a_out.insert(a_out.end(), packed.begin(), packed.end());
            ++kept;
        }
        return kept;
    }

    bool KeepGrassPoint(std::int32_t a_cellX, std::int32_t a_cellY, std::uint32_t a_point, std::uint8_t a_grass, float a_density) noexcept
    {
        if (!(a_density < 1.0f)) return true;
        if (!(a_density > 0.0f)) return false;
        const auto mix = [](std::uint64_t a_value) {  // splitmix64 finalizer
            a_value = (a_value ^ (a_value >> 30)) * 0xBF58476D1CE4E5B9ull;
            a_value = (a_value ^ (a_value >> 27)) * 0x94D049BB133111EBull;
            return a_value ^ (a_value >> 31);
        };
        const auto hash = mix(mix(CellKey(a_cellX, a_cellY)) ^ ((static_cast<std::uint64_t>(a_point) << 8) | a_grass));
        return static_cast<float>(hash >> 40) * (1.0f / 16777216.0f) < a_density;
    }

    std::uint32_t InstanceRoom(std::uint32_t a_current, std::uint32_t a_halfsPerInstance) noexcept
    {
        if (a_halfsPerInstance == 0) return 0;
        const std::uint32_t total = (0x40000u - 1u) / (2u * a_halfsPerInstance);
        return total > a_current ? total - a_current : 0;
    }
}
