#include "fusionframework/Game.h"
#include "fusionframework/Translations.h"
#include "fusionframework/PapyrusCompat.h"
#include "fusionframework/Travel.h"

#include <atomic>
#include <mutex>
#include <numbers>
#include <optional>

namespace fusionframework::travel {
namespace {
constexpr auto kScript = "FusionFramework:Travel";

std::mutex mutex;
std::vector<RE::ObjectRefHandle> doors;
std::atomic_int answer{-2};  // -2 open, -1 cancelled, else an index into doors

const RE::DoorTeleportData* Teleport(const RE::TESObjectREFR& door)
{
    const auto* extra = door.extraList ? door.extraList->GetByType<RE::ExtraTeleport>() : nullptr;
    return extra ? extra->teleportData : nullptr;
}

RE::TESWorldSpace* WorldOf(const RE::TESObjectREFR& ref)
{
    const auto* cell = ref.GetParentCell();
    return cell && cell->IsExterior() ? cell->worldSpace : nullptr;
}

// The linked door's world, else the world of the transition cell the engine resolved for the door.
// A persistent door in a world that has not loaded has no parent cell; its save cell (the world's
// persistent cell) still names the world, as TESObjectREFR::GetWorldSpace falls back to.
RE::TESWorldSpace* TargetWorld(const RE::DoorTeleportData& data, const RE::TESObjectREFR* target)
{
    const auto* cell = target ? target->GetParentCell() : nullptr;
    if (!cell && target) cell = target->GetSaveParentCell();
    if (cell && cell->worldSpace) return cell->worldSpace;
    return data.transitionCell ? data.transitionCell->worldSpace : nullptr;
}

std::string Label(const RE::TESObjectREFR* target, const RE::TESWorldSpace& world)
{
    if (auto name = RE::TESFullName::GetFullName(world); !name.empty())
        // Fallout 3 calls its main world just "Wasteland", which is unclear in a list of several games' worlds.
        return name == "Wasteland" ? "Capital Wasteland" : std::string{name};
    if (target)
        if (auto name = RE::TESFullName::GetFullName(*target); !name.empty()) return std::string{name};
    return world.GetFormEditorID();
}

class Callback final : public RE::IMessageBoxCallback {
public:
    void operator()(std::uint8_t button) override
    {
        std::scoped_lock lock{mutex};
        answer = button < doors.size() ? button : -1;
    }
};

void Consider(RE::TESObjectREFR* door, const RE::TESWorldSpace* home, std::vector<RE::ObjectRefHandle>& handles,
              std::vector<Destination>& found)
{
    const auto* data = door ? Teleport(*door) : nullptr;
    if (!data) return;
    const auto* target = data->linkedDoor.get().get();
    auto* world = TargetWorld(*data, target);
    spdlog::info("travel: door {:08X} -> {:08X} in {}", door->GetFormID(), target ? target->GetFormID() : 0,
                 world ? world->GetFormEditorID() : "no world");
    if (world && world != home) {
        found.push_back({handles.size(), world, Label(target, *world)});
        handles.push_back(door->GetHandle());
    }
}

bool Show(std::vector<Destination> found, const std::vector<RE::ObjectRefHandle>& handles)
{
    const auto rows = Unique(std::move(found));
    if (rows.empty()) return false;

    std::vector<std::string> labels;
    {
        std::scoped_lock lock{mutex};
        doors.clear();
        for (const auto& row : rows) {
            doors.push_back(handles[row.door]);
            labels.push_back(row.label);
        }
        answer = -2;
    }
    labels.emplace_back(fusionframework::translations::Text("Cancel"));
    auto* tasks = F4SE::GetTaskInterface();
    if (!tasks) return false;
    tasks->AddUITask([labels = std::move(labels)] {
        auto* manager = RE::MessageMenuManager::GetSingleton();
        if (!manager) {
            answer = -1;
            return;
        }
        const auto button = [&](std::size_t i) { return i < labels.size() ? labels[i].c_str() : nullptr; };
        auto* callback = new Callback;
        manager->Create("", fusionframework::translations::Text("Where to?").c_str(), callback, RE::WARNING_TYPES::kDefault, button(0), button(1), button(2), button(3));
        // Create takes four buttons; the menu reads the queued data when it opens, so the rest are appended here.
        if (labels.size() <= 4) return;
        RE::BSAutoWriteLock lock{manager->messageRWLock};
        auto* data = manager->messages.empty() ? nullptr : manager->messages.back();
        if (!data || data->callback.get() != callback) {
            spdlog::warn("travel: the destination box is not the last queued message; only its first four buttons show");
            return;
        }
        for (std::size_t i = 4; i < labels.size(); ++i) {
            RE::BSString text;
            text.Set(labels[i].c_str(), 0);
            data->buttonText.emplace_back(std::move(text));
        }
    });
    spdlog::info("travel: {} destinations", rows.size());
    return true;
}

bool ShowDestinationsNative(std::monostate, RE::TESObjectREFR* hub, float radius)
{
    auto* home = hub ? WorldOf(*hub) : nullptr;
    if (!home) return false;
    std::vector<RE::ObjectRefHandle> handles;
    std::vector<Destination> found;
    int scanned = 0;
    const auto visit = [&](RE::TESObjectREFR* door) {
        ++scanned;
        Consider(door, home, handles, found);
        return RE::BSContainer::ForEachResult::kContinue;
    };
    // Load doors are persistent: they live in the world's persistent cell until their own cell attaches.
    const auto origin = hub->GetPosition();
    if (auto* cell = hub->GetParentCell()) cell->ForEachReferenceInRange(origin, radius, visit);
    if (home->persistentCell) home->persistentCell->ForEachReferenceInRange(origin, radius, visit);
    if (Show(std::move(found), handles)) return true;
    spdlog::warn("travel: no destinations near {:08X}: {} refs in range, persistent cell {}", hub->GetFormID(), scanned,
                 home->persistentCell ? "scanned" : "missing");
    return false;
}

bool ShowDoorsNative(std::monostate, std::optional<std::vector<RE::TESObjectREFR*>> listed)
{
    const auto given = listed.value_or(std::vector<RE::TESObjectREFR*>{});
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* here = player ? WorldOf(*player) : nullptr;
    std::vector<RE::ObjectRefHandle> handles;
    std::vector<Destination> found;
    for (auto* door : given) Consider(door, here, handles, found);
    if (Show(std::move(found), handles)) return true;
    spdlog::warn("travel: none of {} doors leads to another worldspace", given.size());
    return false;
}

RE::TESObjectREFR* LinkedDoorNative(std::monostate, RE::TESObjectREFR* door)
{
    const auto* data = door ? Teleport(*door) : nullptr;
    return data ? data->linkedDoor.get().get() : nullptr;
}

// MoveTo offsets: the door's arrival point relative to its linked door, then the arrival heading in degrees.
std::vector<float> ArrivalOffsetNative(std::monostate, RE::TESObjectREFR* door)
{
    const auto* data = door ? Teleport(*door) : nullptr;
    const auto* target = data ? data->linkedDoor.get().get() : nullptr;
    if (!target) return {};
    const auto at = target->GetPosition();
    return {data->position.x - at.x, data->position.y - at.y, data->position.z - at.z,
            data->rotation.z * 180.0f / std::numbers::pi_v<float>};
}

bool AnsweredNative(std::monostate)
{
    return answer != -2;
}

RE::TESObjectREFR* DestinationNative(std::monostate)
{
    std::scoped_lock lock{mutex};
    const int index = answer;
    return index >= 0 && static_cast<std::size_t>(index) < doors.size() ? doors[index].get().get() : nullptr;
}

bool Bind(RE::BSScript::IVirtualMachine* vm)
{
    vm->BindNativeMethod(kScript, "ShowDestinations", ShowDestinationsNative);
    vm->BindNativeMethod(kScript, "ShowDoors", ShowDoorsNative);
    vm->BindNativeMethod(kScript, "LinkedDoor", LinkedDoorNative);
    vm->BindNativeMethod(kScript, "ArrivalOffset", ArrivalOffsetNative);
    vm->BindNativeMethod(kScript, "Answered", AnsweredNative);
    vm->BindNativeMethod(kScript, "Destination", DestinationNative);
    return true;
}
}

bool RegisterPapyrus()
{
    auto* papyrus = F4SE::GetPapyrusInterface();
    return papyrus && papyrus->Register(Bind);
}
}
