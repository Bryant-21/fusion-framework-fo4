#pragma once
// The engine-free core of a container network: the shared state, what each member held when last read, and the pull
// and push rules that keep a member from duplicating or losing items. Reading and changing a real inventory is the
// World's job, so the rules run unchanged against a model in fusionframework_networks_tests. A World provides:
//   const char* Name()                                     for log lines
//   std::vector<std::uint32_t> KeptCurrent()               members every pass reconciles besides its triggers
//   std::optional<StackMap> Read(std::uint32_t id)         live stacks; nullopt once the reference no longer resolves
//   bool BounceRejected(std::uint32_t id, const StackMap&) hands refused deposits back; true if anything moved
//   bool BounceOverLimit(std::uint32_t id, const StackMap&) the same for deposits past the weight limit
//   bool Keeps(std::uint32_t base)                         the network may hold this base object
//   void Apply(std::uint32_t id, const StackMap& ops, const StackMap& live, const StackMap& shared)
#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace fusionframework::networks {

// A stack: the base object plus the encoded extra data that makes same-object stacks different items.
struct StackKey {
    std::uint32_t          base = 0;
    std::vector<std::byte> extra;

    bool operator==(const StackKey& o) const noexcept
    {
        return base == o.base && extra == o.extra;
    }

    bool operator<(const StackKey& o) const noexcept
    {
        if (base != o.base) {
            return base < o.base;
        }
        return std::lexicographical_compare(extra.begin(), extra.end(),
                                            o.extra.begin(), o.extra.end());
    }
};

using StackMap = std::map<StackKey, std::int64_t>;

struct Mirror {
    StackMap shared;
    // Bumped by every change to `shared`; `changed` holds the version that last moved each base object.
    std::uint64_t                          version = 0;
    std::map<std::uint32_t, std::uint64_t> changed;
    std::map<std::uint32_t, StackMap>      last_known;
    // The version each member was last pushed at.
    std::map<std::uint32_t, std::uint64_t> mirrored;
    std::vector<std::uint32_t>             members;
};

// Pushed since the shared state last moved: nothing to catch up on.
inline bool current(const Mirror& mirror, std::uint32_t form_id)
{
    const auto it = mirror.mirrored.find(form_id);
    return it != mirror.mirrored.end() && it->second == mirror.version;
}

inline StackMap diff(const StackMap& to, const StackMap& from)
{
    StackMap out;
    for (const auto& [key, count] : to) {
        out[key] += count;
    }
    for (const auto& [key, count] : from) {
        out[key] -= count;
    }
    std::erase_if(out, [](const auto& entry) { return entry.second == 0; });
    return out;
}

// How much of `live` the shared state already accounts for. Seeds last_known when adopting a container. After a load, a
// box still holding last session's mirror would be adopted twice and double the shared state. Seeding the overlap
// leaves only the player's actual deposit.
inline StackMap mirror_overlap(const StackMap& live, const StackMap& shared)
{
    StackMap out;
    for (const auto& [key, count] : live) {
        const auto it = shared.find(key);
        if (it == shared.end()) {
            continue;
        }
        const auto accounted = std::min(count, it->second);
        if (accounted > 0) {
            out[key] = accounted;
        }
    }
    return out;
}

inline std::int64_t base_total(const StackMap& map, std::uint32_t base)
{
    std::int64_t total = 0;
    for (auto it = map.lower_bound(StackKey{ base, {} });
         it != map.end() && it->first.base == base; ++it) {
        total += it->second;
    }
    return total;
}

inline std::size_t variant_count(const StackMap& map, std::uint32_t base)
{
    std::size_t variants = 0;
    for (auto it = map.lower_bound(StackKey{ base, {} });
         it != map.end() && it->first.base == base; ++it) {
        ++variants;
    }
    return variants;
}

inline std::vector<std::pair<StackKey, std::int64_t>> entries_for_base(const StackMap& map,
                                                                       std::uint32_t   base)
{
    std::vector<std::pair<StackKey, std::int64_t>> out;
    for (auto it = map.lower_bound(StackKey{ base, {} });
         it != map.end() && it->first.base == base; ++it) {
        out.emplace_back(it->first, it->second);
    }
    return out;
}

// Falls back to any variant of the same base object: extra-data encoding can drift by a byte across a push and
// re-read, and a count that never comes down duplicates the item into every other container.
inline void remove_from_shared(StackMap& shared, const StackKey& key, std::int64_t count)
{
    if (auto it = shared.find(key); it != shared.end()) {
        const auto taken = std::min(it->second, count);
        it->second -= taken;
        count -= taken;
        if (it->second <= 0) {
            shared.erase(it);
        }
    }

    auto it = shared.lower_bound(StackKey{ key.base, {} });
    while (count > 0 && it != shared.end() && it->first.base == key.base) {
        const auto taken = std::min(it->second, count);
        it->second -= taken;
        count -= taken;
        if (it->second <= 0) {
            it = shared.erase(it);
        } else {
            ++it;
        }
    }

    if (count > 0) {
        spdlog::warn("networks: withdrawal of {} x {:08X} exceeded tracked count",
                     count, key.base);
    }
}

inline void pull_into_shared(Mirror& mirror, const StackMap& delta)
{
    ++mirror.version;
    for (const auto& [key, count] : delta) {
        mirror.changed[key.base] = mirror.version;
        if (count > 0) {
            mirror.shared[key] += count;
        } else {
            remove_from_shared(mirror.shared, key, -count);
        }
    }
}

// Drops operations that only swap which variant of a base object a member holds, where the shared state has not moved
// for it since the member was last mirrored. A stack pushed through apply() and read back can encode to different
// bytes and look like remove-one/add-one forever. The member's mirror version tells that from a real swap: re-encoding
// cannot change the shared state, but a swap must. Dropping a real swap leaves members holding different items while
// shared counts one.
inline void absorb_rekeys(StackMap& ops, const Mirror& mirror, std::uint32_t form_id)
{
    const auto mirrored = mirror.mirrored.find(form_id);
    if (mirrored == mirror.mirrored.end()) {
        return;
    }

    struct Tally {
        std::int64_t net       = 0;
        bool         additions = false;
        bool         removals  = false;
    };

    std::map<std::uint32_t, Tally> per_base;
    for (const auto& [key, count] : ops) {
        auto& tally = per_base[key.base];
        tally.net += count;
        (count > 0 ? tally.additions : tally.removals) = true;
    }

    std::erase_if(ops, [&](const auto& entry) {
        const auto base  = entry.first.base;
        const auto& tally = per_base[base];
        if (tally.net != 0 || !tally.additions || !tally.removals) {
            return false;
        }
        const auto moved = mirror.changed.find(base);
        return moved == mirror.changed.end() || moved->second <= mirrored->second;
    });
}

template <class World>
void pull_member(Mirror& mirror, World& world, std::uint32_t form_id, StackMap live)
{
    auto it = mirror.last_known.find(form_id);
    if (it == mirror.last_known.end()) {
        // First sighting this session: mirror into it, never read out of it. A container that reset while unloaded would
        // report its whole mirrored inventory as a withdrawal.
        mirror.last_known.emplace(form_id, std::move(live));
        return;
    }

    auto delta = diff(live, it->second);

    if (world.BounceRejected(form_id, delta)) {
        live  = world.Read(form_id).value_or(StackMap{});
        delta = diff(live, it->second);
    }

    if (world.BounceOverLimit(form_id, delta)) {
        live  = world.Read(form_id).value_or(StackMap{});
        delta = diff(live, it->second);
    }

    if (!delta.empty()) {
        spdlog::info("networks[{}]: pulled {} change(s) from {:08X}", world.Name(),
                     delta.size(), form_id);
        pull_into_shared(mirror, delta);
    }
    it->second = std::move(live);
}

// Right after pull_member read the member in the same pass, so last_known is what it holds now.
template <class World>
void push_member(Mirror& mirror, World& world, std::uint32_t form_id)
{
    const auto& live = mirror.last_known[form_id];
    auto        ops  = diff(mirror.shared, live);

    // Never remove what the network merely refuses to hold. It is absent from the shared inventory, so the diff wants it
    // gone, but removing it destroys it. Only pre-network contents reach here. pull_member bounces later deposits.
    std::erase_if(ops, [&](const auto& entry) {
        return entry.second < 0 && !world.Keeps(entry.first.base);
    });

    absorb_rekeys(ops, mirror, form_id);

    if (!ops.empty()) {
        spdlog::info("networks[{}]: pushing {} change(s) into {:08X}", world.Name(), ops.size(),
                     form_id);
        world.Apply(form_id, ops, live, mirror.shared);

        // Re-read rather than assume the push landed: if the engine refused part of it, the next pull would see the
        // shortfall as a deposit and multiply the item.
        mirror.last_known[form_id] = world.Read(form_id).value_or(StackMap{});
    }
    mirror.mirrored[form_id] = mirror.version;
}

// Reconciles the triggers and the World's kept-current members, each once; every other member keeps what it was last
// pushed until a pass includes it, so one change costs the same however many members the network has.
template <class World>
void reconcile(Mirror& mirror, World& world, std::span<const std::uint32_t> triggers)
{
    // The triggers go first so the transfer that scheduled this pass is folded
    // into the shared state before anything is mirrored out of it.
    std::vector<std::uint32_t> order;
    const auto add = [&](std::uint32_t form_id) {
        if (std::ranges::find(order, form_id) == order.end() &&
            std::ranges::find(mirror.members, form_id) != mirror.members.end()) {
            order.push_back(form_id);
        }
    };
    for (const auto form_id : triggers) {
        add(form_id);
    }
    for (const auto form_id : world.KeptCurrent()) {
        add(form_id);
    }

    // Pull before pushing, from every member in the pass: a push is shared minus what the member holds, so an
    // unobserved change (a bench eating workshop components) must reach shared first.
    std::vector<std::uint32_t> resolved;
    resolved.reserve(order.size());
    for (const auto form_id : order) {
        auto live = world.Read(form_id);
        if (!live) {
            mirror.last_known.erase(form_id);
            mirror.mirrored.erase(form_id);
            continue;
        }
        pull_member(mirror, world, form_id, std::move(*live));
        resolved.push_back(form_id);
    }

    for (const auto form_id : resolved) {
        push_member(mirror, world, form_id);
    }
}

}  // namespace fusionframework::networks
