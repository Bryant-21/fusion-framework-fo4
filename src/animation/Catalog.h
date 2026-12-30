#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bridge::catalog
{
    struct FormKey
    {
        std::uint32_t id{};
        std::string plugin;
    };

    std::optional<FormKey> ParseFormKey(std::string_view text);

    // The fixed role vocabulary of the contract; anim::Role follows this order.
    inline constexpr std::array<std::string_view, 33> roles{ "idle", "walk", "run", "backward", "strafe_left",
        "strafe_right", "turn_left", "turn_right", "attack", "power_attack", "attack_ranged", "block", "recoil", "stagger",
        "hit_react", "death", "knockdown", "getup", "special_idle", "equip", "unequip", "jump", "land", "takeoff", "hover",
        "cast", "shout", "aim", "reload", "dodge", "sprint", "mount", "dismount" };
    inline constexpr std::array<std::string_view, 12> sets{ "mt", "h2h", "1hp", "1hm", "1gt", "2ha", "2hh", "2hl", "2hm",
        "2hr", "swimmt", "default" };
    inline constexpr std::array<std::string_view, 4> variants{ "normal", "hurt", "swim", "fly" };
    // KF `Enum:` spelling. The writer maps FNV CSDT slots onto it (LeftFoot -> Left, RightFoot -> Right,
    // LeftBackFoot -> BackLeft, RightBackFoot -> BackRight; the rest keep their name). Front/Back are the Skyrim
    // FootFront/FootBack tags, Voice the shout voice (role shout), Cast the CastFire release.
    inline constexpr std::array<std::string_view, 24> soundSlots{ "Left", "Right", "BackLeft", "BackRight", "Front", "Back", "Idle",
        "Aware", "Attack", "Hit", "Death", "Weapon", "MovementLoop", "ConsciousLoop", "Voice", "Cast", "Auxiliary1", "Auxiliary2",
        "Auxiliary3", "Auxiliary4", "Auxiliary5", "Auxiliary6", "Auxiliary7", "Auxiliary8" };
    // Slot -> SNDRs; the runtime picks one at random (FNV CSDT types list several CSDI sounds).
    using SoundSlots = std::map<std::string, std::vector<FormKey>>;

    struct ClipEntry
    {
        std::filesystem::path file;  // relative to the creature's clip_root
        std::string sequence;        // empty = the file's first sequence
        std::string role;
        std::string set{ "default" };
        std::string variant{ "normal" };
        std::string event;  // `attack_event`: the anim event DoAction's IDLE tree must have chosen
        // `hold_pose` with an empty `file`: no source clip (FNV turrets, robots and held guns fire without one); the runtime plays
        // anim::HoldPoseClip, which keeps the base pose and fires once.
        bool holdPose{};
    };

    struct ActorOverride
    {
        FormKey npc;
        std::vector<ClipEntry> clips;
        SoundSlots sounds;
    };

    struct LookBone
    {
        std::string bone;
        std::array<float, 3> forward{};  // bone-local axis that should point at the target
        float limit{};                   // radians; the bone's share of the turn is proportional to it
        float onGain{ 0.05F };           // per-frame (30 Hz) blend toward the target
        float offGain{ 0.05F };
    };

    // The pose an actor linked to this furniture keeps until it wakes, and its way out of it.
    struct Rest
    {
        FormKey furniture;
        std::filesystem::path idle;
        std::filesystem::path exit;
    };

    struct Creature
    {
        FormKey race;
        // A flying race that also walks: its twin with Flies cleared, worn on the ground in combat (the Flies race gets FO4's
        // flying-creature combat controller, which holds standoff and never reaches melee). Shares this entry's profile.
        std::optional<FormKey> groundRace;
        std::filesystem::path clipRoot;  // Data-relative
        std::string format{ "kf" };      // "kf" or "b21clip"
        float reach{ 150 };
        std::string headBone{ "Bip01 Head" };
        std::vector<LookBone> lookAt;  // Skyrim BSLookAtModifier chain, root to tip; empty = HeadTrack on headBone
        float lookLimit{ 1.0471976F };     // radians of total turn, measured at the last chain bone
        float lookThreshold{ 0.7853982F };  // radians past lookLimit before the look turns off
        bool ragdollGraph{};
        std::vector<ClipEntry> clips;
        // FNV/FO3 talking.kf, relative to clipRoot (empty = none). Not a clip role: an older framework rejects unknown roles.
        std::filesystem::path talk;
        std::vector<Rest> rests;  // kept out of `clips`, where an untagged ActionIdle would pick them
        SoundSlots sounds;
        std::vector<ActorOverride> actors;
    };

    struct File
    {
        std::string plugin;
        std::vector<Creature> creatures;
        std::map<std::string, FormKey> sounds;  // `Sound: <EditorID>` -> SNDR
        std::vector<std::string> skipped;       // one line per malformed creature row left out
    };

    // A malformed creature row is left out and listed in `skipped`, so one bad row can't drop every other race of the file.
    // Throws std::runtime_error (or nlohmann parse errors, derived from std::exception) on a malformed file.
    File Parse(std::string_view json);
}
