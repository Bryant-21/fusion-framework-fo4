#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace handstacks {

// Addresses are witnesses within one inventory generation only. Never serialize them or dereference a cached address.
struct Key {
    std::uintptr_t stack{}, extra{};
    std::uint32_t base{}, uid{};

    bool Same(const Key& other) const
    {
        if (uid && other.uid && (base != other.base || uid != other.uid)) return false;
        return stack && stack == other.stack && (!extra || !other.extra || extra == other.extra);
    }
};

template <class Predicate>
std::optional<std::size_t> Unique(std::size_t count, Predicate matches)
{
    std::optional<std::size_t> result;
    for (std::size_t i = 0; i < count; ++i) {
        if (!matches(i)) continue;
        if (result) return std::nullopt;
        result = i;
    }
    return result;
}

inline std::optional<std::size_t> Find(std::span<const Key> keys, Key wanted)
{
    if (wanted.stack) {
        if (auto i = Unique(keys.size(), [&](auto j) { return wanted.Same(keys[j]); })) return i;
    }
    if (wanted.extra) {
        if (auto i = Unique(keys.size(), [&](auto j) {
            return keys[j].extra == wanted.extra && (!wanted.uid || !keys[j].uid ||
                (wanted.base == keys[j].base && wanted.uid == keys[j].uid));
        })) return i;
    }
    if (!wanted.uid) return std::nullopt;
    return Unique(keys.size(), [&](auto i) { return keys[i].base == wanted.base && keys[i].uid == wanted.uid; });
}

struct Binding {
    Key left, right;
    std::optional<std::size_t> Left(std::span<const Key> worn) const
    {
        const auto l = Find(worn, left), r = Find(worn, right);
        if (l) return l == r ? std::nullopt : l;
        if (r && worn.size() == 2) return 1 - *r;
        return std::nullopt;
    }

    std::optional<std::size_t> Twin(std::span<const Key> worn, std::uint32_t hand) const
    {
        if (hand > 1 || worn.size() != 2) return std::nullopt;
        const auto l = Left(worn);
        if (!l) return std::nullopt;
        return hand ? *l : 1 - *l;
    }

    std::optional<std::size_t> ForWear(std::span<const Key> worn, std::uint32_t hand, bool firstMatches, bool secondMatches) const
    {
        if (hand > 1 || worn.size() != 2 || (!firstMatches && !secondMatches)) return std::nullopt;
        // A firing event can carry the other hand's instance. A live binding takes precedence.
        if (auto index = Twin(worn, hand)) return index;
        if (left.stack || right.stack || firstMatches == secondMatches) return std::nullopt;
        return firstMatches ? 0 : 1;
    }

    void Written(Key source, Key result)
    {
        if (left.Same(source)) left = result;
        else if (right.Same(source)) right = result;
    }
};

inline std::optional<std::size_t> EquippedLeft(Key requested, std::span<const Key> before, std::span<const Key> after)
{
    if (after.size() == 1) return 0;
    if (after.size() != 2) return std::nullopt;
    // A split can create a new stack and leave the requested stack in the right hand.
    if (auto added = Unique(after.size(), [&](auto i) {
        return std::ranges::none_of(before, [&](Key old) { return old.Same(after[i]); });
    })) return added;
    // A request for a split is not proof that the original stack moved out of the right hand.
    if (Find(before, requested)) return std::nullopt;
    return Find(after, requested);
}

struct Saved {
    Key key;
    std::optional<float> health;
};

inline bool ReadSaved(std::span<const std::uint32_t> fields, Saved& result)
{
    if (fields.size() != 3 || fields[1] > UINT16_MAX) return false;
    const auto health = std::bit_cast<float>(fields[2]);
    if (!std::isfinite(health) || health < 0 || health > 2) return false;
    result = {{0, 0, fields[0], fields[1]}, health};
    return true;
}

// A saved condition is only a tie breaker when there is no persistent ID.
inline std::optional<std::size_t> Restore(std::span<const float> health, std::optional<float> saved)
{
    if (health.size() == 1) return 0;
    if (!saved) return std::nullopt;
    return Unique(health.size(), [&](auto i) { return health[i] == *saved; });
}

struct ReloadCopy {
    Key key;
    float health{};
    bool worn{}, sameMods{};
};

// One worn copy belongs to the right hand. Never substitute a spare on a failed save match.
inline std::optional<std::size_t> ReloadLeft(std::span<const ReloadCopy> copies, const Saved& saved)
{
    const auto right = Unique(copies.size(), [&](auto i) { return copies[i].worn; });
    if (!right) return std::nullopt;
    const auto target = Unique(copies.size(), [&](auto i) {
        const auto& copy = copies[i];
        if (saved.key.uid) return copy.key.uid == saved.key.uid && copy.key.base == saved.key.base;
        return !copy.worn && copy.sameMods && (!saved.health || copy.health == *saved.health);
    });
    if (!target || *target == *right || !copies[*target].sameMods || copies[*target].health <= 0) return std::nullopt;
    return target;
}

inline bool MissingLeft(bool sameForm, std::size_t worn)
{
    return sameForm && worn != 2;
}

}  // namespace handstacks
