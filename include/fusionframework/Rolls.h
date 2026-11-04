#pragma once
// The ref a leveled roll is made for, shared across B21 mods: the mod that hooks a caller (Actor::ResetInventory,
// a reward) pushes the subject, the mod that changes rolls reads it. Rolls nest and run on loader threads, so
// each thread keeps its own stack (in FusionFramework.dll, so every DLL sees the same one).
#include <cstddef>
#include <optional>

namespace RE {
class TESObjectCELL;
class TESObjectREFR;
}

namespace fusionframework::rolls {
struct Subject {
    RE::TESObjectREFR* ref{};
    RE::TESObjectCELL* cell{};    // when the roll knows the cell but not the ref (PlaceAtMe)
    bool templateRoll{};          // the ref's own template (CalculateCurrentFormListForRef)
    RE::TESObjectREFR* target{};  // a harvest's harvester; otherwise the roller decides
};

void Push(const Subject& subject);
void Pop();
std::optional<Subject> Top();
std::size_t Depth();

class Scoped {
public:
    explicit Scoped(const Subject& subject) { Push(subject); }
    ~Scoped() { Pop(); }
    Scoped(const Scoped&) = delete;
    Scoped& operator=(const Scoped&) = delete;
};
}
