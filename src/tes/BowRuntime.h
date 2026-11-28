#pragma once

#include "fusionframework/FormLookup.h"
#include "fusionframework/PipboyModelRules.h"

#include <nlohmann/json.hpp>

#include <string_view>

namespace fusionframework::tes::bows {
// kGameDataReady: the Weapons catalogs, then (with any cataloged weapon) the arrowRelease/staffRelease listeners and the
// 10 Hz binding tick; a cataloged staff also activates hand casting. [Bows] and [HandCasting] bEnabled pick the rows.
void Load();
// False from kPreLoadGame until kPostLoadGame / kNewGame.
void SetLoaded(bool loaded);

// A catalog's "XXXXXX:Plugin.esm" key (object id first, as BACUP writes it) -> loaded form, or nullptr.
template <class T>
T* Resolve(const nlohmann::json& key)
{
    const auto parsed = key.is_string() ? pipboy::ParseKey(key.get_ref<const std::string&>()) : std::nullopt;
    return parsed ? forms::LookupForm<T>(parsed->id, parsed->plugin) : nullptr;
}

inline float Number(const nlohmann::json& object, const char* name, float fallback = 0.0F)
{
    const auto found = object.find(name);
    return found != object.end() && found->is_number() ? found->get<float>() : fallback;
}
}

namespace fusionframework::tes::bowstagger {
// One Weapons/<plugin>.json "bow_stagger" section.
void Load(const nlohmann::json& section, std::string_view file);
void Install();
// Drops remembered per-hit magnitudes (call when a save loads).
void Reset();
}
