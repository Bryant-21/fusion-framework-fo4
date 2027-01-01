#include "HandStacks.h"
#include "fusionframework/ConditionRules.h"
#include <array>
#include <cassert>
#include <cstdio>

using namespace handstacks;

int main()
{
    using fusionframework::condition::WornStack;
    assert(WornStack(1, 0) == 0 && WornStack(1, 1) == 0);
    assert(!WornStack(0, 0) && !WornStack(2, 0) && !WornStack(2, 1));
    constexpr Key right{100, 11}, left{200, 22}, spare{300, 33};
    const std::array before{right};
    std::array worn{right, left};
    const auto index = EquippedLeft(left, before, worn);
    assert(index == 1);
    Binding pair{worn[*index], worn[1 - *index]};
    for (int i = 0; i < 2; ++i) {
        const auto r = pair.Twin(worn, 0), l = pair.Twin(worn, 1);
        assert(r && l && worn[*r].Same(right) && worn[*l].Same(left));
        const auto health = [](Key key) { return key.stack == 100 ? 80 : 35; };
        std::printf("order %d main %d off %d\n", i, health(worn[*r]), health(worn[*l]));
        std::swap(worn[0], worn[1]);
    }
    assert(pair.ForWear(worn, 1, true, false) == 1);
    assert(pair.ForWear(worn, 0, false, true) == 0);
    assert(!pair.ForWear(worn, 0, false, false));
    assert(!pair.ForWear(std::array{Key{501}, Key{502}}, 1, false, true));
    assert(!Binding{}.ForWear(worn, 0, true, true));
    assert(Binding{}.ForWear(worn, 1, false, true) == 1);
    assert(!pair.Twin(worn, 2));
    assert(!Binding{}.Twin(worn, 0) && !Binding{}.Twin(worn, 1));
    assert(!pair.Twin(before, 0));
    assert(!pair.Twin(std::array{left, right, spare}, 1));
    assert(!pair.Twin(std::array{Key{100, 44}, Key{200, 55}}, 1));
    assert(!Binding{}.Left(before));
    assert(!pair.Left(before));
    assert(pair.Left(std::array{left}) == 0);
    assert(EquippedLeft(right, before, worn) == 1);
    assert(EquippedLeft(right, before, std::array{left, right}) == 0);
    assert(EquippedLeft(spare, {}, worn) == std::nullopt);
    assert(!EquippedLeft(right, worn, worn));
    const Key sharedA{800, 71, 675, 43}, sharedB{900, 72, 675, 43};
    assert(EquippedLeft(sharedA, std::array{sharedA}, std::array{sharedB, sharedA}) == 0);
    assert(Find(std::array{sharedA, sharedB}, sharedB) == 1);
    assert(Find(std::array{Key{101, 11}, left}, right) == 0);
    assert(EquippedLeft(spare, before, std::array{spare, right}) == 0);
    assert(pair.Twin(std::array{spare, right}, 1) == 0);
    assert(pair.Twin(std::array{left, spare}, 0) == 1);
    pair.Written(left, spare);
    assert(pair.Twin(std::array{spare, right}, 1) == 0);
    pair.Written(right, left);
    assert(pair.Twin(std::array{left, spare}, 1) == 1);
    pair.Written(right, right);
    assert(pair.left.Same(spare) && pair.right.Same(left));
    std::puts("PASS equip, reorder, split, receipt, replacement, ambiguous selection");

    const Saved recorded{{}, .2682729661464691F};
    const ReloadCopy mainGun{right, .46463078260421753F, true, true};
    const ReloadCopy offGun{left, *recorded.health, false, true};
    // Reload with one worn stack, equip the other, then alternate shots as writes reorder the two copies.
    const auto recovered = ReloadLeft(std::array{mainGun, offGun}, recorded);
    assert(recovered == 1);
    const std::array restored{mainGun.key, offGun.key};
    const auto restoredLeft = EquippedLeft(restored[*recovered], before, restored);
    assert(restoredLeft == recovered);
    Binding loadedHands{restored[*restoredLeft], restored[1 - *restoredLeft]};
    auto order = restored;
    for (unsigned shot = 0; shot < 8; ++shot) {
        const auto hand = shot % 2;
        const auto selected = loadedHands.ForWear(order, hand, true, true);
        assert(selected && order[*selected].Same(hand ? left : right));
        std::swap(order[0], order[1]);
    }

    const ReloadCopy other{spare, .65F, false, true};
    assert(MissingLeft(true, 1) && !MissingLeft(true, 2) && !MissingLeft(false, 1));
    assert(ReloadLeft(std::array{mainGun, offGun}, recorded) == 1);
    assert(ReloadLeft(std::array{offGun, other, mainGun}, recorded) == 0);
    assert(!ReloadLeft(std::array{mainGun, other}, recorded));
    assert(!ReloadLeft(std::array{offGun, other}, recorded));
    assert(!ReloadLeft(std::array{mainGun, mainGun, offGun}, recorded));
    assert(!ReloadLeft(std::array{mainGun, offGun, offGun}, recorded));
    assert(!ReloadLeft(std::array{mainGun, ReloadCopy{left, offGun.health, false, false}}, recorded));
    assert(!ReloadLeft(std::array{mainGun, ReloadCopy{left, 0, false, true}}, {}));
    assert(ReloadLeft(std::array{mainGun, offGun}, {}) == 1);
    assert(!ReloadLeft(std::array{mainGun, offGun, other}, {}));
    const ReloadCopy tagged{sharedA, .4F, false, true};
    const Saved wanted{{0, 0, 675, 43}, offGun.health};
    assert(ReloadLeft(std::array{mainGun, offGun, tagged}, wanted) == 2);
    assert(!ReloadLeft(std::array{mainGun, offGun}, wanted));
    assert(!ReloadLeft(std::array{mainGun, tagged, tagged}, wanted));
    assert(!ReloadLeft(std::array{ReloadCopy{sharedA, .4F, true, true}, offGun}, wanted));
    std::puts("PASS offhand reload, main guard, UID, spare, changed mods, missing and ambiguous copies");

    Saved saved;
    const std::array<std::uint32_t, 3> fields{0x123, 42, std::bit_cast<std::uint32_t>(.35F)};
    assert(ReadSaved(fields, saved) && saved.health == .35F && !saved.key.stack && !saved.key.extra);
    assert(!ReadSaved({}, saved));
    assert(!ReadSaved(std::array{1u, 65536u, 0u}, saved));
    assert(!ReadSaved(std::array{1u, 1u, 0x7FC00000u}, saved));
    assert(!ReadSaved(std::array{1u, 1u, std::bit_cast<std::uint32_t>(2.1F)}, saved));
    constexpr Key loaded{600, 42, 0x123, 42};
    assert(Find(std::array{right, loaded}, saved.key) == 1);
    assert(!Find(std::array{right, Key{600, 42, 0x124, 42}}, saved.key));
    assert(!Find(std::array{loaded, Key{601, 43, 0x123, 42}}, saved.key));
    assert(!Find(std::array{Key{600, 42, 0x123, 43}}, loaded));
    assert(Restore(std::array{.80F, .35F}, saved.health) == 1);
    assert(Restore(std::array{.35F, .80F}, saved.health) == 0);
    assert(!Restore(std::array{.35F, .35F}, saved.health));
    assert(!Restore(std::array{.35F, .80F}, {}));
    assert(Restore(std::array{.35F}, {}) == 0);
    std::puts("PASS persistent ID, v1 fallback, health tie breaker, malformed and ambiguous records");
}
