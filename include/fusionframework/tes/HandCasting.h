#pragma once

namespace RE {
class Actor;
class BGSKeyword;
class MagicCaster;
class NiNode;
}

// Source-game hand, voice and staff casting for actors whose graph has no Skyrim magic states. FO4 kept Skyrim's
// ActorMagicCaster pipeline. This drives its steps, maps the left hand, keeps item charge, routes the mouse buttons per
// hand and aims hand spells. It runs once a consumer registers or a FusionFramework/Weapons/ catalog names a loaded
// staff (animation type 8), unless [HandCasting] bEnabled is off in FusionFramework.toml. Without either, nothing
// hooks.
namespace fusionframework::tes::hands {
// kGameDataReady or later, game thread. `leftKeyword`/`rightKeyword` (either may be null) are actor keywords of a
// casting graph. They are put on an actor while that hand holds a castable spell and the right hand holds no weapon.
// Each hand step is then sent to its graph as B21MAG_<Charge|Concentration|Ready|Release|Stop><Left|Right|Dual>.
// True while hand casting runs.
bool Register(RE::BGSKeyword* leftKeyword, RE::BGSKeyword* rightKeyword);

// A mod that drives some casters itself (Northern Fables' creature casting). Hand casting leaves alone the casters
// `manages` claims. `magicNode` (optional) answers ActorMagicCaster::GetMagicNode first and returns null when the
// caster is not its own, since the framework owns that function's only detour. Both run on any thread. kGameDataReady
// or later; at most four.
struct CasterOwner {
    bool (*manages)(RE::MagicCaster* caster);
    RE::NiNode* (*magicNode)(RE::MagicCaster* caster);
};
void AddCasterOwner(const CasterOwner& owner);

// Game thread: points the actor's voice caster at its head now, for a shout cast outside the caster update.
void SeedVoiceNode(RE::Actor& actor);
}
