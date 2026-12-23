#include "fusionframework/Game.h"

#include "LegacyCellNames.h"
#include "LegacyFalloutFiles.h"

#include <RE/C/ConditionCheckParams.h>
#include <RE/S/SCRIPT_FUNCTION.h>

#include <algorithm>
#include <array>
#include <cstring>

namespace fusionfixes::legacycellnames {
    namespace {
        // Oblivion, FO3 and FNV answer GetInCell by name: every cell whose EditorID starts with the named cell's counts.
        // Their data relies on it, with empty cells ("RC", "MuseumAmerican0") that only exist to be named. FO4 compares
        // the cell itself, so "not in Vault101" held inside Vault101a.
        constexpr std::array kCommands{ "GetInCell", "GetInCellParam" };
        std::array<RE::SCRIPT_FUNCTION::ConditionFunction_t*, kCommands.size()> g_original{};

        // Filled once at kGameDataReady, before any condition runs; read-only afterwards.
        std::vector<const RE::TESFile*> g_legacyFiles;

        template <std::size_t Command>
        bool GetInCell(RE::ConditionCheckParams& a_params, void* a_cell, void* a_ref, float& a_result)
        {
            const bool handled = g_original[Command](a_params, a_cell, a_ref, a_result);
            const auto* form = static_cast<const RE::TESForm*>(a_cell);
            const auto* named = form ? form->As<RE::TESObjectCELL>() : nullptr;
            if (a_result != 0.0F || !named || !std::ranges::contains(g_legacyFiles, named->GetFile(0)))
                return handled;
            auto* given = static_cast<RE::TESForm*>(a_ref);
            const auto* ref = given ? given->As<RE::TESObjectREFR>() : nullptr;
            if (!ref)
                ref = a_params.actionRef;
            const auto* cell = ref ? ref->GetParentCell() : nullptr;
            const char* prefix = named->GetFormEditorID();
            const char* name = cell ? cell->GetFormEditorID() : nullptr;
            if (prefix && *prefix && name && _strnicmp(name, prefix, std::strlen(prefix)) == 0)
                a_result = 1.0F;
            return handled;
        }

        template <std::size_t Command>
        bool Replace()
        {
            auto* command = RE::SCRIPT_FUNCTION::LocateScriptCommand(kCommands[Command]);
            if (!command || !command->conditionFunction) {
                spdlog::error("legacy cell names: {} not found", kCommands[Command]);
                return false;
            }
            g_original[Command] = command->conditionFunction;
            command->conditionFunction = GetInCell<Command>;
            return true;
        }
    }

    void Install()
    {
        g_legacyFiles = LoadedFiles(IsLegacyWorld);
        if (g_legacyFiles.empty())
            return;
        if (Replace<0>() && Replace<1>())
            spdlog::info("legacy cell names installed: GetInCell matches by name for {} Oblivion/FO3/FNV plugins", g_legacyFiles.size());
    }
}
