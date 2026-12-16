#include "fusionframework/Game.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Task.h"
#include "fusionframework/WorkshopSession.h"
#include "WorkshopSession.h"

#include <RE/W/Workshop.h>

#include <array>
#include <chrono>

// Main thread only.
namespace fusionframework::workshop::session {
namespace {
using Clock = std::chrono::steady_clock;

constexpr RE::TESFormID kFreeBuildKeyword = 0x24A2E5;  // WorkshopAllowFreeBuild
constexpr RE::TESFormID kClearSkies = 0x02B52A;  // CommonwealthClear
constexpr float kCarry = 100000.0F;
constexpr float kNoFallHeight = 1.0e7F;
constexpr auto kFallGrace = std::chrono::seconds(5);
// The effects a save would keep: they come off while it is written.
constexpr std::uint32_t kSaved = kInvisible | kUnlimitedCarry | kFreeBuild;

std::uint32_t wanted{}, applied{};
bool open{}, saving{};
RE::ObjectRefHandle bench;
bool ownKeyword{}, ownWeather{}, ownFreeze{};
float fallHeight{};
Clock::time_point graceUntil{};

void ModifyPlayer(RE::ActorValueInfo* RE::ActorValue::*value, float delta)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* values = RE::ActorValue::GetSingleton();
    if (player && values && values->*value) player->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, *(values->*value), delta);
}

RE::Setting* FallSetting()
{
    auto* settings = RE::GameSettingCollection::GetSingleton();
    auto* setting = settings ? settings->GetSetting("fJumpFallHeightMin") : nullptr;
    return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kFloat ? setting : nullptr;
}

const RE::IKeywordFormBase* Keywords(const RE::TESObjectREFR& ref) { return &ref; }

// True when the effect is now in force (on) or gone (off).
bool Switch(Effect effect, bool on)
{
    switch (effect) {
    case kInvisible: ModifyPlayer(&RE::ActorValue::invisibility, on ? 1.0F : -1.0F); return true;
    case kUnlimitedCarry: ModifyPlayer(&RE::ActorValue::carryWeight, on ? kCarry : -kCarry); return true;
    case kNoFallDamage: {
        auto* setting = FallSetting();
        if (!setting) return !on;
        if (on) fallHeight = setting->GetFloat(), setting->SetFloat(kNoFallHeight);
        else setting->SetFloat(fallHeight);
        return true;
    }
    case kClearWeather: {
        auto* sky = RE::Sky::GetSingleton();
        if (!on) {
            if (sky && std::exchange(ownWeather, false)) sky->ReleaseWeatherOverride();
            return true;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* clear = RE::TESForm::GetFormByID<RE::TESWeather>(kClearSkies);
        if (!sky || !clear || !player || !player->parentCell || player->parentCell->IsInterior()) return false;
        sky->ForceWeather(clear, true);
        ownWeather = true;
        return true;
    }
    case kFreezeTime: {
        auto* main = RE::Main::GetSingleton();
        if (!main) return !on;
        if (on && !main->freezeTime) main->freezeTime = ownFreeze = true;
        else if (!on && std::exchange(ownFreeze, false)) main->freezeTime = false;
        return true;
    }
    case kFreeBuild: {
        const auto ref = bench.get();
        auto* keyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(kFreeBuildKeyword);
        if (!on) {
            if (ref && keyword && std::exchange(ownKeyword, false)) ref->RemoveKeyword(keyword);
            ownKeyword = false;
            return true;
        }
        if (!ref || !keyword) return false;
        // A workbench another mod made free stays its business.
        if (!Keywords(*ref)->HasKeyword(keyword)) {
            ref->AddKeyword(keyword);
            ownKeyword = true;
        }
        return true;
    }
    }
    return false;
}

void Sync()
{
    auto target = open ? wanted : 0;
    if (Clock::now() < graceUntil) target |= applied & kNoFallDamage;
    if (saving) target &= ~kSaved;
    for (const auto effect : std::array{kInvisible, kNoFallDamage, kUnlimitedCarry, kClearWeather, kFreezeTime, kFreeBuild}) {
        const bool want = target & effect, has = applied & effect;
        if (want == has || !Switch(effect, want)) continue;
        applied ^= effect;
    }
}

class ModeWatch final : public RE::BSTEventSink<RE::Workshop::WorkshopModeEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::WorkshopModeEvent& event, RE::BSTEventSource<RE::Workshop::WorkshopModeEvent>*) override
    {
        if (event.start && event.workshop) {
            open = true;
            bench = event.workshop->GetHandle();
        } else {
            open = false;
            if (applied & kNoFallDamage) graceUntil = Clock::now() + kFallGrace;
        }
        Sync();
        if (!open) bench = {};
        return RE::BSEventNotifyControl::kContinue;
    }
};
ModeWatch watch;

void Install()
{
    static bool installed{};
    if (std::exchange(installed, true)) return;
    RE::Workshop::RegisterForWorkshopModeEvent(&watch);
    task::Every(std::chrono::milliseconds(500), [] { return graceUntil != Clock::time_point{}; }, [] {
        if (Clock::now() < graceUntil) return;
        graceUntil = {};
        Sync();
    });
}
}

void Set(std::uint32_t effects)
{
    wanted = effects;
    if (effects) Install();
    Sync();
}

std::uint32_t Applied() { return applied; }

void BeforeSave()
{
    saving = true;
    Sync();
}

void AfterSave()
{
    saving = false;
    Sync();
}

void Revert()
{
    open = false;
    graceUntil = {};
    Sync();
    bench = {};
}
}
