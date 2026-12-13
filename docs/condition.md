# Equipment condition

FusionFramework.dll runs the engine side of equipment condition so any mod can write its own condition system on it.
B21_CND (condition, repair menu, kits, HUD) is one such mod. API: `include/fusionframework/Condition.h`, pure
rules in `ConditionRules.h`.

## What the framework does

- **Storage.** Condition is the stack's `ExtraHealth`: 0 broken, 1 full, up to 2 overrepaired; a stack without one
  reads 1. `SelectEquipment` / `RefreshSelection` capture a stack, `WriteCondition` writes it and follows the engine's
  split or merge to the stack that now holds it.
- **Broken items.** `Actor::EquipObject` refuses a stack at 0, and `UnequipBroken` takes it off with the break
  sound. Both work only while rules are registered.
- **Attacks.** Shots (the engine's weapon-fired event), melee swings and hits (`TESHitEvent`, explosions traced back to
  their projectile) are matched to the player's weapon stack and to the worn armor on the limb that was hit. Each
  attack wears the weapon once, however many pellets or targets, and each armor piece once.
- **NPC weapons.** Every NPC weapon stack without a condition gets one the first time the actor's inventory is seen,
  and again after `Actor::ResetInventory`. Items the player handed over are left alone. The ledger lives in the
  framework's co-save (`FFWK`, record `CNPC`).
- **Power armor.** The engine's own power armor wear on a limb hit goes through your `powerArmorLoss` before it is
  written, so the piece breaks and unequips through the engine as usual.
- **Combat formulas.** The engine's weapon damage and armor rating formulas see `combatHealth(health)`. Leave it null
  for vanilla scaling (a worn item hits softer); B21_CND returns 1, so condition never changes damage.

Nothing is hooked until a mod calls `SetRules`, `AddListeners`, `AddEquipBlocker` or `AddArmorRatingModifier`.

## Writing a condition mod

Register one `Rules` table at kGameDataReady on the main thread. Only one condition mod can be active: a later
`SetRules` replaces the earlier one, so don't install it alongside B21_CND.

```cpp
#include "fusionframework/Condition.h"

namespace condition = fusionframework::condition;

float WeaponLoss(const condition::EquipmentSelection& weapon, bool bash)
{
    return bash ? 0.002F : 0.001F;  // 1000 shots from full to broken
}

float ArmorLoss(const condition::EquipmentSelection&, const RE::BGSObjectInstanceT<RE::TESObjectWEAP>&)
{
    return 0.0005F;
}

std::optional<float> StartingCondition(RE::Actor&, const condition::EquipmentSelection&)
{
    return 0.6F;
}

const condition::Rules rules{
    .weaponLoss = WeaponLoss,
    .armorLoss = ArmorLoss,
    .startingCondition = StartingCondition,
};

void OnGameDataReady()
{
    if (!condition::SetRules(&rules)) spdlog::error("condition engine unavailable on this runtime");
}
```

- Losses are in condition units (1 = full). A negative loss repairs up to full and never takes away overrepair.
- `weaponLoss`, `armorLoss` and `powerArmorLoss` are asked only for the player's own gear that is not already broken,
  on the game thread. They may roll dice.
- `startingCondition` returns 0..2; nullopt tries again the next time the actor loads.
- Repairs are yours: read `selected.health`, then `WriteCondition(selected, newHealth)`. Refresh a selection you kept
  across frames with `RefreshSelection` first; a stale one writes nothing. Charging components at a workbench, and a
  Repair button there: [components.md](components.md).
- `Revision()` goes up on every write and equip, so a HUD can cache its reads on it.

## Other hooks for any mod

- `AddEquipBlocker`: refuse an equip (B21_ItemLevels' level requirement, through B21_CND's contract).
- `AddArmorRatingModifier`: add to an armor's rating bonus.
- `AddListeners`: the player's attacks as tokens (`weaponFired`, `directHit`) and `actorReset`. They run without
  any rules registered.

Log lines go to FusionFramework's log as `condition: ...`.
