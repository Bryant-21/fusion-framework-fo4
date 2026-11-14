#include "fusionframework/Game.h"
#include "fusionframework/Travel.h"

#include <atomic>
#include <mutex>

namespace fusionframework::travel {
namespace {
constexpr auto kScript = "FusionFramework:Travel";

std::mutex mutex;
std::vector<RE::ObjectRefHandle> doors;
std::atomic_int answer{-2};  // -2 open, -1 cancelled, else an index into doors

RE::TESObjectREFR* LinkedDoor(const RE::TESObjectREFR& door)
{
    const auto* extra = door.extraList ? door.extraList->GetByType<RE::ExtraTeleport>() : nullptr;
    const auto* data = extra ? extra->teleportData : nullptr;
    return data ? data->linkedDoor.get().get() : nullptr;
}

RE::TESWorldSpace* WorldOf(const RE::TESObjectREFR& ref)
{
    const auto* cell = ref.GetParentCell();
    return cell && cell->IsExterior() ? cell->worldSpace : nullptr;
}

std::string Label(const RE::TESObjectREFR& target, const RE::TESWorldSpace& world)
{
    if (auto name = RE::TESFullName::GetFullName(world); !name.empty()) return std::string{name};
    if (auto name = RE::TESFullName::GetFullName(target); !name.empty()) return std::string{name};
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

bool ShowDestinationsNative(std::monostate, RE::TESObjectREFR* hub, float radius)
{
    auto* home = hub ? WorldOf(*hub) : nullptr;
    if (!home) return false;
    std::vector<RE::ObjectRefHandle> handles;
    std::vector<Destination> found;
    const auto visit = [&](RE::TESObjectREFR* door) {
        if (auto* target = door ? LinkedDoor(*door) : nullptr)
            if (auto* world = WorldOf(*target); world && world != home) {
                found.push_back({handles.size(), world, Label(*target, *world)});
                handles.push_back(door->GetHandle());
            }
        return RE::BSContainer::ForEachResult::kContinue;
    };
    // Load doors are persistent: they live in the world's persistent cell until their own cell attaches.
    const auto origin = hub->GetPosition();
    if (auto* cell = hub->GetParentCell()) cell->ForEachReferenceInRange(origin, radius, visit);
    if (home->persistentCell) home->persistentCell->ForEachReferenceInRange(origin, radius, visit);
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
    labels.emplace_back("Cancel");
    auto* tasks = F4SE::GetTaskInterface();
    if (!tasks) return false;
    tasks->AddUITask([labels = std::move(labels)] {
        auto* manager = RE::MessageMenuManager::GetSingleton();
        if (!manager) {
            answer = -1;
            return;
        }
        const auto button = [&](std::size_t i) { return i < labels.size() ? labels[i].c_str() : nullptr; };
        manager->Create("", "Where to?", new Callback, RE::WARNING_TYPES::kDefault, button(0), button(1), button(2), button(3));
        // Create takes four buttons; the menu reads the queued data when it opens, so the rest are appended here.
        if (labels.size() <= 4) return;
        RE::BSAutoWriteLock lock{manager->messageRWLock};
        if (manager->messages.empty()) return;
        auto* data = manager->messages.back();
        for (std::size_t i = 4; i < labels.size(); ++i) {
            RE::BSString text;
            text.Set(labels[i].c_str(), 0);
            data->buttonText.emplace_back(std::move(text));
        }
    });
    spdlog::info("travel: {} destinations from {:08X}", rows.size(), hub->GetFormID());
    return true;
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
