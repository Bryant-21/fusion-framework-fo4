#include "core/Crosshairs.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <set>

namespace fusionui::core::crosshairs {
    bool ValidGame(std::string_view game) { return std::ranges::find(Games, game) != Games.end(); }

    bool ValidKey(std::string_view key) {
        return !key.empty() && key.size() <= MaxKeyLength && key.front() != '.' && key.back() != '.' &&
               key.find("..") == key.npos && std::ranges::all_of(key, [](char c) {
                   return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
               });
    }

    std::string CustomKey(std::string_view game, std::string_view filename) {
        if (!ValidGame(game)) return {};
        std::string normalized(filename);
        for (auto& c : normalized) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        auto key = "custom." + std::string(game) + "." + normalized;
        if (ValidKey(key)) return key;
        std::uint64_t hash = 14695981039346656037ULL;
        for (const unsigned char c : normalized) hash = (hash ^ c) * 1099511628211ULL;
        return std::format("custom.{}.id-{:016x}", game, hash);
    }

    Catalog Parse(const nlohmann::json& document) {
        Catalog out;
        if (!document.is_object() || !document.contains("version") || document["version"] != 1 ||
            !document.contains("crosshairs") || !document["crosshairs"].is_array() || document["crosshairs"].size() > 256) {
            out.warnings.emplace_back("Invalid built-in crosshair catalog (expected version 1).");
            return out;
        }
        std::set<std::string> keys, defaults;
        for (const auto& row : document["crosshairs"]) {
            if (!row.is_object() || !row.contains("key") || !row["key"].is_string() ||
                !row.contains("label") || !row["label"].is_string() || !row.contains("game") || !row["game"].is_string() ||
                (row.contains("default") && !row["default"].is_boolean())) {
                out.warnings.emplace_back("Skipped an invalid built-in crosshair entry.");
                continue;
            }
            fusionui::crosshairs::Entry entry{row["key"].get<std::string>(), row["label"].get<std::string>(),
                                          row["game"].get<std::string>(), row.value("default", false)};
            if (!ValidGame(entry.game) || !ValidKey(entry.key) || !entry.key.starts_with(entry.game + ".crosshair.") ||
                entry.label.empty() || entry.label.size() > 80 || !keys.insert(entry.key).second) {
                out.warnings.emplace_back("Skipped an invalid or duplicate built-in crosshair: " + entry.key);
                continue;
            }
            if (entry.isDefault && !defaults.insert(entry.game).second) {
                entry.isDefault = false;
                out.warnings.emplace_back("Ignored a second default crosshair for " + entry.game);
            }
            out.entries.push_back(std::move(entry));
        }
        return out;
    }

    const fusionui::crosshairs::Entry* Resolve(std::span<const fusionui::crosshairs::Entry> entries,
                                          std::string_view choice, std::string_view game) {
        if (choice == "none") return nullptr;
        if (game == "fo3") game = "fnv";
        const std::string legacy = choice.starts_with("fo3.crosshair.") ? "fnv" + std::string(choice.substr(3)) : "";
        if (!legacy.empty()) choice = legacy;
        if (choice != "theme")
            for (const auto& entry : entries)
                if (entry.key == choice) return &entry;
        for (const bool custom : {true, false})
            for (const auto candidate : {game, game == "fnv" && custom ? std::string_view("fo3") : std::string_view{}})
                for (const auto& entry : entries)
                    if (!candidate.empty() && entry.game == candidate && entry.isDefault && entry.custom == custom) return &entry;
        return nullptr;
    }

    std::vector<std::pair<std::string, Contours>> ParseShapes(const nlohmann::json& document) {
        std::vector<std::pair<std::string, Contours>> out;
        if (!document.is_object() || document.value("version", 0) != 1 || !document.contains("shapes") || !document["shapes"].is_object())
            return out;
        for (const auto& [key, value] : document["shapes"].items()) {
            if (!ValidKey(key) || !value.is_array()) continue;
            Contours contours;
            for (const auto& contour : value) {
                if (!contour.is_array() || contour.size() < 6 || contour.size() % 2) continue;
                std::vector<float> points;
                points.reserve(contour.size());
                for (const auto& v : contour)
                    if (v.is_number()) points.push_back(std::clamp(v.get<float>(), -1.0F, 101.0F));
                if (points.size() == contour.size()) contours.push_back(std::move(points));
            }
            if (!contours.empty()) out.emplace_back(key, std::move(contours));
        }
        return out;
    }

    int RasterBucket(float pixels) {
        for (int step = 20; step < 46; ++step) {
            const int size = static_cast<int>(std::ceil(std::exp2(step / 4.0)));
            if (size >= pixels) return size;
        }
        return static_cast<int>(std::ceil(std::exp2(46 / 4.0)));
    }

    std::vector<std::uint8_t> Rasterize(const Contours& contours, int size) {
        constexpr int kSamples = 16;  // sub-scanlines per row; horizontal coverage is exact
        struct Edge { float x0, y0, x1, y1; };
        std::vector<Edge> edges;
        std::vector<std::vector<std::uint32_t>> rows(static_cast<std::size_t>(size));
        const float scale = static_cast<float>(size) / 100.0F;
        for (const auto& contour : contours) {
            const std::size_t n = contour.size() / 2;
            for (std::size_t i = 0; i < n; ++i) {
                const std::size_t j = (i + 1) % n;
                const Edge edge{contour[2 * i] * scale, contour[2 * i + 1] * scale, contour[2 * j] * scale, contour[2 * j + 1] * scale};
                if (edge.y0 == edge.y1) continue;
                const int first = std::max(0, static_cast<int>(std::floor(std::min(edge.y0, edge.y1))));
                const int last = std::min(size - 1, static_cast<int>(std::ceil(std::max(edge.y0, edge.y1))) - 1);
                for (int row = first; row <= last; ++row) rows[static_cast<std::size_t>(row)].push_back(static_cast<std::uint32_t>(edges.size()));
                edges.push_back(edge);
            }
        }
        std::vector<std::uint8_t> alpha(static_cast<std::size_t>(size) * static_cast<std::size_t>(size));
        std::vector<float> partial(static_cast<std::size_t>(size) + 1), runs(static_cast<std::size_t>(size) + 1), xs;
        for (int row = 0; row < size; ++row) {
            const auto& active = rows[static_cast<std::size_t>(row)];
            if (active.empty()) continue;
            std::ranges::fill(partial, 0.0F);
            std::ranges::fill(runs, 0.0F);
            for (int s = 0; s < kSamples; ++s) {
                const float y = static_cast<float>(row) + (static_cast<float>(s) + 0.5F) / kSamples;
                xs.clear();
                for (const auto index : active) {
                    const auto& e = edges[index];
                    if (y >= std::min(e.y0, e.y1) && y < std::max(e.y0, e.y1)) xs.push_back(e.x0 + (y - e.y0) * (e.x1 - e.x0) / (e.y1 - e.y0));
                }
                std::ranges::sort(xs);
                for (std::size_t k = 0; k + 1 < xs.size(); k += 2) {
                    const float a = std::clamp(xs[k], 0.0F, static_cast<float>(size)), b = std::clamp(xs[k + 1], 0.0F, static_cast<float>(size));
                    if (b <= a) continue;
                    const int i0 = static_cast<int>(a), i1 = static_cast<int>(b);
                    if (i0 == i1) {
                        partial[static_cast<std::size_t>(i0)] += b - a;
                        continue;
                    }
                    partial[static_cast<std::size_t>(i0)] += static_cast<float>(i0 + 1) - a;
                    runs[static_cast<std::size_t>(i0) + 1] += 1.0F;  // whole pixels i0+1 .. i1-1, summed below
                    runs[static_cast<std::size_t>(i1)] -= 1.0F;
                    partial[static_cast<std::size_t>(i1)] += b - static_cast<float>(i1);
                }
            }
            float run = 0.0F;
            for (int x = 0; x < size; ++x) {
                run += runs[static_cast<std::size_t>(x)];
                const float cover = (partial[static_cast<std::size_t>(x)] + run) / kSamples;
                alpha[static_cast<std::size_t>(row) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x)] =
                    static_cast<std::uint8_t>(std::clamp(cover, 0.0F, 1.0F) * 255.0F + 0.5F);
            }
        }
        return alpha;
    }
}

namespace fusionui::crosshairs {
    bool Pickable(const Entry& entry) {
        // A *_ring is the fixed half of a weapon crosshair (the sniper's ring), drawn only under its ticks.
        return entry.custom || (entry.key.find(".crosshair.scope_") == std::string::npos && entry.key.find(".crosshair.ship_") == std::string::npos &&
                                !entry.key.ends_with("_ring"));
    }
}
