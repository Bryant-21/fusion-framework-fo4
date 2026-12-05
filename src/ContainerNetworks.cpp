#include "fusionframework/Game.h"
#include "fusionframework/ContainerNetworks.h"
#include "fusionframework/ContainerNetworkRules.h"
#include "fusionframework/StackExtra.h"
#include "fusionframework/Task.h"
#include "fusionui/fo4/MenuRefs.h"
#include "ContainerNetworks.h"

#include <RE/B/BGSInventoryItem.h>
#include <RE/B/BGSInventoryList.h>
#include <RE/B/BGSKeyword.h>
#include <RE/C/ContainerMenu.h>
#include <RE/E/ExtraDataList.h>
#include <RE/E/ExtraInstanceData.h>
#include <RE/T/TESBoundObject.h>
#include <RE/T/TESObjectCONT.h>
#include <RE/T/TESObjectREFR.h>
#include <RE/T/TESWeightForm.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <map>
#include <mutex>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionframework::networks {

namespace {

constexpr std::string_view kContainerMenu = "ContainerMenu";
constexpr std::string_view kExamineMenu   = "ExamineMenu";
constexpr std::string_view kWorkshopMenu  = "WorkshopMenu";

// One entry per distinguishable stack: the base object plus the encoded extra
// data that makes two stacks of the same object different items.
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

// Weight of one unit of each stack, instance data included, so a weapon's mods
// and a Lightweight legendary count the way the engine weighs them.
using WeightMap = std::map<StackKey, double>;

// One storage network. Each is completely independent of the others -- its own
// inventory, its own members, its own bookkeeping -- so ammo dropped in a stash
// box stays in the stash network and never appears in an ammo box.
//
// `home_id` is the persistent reference whose inventory *is* the network's shared
// state. There is no side file: a load can never bring a network out of step
// with the save it came from.
struct Pool {
    const char* name = "";
    // An item the filter refuses is never taken into the network's inventory.
    bool (*accepts)(const RE::TESForm*) = nullptr;
    std::string (*reject_message)() = nullptr;
    std::string (*full_message)() = nullptr;
    double (*weight_limit)() = nullptr;
    bool workbench_source = false;

    std::uint32_t home_id = 0;

    // Membership. Empty lists mean the network simply has no members.
    std::vector<const RE::BGSKeyword*>    keywords;
    std::vector<const RE::TESObjectCONT*> built;
    std::vector<const RE::TESObjectCONT*> anywhere;
    std::vector<const RE::TESObjectCONT*> workshops;

    StackMap                          shared;
    std::map<std::uint32_t, StackMap> last_known;
    std::map<std::uint32_t, StackMap> mirrored;
    std::vector<std::uint32_t>        members;

    bool reconcile_queued = false;
};

class Context {
public:
    static Context& get()
    {
        static Context instance;
        return instance;
    }

    // Grows only at kGameDataReady, before any save loads, so queued tasks may hold an index.
    std::vector<Pool> pools;

    // The member the crosshair was last resting on, so entering a container is
    // reconciled once rather than on every poll while the player keeps looking.
    std::uint32_t hovered_id = 0;

    int  syncing_depth = 0;
    bool seeded        = false;
};

// Re-entrant suppression for the plugin's own AddObjectToContainer / RemoveItem
// calls. The container sink returns early while it is held, so a mirror push is
// never mistaken for a player transfer.
class SyncGuard {
public:
    SyncGuard() noexcept { ++Context::get().syncing_depth; }

    ~SyncGuard() noexcept
    {
        auto& depth = Context::get().syncing_depth;
        if (depth > 0) {
            --depth;
        }
    }

    SyncGuard(const SyncGuard&)            = delete;
    SyncGuard& operator=(const SyncGuard&) = delete;
};

// --- membership -------------------------------------------------------------

bool passes_filter(std::uint32_t base_id, const Pool& pool)
{
    if (!pool.accepts) {
        return true;
    }
    auto* form = RE::TESForm::GetFormByID(base_id);
    if (!form) {
        return false;
    }
    return pool.accepts(form);
}

void show_message(std::string (*message)())
{
    if (message) {
        RE::SendHUDMessage::ShowHUDMessage(message().c_str(), nullptr, true, false);
    }
}

// The network a container base belongs to, or nullptr if it is not storage at
// all. A container belongs to exactly one network: the lists are disjoint, and
// the first match wins if they ever stop being.
//
// Built-only containers and keywords describe storage skins, and many of those
// are also ordinary world containers (garage cabinets, file cabinets, safes), so
// they only count for a box the player built. A placed world reference joins
// only through the anywhere and workshop lists.
bool contains(const std::vector<const RE::TESObjectCONT*>& list, const RE::TESObjectCONT* cont)
{
    return std::ranges::find(list, cont) != list.end();
}

Pool* pool_for_base(const RE::TESBoundObject* base, bool player_built)
{
    auto* cont = base ? base->As<RE::TESObjectCONT>() : nullptr;
    if (!cont) {
        return nullptr;
    }
    for (auto& pool : Context::get().pools) {
        if (contains(pool.anywhere, cont) || contains(pool.workshops, cont)) {
            return &pool;
        }
        if (!player_built) {
            continue;
        }
        if (contains(pool.built, cont) ||
            std::ranges::any_of(pool.keywords, [&](const auto* keyword) { return cont->HasKeyword(keyword); })) {
            return &pool;
        }
    }
    return nullptr;
}

Pool* pool_for_ref(const RE::TESObjectREFR* ref)
{
    if (!ref) {
        return nullptr;
    }
    // A home reference is a member of its own network -- that is where the
    // shared inventory lives -- and is matched by id rather than base, since a
    // catalog may name any reference as a home.
    for (auto& pool : Context::get().pools) {
        if (pool.home_id && ref->GetFormID() == pool.home_id) {
            return &pool;
        }
    }
    // Workshop-built references are runtime-created; placed world refs never are.
    return pool_for_base(ref->GetObjectReference(), ref->IsCreated());
}

// The network a registered member is in, found by membership rather than by
// base, so a container dropped from a list still cleans up out of the network it
// was actually in.
Pool* pool_of_member(std::uint32_t form_id)
{
    for (auto& pool : Context::get().pools) {
        if (std::find(pool.members.begin(), pool.members.end(), form_id) != pool.members.end()) {
            return &pool;
        }
    }
    return nullptr;
}

bool is_member(const RE::TESObjectREFR* ref)
{
    return pool_for_ref(ref) != nullptr;
}

// Members are tracked as FormIDs and resolved afresh every time. A cached
// TESObjectREFR* can outlive its reference; GetFormID() still reads back sanely
// off the freed slot while inventoryList points at reused memory, which faults
// at BGSInventoryList::rwLock (offset 0x78).
RE::TESObjectREFR* resolve_member(std::uint32_t form_id)
{
    auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(form_id);
    return is_member(ref) ? ref : nullptr;
}

// --- snapshots and diffs ----------------------------------------------------

StackMap snapshot(RE::TESObjectREFR* ref, WeightMap* weights = nullptr)
{
    StackMap out;
    if (!ref) {
        return out;
    }
    auto* inv = ref->inventoryList;
    if (!inv) {
        return out;
    }

    inv->ForEachStack(
        [](RE::BGSInventoryItem&) { return true; },
        [&](RE::BGSInventoryItem& item, RE::BGSInventoryItem::Stack& stack) {
            auto* base  = item.object;
            auto* bound = base ? base->As<RE::TESBoundObject>() : nullptr;
            const auto count = stack.GetCount();
            // Stacks the engine has decremented to zero stay in the chain. Left
            // in, they read as inventory and get replayed into every mirror.
            if (!bound || count == 0) {
                return true;
            }

            StackKey key{ bound->GetFormID(), {} };
            RE::TBO_InstanceData* instance = nullptr;
            if (auto* extras = stack.extra.get()) {
                key.extra = stackextra::Encode(stackextra::EncodeLive(*extras, stackextra::ModKeys::kRuntime));
                if (auto* data = extras->GetByType<RE::ExtraInstanceData>()) {
                    instance = data->data.get();
                }
            }
            if (weights) {
                (*weights)[key] = RE::TESWeightForm::GetFormWeight(bound, instance);
            }
            out[std::move(key)] += static_cast<std::int64_t>(count);
            return true;
        });
    return out;
}

StackMap diff(const StackMap& to, const StackMap& from)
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

// How much of `live` the shared state already accounts for, stack by stack.
//
// Used to seed last_known for a container the plugin is adopting. Seeding it
// empty makes the following pull read the container's whole inventory as a fresh
// deposit, which is correct only when none of it came from the mirror. After a
// load nothing is in last_known, so a box still holding last session's mirror
// would be adopted a second time and double the shared state. Seeding the
// overlap instead leaves exactly the part the shared state cannot explain -- the
// player's actual deposit -- for the pull to adopt.
StackMap mirror_overlap(const StackMap& live, const StackMap& shared)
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

std::int64_t base_total(const StackMap& map, std::uint32_t base)
{
    std::int64_t total = 0;
    for (auto it = map.lower_bound(StackKey{ base, {} });
         it != map.end() && it->first.base == base; ++it) {
        total += it->second;
    }
    return total;
}

std::size_t variant_count(const StackMap& map, std::uint32_t base)
{
    std::size_t variants = 0;
    for (auto it = map.lower_bound(StackKey{ base, {} });
         it != map.end() && it->first.base == base; ++it) {
        ++variants;
    }
    return variants;
}

std::vector<std::pair<StackKey, std::int64_t>> entries_for_base(const StackMap& map,
                                                                std::uint32_t   base)
{
    std::vector<std::pair<StackKey, std::int64_t>> out;
    for (auto it = map.lower_bound(StackKey{ base, {} });
         it != map.end() && it->first.base == base; ++it) {
        out.emplace_back(it->first, it->second);
    }
    return out;
}

// Subtracts a withdrawal from the shared state, preferring the exact stack but
// falling back to any variant of the same base object. Extra-data encoding can
// drift by a byte across a push and re-read; a count that stays right while the
// wrong variant's metadata is dropped is recoverable, a count that never comes
// down duplicates the item into every other container.
void remove_from_shared(StackMap& shared, const StackKey& key, std::int64_t count)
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

void pull_into_shared(StackMap& shared, const StackMap& delta)
{
    for (const auto& [key, count] : delta) {
        if (count > 0) {
            shared[key] += count;
        } else {
            remove_from_shared(shared, key, -count);
        }
    }
}

// Drops operations that only reshuffle which variant of a base object a member
// holds without changing how many it holds -- but only where the shared state
// has not moved for that object since this member was last mirrored.
//
// A stack that goes out through apply() and is read back can encode to slightly
// different bytes than it went in as, and that shows up as "remove one Combat
// Rifle, add one Combat Rifle". Emitting it would churn the same item in and out
// forever. A player genuinely swapping one Combat Rifle for another produces the
// identical shape, and dropping that one leaves two members holding different
// physical items while the shared state counts one -- the next withdrawal then
// deletes the other. `mirrored` separates them: re-encoding cannot have changed
// the shared state, a swap must have.
void absorb_rekeys(StackMap& ops, const StackMap& shared, const StackMap& mirrored)
{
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
        return entries_for_base(shared, base) == entries_for_base(mirrored, base);
    });
}

// --- container mutation -----------------------------------------------------

void add_stack(RE::TESObjectREFR*            ref,
               RE::TESBoundObject*           bound,
               const std::vector<std::byte>& blob,
               std::int32_t                  count)
{
    if (count <= 0) {
        return;
    }

    RE::BSTSmartPointer<RE::ExtraDataList> extras;
    if (!blob.empty()) {
        auto decoded = stackextra::Decode(blob);
        if (decoded && !decoded->entries.empty()) {
            extras.reset(new RE::ExtraDataList());
            stackextra::Apply(*decoded, *extras);
            stackextra::RebuildInstanceData(*bound, *extras);
        }
    }

    ref->AddObjectToContainer(bound, extras, count, nullptr, RE::ITEM_REMOVE_REASON::kNone);
}

void remove_count(RE::TESObjectREFR*  ref,
                  RE::TESBoundObject* bound,
                  std::int64_t        count,
                  RE::TESObjectREFR*  destination = nullptr)
{
    if (count <= 0) {
        return;
    }
    RE::TESObjectREFR::RemoveItemData data{ bound, static_cast<std::int32_t>(count) };
    data.reason = RE::ITEM_REMOVE_REASON::kNone;
    if (destination) {
        data.reason         = RE::ITEM_REMOVE_REASON::kStoreContainer;
        data.otherContainer = destination;
    }
    ref->RemoveItem(data);
}

void apply_ops(RE::TESObjectREFR* ref, const StackMap& ops, const StackMap& live,
               const StackMap& share)
{
    struct BaseOps {
        std::int64_t                                   removals = 0;
        std::vector<std::pair<StackKey, std::int64_t>> additions;
    };

    std::map<std::uint32_t, BaseOps> by_base;
    for (const auto& [key, count] : ops) {
        auto& entry = by_base[key.base];
        if (count < 0) {
            entry.removals += -count;
        } else {
            entry.additions.emplace_back(key, count);
        }
    }

    for (const auto& [base, entry] : by_base) {
        auto* form  = RE::TESForm::GetFormByID(base);
        auto* bound = form ? form->As<RE::TESBoundObject>() : nullptr;
        if (!bound) {
            spdlog::warn("networks: base object {:08X} did not resolve", base);
            continue;
        }

        // RemoveItem addresses a base object, not one stack of it. When the
        // container holds several extra-data variants a partial removal deletes
        // whichever the engine reaches first, so that object is torn down and
        // replayed from the network's inventory instead of edited in place.
        if (entry.removals > 0 && variant_count(live, base) > 1) {
            remove_count(ref, bound, base_total(live, base));
            for (const auto& [key, count] : entries_for_base(share, base)) {
                add_stack(ref, bound, key.extra, static_cast<std::int32_t>(count));
            }
            continue;
        }

        remove_count(ref, bound, entry.removals);
        for (const auto& [key, count] : entry.additions) {
            add_stack(ref, bound, key.extra, static_cast<std::int32_t>(count));
        }
    }
}

// --- reconcile --------------------------------------------------------------

// What a restricted network will not accept is handed straight back to the
// player rather than adopted or destroyed. Returns true if anything moved, in
// which case the caller must re-read the container.
//
// Done here rather than by a filter script on each container because the ammo
// box alone ships as ten seasonal skins, and its recipe builds a leveled list
// rather than any one of them -- there is no single record to attach a script to.
bool bounce_rejected(const Pool& pool, RE::TESObjectREFR* ref, const StackMap& delta)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    bool  bounced = false;

    SyncGuard guard;
    for (const auto& [key, count] : delta) {
        if (count <= 0 || passes_filter(key.base, pool)) {
            continue;
        }
        auto* form  = RE::TESForm::GetFormByID(key.base);
        auto* bound = form ? form->As<RE::TESBoundObject>() : nullptr;
        if (!bound) {
            continue;
        }
        remove_count(ref, bound, count, player);
        bounced = true;
    }
    return bounced;
}

// Zero while the limit is off. Read per deposit so a settings change applies at once.
double weight_limit(const Pool& pool)
{
    const double limit = pool.weight_limit ? pool.weight_limit() : 0.0;
    return limit > 0.0 ? limit : 0.0;
}

double unit_weight(const WeightMap& weights, const StackKey& key)
{
    if (const auto it = weights.find(key); it != weights.end()) {
        return it->second;
    }
    // A stack no container read this pass still holds: its base weight is all that is left.
    auto* form   = RE::TESForm::GetFormByID(key.base);
    auto* weight = form ? form->As<RE::TESWeightForm>() : nullptr;
    return weight ? weight->GetFormWeight() : 0.0;
}

double weigh(const StackMap& map, const WeightMap& weights)
{
    double total = 0.0;
    for (const auto& [key, count] : map) {
        total += static_cast<double>(count) * unit_weight(weights, key);
    }
    return total;
}

double network_weight(const Pool& pool, RE::TESObjectREFR* member, WeightMap& weights)
{
    auto* home = RE::TESForm::GetFormByID<RE::TESObjectREFR>(pool.home_id);
    if (home && home != member) {
        snapshot(home, &weights);
    }
    return weigh(pool.shared, weights);
}

// Hands back the part of a deposit that would carry the network past its
// weight limit, the same way bounce_rejected hands back what a network refuses.
// Returns true if anything moved, in which case the caller must re-read the container.
bool bounce_over_limit(const Pool& pool, RE::TESObjectREFR* ref, const StackMap& delta)
{
    if (std::ranges::none_of(delta, [](const auto& entry) { return entry.second > 0; })) {
        return false;
    }
    const double limit = weight_limit(pool);
    if (limit <= 0.0) {
        return false;
    }

    WeightMap weights;
    snapshot(ref, &weights);
    double weight = network_weight(pool, ref, weights);

    // Withdrawals made in the same pass free their room before any deposit is weighed.
    std::vector<Deposit>       deposits;
    std::vector<std::uint32_t> bases;
    for (const auto& [key, count] : delta) {
        const double unit = unit_weight(weights, key);
        if (count < 0) {
            weight += static_cast<double>(count) * unit;
        } else {
            deposits.push_back({ unit, count });
            bases.push_back(key.base);
        }
    }
    const auto fit = FitDeposits(weight, limit, deposits);

    auto* player  = RE::PlayerCharacter::GetSingleton();
    bool  bounced = false;

    SyncGuard guard;
    for (std::size_t i = 0; i < deposits.size(); ++i) {
        const auto refused = deposits[i].count - fit[i];
        auto*      form    = refused > 0 ? RE::TESForm::GetFormByID(bases[i]) : nullptr;
        auto*      bound   = form ? form->As<RE::TESBoundObject>() : nullptr;
        if (!bound) {
            continue;
        }
        remove_count(ref, bound, refused, player);
        bounced = true;
    }
    if (bounced) {
        spdlog::info("networks[{}]: at {:.1f} of {:.0f} lb; returned deposit(s) over the limit", pool.name,
                     weight, limit);
    }
    return bounced;
}

void pull_member(Pool& pool, RE::TESObjectREFR* ref, std::uint32_t form_id)
{
    auto live = snapshot(ref);

    auto it = pool.last_known.find(form_id);
    if (it == pool.last_known.end()) {
        // First sighting this session: mirror into it, never read out of it. A
        // container that reset while unloaded would otherwise report its whole
        // mirrored inventory as a withdrawal and empty the network.
        pool.last_known.emplace(form_id, std::move(live));
        return;
    }

    auto delta = diff(live, it->second);

    if (pool.accepts && bounce_rejected(pool, ref, delta)) {
        spdlog::info("networks[{}]: returned rejected deposit(s) from {:08X}", pool.name,
                     form_id);
        show_message(pool.reject_message);
        live  = snapshot(ref);
        delta = diff(live, it->second);
    }

    if (bounce_over_limit(pool, ref, delta)) {
        show_message(pool.full_message);
        live  = snapshot(ref);
        delta = diff(live, it->second);
    }

    if (!delta.empty()) {
        spdlog::info("networks[{}]: pulled {} change(s) from {:08X}", pool.name,
                     delta.size(), form_id);
        pull_into_shared(pool.shared, delta);
    }
    it->second = std::move(live);
}

void push_member(Pool& pool, RE::TESObjectREFR* ref, std::uint32_t form_id)
{
    auto live = snapshot(ref);
    auto ops  = diff(pool.shared, live);

    // Never remove something the network merely refuses to hold. Such an item is
    // absent from the shared inventory, so the diff wants it gone -- but acting
    // on that destroys it. Only contents that predate the network reach here, as
    // anything deposited since is bounced back to the player by pull_member;
    // leaving them means an old box keeps whatever was already inside it.
    if (pool.accepts) {
        std::erase_if(ops, [&](const auto& entry) {
            return entry.second < 0 && !passes_filter(entry.first.base, pool);
        });
    }

    static const StackMap kNothingMirrored;
    const auto  mirrored_it = pool.mirrored.find(form_id);
    const auto& mirrored    = mirrored_it != pool.mirrored.end() ? mirrored_it->second
                                                                : kNothingMirrored;
    absorb_rekeys(ops, pool.shared, mirrored);

    if (ops.empty()) {
        pool.last_known[form_id] = std::move(live);
        pool.mirrored[form_id]   = pool.shared;
        return;
    }

    spdlog::info("networks[{}]: pushing {} change(s) into {:08X}", pool.name, ops.size(),
                 form_id);
    {
        SyncGuard guard;
        apply_ops(ref, ops, live, pool.shared);
    }

    // Re-read instead of assuming the push landed. If the engine refused part of
    // it, recording the intended state would make the next pull see the shortfall
    // as a fresh deposit and multiply the item across every member.
    pool.last_known[form_id] = snapshot(ref);
    pool.mirrored[form_id]   = pool.shared;
}

void run_reconcile(Pool& pool, std::uint32_t trigger_form_id)
{
    auto& ctx             = Context::get();
    pool.reconcile_queued = false;
    if (!ctx.seeded) {
        return;
    }

    // The trigger goes first so the transfer that scheduled this pass is folded
    // into the shared state before anything is mirrored out of it.
    std::vector<std::uint32_t> order;
    order.reserve(pool.members.size());
    if (trigger_form_id && std::find(pool.members.begin(), pool.members.end(),
                                     trigger_form_id) != pool.members.end()) {
        order.push_back(trigger_form_id);
    }
    for (const auto form_id : pool.members) {
        if (form_id != trigger_form_id) {
            order.push_back(form_id);
        }
    }

    // Pull before pushing, always and from every member. A push is the shared
    // state minus what the member already holds, so an unobserved change -- a
    // bench eating components straight out of the workshop -- has to reach the
    // shared state first or the push would hand the components back.
    std::vector<std::uint32_t> resolved;
    resolved.reserve(order.size());
    for (const auto form_id : order) {
        auto* ref = resolve_member(form_id);
        if (!ref) {
            pool.last_known.erase(form_id);
            pool.mirrored.erase(form_id);
            continue;
        }
        pull_member(pool, ref, form_id);
        resolved.push_back(form_id);
    }

    for (const auto form_id : resolved) {
        auto* ref = resolve_member(form_id);
        if (!ref) {
            continue;
        }
        push_member(pool, ref, form_id);
    }
}

void queue_reconcile(std::uint32_t trigger_form_id)
{
    auto& ctx = Context::get();
    if (!ctx.seeded) {
        return;
    }
    auto* pool = pool_of_member(trigger_form_id);
    if (!pool || pool->reconcile_queued) {
        return;
    }

    auto* tasks = F4SE::GetTaskInterface();
    if (!tasks) {
        // Deliberately not run inline: a withdrawal's event arrives before the
        // engine commits the removal, so a snapshot taken now would read the
        // item back in and re-share what the player just took.
        spdlog::warn("networks: no task interface; skipping reconcile");
        return;
    }

    pool->reconcile_queued = true;
    const auto index       = static_cast<std::size_t>(pool - ctx.pools.data());
    tasks->AddTask([index, trigger_form_id]() {
        run_reconcile(Context::get().pools[index], trigger_form_id);
    });
}

void register_member(std::uint32_t form_id, bool absorb_existing_contents)
{
    auto* ref  = RE::TESForm::GetFormByID<RE::TESObjectREFR>(form_id);
    auto* pool = pool_for_ref(ref);
    if (!pool) {
        return;
    }

    if (std::find(pool->members.begin(), pool->members.end(), form_id) == pool->members.end()) {
        pool->members.push_back(form_id);
    }

    if (absorb_existing_contents && !pool->last_known.contains(form_id)) {
        // Reached through a transfer the player just made into a container the
        // plugin has not mirrored yet. The first pull has to adopt what is
        // inside, because seeding from the live contents would leave the deposit
        // unaccounted for in the shared state and the following push would
        // delete it.
        //
        // But it must adopt only the part the shared state cannot already
        // explain. Seeding empty adopts everything, and after a load -- where
        // last_known starts empty for every container -- a box still holding
        // last session's mirror was adopted a second time, doubling the network
        // and then pushing the doubled set to every member. That is the
        // duplicate-on-load. The overlap with shared is what the mirror already
        // accounts for; what is left over is the genuine deposit.
        const auto live    = ref ? snapshot(ref) : StackMap{};
        auto       overlap = mirror_overlap(live, pool->shared);

        // On a restricted network, seed the rejects as already-accounted-for so
        // the first pull sees no deposit for them. They are not adopted, and
        // pull_member's bounce is what actually gets them out of the container.
        if (pool->accepts) {
            for (const auto& [key, count] : live) {
                if (!passes_filter(key.base, *pool)) {
                    overlap[key] = count;
                }
            }
        }

        // Logged because this is the seam the duplicate-on-load came through:
        // adopting more than the container's new stacks is the thing to catch.
        spdlog::info("networks[{}]: adopting {:08X} - {} live stack(s), {} already mirrored, "
                     "{} to adopt",
                     pool->name, form_id, live.size(), overlap.size(),
                     live.size() - overlap.size());

        pool->last_known.emplace(form_id, std::move(overlap));
    }
}

void forget_member(std::uint32_t form_id)
{
    auto* pool = pool_of_member(form_id);
    if (!pool || form_id == pool->home_id) {
        return;  // a home is persistent, and is where the network lives
    }
    auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(form_id);
    auto* base = ref ? ref->GetObjectReference() : nullptr;
    if (base && contains(pool->workshops, base->As<RE::TESObjectCONT>())) {
        // Workshops can produce resources while their worldspace is unloaded.
        return;
    }
    std::erase(pool->members, form_id);
    pool->last_known.erase(form_id);
    pool->mirrored.erase(form_id);
}

// --- hover ------------------------------------------------------------------

// ContainerMenu fills itself from the container's own inventory the instant it
// opens, so a reconcile that starts at the open event is already a frame behind
// what the player is looking at. Sampling the crosshair gets ahead of that: a
// member reconciles while it is still just being looked at, and is correct by
// the time it is activated.
//
// The pick never calls bhkPickData::GetHitFraction(). That reads a fraction off a
// collector-owned result that neither pickFailed nor HasHit() speaks for, and it
// faults on a null dereference. Only the NiAVObject that Pick() returns is used here, the same
// subset FusionTools' aim inspector relies on.
constexpr auto  kHoverInterval{ std::chrono::milliseconds{ 250 } };
constexpr float kHoverRayLength{ 1000.0F };

RE::TESObjectREFR* crosshair_ref()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* cell   = player ? player->GetParentCell() : nullptr;
    auto* camera = RE::Main::WorldRootCamera();
    if (!cell || !camera) {
        return nullptr;
    }

    RE::NiPoint3 origin;
    RE::NiPoint3 direction;
    camera->ViewPointToRay(0.5F, 0.5F, std::addressof(origin), std::addressof(direction));
    if (direction.Unitize() <= 0.0F) {
        return nullptr;
    }

    RE::bhkPickData pick;
    pick.SetStartEnd(origin, origin + direction * kHoverRayLength);
    auto* hit = cell->Pick(pick);
    return (pick.HasHit() && hit) ? RE::TESObjectREFR::FindReferenceFor3D(hit) : nullptr;
}

void poll_hover()
{
    auto& ctx = Context::get();
    if (!ctx.seeded) {
        return;
    }

    auto*               ref     = crosshair_ref();
    const std::uint32_t form_id = is_member(ref) ? ref->GetFormID() : std::uint32_t{ 0 };

    // Only the transition matters: looking away and back reconciles again, but
    // holding the crosshair still does not.
    if (form_id == ctx.hovered_id) {
        return;
    }
    ctx.hovered_id = form_id;

    if (form_id != 0) {
        register_member(form_id, false);
        if (auto* pool = pool_of_member(form_id)) {
            run_reconcile(*pool, form_id);
        }
    }
}

void start_hover_watch()
{
    static std::once_flag ticking;
    std::call_once(ticking, [] { fusionframework::task::Every(kHoverInterval, []() -> bool { return Context::get().seeded; }, poll_hover); });
}

// --- sinks ------------------------------------------------------------------

class ContainerSink final : public RE::BSTEventSink<RE::TESContainerChangedEvent> {
public:
    static ContainerSink* get()
    {
        static ContainerSink instance;
        return &instance;
    }

    RE::BSEventNotifyControl ProcessEvent(
        const RE::TESContainerChangedEvent&           evt,
        RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
    {
        auto& ctx = Context::get();
        if (ctx.syncing_depth > 0 || !ctx.seeded) {
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* dst = RE::TESForm::GetFormByID<RE::TESObjectREFR>(evt.newContainerFormID);
        auto* src = RE::TESForm::GetFormByID<RE::TESObjectREFR>(evt.oldContainerFormID);

        auto* member = is_member(dst) ? dst : (is_member(src) ? src : nullptr);
        if (!member) {
            return RE::BSEventNotifyControl::kContinue;
        }

        const auto form_id = member->GetFormID();
        register_member(form_id, true);
        queue_reconcile(form_id);
        return RE::BSEventNotifyControl::kContinue;
    }
};

class ObjectLoadedSink final : public RE::BSTEventSink<RE::TESObjectLoadedEvent> {
public:
    static ObjectLoadedSink* get()
    {
        static ObjectLoadedSink instance;
        return &instance;
    }

    RE::BSEventNotifyControl ProcessEvent(
        const RE::TESObjectLoadedEvent&           evt,
        RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
    {
        if (!Context::get().seeded) {
            return RE::BSEventNotifyControl::kContinue;
        }

        if (!evt.loaded) {
            forget_member(evt.formID);
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(evt.formID);
        if (!is_member(ref)) {
            return RE::BSEventNotifyControl::kContinue;
        }
        register_member(evt.formID, false);
        queue_reconcile(evt.formID);
        return RE::BSEventNotifyControl::kContinue;
    }
};

class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    static MenuSink* get()
    {
        static MenuSink instance;
        return &instance;
    }

    RE::BSEventNotifyControl ProcessEvent(
        const RE::MenuOpenCloseEvent&           evt,
        RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        const std::string_view name{ evt.menuName.c_str() };
        if (name != kContainerMenu && name != kExamineMenu && name != kWorkshopMenu) {
            return RE::BSEventNotifyControl::kContinue;
        }
        if (!Context::get().seeded) {
            return RE::BSEventNotifyControl::kContinue;
        }

        if (evt.opening) {
            if (name != kContainerMenu) {
                return RE::BSEventNotifyControl::kContinue;
            }
            auto* ref  = container_menu_ref();
            auto* pool = pool_for_ref(ref);
            if (!pool) {
                return RE::BSEventNotifyControl::kContinue;
            }
            register_member(ref->GetFormID(), false);
            // Inline, not queued: the menu reads the container's inventory as it
            // opens, so a reconcile deferred to the task queue lands a frame after
            // the player is already looking at stale contents. Nothing is mid-
            // commit at an open the way it is during a withdrawal, which is what
            // queue_reconcile's deferral exists for. This is what B21_TheBank
            // does at the same point (activate_bank_container_for_menu).
            run_reconcile(*pool, ref->GetFormID());
            return RE::BSEventNotifyControl::kContinue;
        }

        // Crafting and construction take components out of the workshop without
        // any container the player opened; the close of the menu that spent them
        // is the reliable point to notice. Only workbench sources are spent that
        // way -- they are what every bench reads.
        for (const auto& pool : Context::get().pools) {
            if (pool.workbench_source) {
                queue_reconcile(pool.home_id);
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }

private:
    static RE::TESObjectREFR* container_menu_ref()
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return nullptr;
        }
        auto menu = fusionui::fo4::menurefs::Get<RE::ContainerMenu>();
        if (!menu) {
            return nullptr;
        }
        auto ref = menu->containerRef.get();
        return ref.get();
    }
};

bool sinks_installed = false;

bool install_sinks()
{
    if (sinks_installed) {
        return true;
    }
    if (auto* source = RE::TESContainerChangedEvent::GetEventSource()) {
        source->RegisterSink(ContainerSink::get());
    } else {
        spdlog::error("networks: no TESContainerChangedEvent source");
        return false;
    }
    if (auto* source = RE::TESObjectLoadedEvent::GetEventSource()) {
        source->RegisterSink(ObjectLoadedSink::get());
    } else {
        spdlog::error("networks: no TESObjectLoadedEvent source");
        return false;
    }
    if (auto* ui = RE::UI::GetSingleton()) {
        ui->RegisterSink<RE::MenuOpenCloseEvent>(MenuSink::get());
    } else {
        spdlog::error("networks: no UI singleton");
        return false;
    }
    start_hover_watch();
    sinks_installed = true;
    return true;
}

Pool* pool_at(std::uint32_t network)
{
    auto& pools = Context::get().pools;
    return network < pools.size() ? &pools[network] : nullptr;
}

} // namespace

std::optional<std::uint32_t> Add(Network network)
{
    if (!network.name || !network.home) {
        spdlog::error("networks: {} has no home; network off", network.name ? network.name : "(unnamed)");
        return std::nullopt;
    }
    if (!install_sinks()) {
        return std::nullopt;
    }
    if (network.workbenchSource && !InstallWorkbench()) {
        spdlog::error("networks[{}]: not a component source at crafting benches on this runtime", network.name);
    }

    auto& pools = Context::get().pools;
    pools.push_back(Pool{ .name             = network.name,
                          .accepts          = network.accepts,
                          .reject_message   = network.rejectMessage,
                          .full_message     = network.fullMessage,
                          .weight_limit     = network.weightLimit,
                          .workbench_source = network.workbenchSource,
                          .home_id          = network.home,
                          .keywords         = std::move(network.keywords),
                          .built            = std::move(network.built),
                          .anywhere         = std::move(network.anywhere),
                          .workshops        = std::move(network.workshops) });
    spdlog::info("networks[{}]: added (home {:08X})", network.name, network.home);
    return static_cast<std::uint32_t>(pools.size() - 1);
}

void OnGameLoaded()
{
    auto& ctx  = Context::get();
    if (ctx.pools.empty()) {
        return;
    }
    ctx.seeded = false;

    for (auto& pool : ctx.pools) {
        pool.shared.clear();
        pool.last_known.clear();
        pool.mirrored.clear();
        pool.members.clear();

        auto* home = RE::TESForm::GetFormByID<RE::TESObjectREFR>(pool.home_id);
        if (!home) {
            spdlog::error("networks[{}]: home {:08X} did not resolve", pool.name,
                          pool.home_id);
            continue;
        }

        // A home reference is persistent, so its inventory is whatever the save
        // says it is. That makes it the shared state's home: no side file, and a
        // load can never bring the mirror back out of step with the save it came
        // from.
        pool.members.push_back(pool.home_id);
        pool.shared                 = snapshot(home);
        pool.last_known[pool.home_id] = pool.shared;
        pool.mirrored[pool.home_id]   = pool.shared;

        spdlog::info("networks[{}]: seeded {} stack(s) from home {:08X}", pool.name,
                     pool.shared.size(), pool.home_id);
    }

    ctx.seeded = true;
}

std::vector<std::uint32_t> WorkbenchSources()
{
    std::vector<std::uint32_t> out;
    const auto& pools = Context::get().pools;
    for (std::uint32_t i = 0; i < pools.size(); ++i) {
        if (pools[i].workbench_source) {
            out.push_back(i);
        }
    }
    return out;
}

RE::TESObjectREFR* Home(std::uint32_t network)
{
    const auto* pool = pool_at(network);
    return pool && Context::get().seeded ? resolve_member(pool->home_id) : nullptr;
}

std::optional<std::uint32_t> NetworkOf(const RE::TESObjectREFR* ref)
{
    const auto* pool = pool_for_ref(ref);
    if (!pool) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(pool - Context::get().pools.data());
}

void Sync(std::uint32_t network, RE::TESObjectREFR* ref)
{
    if (!ref || !pool_at(network)) {
        return;
    }
    F4SE::GetTaskInterface()->AddTask([network, form_id = ref->GetFormID()] {
        if (!Context::get().seeded) {
            return;
        }
        register_member(form_id, false);
        run_reconcile(Context::get().pools[network], form_id);
    });
}

bool Full(std::uint32_t network)
{
    const auto* pool = pool_at(network);
    const double limit = pool ? weight_limit(*pool) : 0.0;
    if (limit <= 0.0 || !Home(network)) {
        return false;
    }
    WeightMap weights;
    return network_weight(*pool, nullptr, weights) >= limit;
}

} // namespace fusionframework::networks
