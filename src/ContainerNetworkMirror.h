#pragma once
// The engine-free half of a container network, so fusionframework_networks_tests can run its rules on a model.
// A World provides:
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
    // `changed` holds the `version` that last moved each base object.
    std::uint64_t                          version = 0;
    std::map<std::uint32_t, std::uint64_t> changed;
    std::map<std::uint32_t, StackMap>      last_known;
    // The version each member was last pushed at.
    std::map<std::uint32_t, std::uint64_t> mirrored;
    std::vector<std::uint32_t>             members;
    // Items moved out of a member before its first pull; that pull counts them as withdrawn.
    std::map<std::uint32_t, StackMap> unseen_withdrawals;
};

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

// Seeds last_known when a container is adopted: after a load, a box still holding last session's mirror would
// otherwise double the shared state.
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

// A stack pushed and read back can encode to different bytes and look like remove-one/add-one forever. Re-encoding
// never moves the shared state but a real swap does, so only swaps the shared state has not moved for are dropped.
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
        // report its whole mirrored inventory as a withdrawal. Only a transfer seen leaving it is read out.
        auto baseline = live;
        if (auto pending = mirror.unseen_withdrawals.extract(form_id)) {
            for (const auto& [key, count] : pending.mapped()) {
                baseline[key] += count;
            }
        }
        const bool withdrew = baseline != live;
        it = mirror.last_known.emplace(form_id, std::move(baseline)).first;
        if (!withdrew) {
            return;
        }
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

// Only right after pull_member in the same pass: last_known must be what the member holds now.
template <class World>
void push_member(Mirror& mirror, World& world, std::uint32_t form_id)
{
    const auto& live = mirror.last_known[form_id];
    auto        ops  = diff(mirror.shared, live);

    // What the network refuses to hold is missing from the shared state, so the diff would remove and destroy it.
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

// Other members wait for a pass that includes them, so a change costs the same however many there are.
template <class World>
void reconcile(Mirror& mirror, World& world, std::span<const std::uint32_t> triggers)
{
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
            mirror.unseen_withdrawals.erase(form_id);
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
