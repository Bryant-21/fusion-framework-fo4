# Workbench components

`include/fusionframework/Components.h`: quote and spend crafting components at an open workbench, for a mod that charges
them for something the engine has no recipe for. B21_CND's workbench repair uses it. Use it inside a plugin that links
FusionFramework (`fusionframework_use()`).

- `QuoteCosts(menu, costs)` gives one `Line` per component (`need` / `have`) and `affordable`. Junk counts for what it
  scraps into, and so do the player, the bench's container and linked workshops.
- `Spend(menu, costs, write)` takes the components, calls `write` once for your own change, and gives everything back
  if it returns false. What the junk yields beyond the price comes back as components.
- `affordable` is the answer, not `have >= need`: quest junk counts in `have` and is never spent.
- Both run on the game thread with the bench open. `write` must check that its target is still there.

## A Repair button at the benches

The button is Fusion HUD's (`fusionhud/Abi.h` in its repository), the condition is
`Condition.h`'s ([condition.md](condition.md)) and the price goes through this service. Cut down from B21_CND
(`HudProvider.cpp`, `RepairMenu.cpp`, `Materials.cpp`):

```cpp
namespace components = fusionframework::components;
namespace condition = fusionframework::condition;

// The player pressed the button (inspectHint, or your own key): UI thread.
void Repair(RE::ExamineMenu& menu)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    const auto item = condition::SelectEquipment(*player, menu.GetCurrentObj(), menu.modStack);
    if (!item || item->health >= 1.0F) return;

    const std::vector<components::Cost> costs{{steel, 3}, {screws, 1}};  // RE::BGSComponent*
    const auto quote = components::QuoteCosts(menu, costs);
    // Show quote.lines as "Steel (2/3)" in your confirm: Fusion HUD's repairShow takes them as FUSIONHUD_RepairCost.
    if (!quote.affordable) return;

    const auto result = components::Spend(menu, costs, [&] {
        return condition::SelectionIsCurrent(*item) && static_cast<bool>(condition::WriteCondition(*item, 1.0F));
    });
    if (result == components::SpendResult::Spent) menu.UpdateItemCard(false);
}
```

Once a confirm is open, keep the selection and the costs you quoted, and check the selection again before you spend.

**Power armor station.** The pieces on the frame are listed as temporary copies in the player's inventory
(`Stack::Flag::kTemporary`) that the game drops when the station closes. Write the frame's own piece
(`SelectEquipment(*menu.workbenchRef, object, 0)`) and then the copy, or the player pays for nothing. B21_CND's
`WriteRepair` (`RepairKits.cpp`) does this.
