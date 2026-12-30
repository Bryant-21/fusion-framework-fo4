#include "fusionframework/Game.h"
#include "fusionframework/Task.h"
#include "WornEffects.h"
#include "WornEffectsRules.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"
#include <REL/Trampoline.h>

#include <mutex>
#include <utility>

namespace fusionfixes::worneffects {
    namespace {
        // The engine's flag for a save being loaded (BGSSaveLoadGame::iGlobalFlags).
        constexpr std::uint32_t kLoadingSave = 2;
        constexpr auto kInstantCaster = static_cast<RE::MagicSystem::CastingSource>(3);
        constexpr auto kConstantEffect = static_cast<RE::MagicSystem::CastingType>(0);
        constexpr auto kSelf = static_cast<RE::MagicSystem::Delivery>(0);
        static_assert(offsetof(RE::ActiveEffect, spell) == 0x48);
        static_assert(offsetof(RE::ActiveEffect, source) == 0x60);
        static_assert(offsetof(RE::ActiveEffect, flags) == 0x84);

        using CastPermanentMagic_t = void (*)(RE::Actor*, bool, bool);
        using DispelPermanentMagic_t = void (*)(RE::Actor*, bool, bool, bool, bool, bool);
        CastPermanentMagic_t g_castPermanentMagic = nullptr;
        DispelPermanentMagic_t g_dispelPermanentMagic = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_WornEffects" };

        std::mutex g_lock;
        std::vector<RE::ObjectRefHandle> g_arrived;
        std::vector<RE::ObjectRefHandle> g_waiting;

        void CheckLater(RE::Actor* a_actor)
        {
            if (a_actor == RE::PlayerCharacter::GetSingleton())
                return;
            const auto handle = a_actor->GetHandle();
            const std::scoped_lock lock{ g_lock };
            if (std::ranges::find(g_arrived, handle) == g_arrived.end())
                g_arrived.push_back(handle);
        }

        void CastPermanentMagic(RE::Actor* a_actor, bool a_base, bool a_every)
        {
            g_castPermanentMagic(a_actor, a_base, a_every);
            CheckLater(a_actor);
        }

        // The trade menu ends the effects of everything the actor wears each time one piece is put on or taken off.
        void DispelAfterTrade(RE::Actor* a_actor, bool a_base, bool a_race, bool a_every, bool a_worn, bool a_now)
        {
            g_dispelPermanentMagic(a_actor, a_base, a_race, a_every, a_worn, a_now);
            CheckLater(a_actor);
        }

        std::vector<Enchantment> Worn(const RE::Actor& a_actor)
        {
            std::vector<Enchantment> worn;
            const auto add = [&](const RE::EnchantmentItem* a_enchantment, const RE::TESBoundObject* a_item) {
                if (a_enchantment && a_enchantment->GetCastingType() == kConstantEffect && a_enchantment->GetDelivery() == kSelf)
                    worn.push_back({ a_enchantment, a_item });
            };
            const RE::BSAutoReadLock lock{ a_actor.inventoryList->rwLock };
            for (const auto& item : a_actor.inventoryList->data) {
                if (!item.object)
                    continue;
                const RE::TESEnchantableForm* form = item.object->As<RE::TESObjectARMO>();
                if (!form)
                    form = item.object->As<RE::TESObjectWEAP>();
                if (!form)
                    continue;
                for (const auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                    if (!stack->IsEquipped())
                        continue;
                    const auto* extra = stack->extra ? stack->extra->GetByType<RE::ExtraInstanceData>() : nullptr;
                    const auto* enchantments = extra && extra->data ? extra->data->GetEnchantmentArray() : nullptr;
                    if (enchantments) {
                        for (const auto* enchantment : *enchantments)
                            add(enchantment, item.object);
                    }
                    add(form->GetBaseEnchanting(), item.object);
                }
            }
            return worn;
        }

        void Restore(RE::Actor& a_actor)
        {
            auto* list = a_actor.GetActiveEffectList();
            auto* caster = a_actor.GetMagicCaster(kInstantCaster);
            if (!list || !caster || !a_actor.inventoryList || a_actor.IsDead(false))
                return;
            const auto worn = Worn(a_actor);
            if (worn.empty())
                return;
            std::vector<ActiveEffect> active;
            for (const auto& effect : list->data) {
                if (effect)
                    active.push_back({ { effect->spell, effect->source }, effect->flags.any(RE::ActiveEffect::Flags::kDispelled) });
            }
            using namespace fusionframework::ids::WornEffects;
            static const REL::Relocation<bool (*)(RE::Actor*, const void*)> canCast{ CanCastWornEnchantment };
            // The last argument says that a loading body casts, so nothing plays its start again.
            static const REL::Relocation<void (*)(RE::MagicCaster*, const void*, const void*, bool)> cast{ CastWornEnchantment };
            std::size_t restored = 0;
            for (const auto& missing : Missing(worn, active)) {
                if (!canCast(&a_actor, missing.enchantment))
                    continue;
                cast(caster, missing.enchantment, missing.item, true);
                ++restored;
            }
            if (restored)
                spdlog::info("worn effects: {:08X} has {} of {} enchantments back", a_actor.GetFormID(), restored, worn.size());
        }

        // An actor waits for one whole tick: its outfit and the magic of its body reach the effect list through queues.
        void Tick()
        {
            if (RE::BGSSaveLoadGame::GetSingleton()->iGlobalFlags & kLoadingSave)
                return;
            std::vector<RE::ObjectRefHandle> due;
            {
                const std::scoped_lock lock{ g_lock };
                due = std::exchange(g_waiting, std::exchange(g_arrived, {}));
            }
            for (const auto& handle : due) {
                const auto ref = handle.get();
                if (auto* actor = ref ? ref->As<RE::Actor>() : nullptr)
                    Restore(*actor);
            }
        }
    }

    void Install()
    {
        constexpr std::string_view name = "worn effects";
        const auto og = VerifiedRuntime(name);
        if (!og)
            return;
        using namespace fusionframework::ids::WornEffects;
        const auto permanent = REL::Relocation<std::uintptr_t>{ fusionframework::ids::WornEffects::CastPermanentMagic }.address();
        constexpr std::array<std::uint8_t, 14> entryOg{ 0x40, 0x55, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0xB1, 0x48, 0x81, 0xEC, 0x88, 0x00, 0x00 };
        constexpr std::array<std::uint8_t, 14> entryAe{ 0x40, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x48, 0x8B, 0x01, 0x48, 0x8B, 0xF1 };
        if (!VerifySite(name, permanent, *og ? entryOg : entryAe))
            return;
        const auto trade = REL::Relocation<std::uintptr_t>{ ToggleItemEquipped }.address() + kDispelCallOffset;
        if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(trade), trade,
                REL::Relocation<std::uintptr_t>{ DispelPermanentMagic }.address())) {
            spdlog::warn("worn effects unchanged: the trade menu does not hold the expected call");
            return;
        }
        if (!fusionframework::hooks::Install({ permanent, reinterpret_cast<void*>(&worneffects::CastPermanentMagic),
                reinterpret_cast<void**>(&g_castPermanentMagic) }, name))
            return;
        g_trampoline.create(16);
        g_dispelPermanentMagic = reinterpret_cast<DispelPermanentMagic_t>(g_trampoline.write_call<5>(trade, &DispelAfterTrade));
        fusionframework::task::Every(std::chrono::seconds(1), [] {
            const std::scoped_lock lock{ g_lock };
            return !g_arrived.empty() || !g_waiting.empty();
        }, Tick);
        spdlog::info("worn effects: people get the effects of what they wear back when their body loads");
    }

    void Reset()
    {
        const std::scoped_lock lock{ g_lock };
        g_arrived.clear();
        g_waiting.clear();
    }
}
