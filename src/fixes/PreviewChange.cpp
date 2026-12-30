#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"

#include "../GameIDs.h"
#include "PreviewChange.h"

#include <RE/B/BGSObjectInstanceExtra.h>
#include <RE/I/Inventory3DManager.h>

#include <algorithm>

namespace fusionfixes::previewchange {
    namespace {
        // The engine ignores a preview request while a model of the same base item still loads. Two mods of one item share
        // the base, so moving through a workbench list left the mod that was loading first on screen, for good if nothing
        // else was selected. Dropping that load first makes the engine take the new one, as it does for another item.
        using Load_t = void (*)(RE::Inventory3DManager*, RE::TESForm*, const RE::ExtraDataList*, std::uint32_t);
        using Unload_t = void (*)(RE::Inventory3DManager*);
        Load_t g_load{};

        constexpr std::size_t kTaskForm = 0xD0;

        std::span<const RE::BGSMod::ObjectIndexData> Mods(const RE::ExtraDataList* a_extra)
        {
            const auto* instance = a_extra ? a_extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr;
            if (!instance || !instance->values)
                return {};
            return instance->GetIndexData();
        }

        bool LoadsOtherMods(const RE::Inventory3DManager& a_manager, const RE::TESForm* a_item, const RE::ExtraDataList* a_extra)
        {
            const auto* task = reinterpret_cast<const std::byte*>(a_manager.loadTask.get());
            if (!task || !a_item || !a_extra || !a_manager.tempRef || *reinterpret_cast<RE::TESForm* const*>(task + kTaskForm) != a_item)
                return false;
            return !std::ranges::equal(Mods(a_extra), Mods(a_manager.tempRef->extraList.get()), [](const auto& a_left, const auto& a_right) {
                return a_left.objectID == a_right.objectID && a_left.disabled == a_right.disabled;
            });
        }

        void Load(RE::Inventory3DManager* a_manager, RE::TESForm* a_item, const RE::ExtraDataList* a_extra, std::uint32_t a_count)
        {
            if (LoadsOtherMods(*a_manager, a_item, a_extra)) {
                static const REL::Relocation<Unload_t> unload{ fusionframework::ids::InventoryPreview::Unload };
                unload(a_manager);
            }
            g_load(a_manager, a_item, a_extra, a_count);
        }
    }

    void Install()
    {
        fusionframework::hooks::Install({ RE::ID::Inventory3DManager::LoadInventoryItem, reinterpret_cast<void*>(&Load),
            reinterpret_cast<void**>(&g_load) }, "preview change");
    }
}
