#include "fusionframework/Game.h"
#include "fusionframework/WorkshopJournal.h"
#include "GameIDs.h"
#include "WorkshopJournal.h"
#include "PrecombinedInternal.h"
#include "WorkshopJournalRules.h"

#include <RE/E/ExtraLinkedRefChildren.h>
#include <RE/W/Workshop.h>

#include <map>
#include <span>
#include <unordered_map>

// Main thread only. No lock: scrapping from here sends the destroyed event straight back into the sinks.
namespace fusionframework::workshop::journal {
namespace {
constexpr RE::TESFormID kWorkshopItemKeyword = 0x054BA6;

struct Inflight {
    std::uint32_t workshop{};
    Action action;
    Plan plan;
    bool undo{};
    Finished finished{};
};

std::uint32_t limit{};
std::map<std::uint32_t, History> histories;
// Where each of the open settlement's objects stands, so a move knows where it came from.
std::unordered_map<std::uint32_t, Transform> where;
std::uint32_t workshop{};
Action pending;
bool flushQueued{};
int depth{};
// Changes made by an undo or redo are its own, never new actions.
bool replaying{};
std::optional<Inflight> inflight;
Placer placer{};
WorldScrap::Replay replayWorldScrap{};
std::vector<Listener> listeners;

Transform TransformOf(const RE::TESObjectREFR& ref)
{
    const auto& [x, y, z] = ref.data.location;
    const auto& [ax, ay, az] = ref.data.angle;
    return {{x, y, z}, {ax, ay, az}};
}

std::uint32_t BaseOf(const RE::TESObjectREFR& ref)
{
    const auto* base = ref.GetObjectReference();
    return base ? base->GetFormID() : 0;
}

bool IsWire(const RE::TESObjectREFR& ref)
{
    const auto* base = ref.GetObjectReference();
    return base && base->GetFormType() == RE::ENUM_FORM_ID::kBNDS;
}

RE::BGSKeyword* WorkshopItemKeyword() { return RE::TESForm::GetFormByID<RE::BGSKeyword>(kWorkshopItemKeyword); }

History& HistoryOf(std::uint32_t settlement) { return histories.try_emplace(settlement, limit).first->second; }

void Tell(const Change& change)
{
    for (const auto listener : listeners) listener(workshop, change);
}

void Flush()
{
    flushQueued = false;
    if (depth || pending.empty()) return;
    const auto action = std::exchange(pending, {});
    if (workshop) HistoryOf(workshop).Record(action);
}

void Note(const Change& change)
{
    Tell(change);
    if (replaying || !limit) return;
    pending.push_back(change);
    if (depth || flushQueued) return;
    // One engine call reports every object of a group move before the task runs.
    if (auto* tasks = F4SE::GetTaskInterface()) {
        flushQueued = true;
        tasks->AddTask([] { Flush(); });
    }
}

void Remember(RE::TESObjectREFR& settlement)
{
    where.clear();
    auto* keyword = WorkshopItemKeyword();
    auto* children = settlement.extraList ? settlement.extraList->GetByType<RE::ExtraLinkedRefChildren>() : nullptr;
    if (!keyword || !children) return;
    for (const auto& child : children->linkedChildren)
        if (child.keyword == keyword)
            if (const auto ref = child.REFR.get()) where[ref->GetFormID()] = TransformOf(*ref);
}

bool Ours(const RE::NiPointer<RE::TESObjectREFR>& settlement) { return settlement && workshop && settlement->GetFormID() == workshop; }

class Sinks final : public RE::BSTEventSink<RE::Workshop::ItemPlacedEvent>,
                    public RE::BSTEventSink<RE::Workshop::ItemMovedEvent>,
                    public RE::BSTEventSink<RE::Workshop::ItemDestroyedEvent>,
                    public RE::BSTEventSink<RE::Workshop::WorkshopModeEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::ItemPlacedEvent& event, RE::BSTEventSource<RE::Workshop::ItemPlacedEvent>*) override
    {
        if (Ours(event.workshop) && event.placedItem) {
            auto& ref = *event.placedItem;
            const auto at = TransformOf(ref);
            where[ref.GetFormID()] = at;
            Note({Kind::Placed, ref.GetFormID(), BaseOf(ref), {}, at, IsWire(ref)});
        }
        return RE::BSEventNotifyControl::kContinue;
    }
    RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::ItemMovedEvent& event, RE::BSTEventSource<RE::Workshop::ItemMovedEvent>*) override
    {
        if (Ours(event.workshop) && event.movedItem) {
            auto& ref = *event.movedItem;
            const auto at = TransformOf(ref);
            const auto [known, added] = where.try_emplace(ref.GetFormID(), at);
            // A cancelled move reports the object where it was picked up: no change, for the layers either.
            if (!added && !SamePlace(known->second, at)) Note({Kind::Moved, ref.GetFormID(), BaseOf(ref), std::exchange(known->second, at), at, IsWire(ref)});
        }
        return RE::BSEventNotifyControl::kContinue;
    }
    RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::ItemDestroyedEvent& event, RE::BSTEventSource<RE::Workshop::ItemDestroyedEvent>*) override
    {
        if (Ours(event.workshop) && event.objectDestroyed) {
            auto& ref = *event.objectDestroyed;
            const auto known = where.find(ref.GetFormID());
            // Scrapped world clutter was never built and can't be built back; a wire is reported as lost.
            if (known == where.end() && !IsWire(ref)) return RE::BSEventNotifyControl::kContinue;
            const auto before = known != where.end() ? known->second : TransformOf(ref);
            if (known != where.end()) where.erase(known);
            Note({Kind::Removed, ref.GetFormID(), BaseOf(ref), before, {}, IsWire(ref)});
        }
        return RE::BSEventNotifyControl::kContinue;
    }
    RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::WorkshopModeEvent& event, RE::BSTEventSource<RE::Workshop::WorkshopModeEvent>*) override
    {
        if (event.start && event.workshop) {
            workshop = event.workshop->GetFormID();
            Remember(*event.workshop);
        } else {
            depth = 0;
            Flush();
            workshop = 0;
            where.clear();
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};
Sinks sinks;

void Install()
{
    static bool installed{};
    if (std::exchange(installed, true)) return;
    RE::Workshop::RegisterForItemPlaced(&sinks);
    RE::Workshop::RegisterForItemMoved(&sinks);
    RE::Workshop::RegisterForItemDestroyed(&sinks);
    RE::Workshop::RegisterForWorkshopModeEvent(&sinks);
    spdlog::info("workshop journal: recording");
}

RE::TESObjectREFR* Live(std::uint32_t id, std::uint32_t settlement)
{
    auto* ref = id ? RE::TESForm::GetFormByID<RE::TESObjectREFR>(id) : nullptr;
    auto* keyword = WorkshopItemKeyword();
    if (!ref || ref->IsDeleted() || !keyword) return nullptr;
    const auto* linked = ref->GetLinkedRef(keyword);
    return linked && linked->GetFormID() == settlement ? ref : nullptr;
}

void MoveTo(RE::TESObjectREFR& ref, const Transform& at)
{
    ref.SetAngleOnReference({at.angle[0], at.angle[1], at.angle[2]});
    ref.SetLocationOnReference({at.position[0], at.position[1], at.position[2]});
    // Moves the loaded 3D and its collision with it.
    ref.Update3DPosition(true);
    if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->parentCell) {
        static REL::Relocation<bool (*)(const RE::Workshop::ContextData&, RE::TESObjectREFR*)> splines{ids::WorkshopJournal::UpdateAttachedSplines};
        splines(RE::Workshop::ContextData(player), &ref);
    }
}

bool Scrap(RE::TESObjectREFR& ref)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !player->parentCell) return false;
    // No reward list: the workshop refunds the object's own scrap value, as the Scrap button does.
    static REL::Relocation<void (*)(const RE::Workshop::ContextData&, RE::NiPointer<RE::TESObjectREFR>&, void*)> scrap{RE::ID::Workshop::ScrapReference};
    RE::NiPointer<RE::TESObjectREFR> held{&ref};
    scrap(RE::Workshop::ContextData(player), held, nullptr);
    return true;
}

void Complete(bool ok, std::span<const std::uint32_t> refs, const char* reason)
{
    if (!inflight) return;
    auto flight = std::move(*inflight);
    inflight.reset();
    Report report;
    auto& history = HistoryOf(flight.workshop);
    const auto giveBack = [&] {
        if (flight.undo) history.PushUndo(std::move(flight.action));
        else history.PushRedo(std::move(flight.action));
    };
    if (!ok || flight.workshop != workshop) {
        replaying = false;
        giveBack();
        std::snprintf(report.reason, sizeof(report.reason), "%s", ok ? "workshop mode closed" : reason ? reason : "placement failed");
        spdlog::info("workshop journal: {} refused: {}", flight.undo ? "undo" : "redo", report.reason);
        if (flight.finished) flight.finished(report);
        return;
    }
    std::size_t placed{};
    std::vector<std::uint32_t> gone;
    replaying = true;
    for (const auto& op : flight.plan.ops) {
        if (op.step == Step::WorldScrap) {
            if (!replayWorldScrap || !replayWorldScrap(op.ref, flight.undo)) {
                replaying = false;
                giveBack();
                std::snprintf(report.reason, sizeof(report.reason), "World object is unavailable");
                if (flight.finished) flight.finished(report);
                return;
            }
            ++report.changes;
            continue;
        }
        if (op.step == Step::Place) {
            const auto to = placed < refs.size() ? refs[placed] : 0;
            ++placed;
            if (!to) {
                gone.push_back(op.ref);
                continue;
            }
            Remap(flight.action, op.ref, to);
            history.Remap(op.ref, to);
            // Placement turns an object only about its yaw and settles it within a unit: put it exactly where it stood.
            if (auto* ref = Live(to, flight.workshop)) {
                MoveTo(*ref, op.at);
                where[to] = op.at;
            }
            ++report.changes;
            continue;
        }
        auto* ref = Live(op.ref, flight.workshop);
        if (!ref) {
            gone.push_back(op.ref);
            continue;
        }
        if (op.step == Step::Move) {
            const auto from = TransformOf(*ref);
            MoveTo(*ref, op.at);
            where[op.ref] = op.at;
            Tell({Kind::Moved, op.ref, op.object, from, op.at, IsWire(*ref)});
        } else if (!Scrap(*ref)) {
            gone.push_back(op.ref);
            continue;
        }
        ++report.changes;
    }
    replaying = false;
    std::erase_if(flight.action, [&](const Change& change) { return std::ranges::find(gone, change.ref) != gone.end(); });
    report.ok = true;
    report.missing = static_cast<std::uint32_t>(gone.size());
    report.lostWires = flight.plan.lostWires;
    // Only once applied: a refused attempt goes back to history with its wires, so a retry still reports them.
    DropWires(flight.action, flight.undo);
    spdlog::info("workshop journal: {} applied ({} changes, {} gone, {} wires lost)", flight.undo ? "undo" : "redo", report.changes,
        report.missing, report.lostWires);
    if (flight.undo) history.PushRedo(std::move(flight.action));
    else history.PushUndo(std::move(flight.action));
    if (flight.finished) flight.finished(report);
}

void PlacementDone(bool ok, const std::uint32_t* refs, std::uint32_t count, const char* reason)
{
    Complete(ok, std::span(refs, refs ? count : 0), reason);
}

Status Run(bool undo, Finished finished)
{
    if (!limit || !workshop) return Status::Unavailable;
    if (inflight) return Status::Busy;
    if (!depth) Flush();
    auto& history = HistoryOf(workshop);
    auto action = undo ? history.TakeUndo() : history.TakeRedo();
    if (!action) return Status::Nothing;
    auto plan = undo ? UndoPlan(*action) : RedoPlan(*action);
    std::vector<Piece> pieces;
    for (const auto& op : plan.ops)
        if (op.step == Step::Place) pieces.push_back({op.object, op.at});
    if (!pieces.empty() && !placer) {
        if (undo) history.PushUndo(std::move(*action));
        else history.PushRedo(std::move(*action));
        return Status::Unavailable;
    }
    inflight = Inflight{workshop, std::move(*action), std::move(plan), undo, finished};
    if (pieces.empty()) Complete(true, {}, nullptr);
    else {
        replaying = true;
        placer(pieces.data(), static_cast<std::uint32_t>(pieces.size()), PlacementDone);
    }
    return Status::Started;
}
}

extern "C" __declspec(dllexport) Scenery* FusionFramework_GetWorkshopSceneryV1()
{
    static Scenery scenery;
    return &scenery;
}

extern "C" __declspec(dllexport) const WorldScrap* FusionFramework_GetWorldScrapV1()
{
    static const WorldScrap service{
        [](std::uint32_t bench, std::uint32_t ref, WorldScrap::Replay replay) {
            if (!limit || !workshop || bench != workshop || !ref || !replay || depth || replaying || inflight) return false;
            if (replayWorldScrap && replayWorldScrap != replay) return false;
            replayWorldScrap = replay;
            Flush();
            return HistoryOf(workshop).Record({{Kind::WorldScrap, ref}});
        },
        precombined::internal::RestoreOwned};
    return &service;
}

void SetLimit(std::uint32_t actions)
{
    limit = actions;
    for (auto& [settlement, history] : histories) history.SetLimit(actions);
    if (!actions) {
        histories.clear();
        pending.clear();
        return;
    }
    Install();
}

void SetPlacer(Placer value) { placer = value; }

void Listen(Listener listener)
{
    if (listener && std::ranges::find(listeners, listener) == listeners.end()) listeners.push_back(listener);
    Install();
}

void BeginAction()
{
    if (!depth++) Flush();
}

void EndAction()
{
    if (depth && !--depth) Flush();
}

Status Undo(Finished finished) { return Run(true, finished); }
Status Redo(Finished finished) { return Run(false, finished); }

std::uint32_t UndoCount() { return workshop && limit ? static_cast<std::uint32_t>(HistoryOf(workshop).UndoCount()) : 0; }
std::uint32_t RedoCount() { return workshop && limit ? static_cast<std::uint32_t>(HistoryOf(workshop).RedoCount()) : 0; }
bool Busy() { return inflight.has_value(); }

void Revert()
{
    histories.clear();
    pending.clear();
    depth = 0;
    replaying = false;
    inflight.reset();
}
}
