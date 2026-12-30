#include "fusionframework/Game.h"
#include "SurvivalFood.h"

#include "../GameIDs.h"
#include "SurvivalFoodRules.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"

#include <algorithm>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

namespace fusionfixes::survivalfood {
namespace {
using VM = RE::BSScript::IVirtualMachine;
std::shared_mutex lock;
std::unordered_map<std::uint32_t, std::int32_t> values;
std::int32_t (*originalGetGoldValue)(VM*, std::uint32_t, RE::TESForm*){};

std::int32_t Find(std::uint32_t formID)
{
    const std::shared_lock guard{ lock };
    const auto found = values.find(formID);
    return found == values.end() ? -1 : found->second;
}

bool CountsFood(VM* vm, std::uint32_t stackID)
{
    RE::BSTSmartPointer<RE::BSScript::Stack> stack;
    if (!vm || !static_cast<RE::BSScript::Internal::VirtualMachine*>(vm)->GetStackByID(stackID, stack) || !stack) return false;
    for (const auto* frame = stack->top; frame; frame = frame->previousFrame) {
        const auto& function = frame->owningFunction;
        if (function && _stricmp(function->GetName().c_str(), "ProcessSingleFoodItem") == 0 &&
            _stricmp(function->GetObjectTypeName().c_str(), "Hardcore:HC_ManagerScript") == 0) return true;
    }
    return false;
}

std::int32_t GetGoldValue(VM* vm, std::uint32_t stackID, RE::TESForm* form)
{
    if (const auto value = form ? Find(form->GetFormID()) : -1; value >= 0 && CountsFood(vm, stackID)) return value;
    return originalGetGoldValue(vm, stackID, form);
}

bool Set(std::uint32_t formID, std::int32_t value)
{
    static const bool hooked = fusionframework::hooks::Install({ fusionframework::ids::SurvivalFood::FormGetGoldValue,
        reinterpret_cast<void*>(&GetGoldValue), reinterpret_cast<void**>(&originalGetGoldValue) }, "survival food");
    if (!hooked) return false;
    const std::unique_lock guard{ lock };
    values.insert_or_assign(formID, value);
    return true;
}

bool IsFrom(const RE::TESForm& form, const char* plugin)
{
    const auto* file = form.GetFile(0);
    return file && _stricmp(file->filename, plugin) == 0;
}

std::uint32_t LocalID(const RE::TESForm* form) { return form ? form->GetFormID() & 0xFFFFFF : 0; }

// Skyrim's drinks differ from its meals only in the sound they are consumed with.
Kind SkyrimKind(const RE::AlchemyItem& item)
{
    constexpr std::uint32_t kJugOfMilk = 0x42E534, kPotionUse = 0x0B6435, kSoupSlurp = 0x10E2EA, kButter = 0x42E53C;
    if (LocalID(&item) == kJugOfMilk) return Kind::Drink;
    const auto sound = LocalID(item.data.consumptionSound);
    if (sound == kPotionUse) return Kind::Alcohol;
    return sound == kSoupSlurp && LocalID(&item) != kButter ? Kind::Soup : Kind::Food;
}

Kind StarfieldKind(const RE::AlchemyItem& item, const RE::BGSKeyword* drink, const RE::BGSKeyword* coffee)
{
    constexpr std::uint32_t kAlcoholEffect = 0x1BF5AA;
    if (!drink || !item.HasKeyword(drink)) return Kind::Food;
    if (coffee && item.HasKeyword(coffee)) return Kind::Coffee;
    const bool alcohol = std::ranges::any_of(item.listOfEffects, [](const auto* effect) { return effect && LocalID(effect->effectSetting) == kAlcoholEffect; });
    return alcohol ? Kind::Alcohol : Kind::Drink;
}
}

void Apply()
{
    using fusionframework::forms::LookupForm;
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return;
    const auto keyword = [](std::uint32_t id) { return LookupForm<RE::BGSKeyword>(id, "Fallout4.esm"); };
    auto* food = keyword(0x055ECC);         // ObjectTypeFood
    auto* drink = keyword(0x0F4AEC);        // ObjectTypeDrink
    auto* alcohol = keyword(0x10C416);      // ObjectTypeAlcohol
    auto* caffeinated = keyword(0x249F31);  // ObjectTypeCaffeinated
    auto* quenches = keyword(0x000884);     // HC_SustenanceType_QuenchesThirst
    if (!food || !drink || !alcohol || !caffeinated || !quenches) return;
    const auto* starfieldDrink = LookupForm<RE::BGSKeyword>(0x14253C, "Starfield.esm");
    const auto* starfieldCoffee = LookupForm<RE::BGSKeyword>(0x2CF285, "Starfield.esm");
    constexpr std::uint32_t kFoodItem = 0x2;
    std::size_t counted = 0;
    for (auto* item : data->GetFormArray<RE::AlchemyItem>()) {
        if (!item || !(item->data.flags & kFoodItem) || item->HasKeyword(food) || item->HasKeyword(alcohol) || item->HasKeyword(quenches)) continue;
        Game game;
        Kind kind;
        if (IsFrom(*item, "Skyrim.esm")) game = Game::Skyrim, kind = SkyrimKind(*item);
        else if (IsFrom(*item, "Starfield.esm")) game = Game::Starfield, kind = StarfieldKind(*item, starfieldDrink, starfieldCoffee);
        else if (IsFrom(*item, "Oblivion.esm")) game = Game::Oblivion, kind = Kind::Alcohol;  // its meals are ingredients
        else continue;
        if (!Set(item->GetFormID(), ValueOf(game, kind, item->data.costOverride))) return;
        if (kind == Kind::Food || kind == Kind::Soup) item->AddKeyword(food);
        else item->AddKeyword(drink);
        if (kind == Kind::Soup || kind == Kind::Drink || kind == Kind::Coffee) item->AddKeyword(quenches);
        if (kind == Kind::Alcohol) item->AddKeyword(alcohol);
        if (kind == Kind::Coffee) item->AddKeyword(caffeinated);
        ++counted;
    }
    if (counted) spdlog::info("survival food: {} converted foods and drinks count for hunger and thirst", counted);
}
}

extern "C" __declspec(dllexport) std::int32_t FusionFramework_SurvivalFoodValue(std::uint32_t formID)
{
    return fusionfixes::survivalfood::Find(formID);
}

extern "C" __declspec(dllexport) bool FusionFramework_SetSurvivalFoodValue(std::uint32_t formID, std::int32_t value)
{
    return value >= 0 && fusionfixes::survivalfood::Set(formID, value);
}
