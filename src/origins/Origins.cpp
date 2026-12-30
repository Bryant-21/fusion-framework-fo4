#include "fusionframework/Game.h"
#include "fusionframework/Config.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/PluginCatalog.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "Origins.h"
#include "OriginsRules.h"

#include <algorithm>

namespace fusionframework::origins {
namespace {
constexpr std::uint32_t kRecord = 'FORG';
constexpr std::uint32_t kRecordVersion = 1;
constexpr std::uint32_t kMaxKey = 512;
constexpr std::uint32_t kAbility = 4;

struct Loaded {
    std::string plugin;
    Definition definition;
};
std::vector<Loaded> loaded;

struct State {
    std::string key;
    // What the service gave the player, so that only that is ever taken back.
    RE::TESFaction* marker{};
    std::vector<RE::SpellItem*> abilities;
};
State state;

// The engine does not save the player's base height, so it is changed in memory only: {height, heightMax}.
std::optional<std::array<float, 2>> ownHeight;
bool rescale{};

const Definition* Find(std::string_view key)
{
    for (const auto& entry : loaded)
        if (entry.definition.key == key) return &entry.definition;
    return nullptr;
}

void RestoreHeight()
{
    auto* base = ownHeight ? RE::TESForm::GetFormByID<RE::TESNPC>(0x7) : nullptr;
    if (!base) return;
    base->height = (*ownHeight)[0];
    base->heightMax = (*ownHeight)[1];
    ownHeight.reset();
    rescale = true;
}

void ApplyHeight(RE::PlayerCharacter& player, const Definition* origin)
{
    RestoreHeight();
    auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(0x7);
    if (!base) return;
    if (origin) {
        ownHeight = {base->height, base->heightMax};
        base->height = base->heightMax = origin->height[base->GetSex() == RE::SEX::kFemale ? 1 : 0];
        rescale = true;
    }
    // The reference's own scale again: it only makes the engine rescale the player's 3D.
    if (std::exchange(rescale, false)) player.SetScale(static_cast<float>(player.refScale) / 100.0F);
}

void ApplyMarker(RE::PlayerCharacter& player, const Definition* origin)
{
    using SetFactionRank_t = void (*)(RE::Actor*, RE::TESFaction*, std::int8_t);
    using RemoveFaction_t = void (*)(RE::Actor*, RE::TESFaction*);
    static REL::Relocation<SetFactionRank_t> setFactionRank{ ids::Origins::SetFactionRank };
    static REL::Relocation<RemoveFaction_t> removeFaction{ ids::Origins::RemoveFaction };

    auto* wanted = origin && origin->marker ? forms::LookupForm<RE::TESFaction>(origin->marker->id, origin->marker->plugin) : nullptr;
    if (state.marker == wanted) return;
    if (state.marker) removeFaction(&player, state.marker);
    // A membership the player already had belongs to whoever granted it: neither its rank nor its removal is ours.
    if (wanted && player.IsInFaction(wanted)) wanted = nullptr;
    if (wanted) setFactionRank(&player, wanted, 0);
    state.marker = wanted;
}

void ApplyAbilities(RE::PlayerCharacter& player, const Definition* origin)
{
    using Spell_t = bool (*)(RE::Actor*, RE::SpellItem*);
    static REL::Relocation<Spell_t> addSpell{ ids::Origins::AddSpell };
    static REL::Relocation<Spell_t> removeSpell{ ids::Origins::RemoveSpell };

    std::vector<RE::SpellItem*> wanted;
    if (origin && FrameworkToml().LoadShared()->GetBool("Origins", "bRacialAbilities", false))
        for (const auto& key : origin->abilities)
            if (auto* spell = forms::LookupForm<RE::SpellItem>(key.id, key.plugin);
                spell && std::to_underlying(spell->GetSpellType()) == kAbility)
                wanted.push_back(spell);
    std::erase_if(state.abilities, [&](RE::SpellItem* spell) {
        if (std::ranges::contains(wanted, spell)) return false;
        removeSpell(&player, spell);
        return true;
    });
    for (auto* spell : wanted)
        if (!std::ranges::contains(state.abilities, spell) && addSpell(&player, spell)) state.abilities.push_back(spell);
}

void Apply()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return;
    const auto* origin = Find(state.key);
    ApplyMarker(*player, origin);
    ApplyAbilities(*player, origin);
    ApplyHeight(*player, origin);
}

bool Untouched() { return state.key.empty() && !state.marker && state.abilities.empty() && !ownHeight && !rescale; }

void Save(const F4SE::SerializationInterface* serial)
{
    if (state.key.empty()) return;
    const auto count = [](const auto& list) { return static_cast<std::uint32_t>(list.size()); };
    bool ok = serial->OpenRecord(kRecord, kRecordVersion) && serial->WriteRecordData(count(state.key)) &&
              serial->WriteRecordData(state.key.data(), count(state.key)) &&
              serial->WriteRecordData(state.marker ? state.marker->GetFormID() : 0u) && serial->WriteRecordData(count(state.abilities));
    for (const auto* spell : state.abilities) ok = ok && serial->WriteRecordData(spell->GetFormID());
    if (!ok) spdlog::error("origins: co-save write failed");
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t)
{
    if (type != kRecord) return false;
    const auto read = [&](auto& value) { return serial->ReadRecordData(&value, sizeof(value)) == sizeof(value); };
    const auto form = [&]<class T>(T*& out) {
        std::uint32_t saved{};
        if (!read(saved)) return false;
        const auto id = saved ? serial->ResolveFormID(saved) : std::nullopt;
        out = id ? RE::TESForm::GetFormByID<T>(*id) : nullptr;
        return true;
    };
    State next;
    std::uint32_t size{}, count{};
    bool ok = version == kRecordVersion && read(size) && size <= kMaxKey;
    if (ok) {
        next.key.resize(size);
        ok = serial->ReadRecordData(next.key.data(), size) == size && form(next.marker) && read(count) && count <= kMaxAbilities;
    }
    for (std::uint32_t i = 0; ok && i < count; ++i) {
        RE::SpellItem* spell{};
        ok = form(spell);
        if (spell) next.abilities.push_back(spell);
    }
    if (ok) state = std::move(next);
    else spdlog::error("origins: co-save record v{} unreadable; the player's origin is lost", version);
    return true;
}

void Revert()
{
    RestoreHeight();
    state = {};
}
}

cosave::Handler CoSave() { return {Save, Load, Revert}; }

void Install()
{
    for (const auto& document : catalog::LoadDocuments("FusionFramework", "Origins")) {
        std::vector<std::string> errors;
        auto origins = Parse(config::Utf8(document.plugin), document.json, errors);
        for (const auto& error : errors) spdlog::error("origins: {}: {}", document.plugin, error);
        spdlog::info("origins: {} offers {}", document.plugin, origins.size());
        for (auto& origin : origins) loaded.push_back({document.plugin, std::move(origin)});
    }
}

void OnGameLoaded()
{
    if (Untouched()) return;
    if (!state.key.empty() && !Find(state.key)) spdlog::info("origins: {} is not loaded; the player is a plain human", state.key);
    Apply();
}

std::vector<Origin> List()
{
    std::vector<Origin> out;
    for (const auto& entry : loaded) out.push_back({entry.definition.key, entry.plugin, entry.definition.data});
    return out;
}

std::string Current() { return Find(state.key) ? state.key : std::string{}; }

bool Set(std::string_view key)
{
    if (!key.empty() && !Find(key)) return false;
    state.key = key;
    Refresh();
    return true;
}

void Refresh()
{
    if (!Untouched()) Apply();
}
}
