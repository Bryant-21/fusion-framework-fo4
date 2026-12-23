#include "fusionframework/Game.h"
#include "StoreHudColors.h"
#include "StoreHudColorsRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <algorithm>
#include <cstring>
#include <mutex>

namespace fusionfixes::storehudcolors {
    namespace {
        constexpr std::string_view kFeature = "store HUD colors";
        constexpr std::array<std::string_view, 9> kNames{
            "iHUDColorR:Interface", "iHUDColorG:Interface", "iHUDColorB:Interface",
            "fModMenuEffectColorR:VATS", "fModMenuEffectColorG:VATS", "fModMenuEffectColorB:VATS",
            "fModMenuEffectHighlightColorR:VATS", "fModMenuEffectHighlightColorG:VATS", "fModMenuEffectHighlightColorB:VATS"
        };
        // sub rsp, 28h; movss xmm3, [1/255]
        constexpr std::array<std::uint8_t, 8> kWhitenEntry{ 0x48, 0x83, 0xEC, 0x28, 0xF3, 0x0F, 0x10, 0x1D };
        // sub rsp, 38h; movaps [rsp+20h], xmm6; lea rcx, [iHUDColorR]
        constexpr std::array<std::uint8_t, 12> kRestoreEntry{ 0x48, 0x83, 0xEC, 0x38, 0x0F, 0x29, 0x74, 0x24, 0x20, 0x48, 0x8D, 0x0D };
        constexpr std::size_t kWriteSetting = 3;
        constexpr std::ptrdiff_t kValue = 8;
        static_assert(sizeof(RE::Setting) == 0x18);

        std::array<RE::Setting*, kNames.size()> g_settings{};
        std::array<std::uintptr_t, 2> g_original{};
        bool (*g_writeSetting)(RE::INISettingCollection*, RE::Setting*){};
        std::mutex g_mutex;
        Kept g_kept;

        void* Value(RE::Setting* a_setting) { return reinterpret_cast<std::byte*>(a_setting) + kValue; }

        bool GiveBack()
        {
            std::lock_guard lock(g_mutex);
            const auto own = g_kept.Return();
            if (own)
                for (std::size_t i = 0; i < own->size(); ++i)
                    std::memcpy(Value(g_settings[i]), &(*own)[i], sizeof((*own)[i]));
            return own.has_value();
        }

        void Whiten(void* a_settings)
        {
            {
                std::lock_guard lock(g_mutex);
                Colors now{};
                for (std::size_t i = 0; i < now.size(); ++i)
                    std::memcpy(&now[i], Value(g_settings[i]), sizeof(now[i]));
                g_kept.Keep(now);
            }
            reinterpret_cast<void (*)(void*)>(g_original[0])(a_settings);
        }

        // The game's own version gives the workbench the HUD's color, and white once it kept its colors twice.
        void Restore(void*)
        {
            if (GiveBack())
                spdlog::info("{}: put back as the Creations menu closed", kFeature);
        }

        // Quitting from the Creations menu saves every setting, and some of the menu's own options do too.
        bool WriteSetting(RE::INISettingCollection* a_prefs, RE::Setting* a_setting)
        {
            const auto at = static_cast<std::size_t>(std::ranges::find(g_settings, a_setting) - g_settings.begin());
            std::optional<std::uint64_t> own;
            {
                std::lock_guard lock(g_mutex);
                own = g_kept.Own(at);
            }
            if (!own)
                return g_writeSetting(a_prefs, a_setting);
            alignas(RE::Setting) std::byte copy[sizeof(RE::Setting)];
            std::memcpy(copy, a_setting, sizeof(copy));
            std::memcpy(copy + kValue, &*own, sizeof(*own));
            return g_writeSetting(a_prefs, reinterpret_cast<RE::Setting*>(copy));
        }

        // The game puts them back only through the title menu that saw the Creations menu open.
        class StoreClose final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (!a_event.opening && a_event.menuName == "MarketplaceMenu")
                    Restore(nullptr);
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        StoreClose g_storeClose;
    }

    void Install()
    {
        // The Creations menu came with 1.11.
        if (!REX::FModule::IsRuntimeAE() || !VerifiedRuntime(kFeature))
            return;
        auto* prefs = RE::INIPrefSettingCollection::GetSingleton();
        auto* ui = RE::UI::GetSingleton();
        if (!prefs || !ui)
            return;
        for (std::size_t i = 0; i < kNames.size(); ++i)
            if (g_settings[i] = prefs->GetSetting(kNames[i]); !g_settings[i]) {
                spdlog::warn("{} unchanged: no setting {}", kFeature, kNames[i]);
                return;
            }
        using namespace fusionframework::ids;
        const std::array targets{ REL::Relocation<std::uintptr_t>{ StoreHudColors::Whiten }.address(),
            REL::Relocation<std::uintptr_t>{ StoreHudColors::Restore }.address() };
        if (!VerifySite(kFeature, targets[0], kWhitenEntry) || !VerifySite(kFeature, targets[1], kRestoreEntry))
            return;
        REL::Relocation<std::uintptr_t> table{ *reinterpret_cast<const std::uintptr_t*>(prefs) };
        g_writeSetting = reinterpret_cast<decltype(g_writeSetting)*>(table.address())[kWriteSetting];
        if (!Detour(kFeature, targets, std::array{ reinterpret_cast<std::uintptr_t>(&Whiten), reinterpret_cast<std::uintptr_t>(&Restore) }, g_original))
            return;
        table.write_vfunc(kWriteSetting, &WriteSetting);
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&g_storeClose);
        spdlog::info("{}: the Creations menu's white is never saved", kFeature);
    }
}
