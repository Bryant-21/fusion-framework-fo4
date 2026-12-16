#pragma once
// The pure rules of the item render service (ItemRender.h): what a stack renders as, its cache key, the render queue's
// stepping, the renders kept, and how flat apparel is framed.
#include "fusionframework/icons/Cache.h"
#include "fusionframework/icons/Raster.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <format>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace fusionframework::icons {
    // Weapons, power armor and any playable apparel render from their model. Skins and race armor are non-playable:
    // nothing the player could hold.
    enum class Render { None, Weapon, Apparel, PowerArmor };
    inline Render RenderOf(bool weapon, bool armor, bool powerArmor, bool nonPlayable) {
        if (weapon) return Render::Weapon;
        if (!armor || nonPlayable) return Render::None;
        return powerArmor ? Render::PowerArmor : Render::Apparel;
    }

    struct ModIndex {
        std::uint32_t objectID;
        std::uint8_t index, rank, disabled;
    };
    // Save-local forms (created, or a created mod) add the load epoch: their IDs name other forms in the next save.
    inline std::string RenderKeyOf(Render render, std::uint32_t formID, std::optional<std::uint16_t> instance,
                                   std::span<const ModIndex> mods, bool created, std::uint64_t epoch) {
        if (render == Render::None) return {};
        const auto local = created ? std::format(":load{}", epoch) : std::string{};
        if (render == Render::PowerArmor) return std::format("pa:{}", formID) + local;
        auto key = std::to_string(formID);
        bool saveLocal = created;
        if (instance) {
            key += std::format(":{}", *instance);
            for (const auto& mod : mods) {
                key += std::format(":{}/{}/{}/{}", mod.objectID, mod.index, mod.rank, mod.disabled);
                saveLocal |= (mod.objectID >> 24) == 0xFF;
            }
        }
        if (saveLocal) key += std::format(":load{}", epoch);
        return key;
    }

    // The front is worked from a copy with the lock free, and stays queued so no row queues it again. Only the stepping
    // thread may remove entries. True: that was the last one.
    template <class Request, class Work, class Popped>
    bool StepFront(std::mutex& mutex, std::deque<Request>& queue, Work&& work, Popped&& popped) {
        std::unique_lock lock(mutex);
        if (queue.empty()) return false;
        const Request request = queue.front();
        lock.unlock();
        if (!work(request)) return false;
        lock.lock();
        queue.pop_front();
        popped();
        return queue.empty();
    }

    // Rendered icons kept between frames: a few full renders (~130 KB each) and many list-grid copies (~9 KB each).
    // Lists read their rows again when a render finishes and ask for every row's render, so a key whose list copy is kept
    // never queues again for a list: a list longer than the full renders kept looped render -> re-read -> render forever.
    // Only a larger grid's miss (a 128 grid) asks for a fresh full render.
    class RenderedIcons {
    public:
        bool Wanted(const std::string& key) { return !full.Find(key) && (larger.contains(key) || !list.Find(key)); }

        // A finished render; empty: no readable model.
        void Done(const std::string& key, Icon icon) {
            list.Insert(key, Downsample(icon, kWidth, kListIconSize));
            full.Insert(key, std::move(icon));
            larger.erase(key);
        }

        const Icon* OnGrid(const std::string& key, int grid) {
            auto& scaled = grid == kListIconSize ? list : large;
            if (const auto* kept = scaled.Find(key)) return kept;
            const auto* source = full.Find(key);
            if (!source) {
                if (grid != kListIconSize) larger.insert(key);
                return nullptr;
            }
            scaled.Insert(key, Downsample(*source, kWidth, grid));
            return scaled.Find(key);
        }

    private:
        IconCache full, list{1024}, large{64};
        std::unordered_set<std::string> larger;  // asked on the 128 grid with no full render kept
    };

    // Apparel's model as the front view frames it. Hats, helmets and limb pieces stand upright, but dropped clothing lies
    // flat: seen from the front it is a sliver, so a flat model is turned to be seen from above.
    inline constexpr float kFlatRatio = 0.35F;

    inline bool LiesFlat(const std::vector<Triangle>& triangles) {
        if (triangles.empty()) return false;
        auto low = triangles.front()[0], high = low;
        for (const auto& triangle : triangles)
            for (const auto& p : triangle) {
                low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
            }
        return high.z - low.z < kFlatRatio * std::max(high.x - low.x, high.y - low.y);
    }

    // View::Front projects (-x, -z) with depth +y; swapping y and z shows the top, nearer the higher it is.
    inline void TopForFront(std::vector<Triangle>& triangles) {
        for (auto& triangle : triangles)
            for (auto& p : triangle) p = {p.x, p.z, p.y};
    }
}
