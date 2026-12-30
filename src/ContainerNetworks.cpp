#include "fusionframework/Game.h"
#include "fusionframework/ContainerNetworks.h"
#include "fusionframework/ContainerNetworkRules.h"
#include "fusionframework/StackExtra.h"
#include "fusionframework/Task.h"
#include "fusionui/fo4/MenuRefs.h"
#include "ContainerNetworks.h"
#include "ContainerNetworkMirror.h"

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
#include <array>
#include <chrono>
#include <cstddef>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionframework::networks {

namespace {

constexpr std::string_view kContainerMenu = "ContainerMenu";
constexpr std::string_view kExamineMenu   = "ExamineMenu";
constexpr std::string_view kWorkshopMenu  = "WorkshopMenu";

constexpr std::uint32_t kMembersRecord  = 'CNET';
constexpr std::uint32_t kMembersVersion = 2;  // 2 adds moved_while_off
constexpr std::uint32_t kMaxName        = 256;
constexpr std::uint32_t kPlayerRef      = 0x14;
// The other WorkbenchMenuBase menus: they spend components as ExamineMenu does.
constexpr std::array<std::string_view, 3> kBenchMenus{ "CookingMenu", "PowerArmorModMenu", "RobotModMenu" };

// Per-unit weight, instance data included, so weapon mods and a Lightweight legendary weigh as the engine weighs them.
using WeightMap = std::map<StackKey, double>;

// One storage network, independent of the others. `home_id` is the persistent reference whose inventory is the shared
// state, so a load can never bring a network out of step with its save.
struct Pool {
    const char* name = "";
    bool (*accepts)(const RE::TESForm*) = nullptr;
    std::string (*reject_message)() = nullptr;
    std::string (*full_message)() = nullptr;
    double (*weight_limit)() = nullptr;
    bool workbench_source = false;

    std::uint32_t home_id = 0;

    std::vector<const RE::BGSKeyword*>    keywords;
    std::vector<const RE::TESObjectCONT*> built;
    std::vector<const RE::TESObjectCONT*> anywhere;
    std::vector<const RE::TESObjectCONT*> workshops;

    Mirror mirror;

    std::vector<std::uint32_t> pending;
    bool                       reconcile_queued = false;

    // False until this load seeded the home: diffing a member against an unseeded (empty) shared state empties it.
    bool live = false;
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

    // By network name, from the save being loaded. After OnGameLoaded only the networks that are off are left.
    std::map<std::string, Membership> saved;

    std::vector<std::uint32_t> bench_sources;

    int  syncing_depth = 0;
    bool seeded        = false;
};

// Re-entrant: the container sink returns early while it is held, so the plugin's own AddObjectToContainer / RemoveItem
// calls are not mistaken for player transfers.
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

// A container belongs to exactly one network (first match wins).
// Built-only containers and keywords are storage skins that are also ordinary world containers (garage cabinets,
// file cabinets, safes), so they count only for a box the player built; a placed world reference joins only through
// the anywhere and workshop lists.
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
        if (!pool.live) {
            continue;
        }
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
    // A home reference is matched by id, not base: a catalog may name any reference as a home.
    for (auto& pool : Context::get().pools) {
        if (pool.live && ref->GetFormID() == pool.home_id) {
            return &pool;
        }
    }
    // Workshop-built references are runtime-created; placed world refs never are.
    return pool_for_base(ref->GetObjectReference(), ref->IsCreated());
}

// Found by membership, not base, so a container dropped from a list still cleans up out of the network it was in.
Pool* pool_of_member(std::uint32_t form_id)
{
    for (auto& pool : Context::get().pools) {
        if (std::find(pool.mirror.members.begin(), pool.mirror.members.end(), form_id) != pool.mirror.members.end()) {
            return &pool;
        }
    }
    return nullptr;
}

bool is_member(const RE::TESObjectREFR* ref)
{
    return pool_for_ref(ref) != nullptr;
}

// Members are tracked as FormIDs and resolved fresh: a cached TESObjectREFR* can outlive its reference, and
// inventoryList then points at reused memory and faults at BGSInventoryList::rwLock (offset 0x78).
RE::TESObjectREFR* resolve_member(std::uint32_t form_id)
{
    auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(form_id);
    return is_member(ref) ? ref : nullptr;
}

RE::TESObjectREFR* workshop_member(const Pool& pool, std::uint32_t form_id)
{
    auto* ref  = RE::TESForm::GetFormByID<RE::TESObjectREFR>(form_id);
    auto* base = ref ? ref->GetObjectReference() : nullptr;
    return base && contains(pool.workshops, base->As<RE::TESObjectCONT>()) ? ref : nullptr;
}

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
            // Stacks the engine decremented to zero stay in the chain; left in, they replay into every mirror.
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

        // RemoveItem addresses a base object, not one stack: with several extra-data variants a partial removal deletes
        // whichever the engine reaches first, so the object is torn down and replayed from the network's inventory.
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

// Hands back what a restricted network refuses instead of adopting or destroying it; true if anything moved (the
// caller must re-read the container). Not a filter script per container: the ammo box ships as ten seasonal skins and
// its recipe builds a leveled list, so no single record exists to attach one to.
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
    return weigh(pool.mirror.shared, weights);
}

// Hands back the part of a deposit past the weight limit, as bounce_rejected does; true if anything moved (the caller
// must re-read the container).
bool bounce_over_limit(const Pool& pool, RE::TESObjectREFR* ref, const StackMap& delta)
{
    if (std::ranges::none_of(delta, [](const auto& entry) { return entry.second > 0; })) {
        return false;
    }
    const double limit = weight_limit(pool);
    if (limit <= 0.0) {
        return false;
    }

    WeightMap      weights;
    const auto     live   = snapshot(ref, &weights);
    double         weight = network_weight(pool, ref, weights);

    // Withdrawals made in the same pass free their room before any deposit is weighed.
    std::vector<Deposit>  deposits;
    std::vector<StackKey> keys;
    for (const auto& [key, count] : delta) {
        const double unit = unit_weight(weights, key);
        if (count < 0) {
            weight += static_cast<double>(count) * unit;
        } else {
            deposits.push_back({ unit, count });
            keys.push_back(key);
        }
    }
    const auto fit = FitDeposits(weight, limit, deposits);

    StackMap refused;
    for (std::size_t i = 0; i < deposits.size(); ++i) {
        if (deposits[i].count > fit[i]) {
            refused[keys[i]] += deposits[i].count - fit[i];
        }
    }

    auto* player  = RE::PlayerCharacter::GetSingleton();
    bool  bounced = false;

    SyncGuard guard;
    std::uint32_t done = 0;
    for (const auto& [key, count] : refused) {
        if (key.base == done) {
            continue;
        }
        done        = key.base;
        auto* form  = RE::TESForm::GetFormByID(key.base);
        auto* bound = form ? form->As<RE::TESBoundObject>() : nullptr;
        if (!bound) {
            continue;
        }
        // The refusal was weighed per variant, but RemoveItem takes whichever stack of the base it reaches first; with
        // several variants here the base is torn down and replayed, and the refused variants go back as themselves.
        if (variant_count(live, key.base) > 1) {
            remove_count(ref, bound, base_total(live, key.base));
            for (const auto& [kept, held] : entries_for_base(live, key.base)) {
                const auto it = refused.find(kept);
                add_stack(ref, bound, kept.extra, static_cast<std::int32_t>(held - (it != refused.end() ? it->second : 0)));
            }
            for (const auto& [back, returned] : entries_for_base(refused, key.base)) {
                add_stack(player, bound, back.extra, static_cast<std::int32_t>(returned));
            }
        } else {
            remove_count(ref, bound, count, player);
        }
        bounced = true;
    }
    if (bounced) {
        spdlog::info("networks[{}]: at {:.1f} of {:.0f} lb; returned deposit(s) over the limit", pool.name,
                     weight, limit);
    }
    return bounced;
}

struct EngineWorld {
    Pool& pool;

    const char* Name() const { return pool.name; }

    // The home is what the save keeps, and benches and build mode read a loaded workshop without opening it.
    std::vector<std::uint32_t> KeptCurrent() const
    {
        std::vector<std::uint32_t> out{ pool.home_id };
        for (const auto form_id : pool.mirror.members) {
            if (auto* workshop = workshop_member(pool, form_id); workshop && workshop->Get3D()) {
                out.push_back(form_id);
            }
        }
        return out;
    }

    std::optional<StackMap> Read(std::uint32_t form_id) const
    {
        auto* ref = resolve_member(form_id);
        if (!ref) {
            return std::nullopt;
        }
        return snapshot(ref);
    }

    bool BounceRejected(std::uint32_t form_id, const StackMap& delta) const
    {
        auto* ref = resolve_member(form_id);
        if (!pool.accepts || !ref || !bounce_rejected(pool, ref, delta)) {
            return false;
        }
        spdlog::info("networks[{}]: returned rejected deposit(s) from {:08X}", pool.name, form_id);
        show_message(pool.reject_message);
        return true;
    }

    bool BounceOverLimit(std::uint32_t form_id, const StackMap& delta) const
    {
        auto* ref = resolve_member(form_id);
        if (!ref || !bounce_over_limit(pool, ref, delta)) {
            return false;
        }
        show_message(pool.full_message);
        return true;
    }

    bool Keeps(std::uint32_t base) const { return passes_filter(base, pool); }

    void Apply(std::uint32_t form_id, const StackMap& ops, const StackMap& live, const StackMap& shared) const
    {
        if (auto* ref = resolve_member(form_id)) {
            SyncGuard guard;
            apply_ops(ref, ops, live, shared);
        }
    }
};

void run_reconcile(Pool& pool, std::span<const std::uint32_t> triggers)
{
    if (!Context::get().seeded || !pool.live) {
        return;
    }
    EngineWorld world{ pool };
    reconcile(pool.mirror, world, triggers);
}

void queue_reconcile(std::uint32_t trigger_form_id)
{
    auto& ctx = Context::get();
    if (!ctx.seeded) {
        return;
    }
    auto* pool = pool_of_member(trigger_form_id);
    if (!pool) {
        return;
    }

    auto* tasks = F4SE::GetTaskInterface();
    if (!tasks) {
        // Not inline: a withdrawal's event arrives before the engine commits the removal, so a snapshot now would
        // re-share what the player took.
        spdlog::warn("networks: no task interface; skipping reconcile");
        return;
    }

    if (std::ranges::find(pool->pending, trigger_form_id) == pool->pending.end()) {
        pool->pending.push_back(trigger_form_id);
    }
    if (pool->reconcile_queued) {
        return;
    }
    pool->reconcile_queued = true;
    const auto index       = static_cast<std::size_t>(pool - ctx.pools.data());
    tasks->AddTask([index]() {
        auto& queued            = Context::get().pools[index];
        queued.reconcile_queued = false;
        run_reconcile(queued, std::exchange(queued.pending, {}));
    });
}

void register_member(std::uint32_t form_id, bool absorb_existing_contents)
{
    auto* ref  = RE::TESForm::GetFormByID<RE::TESObjectREFR>(form_id);
    auto* pool = pool_for_ref(ref);
    if (!pool) {
        return;
    }

    if (std::find(pool->mirror.members.begin(), pool->mirror.members.end(), form_id) == pool->mirror.members.end()) {
        pool->mirror.members.push_back(form_id);
    }

    // A box that never held the mirror is taken in whole by its first pull.
    if (absorb_existing_contents && pool->mirror.joined.contains(form_id) && !pool->mirror.last_known.contains(form_id)) {
        // Reached through a transfer into a container not mirrored yet: the first pull must adopt the deposit, but only the
        // part the shared state cannot already explain (after a load a box holding last session's mirror was adopted
        // twice, doubling the network).
        const auto live    = ref ? snapshot(ref) : StackMap{};
        auto       overlap = mirror_overlap(diff(live, take_put_in(pool->mirror, form_id, live)), pool->mirror.shared);

        // On a restricted network the rejects are seeded as accounted for; pull_member's bounce removes them.
        if (pool->accepts) {
            for (const auto& [key, count] : live) {
                if (!passes_filter(key.base, *pool)) {
                    overlap[key] = count;
                }
            }
        }

        // Logged to catch adopting more than the container's new stacks.
        spdlog::info("networks[{}]: adopting {:08X} - {} live stack(s), {} already mirrored, "
                     "{} to adopt",
                     pool->name, form_id, live.size(), overlap.size(),
                     live.size() - overlap.size());

        pool->mirror.last_known.emplace(form_id, std::move(overlap));
    }
}

void forget_member(std::uint32_t form_id)
{
    auto* pool = pool_of_member(form_id);
    if (!pool || form_id == pool->home_id) {
        return;  // a home is persistent, and is where the network lives
    }
    if (workshop_member(*pool, form_id)) {
        // Workshops can produce resources while their worldspace is unloaded.
        return;
    }
    std::erase(pool->mirror.members, form_id);
    pool->mirror.last_known.erase(form_id);
    pool->mirror.mirrored.erase(form_id);
    pool->mirror.unseen_withdrawals.erase(form_id);
}

// ContainerMenu fills from the container's inventory the instant it opens, so reconciling at the open event is a frame
// late. Sampling the crosshair reconciles a member while it is only being looked at.
// The pick never calls bhkPickData::GetHitFraction(): it reads a collector-owned result that neither pickFailed nor
// HasHit() covers and faults on null. Only the NiAVObject Pick() returns is used, as in FusionTools' aim inspector.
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

    auto* ref = crosshair_ref();
    if (!is_member(ref)) {
        return;
    }
    const auto form_id = ref->GetFormID();
    register_member(form_id, false);

    // On every poll: the shared state can move while the crosshair rests here.
    if (auto* pool = pool_of_member(form_id); pool && !current(pool->mirror, form_id)) {
        run_reconcile(*pool, std::array{ form_id });
    }
}

void start_hover_watch()
{
    static std::once_flag ticking;
    std::call_once(ticking, [] {
        fusionframework::task::Every(
            kHoverInterval, []() -> bool { return Context::get().seeded && !Context::get().pools.empty(); }, poll_hover);
    });
}

void count_for_networks_off(const RE::TESContainerChangedEvent& evt, RE::TESObjectREFR* dst)
{
    const auto* base   = dst ? dst->GetObjectReference() : nullptr;
    const bool  stored = evt.oldContainerFormID == kPlayerRef && base && base->Is(RE::ENUM_FORM_ID::kCONT);
    for (auto& [name, saved] : Context::get().saved) {
        if (counted_while_off(saved, evt.oldContainerFormID, false)) {
            saved.moved_while_off[evt.oldContainerFormID][evt.baseObjectFormID] -= evt.itemCount;
        }
        if (dst && counted_while_off(saved, evt.newContainerFormID, stored)) {
            // The engine sends the event after it added the items.
            put_in_while_off(saved, evt.newContainerFormID, evt.baseObjectFormID, evt.itemCount,
                             base_total(snapshot(dst), evt.baseObjectFormID));
        }
    }
}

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
        count_for_networks_off(evt, dst);

        auto* member = is_member(dst) ? dst : (is_member(src) ? src : nullptr);
        if (!member) {
            return RE::BSEventNotifyControl::kContinue;
        }

        // A source not pulled yet this session would take its post-transfer contents as its baseline and never report
        // the withdrawal, so the next push would put the moved items back.
        if (is_member(src) && evt.itemCount > 0) {
            if (auto* pool = pool_for_ref(src); pool && !pool->mirror.last_known.contains(src->GetFormID())) {
                pool->mirror.unseen_withdrawals[src->GetFormID()][StackKey{ evt.baseObjectFormID, {} }] += evt.itemCount;
            }
        }

        const auto form_id = member->GetFormID();
        register_member(form_id, member == dst);
        queue_reconcile(form_id);

        // A move between members: a pass reads only its triggers, so the source's withdrawal is queued too. It is not
        // adopted: what it held was mirrored, not deposited.
        if (member == dst && is_member(src)) {
            register_member(src->GetFormID(), false);
            queue_reconcile(src->GetFormID());
        }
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
        if (name != kContainerMenu && name != kExamineMenu && name != kWorkshopMenu &&
            std::ranges::find(kBenchMenus, name) == kBenchMenus.end()) {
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
            // Inline, not queued: the menu reads the container's inventory as it opens, and nothing is mid-commit at an open
            // the way it is during a withdrawal (why queue_reconcile defers).
            run_reconcile(*pool, std::array{ ref->GetFormID() });
            return RE::BSEventNotifyControl::kContinue;
        }

        // Crafting and construction spend workshop components without an opened container; the menu close is the reliable
        // point to notice. A bench spends from the containers it read and a workbench source's home, build mode from
        // the workshops.
        for (const auto form_id : std::exchange(Context::get().bench_sources, {})) {
            queue_reconcile(form_id);
        }
        for (const auto& pool : Context::get().pools) {
            if (!pool.workbench_source) {
                continue;
            }
            queue_reconcile(pool.home_id);
            for (const auto form_id : pool.mirror.members) {
                if (workshop_member(pool, form_id)) {
                    queue_reconcile(form_id);
                }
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
    if (!RE::TESForm::GetFormByID<RE::TESObjectREFR>(network.home)) {
        spdlog::error("networks[{}]: home {:08X} is not a loaded reference; network off", network.name, network.home);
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
    ctx.seeded = false;

    for (auto& pool : ctx.pools) {
        pool.mirror = {};
        pool.pending.clear();
        pool.reconcile_queued = false;
        pool.live             = false;

        auto* home = RE::TESForm::GetFormByID<RE::TESObjectREFR>(pool.home_id);
        if (!home) {
            spdlog::error("networks[{}]: home {:08X} did not resolve", pool.name,
                          pool.home_id);
            continue;
        }

        // A home reference is persistent: its inventory is whatever the save says, so no side file is needed.
        pool.mirror.members.push_back(pool.home_id);
        pool.mirror.shared                 = snapshot(home);
        pool.mirror.last_known[pool.home_id] = pool.mirror.shared;
        pool.mirror.mirrored[pool.home_id]   = pool.mirror.version;
        const auto saved = ctx.saved.extract(pool.name);
        restore(pool.mirror, pool.home_id, saved ? &saved.mapped() : nullptr);
        pool.live                            = true;

        spdlog::info("networks[{}]: seeded {} stack(s) from home {:08X}", pool.name,
                     pool.mirror.shared.size(), pool.home_id);
    }

    ctx.bench_sources.clear();
    ctx.seeded = !ctx.pools.empty() || (!ctx.saved.empty() && install_sinks());
}

void Save(const F4SE::SerializationInterface* serial)
{
    auto networks = Context::get().saved;
    for (const auto& pool : Context::get().pools) {
        if (pool.live) {
            networks[pool.name] = pool.mirror;
        }
    }
    if (networks.empty()) {
        return;
    }
    const auto count = [](const auto& list) { return static_cast<std::uint32_t>(list.size()); };
    bool       ok    = serial->OpenRecord(kMembersRecord, kMembersVersion) && serial->WriteRecordData(count(networks));
    for (const auto& [name, saved] : networks) {
        ok = ok && serial->WriteRecordData(count(name)) && serial->WriteRecordData(name.data(), count(name)) &&
             serial->WriteRecordData(saved.home) && serial->WriteRecordData(saved.joined_unknown) &&
             serial->WriteRecordData(count(saved.joined));
        for (const auto form_id : saved.joined) {
            ok = ok && serial->WriteRecordData(form_id);
        }
        ok = ok && serial->WriteRecordData(count(saved.moved_while_off));
        for (const auto& [box, moves] : saved.moved_while_off) {
            ok = ok && serial->WriteRecordData(box) && serial->WriteRecordData(count(moves));
            for (const auto& [base, moved] : moves) {
                ok = ok && serial->WriteRecordData(base) && serial->WriteRecordData(moved);
            }
        }
    }
    if (!ok) {
        spdlog::error("networks: co-save write failed");
    }
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t)
{
    if (type != kMembersRecord) {
        return false;
    }
    const auto read = [&](auto& value) { return serial->ReadRecordData(&value, sizeof(value)) == sizeof(value); };
    std::uint32_t networks{};
    bool          ok = version <= kMembersVersion && read(networks);
    for (std::uint32_t i = 0; ok && i < networks; ++i) {
        std::uint32_t length{}, members{};
        std::string   name;
        Membership    saved;
        ok = read(length) && length <= kMaxName;
        if (ok) {
            name.resize(length);
            ok = serial->ReadRecordData(name.data(), length) == length && read(saved.home) && read(saved.joined_unknown) && read(members);
        }
        saved.home = serial->ResolveFormID(saved.home).value_or(0);
        for (std::uint32_t m = 0; ok && m < members; ++m) {
            std::uint32_t form_id{};
            ok = read(form_id);
            if (const auto resolved = serial->ResolveFormID(form_id)) {
                saved.joined.insert(*resolved);
            }
        }
        std::uint32_t boxes{};
        ok = ok && (version < 2 || read(boxes));
        for (std::uint32_t b = 0; ok && b < boxes; ++b) {
            std::uint32_t box{}, bases{};
            ok = read(box) && read(bases);
            for (std::uint32_t m = 0; ok && m < bases; ++m) {
                std::uint32_t base{};
                std::int64_t  moved{};
                ok = read(base) && read(moved);
                const auto resolved_box  = serial->ResolveFormID(box);
                const auto resolved_base = serial->ResolveFormID(base);
                if (resolved_box && resolved_base) {
                    saved.moved_while_off[*resolved_box][*resolved_base] += moved;
                }
            }
        }
        if (ok) {
            Context::get().saved[name] = std::move(saved);
        }
    }
    if (!ok) {
        spdlog::error("networks: co-save record v{} unreadable; boxes join anew", version);
    }
    return true;
}

void Revert()
{
    auto& ctx = Context::get();
    ctx.saved.clear();
    ctx.seeded = false;  // nothing is counted for the save being loaded before OnGameLoaded
}

void NoteBenchSource(std::uint32_t form_id)
{
    auto& sources = Context::get().bench_sources;
    if (std::ranges::find(sources, form_id) == sources.end()) {
        sources.push_back(form_id);
    }
}

void OnPreSave()
{
    for (auto& pool : Context::get().pools) {
        // Queued changes and spending that raised no event can move the shared state past members that were current.
        run_reconcile(pool, pool.pending);
        if (std::ranges::any_of(pool.mirror.members, [&](auto form_id) { return !current(pool.mirror, form_id); })) {
            run_reconcile(pool, pool.mirror.members);
        }
    }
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
        run_reconcile(Context::get().pools[network], std::array{ form_id });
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
