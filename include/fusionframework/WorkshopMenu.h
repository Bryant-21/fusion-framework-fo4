#pragma once
#include "fusionframework/FormLookup.h"

#include <algorithm>
#include <string_view>

namespace fusionframework::workshop {
// Settlement build menu tabs, put in memory at kGameDataReady: no Workshop Framework or Settlement Menu Manager
// master, nothing in the save, and both of those managers' menus work beside them.
//
// The tab goes in front of the list's script-added entries. Papyrus AddForm appends a plugin form to the same
// array and counts it, and FormList.Revert (both managers' cleanup) drops that many from the array's end, so a
// tab behind them would be dropped in their place. AddForm skips a form already in the array, so their re-adds
// after a cleanup never double it.
inline void AddTab(RE::BGSListForm& menu, RE::TESForm& tab)
{
    if (menu.ContainsItem(&tab)) return;
    auto& forms = menu.arrayOfForms;
    const auto added = std::min<std::uint32_t>(menu.scriptAddedFormCount, forms.size());
    forms.insert(forms.end() - added, &tab);
}

inline constexpr RE::TESFormID kWorkshopMenuMain = 0x106DA2;

// A tab at the top of the build menu: a RecipeFilter keyword of `plugin` that recipes name as their category.
inline bool AddTab(RE::TESFormID keyword, std::string_view plugin, RE::TESFormID menu = kWorkshopMenuMain)
{
    auto* const list = forms::LookupForm<RE::BGSListForm>(menu, "Fallout4.esm");
    auto* const tab = forms::LookupForm<RE::BGSKeyword>(keyword, plugin);
    if (!list || !tab) return false;
    AddTab(*list, *tab);
    return true;
}
}
