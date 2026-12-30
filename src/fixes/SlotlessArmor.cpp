#include "fusionframework/Game.h"

#include "../tes/ConvertedPlugins.h"
#include "SlotlessArmor.h"

#include <RE/T/TESObjectARMA.h>
#include <RE/T/TESObjectARMO.h>

#include <algorithm>

namespace fusionfixes::slotlessarmor {
    // The game draws an armor's parts only in the body slots that the armor fills itself. The skins of the radhog pets came
    // over without any slot, so the animals were there but could not be seen.
    void Install()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data)
            return;
        std::size_t repaired = 0;
        for (auto* armor : data->GetFormArray<RE::TESObjectARMO>()) {
            auto& slots = armor->bipedModelData.bipedObjectSlots;
            auto* race = armor->GetFormRace();
            const auto* file = armor->GetFile(0);
            if (slots || !race || !file || armor->modelArray.empty() || !fusionframework::tes::IsConvertedPlugin(*file))
                continue;
            for (const auto& [index, part] : armor->modelArray)
                if (part && (part->GetFormRace() == race || std::ranges::find(part->additionalRaces, race) != part->additionalRaces.end()))
                    slots |= part->bipedModelData.bipedObjectSlots;
            repaired += slots != 0;
        }
        if (repaired)
            spdlog::info("armor without body slots: {} converted ones take the slots of their parts", repaired);
    }
}
