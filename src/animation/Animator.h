#pragma once

#include "Catalog.h"
#include "KfClip.h"

#include <map>
#include <random>
#include <string_view>
#include <tuple>
#include <unordered_map>

namespace bridge::anim
{
    // Same order as catalog::roles.
    enum class Role : std::uint8_t
    {
        Idle,
        Walk,
        Run,
        Backward,
        StrafeLeft,
        StrafeRight,
        TurnLeft,
        TurnRight,
        Attack,
        PowerAttack,
        AttackRanged,
        Block,
        Recoil,
        Stagger,
        HitReact,
        Death,
        Knockdown,
        GetUp,
        SpecialIdle,
        Equip,
        Unequip,
        Jump,
        Land,
        Takeoff,
        Hover,
        Cast,
        Shout,
        Aim,
        Reload,
        Dodge,
        Sprint,  // forward gait faster than run; its clip makes ActionSprintStart acceptable (Skyrim horse)
        Mount,     // the mount's half of a paired mount (ActionInteractionEnter on the mount)
        Dismount,  // ActionInteractionExit / ExitQuick
        Count
    };
    static_assert(static_cast<std::size_t>(Role::Count) == catalog::roles.size());

    std::optional<Role> RoleFromName(std::string_view name);
    std::string_view RoleName(Role role);
    bool IsBase(Role role);  // driven by movement state and looped

    // DoAction mapping. Actions are keyed by their Fallout4.esm AACT object id.
    std::optional<Role> RoleForAction(std::uint32_t action);
    std::optional<Role> RoleForEvent(std::string_view animEvent);
    // A race attack's role for timing: power when its BGSAttackData has the PowerAttack flag (FO4 race events such as
    // "meleeStart_6" or "meleeAttackStartPowerHornRam" don't say so) or its event does, and the profile has power clips.
    Role AttackRoleFor(std::string_view animEvent, bool powerFlag, bool hasPowerClips);
    // Paired / killmove idles are left to the engine (planned follow-up).
    bool IsPaired(std::string_view animEvent);
    bool IsIdleStop(std::uint32_t action);
    // Whether a playing action makes the actor busy (IsBusy true, IsAttackReady false). Special idles are interruptible
    // fidgets: busy during them kept combat AI from ever choosing an attack (Actor::CanMeleeAttack -> IsAttackReady).
    bool Busy(Role action);
    // Yaw step (rad) toward the combat target, `facing` rad off, when the movement controller asks for no turn
    // (|requestedRate| <= 0.05 rad/s): standing or hovering with no action, or during an aimed action (shout, cast, ranged,
    // aim). A graph turns a standing Skyrim creature to face; graphless, FO4's controller often never asks. Melee clips keep
    // their heading (combat picked them by attack angle), as do turn/takeoff/land clips.
    float FaceTargetTurn(float facing, float requestedRate, float speed, std::optional<Role> action, float seconds);
    // The catalog jump event for the actor's state (ActionJump names none): jumpSprint, jumpForward or jumpStanding.
    std::string_view JumpEvent(float speed, bool sprinting);
    // The graph event the engine's handlers wait for when an action clip ends ("" = none).
    std::string_view EndEvent(Role role);
    // The graph event a graph sends as the action starts ("" = none): BeginWeaponDraw/Sheathe, GetUpStart, BeginCast*. A cast
    // clip's hand is its first CastFire key (none: right).
    std::string_view StartEvent(Role role, const kf::Clip* clip);
    // Roles behind the actions CombatAnimation::CanExecute asks TESIdleManager::HasAction about: START_BLOCK is ActionLeftAttack,
    // DODGE/EVADE ActionDodge/ActionEvade, the flip throw ActionFlipThrow (CombatAnimation ANIM table, 1.10.163).
    std::optional<Role> CanExecuteRole(std::uint32_t action);
    // Meshes/Responses/ActorResponse.txt flight events (their handlers queue Actor::SetFlyState) a flying race's graph sends when
    // the takeoff / hover / landing clip starts or ends. Actor::StartFlight(TAKEOFF) and StartHover leave the fly state to them.
    std::vector<std::string_view> FlightStartEvents(Role role);
    std::vector<std::string_view> FlightEndEvents(Role role);
    // Weapon-type sets to try in order; WEAPON_TYPE values, 0xFF = nothing equipped.
    std::vector<std::string> SetsForWeapon(std::uint32_t weaponType);
    // The FNV/FO3 gun set a converted WEAP's `B21_<game>_<Kind>_...WeaponAnimationKeyword` names, else empty.
    std::string_view SetForLegacyGunKeyword(std::string_view editorID);

    struct Transform
    {
        kf::Value<3> translation{};
        kf::Value<4> rotation{ 1, 0, 0, 0 };
        float scale{ 1 };
    };

    Transform Mix(const Transform& from, const Transform& to, float weight);

    // Accumulation-root planar travel, in the actor's model space (FO4: +Y forward).
    kf::Value<3> RootDelta(const kf::Clip& clip, float from, float to);
    // Accumulation-root vertical travel (+Z up), wrapping across the loop point: a takeoff clip's climb.
    float RootRise(const kf::Clip& clip, float from, float to);
    float LoopSpeed(const kf::Clip& clip);
    // Accumulation-root yaw change (radians, counter-clockwise about +Z), wrapping across the loop point.
    float RootYawDelta(const kf::Clip& clip, float from, float to);
    // FNV "Blend:N" / "BlendIn:N" (and exporter typos) text key, N frames at 30 fps; default 0.2 s.
    float BlendSeconds(const kf::Clip& clip);
    // "BlendOut:N", else the blend-in time.
    float BlendOutSeconds(const kf::Clip& clip);
    // The clip of a catalog `hold_pose` entry: no tracks (the base pose shows through), 0.5 s, one Fire key.
    kf::Clip HoldPoseClip();
    // FNV's AttackLoop (2ha rifles, 2hh miniguns): a looping sequence with no loop or shot (Fire, Release, Hit) key. The
    // engine replayed all of it while the trigger was held and fired at the weapon's rate from its first frame.
    bool IsAttackLoop(const kf::Clip& clip);
    // Scene-graph names to try for a clip's bone or property target, in order: as keyed, without the KF "##" prefix (Gutsy's
    // "##Buzzsawblad" is "Buzzsawblad" in gutsybuzzsaw.nif), and without a geometry ":<index>" suffix.
    std::array<std::string, 3> NodeSpellings(const std::string& name);

    struct Cue
    {
        enum class Kind
        {
            Hit,
            Sound,        // value: source sound EditorID
            Slot,         // value: Enum: sound slot
            Fire,
            Eject,
            Hold,
            Release,
            Attach,
            Detach,
            Node,         // value: prn: node
            Foot,         // value: FootLeft / FootRight / FootFront / FootBack
            Cast,         // value: Left / Right / Voice
            CameraShake,  // value: strength / duration text
            DeathStop
        } kind;
        std::string value;
    };
    // One text key can hold several lines (Liberty Prime "Sound: A\r\nSound: B").
    std::vector<Cue> ParseCues(std::string_view text);
    // Catalog sound slot for a footstep tag (FootLeft -> Left, FootFront -> Front, ...).
    std::string_view FootSoundSlot(std::string_view tag);
    // Slot an action clip plays when it starts (death -> Death, hit reactions -> Hit, attacks -> Attack, shout -> Voice).
    std::optional<std::string_view> RoleSoundSlot(Role role);

    struct ClipInfo
    {
        Role role{};
        std::string set{ "default" };
        std::string variant{ "normal" };
        std::string event;
    };

    struct Style
    {
        std::vector<std::string> sets;  // preferred first; "mt" and "default" are always tried after
        std::string variant{ "normal" };
        float aimPitch{};  // radians up to the combat target; picks the Up/Down/level attack and aim clips
    };

    // +1 for an `...Up` clip, -1 for `...Down`, 0 otherwise (a trailing `_a`/`_b` take letter ignored).
    int PitchVariant(std::string_view clipName);
    int WantedPitchVariant(float aimPitch);

    // TESObjectREFR::TalkingSequenceUpdate (FO4 1.10.155 PDB, as FNV): a talking sequence is posed at mouth openness (0..1,
    // the loudest lip phoneme at the voice's playback position) times its length.
    float TalkTime(const kf::Clip& clip, float openness);
    // Its fallback while the voice has no lip data: openness sweeps 0 -> 1 -> 0, each sweep taking the clip's
    // length in seconds.
    float TalkFlap(float openness, float seconds, float length, bool& opening);

    // What CombatBehaviorContextMelee::CalculateAnimationData takes from a graph's clip data for one attack
    // (BGSAttackData::GetAttackClipData): seconds to the HitFrame, accumulation-root travel up to it and over the clip
    // (model space, +Y forward).
    struct AttackTiming
    {
        float hitSeconds{};
        kf::Value<3> toHit{};
        kf::Value<3> total{};
        std::size_t clips{};  // how many clips the values average
    };
    // Nullopt without a Hit key.
    std::optional<AttackTiming> TimingFor(const kf::Clip& clip);

    class ClipSet
    {
    public:
        ClipSet(std::vector<kf::Clip> clips, std::vector<ClipInfo> infos);

        const std::vector<kf::Clip>& Clips() const { return clips; }
        const ClipInfo& Info(std::size_t clip) const { return infos[clip]; }
        // Clips for a role under a style: exact set+variant, then the normal variant, then mt/default, then any set.
        // Attack, aim and ranged roles keep the clips whose Up/Down/level name matches the style's aim pitch, when any does.
        std::vector<std::size_t> Candidates(Role role, const Style& style) const;
        // Only the style's own sets and mt/default, never the any-set fallback.
        std::vector<std::size_t> Styled(Role role, const Style& style) const;
        // Styled, narrowed to the style's aim pitch like Candidates: the clips a stance layer may loop.
        std::vector<std::size_t> Stance(Role role, const Style& style) const;
        bool Has(Role role) const { return !byRole[static_cast<std::size_t>(role)].empty(); }
        std::size_t Count(Role role) const { return byRole[static_cast<std::size_t>(role)].size(); }
        std::optional<std::size_t> ForEvent(Role role, std::string_view event) const;
        // The clip tagged with the attack event, else the average over the clips Request could pick (it picks at random).
        std::optional<AttackTiming> Timing(Role role, std::string_view event, const Style& style) const;
        float Speed(std::size_t clip) const { return speeds[clip]; }
        const kf::Track* Find(std::size_t clip, const std::string& bone) const;
        // LoopStart/StartLoop .. LoopEnd/EndLoop/LoopStop region, if the clip has one; all of an attack_ranged AttackLoop.
        std::optional<std::pair<float, float>> LoopRegion(std::size_t clip) const { return loops[clip]; }

    private:
        std::vector<std::size_t> Unpitched(Role role, const Style& style) const;

        std::vector<kf::Clip> clips;
        std::vector<ClipInfo> infos;
        std::vector<std::unordered_map<std::string, std::size_t>> trackIndex;
        std::array<std::vector<std::size_t>, static_cast<std::size_t>(Role::Count)> byRole;
        std::map<std::tuple<Role, std::string, std::string>, std::vector<std::size_t>> byKey;
        std::vector<float> speeds;
        std::vector<std::optional<std::pair<float, float>>> loops;
    };

    struct Inputs
    {
        float seconds{};
        float speed{};    // planar units per second
        float lateral{};  // planar units per second, positive to the actor's right
        float yawRate{};  // radians per second, positive turns right
        bool backward{};
        bool sustain{};          // keep looping an action's loop region (gatling, held attack)
        bool driveLocomotion{};  // the engine is not moving the actor; locomotion root motion moves it
        // A looping layer over the base, as FNV's weapon-out aim idle: per bone it wins where its priority >= the base's.
        std::optional<Role> stance;
        Style style;
    };

    struct Output
    {
        std::vector<Cue> cues;
        kf::Value<3> rootDelta{};  // model space; apply only when nonzero
        float rise{};              // vertical root travel of the clips that carry root motion (rootDelta is planar)
        float yawDelta{};          // turn clips: accumulation-root yaw, counter-clockwise radians
        std::optional<Role> finished;  // an action clip reached its end this update
        bool finishedHadDeathStop{};
    };

    class Animator
    {
    public:
        static constexpr std::size_t none = static_cast<std::size_t>(-1);

        Animator(const ClipSet& clips, std::uint32_t seed);

        Output Update(const Inputs& inputs);
        // Starts an action clip for a role, preferring the clip tagged with `event`. False when there is none.
        bool Request(Role role, const Style& style, std::string_view event = {});
        void StopAction();
        // Final local transform for a bone, falling back to its rest transform for unauthored channels.
        Transform Evaluate(const std::string& bone, const Transform& rest) const;
        float HeadTrack() const;
        // Highest priority among the playing clips' tracks on the bone (0xFF counts as 0, as in Evaluate); 0 without one.
        std::uint8_t Priority(const std::string& bone) const;
        // Whether a playing clip (base, fading base, stance or action) has a track on the bone.
        bool Keys(const std::string& bone) const;
        Role BaseRole() const { return baseRole; }
        std::optional<Role> ActionRole() const;
        // Death holds its last frame; true once it got there.
        bool Holding() const { return holding; }
        const kf::Clip* BaseClip() const { return current.clip == none ? nullptr : &set->Clips()[current.clip]; }
        const kf::Clip* ActionClip() const { return action.clip == none ? nullptr : &set->Clips()[action.clip]; }
        const kf::Clip* StanceClip() const { return stance.clip == none ? nullptr : &set->Clips()[stance.clip]; }
        // The base clip's accumulation-root speed (units/s) and the playback rate the last Update gave it.
        float BaseSpeed() const { return current.clip == none ? 0.0F : set->Speed(current.clip); }
        float BaseRate() const { return baseRate; }

        struct PropertyValue
        {
            const kf::PropertyTrack* track;
            kf::Value<3> value;
        };
        // Base-clip controllers first, then the action clip's (later entries win).
        std::vector<PropertyValue> Properties() const;

    private:
        struct Play
        {
            std::size_t clip{ none };
            float time{};
        };

        Role ChooseBase(const Inputs& inputs) const;
        // The walk/run/sprint clip whose root speed is nearest the speed (log scale), none without one.
        std::size_t ChooseGait(const Inputs& inputs) const;
        void StartBase(Role role, const Style& style, std::size_t gait = none);
        std::size_t Pick(const std::vector<std::size_t>& candidates);
        void Advance(Play& play, float seconds, float rate, bool loop, Output* output, bool rootMotion, float weight,
            std::optional<std::pair<float, float>> region = std::nullopt);
        Transform SampleOrRest(const Play& play, const std::string& bone, const Transform& rest) const;

        const ClipSet* set;
        std::mt19937 random;
        Role baseRole{ Role::Idle };
        Style baseStyle;
        Play current;
        Play previous;
        float previousWeight{};
        float fadeSeconds{ 0.2F };
        Play stance;
        float stanceWeight{};
        Play action;
        Role actionRole{};
        float actionWeight{};
        bool holding{};
        bool deathStopSeen{};
        bool cancelling{};  // a special idle fading out because the actor moves
        float baseRate{ 1 };
    };

    // Rotates a head bone toward a look direction. Matrices are in the engine's native NiMatrix3 layout
    // (the transpose of the column-vector matrix; see GamebryoRotation). yaw is clockwise from the actor's
    // heading (FO4 heading convention), pitch raises the gaze.
    std::array<kf::Value<3>, 3> HeadTrackLocal(const std::array<kf::Value<3>, 3>& local,
        const std::array<kf::Value<3>, 3>& parentWorld, float heading, float yaw, float pitch);
    // Turns a bone so its bone-local forward axis points along the world direction `target`, by at most `limit`
    // radians, scaled by `weight` (Skyrim BSLookAtModifier). Returns the new local rotation (native layout).
    std::array<kf::Value<3>, 3> AimLocal(const std::array<kf::Value<3>, 3>& local, const std::array<kf::Value<3>, 3>& parentWorld,
        const kf::Value<3>& forward, const kf::Value<3>& target, float limit, float weight);
    // A scene-graph transform with the rotation in native NiMatrix3 layout.
    struct Native
    {
        std::array<kf::Value<3>, 3> rotate{ { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
        kf::Value<3> translate{};
        float scale{ 1 };
    };
    Native Compose(const Native& parentWorld, const Native& local);
    // The local transform that places a child of parentWorld at world.
    Native Relative(const Native& world, const Native& parentWorld);

    // Inverse of kf::GamebryoRotation.
    kf::Value<4> QuaternionFromNative(const std::array<kf::Value<3>, 3>& native);
}
