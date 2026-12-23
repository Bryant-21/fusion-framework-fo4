#pragma once
#include <cstring>

namespace fusionframework::powerarmor {
// The name a player rename writes: ExtraTextDisplayData marked kCustomName. It travels with the
// item into and out of containers.
inline void SetCustomName(RE::ExtraDataList& list, const char* name)
{
    auto* extra = list.GetByType<RE::ExtraTextDisplayData>();
    if (!extra) {
        extra = new RE::ExtraTextDisplayData();
        REX::EMPLACE_VTABLE(extra);
        extra->type = decltype(extra->type){ RE::EXTRA_DATA_TYPE::kTextDisplayData };
        extra->displayNameText = nullptr;
        extra->ownerQuest = nullptr;
        extra->textPairs = nullptr;
        list.AddExtra(extra);
    }
    const char* text = name ? name : "";
    extra->displayName = RE::BSFixedStringCS{ text };
    extra->ownerInstance = decltype(extra->ownerInstance){ RE::ExtraTextDisplayData::DisplayDataType::kCustomName };
    extra->customNameLength = static_cast<std::uint16_t>(std::strlen(text));
}

// Empty unless the list carries a custom name; the base form's own name is not one.
inline const char* CustomNameOf(const RE::ExtraDataList* list)
{
    const auto* extra = list ? list->GetByType<RE::ExtraTextDisplayData>() : nullptr;
    const bool custom = extra && extra->ownerInstance == RE::ExtraTextDisplayData::DisplayDataType::kCustomName;
    return custom && extra->displayName.c_str() ? extra->displayName.c_str() : "";
}

}
