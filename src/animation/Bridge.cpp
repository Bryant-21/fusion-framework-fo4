#include "fusionframework/Game.h"
#include "fusionframework/ActorUpdate.h"
#include "fusionframework/Config.h"
#include "fusionframework/FileSize.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/AnimationBridgeAPI.h"
#include "AnimationBridge.h"
#include "Animator.h"
#include "BridgeClip.h"
#include "ClipOverrides.h"
#include "Catalog.h"
#include "FlightDirector.h"
#include "../FireLocation.h"
#include "../GameIDs.h"
#include "KfClip.h"
#include "TailRuntime.h"

#include <MinHook.h>
#undef ERROR
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>
#include <numbers>
#include <shared_mutex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace bridge
{
    namespace ids = fusionframework::ids::AnimationBridge;

    namespace
    {
        constexpr float pi = std::numbers::pi_v<float>;
        using anim::Role;

        // BGSActionData: ActionInput 0x00 (vtable, ref, target, action, priority, data), ActionOutput 0x28, uiFlags 0x58.
        struct ActionData
        {
            void* vtable;
            RE::TESObjectREFR* ref;
            RE::TESObjectREFR* target;
            RE::BGSAction* action;
            std::uint32_t priority;
            std::uint32_t data;
            RE::ActionOutput output;
            std::uint32_t flags;
        };
        static_assert(sizeof(ActionData) == 0x60);

        struct Profile
        {
            std::string name;
            std::optional<anim::ClipSet> clips;
            std::optional<kf::Clip> talk;
            float reach{};
            std::string headBone;
            std::vector<catalog::LookBone> lookAt;
            float lookLimit{};
            float lookThreshold{};
            bool flies{};
            bool walks{};  // with flies: lands and walks (dragon), so the fly variant follows the actor's fly state
            // Gamebryo (.kf) leaves a node no playing sequence keys where the last one put it: FNV's 2hrequip/2hrattack3 place the
            // Weapon bone for the hold and the aim and locomotion clips never key it. Falling back to rest slides the rifle out of the
            // hand after every shot.
            bool holdsUnkeyed{};
            RE::TESRace* flyingRace{};  // with groundRace: the director swaps Actor::race between the two
            RE::TESRace* groundRace{};
            std::unordered_map<std::string, RE::BGSSoundDescriptorForm*> sounds;  // lower-case source EditorID
            std::unordered_map<std::string, std::vector<RE::BGSSoundDescriptorForm*>> slots;  // lower-case Enum: slot -> pick one
            std::vector<std::string> bones;
            std::unordered_set<std::string> propertyNodes;
            struct Rest
            {
                std::size_t idle{};
                std::size_t exit{};
            };
            std::unordered_map<RE::TESFormID, Rest> rests;  // by furniture base form
        };

        struct RaceProfiles
        {
            // Shared: a ground twin race maps to its flying race's profiles, so the swap keeps the actor's playback.
            std::shared_ptr<Profile> base;
            std::unordered_map<const RE::TESNPC*, std::shared_ptr<Profile>> npcs;
        };

        struct BoundBone
        {
            std::string name;
            RE::NiPointer<RE::NiAVObject> node;
            const RE::NiNode* parent{};
            anim::Transform rest;
            std::vector<RE::NiPointer<RE::NiAVObject>> mirrors;
            std::optional<anim::Transform> held;  // last keyed pose, for profiles that hold unkeyed bones
        };

        enum class Phase { Alive, Dying, Dead, Ragdoll, Recovering };

        struct ActorPlayback
        {
            RE::NiPointer<RE::NiAVObject> root;
            const Profile* profile{};
            std::optional<anim::Animator> animator;
            std::vector<BoundBone> bones;
            // Nodes a re-bind let go of: the engine may still point at them raw (skin bone lists, a found attach node).
            // shortcut: kept until this state resets (the actor's 3D changes); a few weapon-part nodes per weapon swap.
            std::vector<RE::NiPointer<RE::NiAVObject>> retired;
            std::unordered_map<std::string, RE::NiPointer<RE::NiAVObject>> propertyNodes;
            std::optional<std::size_t> head;
            std::vector<std::pair<std::size_t, const catalog::LookBone*>> lookChain;
            std::vector<float> lookWeights;  // per chain bone, eased by its on/off gain
            std::size_t pelvis{};
            const void* middleHigh{};
            RE::NiPoint3 lastPosition;
            float lastHeading{};
            float lastClock{};
            float stalled{};
            float lookYaw{};
            float lookPitch{};
            Phase phase{ Phase::Alive };
            float phaseTime{};
            // In its catalog `rests` furniture; `waking` while the way out plays.
            const Profile::Rest* rest{};
            bool waking{};
            RE::NiPoint3 restPosition;  // travels with the way out
            float restHeading{};
            float still{};
            RE::NiPoint3 lastPelvis;
            std::vector<anim::Transform> snapshot;
            RE::NiPoint3 deadPelvis;  // pelvis when the ragdoll took over; the dead-phase log measures from it
            int ragdollSamples{};
            const void* world{};      // the cell's bhkWorld when the ragdoll was last checked; a change re-checks at once
            float ragdollCheck{};     // seconds to the next "ragdoll still in the world" check
            float knockHeld{};        // seconds the engine's knock state has held a settled knockdown down (paralysis)
            float recover{};
            bool hasClock{};
            bool drive{};
            bool failed{};
            std::size_t failedNodes{};  // named nodes under root when Bind failed; a change re-binds
            // Named nodes when Bind left clip bones unmatched (0 = all matched): body-part NIFs (Gutsy's saw, Robobrain treads)
            // attach after the skeleton, so a later count change re-binds.
            std::size_t partialNodes{};
            std::uint32_t partialCheck{};
            bool sanityLogged{};
            float sanityWait{};  // seconds posed without geometry; armor 3D attaches after the skeleton
            float limbsWait{};
            float moveLogTime{};
            float moveLogDistance{};
            float moveLogForward{};  // heading-relative displacement this log second
            float moveLogLateral{};
            float moveLogYaw{};  // heading change this log second
            int baseSwitches{};
            float smoothForward{};  // smoothed heading-relative velocity and yaw rate fed to base clip selection
            float smoothLateral{};
            float smoothYaw{};
            std::string gateReason;  // why IsAttackReady answers false, empty when ready
            bool released{};         // ActionRightRelease: the playing attack stops holding its loop region
            float autoFire{ -1 };    // seconds to an automatic gun's next shot after the clip's Fire key; < 0 = not firing
            bool ceaseFire{};        // ActionRightRelease after the burst's first shot (one before it is the spin-up's)
            bool clipFired{};        // the playing action clip has fired its gun
            flight::Director director;
            bool descending{};
            bool landClip{};       // the land clip has started this descent
            bool approached{};     // the approach clip was tried this descent
            bool goalLogged{};
            float descentTime{};
            float landLeft{};      // seconds left of the land clip
            // Catalog slot sounds the graph's SoundPlay events and race sound data would have played.
            const kf::Clip* soundClip{};  // the action clip whose start sound already went out
            bool soundCombat{};
            bool soundDead{};
            float idleSound{ -1 };  // seconds to the next Idle chatter; < 0 = not rolled yet
            float talkOpen{};          // TalkFlap state while the voice has no lip data
            bool talkOpening{ true };
        };

        struct Request
        {
            Role role;
            std::string event;
            bool stop{};
            RE::NiPoint3 source;  // knockdown: explosion source and magnitude
            float magnitude{};
            std::vector<Role> dropped;  // accepted actions a later DoAction in the same frame replaced; their end events still go out
            std::optional<std::uint32_t> fireIndex;  // ranged actions: the gun's equip index, applied when the clip starts
        };

        // What the graph-variable getters answer; written by the posing task and DoAction, read from any thread.
        struct GraphState
        {
            bool busy{};
            bool attackReady{};
            bool blocking{};
            bool deathClip{};
            bool mobile{ true };
            bool anchored{};  // Animator::Anchored: UpdateMovement holds the actor still
            bool gun{};        // aim-cone variables answer for a gun-carrying creature
            bool sprinting{};  // set by ActionSprintStart/Stop in DoAction; PublishGraph keeps it
            bool requiresDismount{};  // B21MountRequiresDismount: a rider can't stay on (dying, dead, ragdolled, knocked down)
            float speed{};
            // What the animator plays, for GetLocomotion. A rider's graph follows the mount's gait.
            Role base{ Role::Idle };
            std::optional<Role> action;
            float clipSpeed{};
            float rate{ 1 };
            float yawRate{};
            // Equip index of the playing attack_ranged clip once it has fired: another gun may start then (CanRangedAttack).
            std::optional<std::uint32_t> firedGun;
        };

        // Engine calls collected under the playback lock and run after it is released.
        struct Effect
        {
            enum class Kind { Event, Sound, Fire, StopFire, Motion, Position, Move, Heading, Response, Impulse, DeathMotion, AddRagdoll, LogBodies, EnsureRagdoll } kind;
            std::string tag;
            std::string payload;
            RE::BGSSoundDescriptorForm* sound{};
            std::uint32_t preset{};
            RE::NiPoint3 point;
            float value{};
        };

        std::unordered_map<const RE::TESRace*, RaceProfiles> races;
        // Catalogs whose plugin is loaded: with none (plain FO4, or a load order without converted creatures) nothing is hooked.
        std::size_t loadedCatalogs{};
        bool installed{};
        std::recursive_mutex playbackMutex;
        std::unordered_set<RE::TESFormID> queued;
        std::unordered_map<RE::TESFormID, ActorPlayback> actors;
        std::unordered_map<RE::TESFormID, Request> requests;
        // API SetFlightHold: true keeps the flyer in the air, false on the ground; no entry leaves it to the director.
        std::unordered_map<RE::TESFormID, bool> flightHolds;
        // ActionRight/LeftRelease since the last posing task (bit 1 attack, bit 2 block); kept apart from requests so a release
        // in the same frame as its attack (BGSProcedureUseWeapon, Actor::DoMeleeAttack) never displaces the attack.
        std::unordered_map<RE::TESFormID, std::uint8_t> releases;
        // Equip index of the gun the last ranged action named (CombatAnimation passes CombatBehaviorContextGun::EquipIndex as the
        // ActionInput data): a robot carries one gun per equip slot and combat fires each through its own index.
        std::unordered_map<RE::TESFormID, std::uint32_t> fireIndices;
        std::shared_mutex graphMutex;
        std::unordered_map<RE::TESFormID, GraphState> graphStates;

        using DoActionFn = bool (*)(void*, ActionData*);
        DoActionFn originalDoAction{};
        using KnockExplosionFn = void (*)(RE::AIProcess*, RE::Actor*, const RE::NiPoint3*, float);
        KnockExplosionFn originalKnockExplosion{};
        using UpdateMovementFn = void (*)(RE::Actor*, float);
        UpdateMovementFn originalUpdateMovement{};

        // What the UpdateMovement_Primary detour asked for and applied (it runs on actor-update jobs); the posing task logs the
        // per-second average.
        struct MoveSample
        {
            float requested{};
            float applied{};
            float turnRequested{};  // controller yaw rate (rad/s), summed per tick
            float turnApplied{};    // yaw handed to ApplyMovementDelta (rad/s), tween included
            int frames{};
            int actionFrames{};  // ticks with an action clip playing
            int moveHeld{};      // of those: controller asked to move (>= 5 u/s) but nothing was applied
            int turnHeld{};      // of those: controller asked to turn (> 0.05 rad/s) but nothing was applied
            int faceTarget{};    // ticks the bridge turned toward the combat target (anim::FaceTargetTurn)
        };
        // Action-clip root motion (world space) for the detour to add to its ApplyMovementDelta: a second Actor::Move in the
        // same frame steps the character controller twice.
        struct PendingMotion
        {
            RE::NiPoint3 delta;
            float seconds{};
        };
        std::mutex moveMutex;
        // API SetFlightSteer, under moveMutex. An entry dies half a second after its last call, so a consumer that stops
        // calling (dismount, unload, crash of its own tick) hands the flyer back to its movement controller.
        struct FlightSteer
        {
            flight::Steer steer;
            std::chrono::steady_clock::time_point until;
        };
        std::unordered_map<RE::TESFormID, FlightSteer> flightSteers;
        std::unordered_map<RE::TESFormID, MoveSample> moveSamples;
        std::unordered_map<RE::TESFormID, PendingMotion> pendingMotion;
        // A landing flyer: the movement tick replaces the flight path's climb with this sink rate (u/s, negative), stops it
        // at the ground, and slows its glide.
        struct Descent
        {
            float rate{};
            float height{};  // above the ground at the last posing task
            std::optional<RE::NiPoint3> goal;  // in combat: a point near the target the glide heads for
        };
        std::unordered_map<RE::TESFormID, Descent> descents;
        bool movementHooked{};

        // IsAttackReady answers per actor (graph-variable getters run on AI threads); the posing task logs them per second.
        struct AttackQueries
        {
            int asked{};
            int refused{};
        };
        std::mutex queryMutex;
        std::unordered_map<RE::TESFormID, AttackQueries> attackQueries;
        std::unordered_map<std::uint64_t, int> actionLogCounts;  // (actor, action, result) -> times seen; under queryMutex
        std::unordered_set<RE::TESFormID> sprintRefused;  // actors whose ActionSprintStart was refused (logged once); under queryMutex

        std::string Lower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }

        float Wrap(float angle)
        {
            return std::remainder(angle, 2 * pi);
        }

        anim::Native ToNative(const RE::NiTransform& transform)
        {
            anim::Native native;
            for (std::size_t row = 0; row < 3; ++row) {
                const auto& entry = transform.rotate[row];
                native.rotate[row] = { entry.x, entry.y, entry.z };
            }
            native.translate = { transform.translate.x, transform.translate.y, transform.translate.z };
            native.scale = transform.scale;
            return native;
        }

        RE::NiMatrix3 ToMatrix(const std::array<kf::Value<3>, 3>& m)
        {
            return { m[0][0], m[0][1], m[0][2], 0, m[1][0], m[1][1], m[1][2], 0, m[2][0], m[2][1], m[2][2], 0 };
        }

        RE::NiTransform ToEngine(const anim::Native& native)
        {
            return { ToMatrix(native.rotate), { native.translate[0], native.translate[1], native.translate[2] }, native.scale };
        }

        RE::NiTransform ToEngine(const anim::Transform& transform)
        {
            return { ToMatrix(kf::GamebryoRotation(transform.rotation)),
                { transform.translation[0], transform.translation[1], transform.translation[2] }, transform.scale };
        }

        anim::Transform ToPose(const RE::NiTransform& transform)
        {
            const auto native = ToNative(transform);
            return { native.translate, anim::QuaternionFromNative(native.rotate), native.scale };
        }

        using ClipCache = std::unordered_map<std::string, std::vector<kf::Clip>>;

        const kf::Clip& LoadClip(const catalog::Creature& creature, const catalog::ClipEntry& entry, ClipCache& cache)
        {
            const auto path = std::filesystem::path("Data") / creature.clipRoot / entry.file;
            const auto key = Lower(fusionframework::config::Utf8(path));
            auto found = cache.find(key);
            if (found == cache.end()) {
                std::vector<kf::Clip> clips;
                if (creature.format == "b21clip") {
                    auto clip = clip::Load(path);
                    if (!clip) {
                        throw std::runtime_error(clip::LastError());
                    }
                    clips.push_back(std::move(*clip));
                } else {
                    clips = kf::LoadAll(path);
                }
                found = cache.emplace(key, std::move(clips)).first;
            }
            if (entry.sequence.empty()) {
                return found->second.front();
            }
            const auto wanted = Lower(entry.sequence);
            for (const auto& clip : found->second) {
                if (Lower(clip.name) == wanted) {
                    return clip;
                }
            }
            throw std::runtime_error("no sequence " + entry.sequence);
        }

        std::unique_ptr<Profile> BuildProfile(const catalog::File& file, const catalog::Creature& creature, const RE::TESRace& race,
            const catalog::ActorOverride* actor, ClipCache& cache)
        {
            auto entries = creature.clips;
            if (actor) {
                std::erase_if(entries, [&](const catalog::ClipEntry& base) {
                    return std::any_of(actor->clips.begin(), actor->clips.end(), [&](const catalog::ClipEntry& own) {
                        return own.role == base.role && own.set == base.set && own.variant == base.variant;
                    });
                });
                entries.insert(entries.end(), actor->clips.begin(), actor->clips.end());
            }
            std::vector<kf::Clip> clips;
            std::vector<anim::ClipInfo> infos;
            std::size_t rejected{};
            for (const auto& entry : entries) {
                try {
                    clips.push_back(entry.file.empty() ? anim::HoldPoseClip() : LoadClip(creature, entry, cache));
                    infos.push_back({ *anim::RoleFromName(entry.role), entry.set, entry.variant, entry.event });
                } catch (const std::exception& error) {
                    ++rejected;
                    spdlog::warn("AnimationBridge: {}: skipped {}: {}", race.GetFormEditorID(), fusionframework::config::Utf8(entry.file), error.what());
                }
            }
            if (const auto held = std::ranges::count_if(entries, [](const auto& entry) { return entry.file.empty(); })) {
                spdlog::info("AnimationBridge: {}: {} hold-pose clip(s): fires without a source clip", race.GetFormEditorID(), held);
            }
            auto profile = std::make_unique<Profile>();
            for (const auto& rest : creature.rests) {
                const auto* furniture = fusionframework::forms::LookupForm<RE::TESForm>(rest.furniture.id, rest.furniture.plugin);
                if (!furniture) {
                    continue;
                }
                try {
                    auto idle = LoadClip(creature, { .file = rest.idle }, cache);
                    auto exit = LoadClip(creature, { .file = rest.exit }, cache);
                    profile->rests.emplace(furniture->GetFormID(), Profile::Rest{ clips.size(), clips.size() + 1 });
                    clips.push_back(std::move(idle));
                    clips.push_back(std::move(exit));
                } catch (const std::exception& error) {
                    spdlog::warn("AnimationBridge: {}: skipped resting pose {}: {}", race.GetFormEditorID(), fusionframework::config::Utf8(rest.idle), error.what());
                }
            }
            profile->name = race.GetFormEditorID();
            profile->reach = creature.reach;
            profile->headBone = creature.headBone;
            profile->lookAt = creature.lookAt;
            profile->holdsUnkeyed = creature.format == "kf";
            profile->lookLimit = creature.lookLimit;
            profile->lookThreshold = creature.lookThreshold;
            profile->flies = (race.data.flags & 0x80) != 0;  // RACE DATA flag "Flies"
            profile->walks = (race.data.flags & 0x100) != 0;  // "Walks"
            profile->clips.emplace(std::move(clips), std::move(infos));
            if (!profile->clips->Has(Role::Idle)) {
                throw std::runtime_error("no idle clip under " + fusionframework::config::Utf8(creature.clipRoot));
            }
            if (!creature.talk.empty()) {
                try {
                    profile->talk = LoadClip(creature, { .file = creature.talk }, cache);
                } catch (const std::exception& error) {
                    spdlog::warn("AnimationBridge: {}: skipped talk clip {}: {}", race.GetFormEditorID(), fusionframework::config::Utf8(creature.talk), error.what());
                }
            }
            std::unordered_set<std::string> bones;
            const auto addBones = [&](const kf::Clip& clip) {
                for (const auto& track : clip.tracks) {
                    if (bones.insert(track.bone).second) {
                        profile->bones.push_back(track.bone);
                    }
                }
            };
            for (const auto& clip : profile->clips->Clips()) {
                addBones(clip);
                for (const auto& property : clip.properties) {
                    profile->propertyNodes.insert(property.node);
                }
            }
            if (profile->talk) {
                addBones(*profile->talk);
            }
            const auto resolve = [&](const catalog::FormKey& key) { return fusionframework::forms::LookupForm<RE::BGSSoundDescriptorForm>(key.id, key.plugin); };
            for (const auto& [name, key] : file.sounds) {
                if (auto* sound = resolve(key)) {
                    profile->sounds.emplace(Lower(name), sound);
                }
            }
            auto slots = creature.sounds;
            if (actor) {
                for (const auto& [slot, keys] : actor->sounds) {
                    slots.insert_or_assign(slot, keys);
                }
            }
            for (const auto& [slot, keys] : slots) {
                std::vector<RE::BGSSoundDescriptorForm*> resolved;
                for (const auto& key : keys) {
                    if (auto* sound = resolve(key)) {
                        resolved.push_back(sound);
                    } else {
                        spdlog::warn("AnimationBridge: {}: sound slot {} names {:06X}:{}, not a loaded SNDR", race.GetFormEditorID(), slot, key.id, key.plugin);
                    }
                }
                if (!resolved.empty()) {
                    profile->slots.emplace(Lower(slot), std::move(resolved));
                }
            }
            std::string roles;
            for (std::size_t role = 0; role < static_cast<std::size_t>(Role::Count); ++role) {
                if (const auto count = profile->clips->Count(static_cast<Role>(role))) {
                    roles += std::format(" {} {}", anim::RoleName(static_cast<Role>(role)), count);
                }
            }
            spdlog::info("AnimationBridge: {}{}: {} clips ({} unreadable),{}; {} sounds, {} slots{}", profile->name, actor ? " (actor override)" : "",
                profile->clips->Clips().size(), rejected, roles, profile->sounds.size(), profile->slots.size(), profile->talk ? ", talk clip" : "");
            return profile;
        }

        // A held slot that names the FNV equip "prn:" bone (the hand) breaks guns. Actor::RemoveWeapon sweeps that node's
        // children on every swap (the fingers and the Weapon node go with the old gun), and SetWeaponBonesCulled unculls it on
        // draw while AttachToParent culls the real attach node, "Weapon", so the gun stays invisible. Converted guns always
        // hang from "Weapon" (their Prn), so the held slots must name it.
        void AimHeldSlotsAtWeaponNode(RE::TESRace& race)
        {
            constexpr std::uint32_t kHeldSlot = 0x013F42, kThrownSlot = 0x046AAC;  // Fallout4.esm EQUP
            for (auto& slot : race.equipSlotArray) {
                const auto id = slot.equipSlot ? slot.equipSlot->GetFormID() : 0;
                const std::string_view node = slot.equipSlotNode.c_str();
                if ((id == kHeldSlot || id == kThrownSlot) && !node.empty() && Lower(std::string(node)) != "weapon") {
                    spdlog::info("AnimationBridge: {}: held weapon slot {:06X} node '{}' -> 'Weapon'", race.GetFormEditorID(), id, node);
                    slot.equipSlotNode = "Weapon";
                }
            }
        }

        void LoadCatalogs()
        {
            const std::filesystem::path folder("Data/F4SE/Plugins/FusionFramework/AnimationBridge");
            std::error_code error;
            if (!std::filesystem::is_directory(folder, error)) {
                return;
            }
            for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
                const auto& entry = *it;
                if (Lower(fusionframework::config::Utf8(entry.path().extension())) != ".json") {
                    continue;
                }
                const auto name = fusionframework::config::Utf8(entry.path().filename());
                try {
                    std::ifstream input(entry.path(), std::ios::binary);
                    std::stringstream text;
                    text << input.rdbuf();
                    const auto file = catalog::Parse(text.str());
                    const auto* plugin = fusionframework::forms::LoadedFile(file.plugin);
                    if (!plugin || plugin->compileIndex == 0xFF) {
                        spdlog::info("AnimationBridge: {}: {} is not loaded", name, file.plugin);
                        continue;
                    }
                    ++loadedCatalogs;
                    for (const auto& why : file.skipped) {
                        spdlog::warn("AnimationBridge: {}: skipped {}", name, why);
                    }
                    ClipCache cache;
                    for (const auto& creature : file.creatures) {
                        auto* race = fusionframework::forms::LookupForm<RE::TESRace>(creature.race.id, creature.race.plugin);
                        if (!race) {
                            spdlog::warn("AnimationBridge: {}: race {:06X}:{} not found", name, creature.race.id, creature.race.plugin);
                            continue;
                        }
                        if (races.contains(race)) {
                            spdlog::warn("AnimationBridge: {}: race {} is already cataloged; first entry kept", name, race->GetFormEditorID());
                            continue;
                        }
                        try {
                            RaceProfiles profiles{ BuildProfile(file, creature, *race, nullptr, cache), {} };
                            for (const auto& actor : creature.actors) {
                                if (auto* npc = fusionframework::forms::LookupForm<RE::TESNPC>(actor.npc.id, actor.npc.plugin)) {
                                    profiles.npcs.emplace(npc, BuildProfile(file, creature, *race, &actor, cache));
                                } else {
                                    spdlog::warn("AnimationBridge: {}: npc {:06X}:{} not found", name, actor.npc.id, actor.npc.plugin);
                                }
                            }
                            if (creature.groundRace) {
                                auto* ground = fusionframework::forms::LookupForm<RE::TESRace>(creature.groundRace->id, creature.groundRace->plugin);
                                const bool twin = ground && !races.contains(ground) && (race->data.flags & 0x180) == 0x180 &&
                                                  (ground->data.flags & 0x180) == 0x100;  // flying race Flies+Walks, twin Walks only
                                if (twin) {
                                    profiles.base->flyingRace = race;
                                    profiles.base->groundRace = ground;
                                    for (auto& [npc, profile] : profiles.npcs) {
                                        profile->flyingRace = race;
                                        profile->groundRace = ground;
                                    }
                                    races.emplace(ground, profiles);
                                } else {
                                    spdlog::warn("AnimationBridge: {}: ground_race {:06X}:{} missing, cataloged, or not a Walks-only twin; no flight director",
                                        name, creature.groundRace->id, creature.groundRace->plugin);
                                }
                            }
                            races.emplace(race, std::move(profiles));
                            AimHeldSlotsAtWeaponNode(*race);
                            if (creature.groundRace) {
                                if (auto* ground = fusionframework::forms::LookupForm<RE::TESRace>(creature.groundRace->id, creature.groundRace->plugin)) {
                                    AimHeldSlotsAtWeaponNode(*ground);
                                }
                            }
                            if (race->equipSlotArray.empty()) {
                                // CombatInventory::Init admits only items whose equip slot the race lists, so combat AI panics.
                                spdlog::warn("AnimationBridge: {}: race lists no equip slots; its creatures won't fight (combat AI panics)",
                                    race->GetFormEditorID());
                            }
                        } catch (const std::exception& failure) {
                            spdlog::error("AnimationBridge: {}: {}", race->GetFormEditorID(), failure.what());
                        }
                    }
                } catch (const std::exception& failure) {
                    spdlog::error("AnimationBridge: Skipped catalog {}: {}", name, failure.what());
                }
            }
        }

        const Profile* Find(const RE::Actor* actor)
        {
            const auto found = actor && actor->race ? races.find(actor->race) : races.end();
            if (found == races.end()) {
                return nullptr;
            }
            // Leveled and template-built actors get a generated TESNPC whose faceNPC chain leads back to the cataloged NPC.
            if (!found->second.npcs.empty()) {
                for (auto* npc = actor->GetNPC(); npc; npc = npc->faceNPC) {
                    if (const auto entry = found->second.npcs.find(npc); entry != found->second.npcs.end()) {
                        return entry->second.get();
                    }
                }
            }
            return found->second.base.get();
        }

        std::mutex subscriberMutex;
        std::vector<std::pair<FusionAnimationBridgeClipEvent, void*>> subscribers;

        void SendEvent(RE::Actor& actor, const std::string& tag, const std::string& payload = {})
        {
            std::vector<std::pair<FusionAnimationBridgeClipEvent, void*>> current;
            {
                const std::lock_guard lock(subscriberMutex);
                current = subscribers;
            }
            bool withheld = false;
            for (const auto& [callback, user] : current) {
                withheld |= callback(&actor, tag.c_str(), payload.c_str(), user);
            }
            if (withheld) {
                return;
            }
            const RE::BSAnimationGraphEvent event{ 0, RE::BSFixedString(tag.c_str()), RE::BSFixedString(payload.c_str()) };
            static_cast<RE::BSTEventSink<RE::BSAnimationGraphEvent>&>(actor).ProcessEvent(event, nullptr);
        }

        // Actor::PostCreateAnimationGraphManager looks up the race's response map ("ActorResponse") and hands it to
        // AIProcess::SetAnimationEventResponse; it only tests the graph manager pointer for null (OG and AE bodies).
        void SetResponse(RE::Actor& actor)
        {
            static void* placeholder{};
            void* fake[1]{ &placeholder };
            static_cast<RE::IAnimationGraphManagerHolder&>(actor).PostCreateAnimationGraphManager(
                *reinterpret_cast<RE::BSTSmartPointer<RE::BSAnimationGraphManager>*>(fake));
        }

        // KillImpl, KillDying and DoKnockExplosion mark the cell's physics world for write around SetMotion and impulses. Effects
        // run from the F4SE task on the main thread, outside a physics step, so the engine's TLS "in step" test is not needed.
        template <class F>
        void WritePhysics(RE::Actor& actor, F&& change)
        {
            using Fn = void (*)(RE::hknpBSWorld*);
            static REL::Relocation<Fn> mark{ ids::MarkForWrite };
            static REL::Relocation<Fn> unmark{ ids::UnmarkForWrite };
            auto* world = actor.parentCell ? actor.parentCell->GetbhkWorld() : nullptr;
            auto* physics = world ? world->m_worldNP.get() : nullptr;
            if (physics) {
                mark(physics);
            }
            change();
            if (physics) {
                unmark(physics);
            }
        }

        void SetMotion(RE::NiAVObject* root, std::uint32_t preset)
        {
            using Fn = void (*)(RE::NiAVObject*, std::uint32_t, bool, bool, bool);
            static REL::Relocation<Fn> setMotion{ RE::ID::bhkWorld::SetMotion };
            setMotion(root, preset, true, true, true);
        }

        // bhkWorld::AddObjects asks this per collision object (bhkIAddToWorld vtable slot 0, like FilterBipedPartOnAdd). Only the
        // ragdoll goes in: the converter's CharacterController capsule is a layer-1 static template for the char controller.
        struct RagdollOnly
        {
            virtual bool ShouldAddToWorld(RE::bhkNPCollisionObject* object) const
            {
                static REL::Relocation<const RE::NiRTTI*> ragdoll{ RE::Ni_RTTI::bhkRagdollSystem };
                return object && object->system && object->system->GetRTTI() == ragdoll.get();
            }
        };

        // A graph adds its NIF ragdoll on the AddRagdollToWorld event (AddRagdollHandler -> QueueHavokAdd -> bhkWorld::AddObjects).
        // A graphless actor never gets it, so its bodies are never instanced, and InitHavok's keyframing, KillImpl's
        // SetMotion(DYNAMIC) and the crosshair's corpse pick all find no body. This makes the same call as the handler. The
        // bodies are keyframed while the actor is alive and dynamic once it is dead.
        void AddRagdoll(RE::Actor& actor, std::uint32_t preset)
        {
            auto* root = actor.Get3D();
            auto* world = actor.parentCell ? actor.parentCell->GetbhkWorld() : nullptr;
            if (!root || !world) {
                return;
            }
            const RagdollOnly filter;
            world->AddObjects(root, true, true, actor.GetCollisionFilter().GetSystemGroup(), false, reinterpret_cast<const RE::bhkIAddToWorld*>(&filter));
            WritePhysics(actor, [&] { SetMotion(root, preset); });
        }

        void LogBodies(RE::Actor& actor, const std::string& when)
        {
            auto* root = actor.Get3D();
            auto* world = actor.parentCell ? actor.parentCell->GetbhkWorld() : nullptr;
            if (!root) {
                return;
            }
            std::string list;
            int count{};
            int added{};
            int dynamic{};
            RE::BSVisit::TraverseScenegraphObjects(root, [&](RE::NiAVObject* node) {
                auto* object = node->collisionObject ? node->collisionObject->IsbhkNPCollisionObject() : nullptr;
                if (!object) {
                    return RE::BSVisitControl::kContinue;
                }
                const auto* body = object->GetBody();
                RE::hknpBodyId bodyId;
                object->GetBodyId(bodyId);
                const bool inWorld = body && world && world->IsBodyAdded(bodyId);
                const auto flags = body ? body->m_flags.underlying() : 0;
                const bool isDynamic = body && (flags & 5) == 0;  // hknpBody flags: 1 static, 4 keyframed
                ++count;
                added += inWorld;
                dynamic += isDynamic;
                const auto filter = body ? body->m_collisionFilterInfo : 0;
                list += std::format(" [{}: {}, {}, layer {}, filter {:X}]", node->name.c_str(), inWorld ? "in world" : body ? "not in world" : "no body",
                    !body ? "-" : (flags & 1) ? "static" : (flags & 4) ? "keyframed" : "dynamic", filter & 0x7F, filter);
                return RE::BSVisitControl::kContinue;
            });
            spdlog::info("AnimationBridge: {:08X}: bodies {}: {} collision objects, {} in world, {} dynamic;{}", actor.GetFormID(), when, count, added, dynamic, list);
        }

        enum class RagdollPlace { InWorld, Missing, OtherWorld };

        // The graph re-adds its ragdoll itself (MoveHavok's SetPhysicsWorld/RagdollInstanceCreated, the getup's AddRagdollToWorld);
        // a graphless actor loses the bridge's bodies to Actor::MoveHavok on a world change (CreateInstance in the new world, never
        // added) and to GetUpEndImpl's QueueHavokRemove(root) after every getup. Judged on the first ragdoll body.
        RagdollPlace FindRagdoll(RE::Actor& actor)
        {
            auto* root = actor.Get3D();
            auto* world = actor.parentCell ? actor.parentCell->GetbhkWorld() : nullptr;
            if (!root || !world) {
                return RagdollPlace::InWorld;  // nothing to add it to
            }
            const RagdollOnly filter;
            RE::bhkNPCollisionObject* first{};
            RE::BSVisit::TraverseScenegraphObjects(root, [&](RE::NiAVObject* node) {
                auto* object = node->collisionObject ? node->collisionObject->IsbhkNPCollisionObject() : nullptr;
                if (object && filter.ShouldAddToWorld(object)) {
                    first = object;
                    return RE::BSVisitControl::kStop;
                }
                return RE::BSVisitControl::kContinue;
            });
            if (!first) {
                return RagdollPlace::InWorld;
            }
            const auto* instance = first->system->systemInstance.get();
            if (!instance) {
                return RagdollPlace::Missing;
            }
            // hknpPhysicsSystem::m_world at +0x18 (bhkPhysicsSystem::AddToWorld reads it there in 1.10.163).
            const auto* instanceWorld = *reinterpret_cast<void* const*>(reinterpret_cast<const std::byte*>(instance) + 0x18);
            if (instanceWorld && instanceWorld != world->m_worldNP.get()) {
                return RagdollPlace::OtherWorld;
            }
            RE::hknpBodyId body;
            first->GetBodyId(body);
            return world->IsBodyAdded(body) ? RagdollPlace::InWorld : RagdollPlace::Missing;
        }

        const RE::EquippedItem* EquippedWeapon(RE::Actor& actor)
        {
            auto* process = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
            if (!process) {
                return nullptr;
            }
            for (const auto& equipped : process->equippedItems) {
                if (equipped.item.object && equipped.item.object->As<RE::TESObjectWEAP>()) {
                    return &equipped;
                }
            }
            return nullptr;
        }

        const RE::EquippedItem* EquippedGun(RE::Actor& actor)
        {
            auto* process = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
            if (!process) {
                return nullptr;
            }
            std::optional<std::uint32_t> index;
            {
                const std::lock_guard lock(playbackMutex);
                if (const auto found = fireIndices.find(actor.GetFormID()); found != fireIndices.end()) {
                    index = found->second;
                }
            }
            const RE::EquippedItem* first{};
            for (const auto& equipped : process->equippedItems) {
                const auto* weapon = equipped.item.object ? equipped.item.object->As<RE::TESObjectWEAP>() : nullptr;
                if (!weapon || !(weapon->IsGunWeapon() || weapon->weaponData.type == RE::WEAPON_TYPE::kGrenade)) {
                    continue;
                }
                if (index && equipped.equipIndex.index == *index) {
                    return &equipped;
                }
                first = first ? first : &equipped;
            }
            return first;
        }

        // Actor::GetFireNode caches TESObjectWEAP::GetFireNode(race weapon bone): a "ProjectileNode" (or "##ProjectileNode") under
        // the equip slot's node, which a weapon model brings. An embedded creature gun has no model there, so the node stays null
        // and Projectile::SetOriginAndDirection launches from the actor's feet; FNV fires from the NNAM node itself.
        // The per-weapon data outlives a 3D reload (cell change, Disable/Enable, race swap), so a preset bone of the old 3D would
        // stay cached. The bridge keeps a reference to every node it wrote (never freed while cached) and finds it again once the
        // actor's 3D root changes. Key: actor id << 32 | equip index.
        struct PresetNode
        {
            const void* data{};
            const void* root{};
            RE::NiPointer<RE::NiAVObject> node;
        };
        std::mutex presetNodeMutex;
        std::unordered_map<std::uint64_t, PresetNode> presetNodes;

        RE::NiAVObject* PresetFireNode(RE::Actor& actor, const RE::EquippedItem& gun)
        {
            auto* data = static_cast<RE::EquippedWeaponData*>(gun.data.get());
            const auto* race = actor.GetVisualsRace();
            auto* root = actor.Get3D();
            if (!data) {
                return nullptr;
            }
            const auto key = (static_cast<std::uint64_t>(actor.GetFormID()) << 32) | gun.equipIndex.index;
            const std::lock_guard lock(presetNodeMutex);
            if (const auto found = presetNodes.find(key); found != presetNodes.end() && data->fireNode == found->second.node.get()) {
                if (found->second.data == data && found->second.root != root) {
                    spdlog::info("AnimationBridge: {:08X}: fire node '{}' belongs to the previous 3D; finding it again", actor.GetFormID(), found->second.node->name.c_str());
                    data->fireNode = nullptr;
                }
            }
            if (data->fireNode || !race || !root || gun.equipIndex.index >= race->equipSlotArray.size()) {
                return data->fireNode;
            }
            auto* bone = root->GetObjectByName(race->equipSlotArray[gun.equipIndex.index].equipSlotNode);
            if (bone && !bone->GetObjectByName("ProjectileNode") && !bone->GetObjectByName("##ProjectileNode")) {
                data->fireNode = bone;
                presetNodes[key] = { data, root, RE::NiPointer<RE::NiAVObject>(bone) };
            }
            return data->fireNode;
        }

        // The converter wraps FNV/FO3 guns in "LegacyWeaponBasis", turning the barrel from FNV's +X to +Y for FO4's human
        // WEAPON node. A bridged FNV/FO3 creature keeps FNV's own Weapon bone, which holds guns barrel +X and melee blade +Y
        // in one frame, so the basis points its guns straight up. Undone on its held weapons only; humans keep the basis.
        void UnrotateLegacyGuns(RE::Actor& actor, RE::NiAVObject& root)
        {
            const auto* race = actor.GetVisualsRace();
            if (!race) {
                return;
            }
            for (const auto& slot : race->equipSlotArray) {
                if (slot.equipSlotNode.empty()) {
                    continue;
                }
                auto* bone = root.GetObjectByName(slot.equipSlotNode);
                auto* basis = bone ? bone->GetObjectByName("LegacyWeaponBasis") : nullptr;
                if (basis) {
                    basis->local.rotate.MakeIdentity();
                }
            }
        }

        // Per gun (actor id << 32 | equip index): the fire node's actor-space offset, refreshed by the posing task for
        // GunFireLocation (combat threads).
        std::mutex fireOffsetMutex;
        std::unordered_map<std::uint64_t, RE::NiPoint3> fireOffsets;

        void UpdateFireOffsets(RE::Actor& actor)
        {
            auto* process = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
            if (!process) {
                return;
            }
            const float heading = actor.GetHeading();
            const auto position = actor.GetPosition();
            for (const auto& equipped : process->equippedItems) {
                const auto* weapon = equipped.item.object ? equipped.item.object->As<RE::TESObjectWEAP>() : nullptr;
                if (!weapon || !weapon->IsGunWeapon()) {
                    continue;
                }
                if (const auto* node = PresetFireNode(actor, equipped)) {
                    const auto d = node->world.translate - position;
                    const RE::NiPoint3 local{ d.x * std::cos(heading) - d.y * std::sin(heading), d.x * std::sin(heading) + d.y * std::cos(heading), d.z };
                    const std::lock_guard lock(fireOffsetMutex);
                    fireOffsets[(static_cast<std::uint64_t>(actor.GetFormID()) << 32) | equipped.equipIndex.index] = local;
                }
            }
        }

        enum class GunQuery { Asked, Allowed, Aimed };
        std::mutex gunQueryMutex;
        std::unordered_map<std::uint64_t, std::array<int, 3>> gunQueries;

        void CountGunQuery(RE::TESFormID actor, std::uint32_t index, GunQuery query)
        {
            const std::lock_guard lock(gunQueryMutex);
            auto& counts = gunQueries[(static_cast<std::uint64_t>(actor) << 32) | index];
            ++counts[static_cast<std::size_t>(query)];
            if (query == GunQuery::Allowed) {
                ++counts[static_cast<std::size_t>(GunQuery::Asked)];
            }
        }

        std::array<int, 3> TakeGunQueries(RE::TESFormID actor, std::uint32_t index)
        {
            const std::lock_guard lock(gunQueryMutex);
            return std::exchange(gunQueries[(static_cast<std::uint64_t>(actor) << 32) | index], {});
        }

        void StopGunSounds(RE::Actor& actor)
        {
            auto* process = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
            if (!process) {
                return;
            }
            using Stop = void (*)(RE::EquippedWeaponData*);
            static REL::Relocation<Stop> stop{ ids::StopLoopingFireSounds };
            for (const auto& equipped : process->equippedItems) {
                const auto* weapon = equipped.item.object ? equipped.item.object->As<RE::TESObjectWEAP>() : nullptr;
                if (weapon && weapon->IsGunWeapon() && equipped.data) {
                    stop(static_cast<RE::EquippedWeaponData*>(equipped.data.get()));
                }
            }
        }

        // Logs every named node and shape under the held weapon nodes (actor space, heading undone) at an actor's
        // first shots and 1 s after each; "culled" = app-culled.
        std::mutex gunNodeLogMutex;
        std::unordered_map<RE::TESFormID, std::pair<int, std::chrono::steady_clock::time_point>> gunNodeLogs;  // shots logged, follow-up due

        void LogGunNodes(RE::Actor& actor, std::string_view when)
        {
            auto* root = actor.Get3D();
            const auto* race = actor.GetVisualsRace();
            if (!root || !race) {
                return;
            }
            const float heading = actor.GetHeading();
            const auto position = actor.GetPosition();
            std::unordered_set<const RE::NiAVObject*> seen;
            std::string out;
            int count{};
            for (const auto& slot : race->equipSlotArray) {
                auto* bone = slot.equipSlotNode.empty() ? nullptr : root->GetObjectByName(slot.equipSlotNode);
                if (!bone || !seen.insert(bone).second) {
                    continue;
                }
                RE::BSVisit::TraverseScenegraphObjects(bone, [&](RE::NiAVObject* object) {
                    if (!object->name.empty() && count++ < 60) {
                        const auto d = object->world.translate - position;
                        out += std::format(" | '{}' < '{}' ({:.0f}, {:.0f}, {:.0f}){}", object->name.c_str(), object->parent ? object->parent->name.c_str() : "",
                            d.x * std::cos(heading) - d.y * std::sin(heading), d.x * std::sin(heading) + d.y * std::cos(heading), d.z,
                            object->GetAppCulled() ? " culled" : "");
                    }
                    return RE::BSVisitControl::kContinue;
                });
            }
            // Bound "##" gun-part bones with extra copies elsewhere in the 3D: the posing task places each copy at its bone.
            {
                const std::lock_guard lock(playbackMutex);
                if (const auto found = actors.find(actor.GetFormID()); found != actors.end()) {
                    for (const auto& bone : found->second.bones) {
                        if (!bone.name.starts_with("##")) {
                            continue;
                        }
                        for (const auto& mirror : bone.mirrors) {
                            std::string chain;
                            int depth{};
                            for (const auto* parent = mirror->parent; parent && depth < 5; parent = parent->parent, ++depth) {
                                chain += std::format(" < '{}'", parent->name.c_str());
                            }
                            const auto d = mirror->world.translate - position;
                            out += std::format(" | mirror of '{}'{} ({:.0f}, {:.0f}, {:.0f}){}", bone.name, chain,
                                d.x * std::cos(heading) - d.y * std::sin(heading), d.x * std::sin(heading) + d.y * std::cos(heading), d.z,
                                mirror->GetAppCulled() ? " culled" : "");
                        }
                    }
                }
            }
            spdlog::info("AnimationBridge: {:08X}: gun nodes {} ({} named):{}", actor.GetFormID(), when, count, out);
        }

        void FollowUpGunNodes(RE::Actor& actor)
        {
            {
                const std::lock_guard lock(gunNodeLogMutex);
                const auto found = gunNodeLogs.find(actor.GetFormID());
                if (found == gunNodeLogs.end() || found->second.second == std::chrono::steady_clock::time_point{} ||
                    std::chrono::steady_clock::now() < found->second.second) {
                    return;
                }
                found->second.second = {};
            }
            LogGunNodes(actor, "1 s after the shot");
        }

        void FireGun(RE::Actor& actor)
        {
            bool logNodes{};
            {
                const std::lock_guard lock(gunNodeLogMutex);
                auto& [logged, due] = gunNodeLogs[actor.GetFormID()];
                if (logged < 3) {
                    ++logged;
                    due = std::chrono::steady_clock::now() + std::chrono::seconds(1);
                    logNodes = true;
                }
            }
            if (logNodes) {
                LogGunNodes(actor, "before the shot");
            }
            if (const auto* gun = EquippedGun(actor)) {
                const auto* node = PresetFireNode(actor, *gun);
                using Fire = void (*)(const RE::BGSObjectInstance&, RE::TESObjectREFR*, std::uint32_t, RE::TESAmmo*, RE::AlchemyItem*);
                static REL::Relocation<Fire> fire{ RE::ID::TESObjectWEAP::Fire };
                fire(gun->item, &actor, gun->equipIndex.index, nullptr, nullptr);
                static std::array<std::atomic<int>, 4> shots;
                const auto index = std::min<std::uint32_t>(gun->equipIndex.index, 3);
                if (const int shot = ++shots[index]; shot <= 10 || shot % 100 == 0) {
                    const auto target = actor.currentCombatTarget.get();
                    const auto from = node ? node->world.translate - actor.GetPosition() : RE::NiPoint3{};
                    spdlog::info("AnimationBridge: {:08X}: fired {:08X} (shot #{} of equip index {}) at {:08X} from '{}' ({:.0f}, {:.0f}, {:.0f}) off the actor",
                        actor.GetFormID(), gun->item.object->GetFormID(), shot, gun->equipIndex.index, target ? target->GetFormID() : 0,
                        node ? node->name.c_str() : "actor origin", from.x, from.y, from.z);
                }
            }
        }

        // FLY_STATE (ActorState +0x08 bits 14-16): 0 none, 1 takeoff, 2 cruising, 3 hovering, 4 landing, 5 perching; GetIsFlying
        // (OG 0x4D3FD0) counts 1-4.
        bool Flying(const RE::Actor& actor)
        {
            return actor.flyState != 0 && actor.flyState != 5;
        }

        std::string TargetDistance(RE::Actor& actor)
        {
            const auto target = actor.currentCombatTarget.get();
            if (!target || target.get() == &actor) {
                return "none";
            }
            const auto to = target->GetPosition() - actor.GetPosition();
            return std::format("{:.0f} u", std::hypot(to.x, to.y));
        }

        // No hit within depth, water or a detached cell gives none. The hit fraction is read off Pick's result, never GetHitFraction (it faults).
        std::optional<float> HeightAboveGround(RE::Actor& actor, float depth)
        {
            auto* cell = actor.parentCell;
            if (!cell || !cell->IsAttached() || !cell->GetbhkWorld()) {
                return std::nullopt;
            }
            const auto position = actor.GetPosition();
            // A heightfield is one-sided: a ray from under the feet of an actor on the terrain passes through it (grounded
            // dragons read 3151 u). The layers below leave out the actor's own capsule.
            constexpr float lift = 100;
            const RE::NiPoint3 start{ position.x, position.y, position.z + lift };
            const RE::NiPoint3 end{ position.x, position.y, position.z - depth };
            RE::bhkPickData pick;
            pick.SetStartEnd(start, end);
            pick.allowFailedPicks = false;
            pick.customCollideLayers = (1ULL << std::to_underlying(RE::COL_LAYER::kStatic)) |
                                       (1ULL << std::to_underlying(RE::COL_LAYER::kAnimStatic)) |
                                       (1ULL << std::to_underlying(RE::COL_LAYER::kTerrain)) |
                                       (1ULL << std::to_underlying(RE::COL_LAYER::kGround));
            (void)cell->Pick(pick);
            const float length = pick.castQuery.m_ray.m_direction.w;
            if (pick.pickFailed || !pick.result.hitResult.val() || !std::isfinite(length) || length <= 0) {
                return std::nullopt;
            }
            const float fraction = pick.result.fraction.val() / length;
            if (!std::isfinite(fraction) || fraction < 0 || fraction > 1) {
                return std::nullopt;
            }
            return std::max(0.0F, (lift + depth) * fraction - lift);
        }

        anim::Style StyleFor(RE::Actor& actor, const Profile& profile)
        {
            anim::Style style;
            const auto* gun = EquippedGun(actor);
            const auto* equipped = gun ? gun : EquippedWeapon(actor);
            const auto* weapon = equipped ? equipped->item.object->As<RE::TESObjectWEAP>() : nullptr;
            // Nothing equipped is fists: with no set preferred an unarmed creature would swing 2hm sword clips.
            style.sets = anim::SetsForWeapon(weapon ? static_cast<std::uint32_t>(weapon->weaponData.type.get()) : 0);
            if (gun) {
                // FNV splits guns FO4 merges. The converter's animation keyword names the source type; without one, 2hl launchers
                // (explosive projectile) and 2hh/2ha automatics come first.
                std::string_view keyed;
                static_cast<const RE::BGSKeywordForm*>(weapon)->ForEachKeyword([&](RE::BGSKeyword* keyword) {
                    const char* name = keyword->formEditorID.c_str();
                    keyed = anim::SetForLegacyGunKeyword(name ? name : "");
                    return keyed.empty() ? RE::BSContainer::ForEachResult::kContinue : RE::BSContainer::ForEachResult::kStop;
                });
                const auto* ranged = weapon->weaponData.rangedData;
                const auto* projectile = ranged && ranged->overrideProjectile ? ranged->overrideProjectile
                    : weapon->weaponData.ammo ? weapon->weaponData.ammo->data.projectile : nullptr;
                const bool launcher = projectile && (projectile->data.flags & 0x2) != 0;  // BGSProjectile kExplosion
                const bool automatic = weapon->weaponData.flags.any(RE::WEAPON_FLAGS::kAutomatic);
                const auto preferred = !keyed.empty() ? std::vector<std::string>{ std::string(keyed) }
                    : launcher                        ? std::vector<std::string>{ "2hl" }
                    : automatic                       ? std::vector<std::string>{ "2hh", "2ha" }
                                                      : std::vector<std::string>{};
                std::ranges::stable_partition(style.sets, [&](const std::string& set) { return std::ranges::find(preferred, set) != preferred.end(); });
            }
            // Feet to feet: otherwise a rifle mutant picks Attack3Up a third of the time and shoots at the sky at level targets.
            if (const auto target = actor.currentCombatTarget.get(); target && target.get() != &actor) {
                const auto to = target->GetPosition() - actor.GetPosition();
                style.aimPitch = std::atan2(to.z, std::max(1.0F, std::hypot(to.x, to.y)));
            }
            if (actor.IsSwimming()) {
                style.variant = "swim";
                style.sets.insert(style.sets.begin(), "swimmt");
            } else if (profile.flies && (!profile.walks || (Flying(actor) && actor.flyState != 1))) {
                // A walking flyer's takeoff (fly state 1) keeps its ground clips under the takeoff clip until FlightCruising.
                style.variant = "fly";
            } else if (auto* values = RE::ActorValue::GetSingleton()) {
                const bool left = values->leftMobiltyCondition && actor.GetActorValue(*values->leftMobiltyCondition) <= 0;
                const bool right = values->rightMobilityCondition && actor.GetActorValue(*values->rightMobilityCondition) <= 0;
                if (left || right) {
                    style.variant = "hurt";
                }
            }
            return style;
        }

        // A gun holder melees only with a clip of its gun's sets or its own mt/default ones, as FNV played only the weapon type's
        // clips: the any-set fallback would swing 2hm sword and 1gt throw clips one-handed with the rifle.
        bool GunMeleeWithoutClip(RE::Actor& actor, const Profile& profile, Role role)
        {
            return (role == Role::Attack || role == Role::PowerAttack) && EquippedGun(actor) && profile.clips->Styled(role, StyleFor(actor, profile)).empty();
        }

        std::size_t NamedNodes(RE::NiAVObject* root)
        {
            std::size_t count{};
            RE::BSVisit::TraverseScenegraphObjects(root, [&](RE::NiAVObject* object) {
                count += !object->name.empty();
                return RE::BSVisitControl::kContinue;
            });
            return count;
        }

        // Debug aid for the 1.11.240 AttachToParent crash on a freed 'Weapon' bone. Logs what the bone tree holds for each
        // moved, sole-owned (freed when Bind drops it) or unmatched bone around a "skeleton changed" re-bind.
        void LogBoneTree(const ActorPlayback& state, RE::TESFormID id, const char* tag)
        {
            RE::BSFlattenedBoneTree* tree{};
            RE::BSVisit::TraverseScenegraphObjects(state.root.get(), [&](RE::NiAVObject* object) {
                tree = netimmerse_cast<RE::BSFlattenedBoneTree*>(object);
                return tree ? RE::BSVisitControl::kStop : RE::BSVisitControl::kContinue;
            });
            const auto entry = [&](const std::string& name) -> std::string {
                if (!tree) {
                    return "no tree";
                }
                const bool mapped = tree->boneMap.find(RE::BSFixedString(name)) != tree->boneMap.end();
                for (std::int32_t i = 0; i < tree->boneCount; ++i) {
                    const auto& bone = tree->bone[i];
                    if (_stricmp(bone.name.c_str(), name.c_str()) == 0) {
                        auto* node = bone.node.get();
                        return std::format("entry {} node {} rc {} parent {} deferred {} mapped {}", i, static_cast<const void*>(node), node ? node->refCount : 0,
                            static_cast<const void*>(node ? node->parent : nullptr), bone.deferredAttach, mapped);
                    }
                }
                return std::format("no entry, mapped {}", mapped);
            };
            std::string out;
            std::unordered_set<std::string> bound;
            for (const auto& bone : state.bones) {
                bound.insert(Lower(bone.name));
                auto* node = bone.node.get();
                const bool moved = node->parent != bone.parent;
                if (!moved && node->refCount > 1) {
                    continue;
                }
                out += std::format(" | '{}' {} rc {} parent {} -> {} '{}' mirrors {}; {}", bone.name, static_cast<const void*>(node), node->refCount,
                    static_cast<const void*>(bone.parent), static_cast<const void*>(node->parent), node->parent ? node->parent->name.c_str() : "",
                    bone.mirrors.size(), entry(bone.name));
            }
            for (const auto& name : state.profile->bones) {
                if (!bound.contains(Lower(name))) {
                    out += std::format(" | unbound '{}'; {}", name, entry(name));
                }
            }
            spdlog::info("AnimationBridge: {:08X}: bone tree {} ({} bound, tree {} of {} bones):{}", id, tag, state.bones.size(), tree ? tree->boneCount : 0,
                tree ? tree->boneCountExpanded : 0, out);
        }

        void Bind(ActorPlayback& state)
        {
            state.bones.clear();
            state.propertyNodes.clear();
            state.head.reset();
            state.lookChain.clear();
            state.lookWeights.clear();
            // The engine folds skeleton nodes without collision, controllers or extra data into a BSFlattenedBoneTree
            // (BSFlattenedBoneTree::ConvertNodeTree); looking a bone up by name creates its node, parented on the next update.
            for (const auto& bone : state.profile->bones) {
                state.root->GetObjectByName(RE::BSFixedString(bone));
            }
            RE::NiUpdateData materialize;
            state.root->Update(materialize);
            // Engine node names are BSFixedStrings: case-insensitive, spelled as first interned anywhere in the game.
            std::unordered_map<std::string, std::vector<RE::NiAVObject*>> nodes;
            RE::BSVisit::TraverseScenegraphObjects(state.root.get(), [&](RE::NiAVObject* object) {
                if (!object->name.empty()) {
                    nodes[Lower(object->name.c_str())].push_back(object);
                }
                return RE::BSVisitControl::kContinue;
            });
            std::unordered_set<std::string> names;
            for (const auto& bone : state.profile->bones) {
                names.insert(Lower(bone));
            }
            // A converted body may carry its own detached copy of each skin bone; the copy linked into the
            // bone hierarchy is posed and the others are placed at its world transform.
            const auto linked = [&](RE::NiAVObject* node) {
                for (auto* parent = node->parent; parent; parent = parent->parent) {
                    if (names.contains(Lower(parent->name.c_str()))) {
                        return true;
                    }
                }
                if (auto* group = node->IsNode()) {
                    for (const auto& child : group->children) {
                        if (child && names.contains(Lower(child->name.c_str()))) {
                            return true;
                        }
                    }
                }
                return false;
            };
            const auto depth = [](const RE::NiAVObject* node) {
                int value{};
                for (; node; node = node->parent) {
                    ++value;
                }
                return value;
            };
            const auto under = [](const RE::NiAVObject* node, const char* name) {
                for (const auto* parent = node->parent; parent; parent = parent->parent) {
                    if (_stricmp(parent->name.c_str(), name) == 0) {
                        return true;
                    }
                }
                return false;
            };
            // A converted gun's parts can also sit in display clones (B21_Holsters hangs carried guns on the back). Mirroring
            // those would pull the clones' bolt, clip and trigger to the held gun every frame. Only the
            // held copy (under the race's "Weapon" node) is posed; other gun copies are left to their owner.
            const auto foreignGunCopy = [&](const RE::NiAVObject* node) { return under(node, "LegacyWeaponBasis") && !under(node, "Weapon"); };
            std::vector<std::string> unmatched;
            const auto findNode = [&](const std::string& name) {
                for (const auto& spelling : anim::NodeSpellings(name)) {
                    if (const auto found = nodes.find(Lower(spelling)); found != nodes.end()) {
                        return found;
                    }
                }
                return nodes.end();
            };
            for (const auto& name : state.profile->bones) {
                const auto found = findNode(name);
                if (found == nodes.end()) {
                    unmatched.push_back(name);
                    continue;
                }
                auto candidates = found->second;
                std::erase_if(candidates, foreignGunCopy);
                if (candidates.empty()) {
                    unmatched.push_back(name);
                    continue;
                }
                const auto primary = std::find_if(candidates.begin(), candidates.end(), linked);
                auto* node = primary == candidates.end() ? candidates.front() : *primary;
                std::erase(candidates, node);
                std::vector<RE::NiPointer<RE::NiAVObject>> mirrors(candidates.begin(), candidates.end());
                state.bones.push_back({ name, RE::NiPointer<RE::NiAVObject>(node), node->parent, ToPose(node->local), std::move(mirrors) });
            }
            if (state.bones.empty() || state.bones.size() * 2 < state.profile->bones.size()) {
                const auto* group = state.root->IsNode();
                std::string missing;
                for (std::size_t index = 0; index < std::min<std::size_t>(15, unmatched.size()); ++index) {
                    missing += (index ? ", " : "") + unmatched[index];
                }
                throw std::runtime_error(std::format("skeleton matches only {} of {} clip bones; root '{}' ({}, {} children, {} named nodes); "
                    "unmatched: {}", state.bones.size(), state.profile->bones.size(), state.root->name.c_str(),
                    state.root->GetRTTI() ? state.root->GetRTTI()->GetName() : "?", group ? group->children.size() : 0, nodes.size(), missing));
            }
            std::stable_sort(state.bones.begin(), state.bones.end(),
                [&](const BoundBone& left, const BoundBone& right) { return depth(left.node.get()) < depth(right.node.get()); });
            state.pelvis = std::min<std::size_t>(1, state.bones.size() - 1);
            for (std::size_t index = 0; index < state.bones.size(); ++index) {
                if (state.bones[index].name == state.profile->headBone) {
                    state.head = index;
                }
                if (Lower(state.bones[index].name).find("pelvis") != std::string::npos) {
                    state.pelvis = index;
                }
            }
            for (const auto& look : state.profile->lookAt) {
                for (std::size_t index = 0; index < state.bones.size(); ++index) {
                    if (_stricmp(state.bones[index].name.c_str(), look.bone.c_str()) == 0) {
                        state.lookChain.emplace_back(index, &look);
                        state.lookWeights.push_back(0);
                    }
                }
            }
            state.partialNodes = unmatched.empty() ? 0 : NamedNodes(state.root.get());
            for (const auto& name : state.profile->propertyNodes) {
                if (const auto found = findNode(name); found != nodes.end()) {
                    state.propertyNodes.emplace(name, RE::NiPointer<RE::NiAVObject>(found->second.front()));
                }
            }
            const auto hasBody = [](const BoundBone& bone) { return bone.node->collisionObject.get() != nullptr; };
            const auto bodies = std::ranges::count_if(state.bones, hasBody);
            // Bones are sorted by depth, so the first one with a body is the ragdoll root (FNV/FO3 'Bip01 NonAccum', Skyrim COM).
            const auto rootBody = std::ranges::find_if(state.bones, hasBody);
            spdlog::info("AnimationBridge: Bound {} ({}): {} of {} clip bones ({} carry a ragdoll body, root body on '{}', pelvis '{}'), {} controller nodes",
                state.profile->name, state.root->name.c_str(), state.bones.size(), state.profile->bones.size(), bodies,
                rootBody == state.bones.end() ? "" : rootBody->name, state.bones.empty() ? "" : state.bones[state.pelvis].name,
                state.propertyNodes.size());
        }

        void EnterDead(ActorPlayback& state, RE::TESFormID id, const char* why)
        {
            state.phase = Phase::Dead;
            state.phaseTime = 0;
            state.ragdollSamples = 0;
            state.deadPelvis = state.bones.empty() ? RE::NiPoint3{} : state.bones[state.pelvis].node->world.translate;
            spdlog::info("AnimationBridge: {:08X}: dead, ragdoll owns the bones ({}); pelvis at ({:.0f}, {:.0f}, {:.0f})", id, why, state.deadPelvis.x,
                state.deadPelvis.y, state.deadPelvis.z);
        }

        void LogRagdoll(ActorPlayback& state, RE::TESFormID id, std::vector<Effect>& effects)
        {
            static constexpr std::array<float, 3> at{ 0.1F, 0.5F, 2.0F };
            if (state.bones.empty() || state.ragdollSamples >= static_cast<int>(at.size()) || state.phaseTime < at[state.ragdollSamples]) {
                return;
            }
            const auto pelvis = state.bones[state.pelvis].node->world.translate;
            spdlog::info("AnimationBridge: {:08X}: ragdoll +{:.1f}s: pelvis moved {:.1f} (z {:.0f} -> {:.0f})", id, state.phaseTime, pelvis.GetDistance(state.deadPelvis),
                state.deadPelvis.z, pelvis.z);
            if (state.ragdollSamples == 0) {
                effects.push_back({ Effect::Kind::LogBodies, "after death" });
            }
            ++state.ragdollSamples;
        }

        // A severed limb is re-parented or detached (BSDismember clones bones); re-bind when any posed bone moved.
        bool BonesChanged(const ActorPlayback& state)
        {
            return std::any_of(state.bones.begin(), state.bones.end(), [](const BoundBone& bone) { return bone.node->parent != bone.parent; });
        }

        // A bone knocked off a bound bone that is still in the skeleton was swept, not severed (BipedAnim::RemovePart takes
        // every child of a held weapon's parent; see RemovePart below): it goes back on, unless the actor is dismembered.
        std::size_t RestoreSweptBones(ActorPlayback& state, const RE::Actor& actor)
        {
            if (actor.extraList && actor.extraList->HasType(RE::EXTRA_DATA_TYPE::kDismemberedLimbs)) {
                return 0;
            }
            std::size_t restored{};
            for (auto& bone : state.bones) {
                if (bone.node->parent || !bone.parent) {
                    continue;
                }
                // bone.parent is raw: only a bound (so alive) bone still attached to the skeleton takes the child back.
                const auto owner = std::ranges::find_if(state.bones, [&](const BoundBone& other) { return other.node.get() == bone.parent; });
                if (owner != state.bones.end() && owner->node->parent) {
                    const_cast<RE::NiNode*>(bone.parent)->AttachChild(bone.node.get(), true);
                    ++restored;
                }
            }
            return restored;
        }

        void ApplyProperty(RE::NiAVObject* node, const kf::PropertyTrack& track, const kf::Value<3>& value)
        {
            using Kind = kf::PropertyTrack::Kind;
            if (track.kind == Kind::Visibility || track.kind == Kind::Emitter) {
                // shortcut: emitters are switched by culling their particle-system node; birth rate is not replayed.
                node->SetAppCulled(value[0] < 0.5F);
                return;
            }
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* geometry) {
                auto* shader = static_cast<RE::BSShaderProperty*>(geometry->properties[1].get());
                if (!shader) {
                    return RE::BSVisitControl::kContinue;
                }
                switch (track.kind) {
                case Kind::Alpha:
                    shader->alpha = value[0];
                    break;
                case Kind::EmissiveColor:
                case Kind::EmittanceMult:
                    if (auto* lighting = netimmerse_cast<RE::BSLightingShaderProperty*>(shader)) {
                        if (track.kind == Kind::EmittanceMult) {
                            lighting->emitColorScale = value[0];
                        } else if (lighting->emitColor) {
                            lighting->emitColor->r = value[0];
                            lighting->emitColor->g = value[1];
                            lighting->emitColor->b = value[2];
                        }
                    }
                    break;
                default:
                    // shortcut: UV transforms write the shared material, so every user of it scrolls; clone it if that shows.
                    if (auto* material = shader->material) {
                        auto& offset = material->texCoordOffset[0];
                        auto& scale = material->texCoordScale[0];
                        switch (track.kind) {
                        case Kind::TranslateU:
                            offset.x = value[0];
                            break;
                        case Kind::TranslateV:
                            offset.y = value[0];
                            break;
                        case Kind::ScaleU:
                            scale.x = value[0];
                            break;
                        case Kind::ScaleV:
                            scale.y = value[0];
                            break;
                        default:
                            break;  // FO4 materials have no UV rotation
                        }
                    }
                    break;
                }
                return RE::BSVisitControl::kContinue;
            });
        }

        RE::Actor* LookTarget(RE::Actor& actor)
        {
            if (auto target = actor.currentCombatTarget.get()) {
                return target.get();
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            return player && actor.GetPosition().GetDistance(player->GetPosition()) < 512 ? player : nullptr;
        }

        // Mouth openness (0..1) of the line the actor is saying, nullopt when it says none. As TESObjectREFR::TalkingSequenceUpdate:
        // the loudest phoneme of the line's lip file at the voice's playback position, else a steady flap.
        std::optional<float> MouthOpenness(RE::Actor& actor, ActorPlayback& state, float seconds, float length)
        {
            auto* process = actor.currentProcess;
            auto* high = process ? process->high : nullptr;
            if (!high || !high->soundHandle[0].IsPlaying()) {
                state.talkOpen = 0;
                state.talkOpening = true;
                return std::nullopt;
            }
            using GetLip = const RE::LipSynchAnim* (*)(RE::AIProcess*);
            using GetPhonemes = bool (*)(const RE::LipSynchAnim*, float, float*, std::uint32_t, std::uint32_t);
            using GetPosition = std::uint32_t (*)(const RE::BSSoundHandle*);
            static REL::Relocation<GetLip> getLip{ ids::GetLipAnim };
            static REL::Relocation<GetPhonemes> getPhonemes{ ids::GetPhonemesForTime };
            static REL::Relocation<GetPosition> getPosition{ ids::GetPlaybackPosition };
            std::array<float, 64> phonemes{};  // the engine's own buffer holds 44
            if (const auto* lip = getLip(process); lip && lip->numPhonemeTargets > 0 && lip->numPhonemeTargets <= phonemes.size()) {
                getPhonemes(lip, getPosition(&high->soundHandle[0]) * 0.001F, phonemes.data(), lip->numPhonemeTargets, 0);
                return std::clamp(*std::max_element(phonemes.begin(), phonemes.begin() + lip->numPhonemeTargets), 0.0F, 1.0F);
            }
            state.talkOpen = anim::TalkFlap(state.talkOpen, seconds, length, state.talkOpening);
            return state.talkOpen;
        }

        void PublishGraph(RE::TESFormID id, const GraphState& state)
        {
            const std::unique_lock lock(graphMutex);
            auto& published = graphStates[id];
            const bool sprinting = published.sprinting;
            published = state;
            published.sprinting = sprinting;
        }

        void SlotSound(const Profile& profile, std::string_view slot, std::vector<Effect>& effects)
        {
            const auto found = profile.slots.find(Lower(std::string(slot)));
            if (found == profile.slots.end()) {
                return;
            }
            static thread_local std::minstd_rand random{ std::random_device{}() };
            const auto& sounds = found->second;
            effects.push_back({ Effect::Kind::Sound, {}, {}, sounds[std::uniform_int_distribution<std::size_t>(0, sounds.size() - 1)(random)] });
        }

        void StateSounds(RE::Actor& actor, const Profile& profile, const anim::Animator& animator, ActorPlayback& state, float seconds,
            std::vector<Effect>& effects)
        {
            if (profile.slots.empty()) {
                return;
            }
            const bool dead = actor.IsDead(false);
            if (dead != state.soundDead) {
                state.soundDead = dead;
                if (dead) {
                    SlotSound(profile, "Death", effects);
                }
            }
            const auto* clip = animator.ActionRole() ? animator.ActionClip() : nullptr;
            if (clip != state.soundClip) {
                state.soundClip = clip;
                const auto slot = clip ? anim::RoleSoundSlot(*animator.ActionRole()) : std::nullopt;
                // A clip that keys its own vocal (Enum: Attack, Sound: ...) already plays it.
                const bool keyed = slot && std::ranges::any_of(clip->events, [&](const kf::Event& event) {
                    return std::ranges::any_of(anim::ParseCues(event.text), [&](const anim::Cue& cue) {
                        return (cue.kind == anim::Cue::Kind::Slot && Lower(cue.value) == Lower(std::string(*slot))) ||
                            (cue.kind == anim::Cue::Kind::Sound && *slot == "Attack");
                    });
                });
                if (slot && *slot != "Death" && !keyed) {
                    SlotSound(profile, *slot, effects);
                }
            }
            const bool combat = !dead && actor.IsInCombat();
            if (combat && !state.soundCombat) {
                SlotSound(profile, "Aware", effects);
            }
            state.soundCombat = combat;
            static thread_local std::minstd_rand random{ std::random_device{}() };
            if (dead || combat || clip) {
                return;
            }
            if (state.idleSound < 0) {
                state.idleSound = std::uniform_real_distribution<float>(5, 30)(random);
            } else if ((state.idleSound -= seconds) <= 0) {
                SlotSound(profile, "Idle", effects);
                state.idleSound = std::uniform_real_distribution<float>(10, 30)(random);
            }
        }

        void CueEffects(RE::Actor& actor, const Profile& profile, const anim::Animator& animator, const std::vector<anim::Cue>& cues,
            std::vector<Effect>& effects)
        {
            const auto* action = animator.ActionRole() ? animator.ActionClip() : nullptr;
            const bool clipFires = action && std::any_of(action->events.begin(), action->events.end(), [](const kf::Event& event) {
                return std::ranges::any_of(anim::ParseCues(event.text), [](const anim::Cue& cue) { return cue.kind == anim::Cue::Kind::Fire; });
            });
            const bool gun = EquippedGun(actor) != nullptr;
            const auto sound = [&](const auto& map, const std::string& key) {
                if (const auto found = map.find(Lower(key)); found != map.end()) {
                    effects.push_back({ Effect::Kind::Sound, {}, {}, found->second });
                }
            };
            using Kind = anim::Cue::Kind;
            for (const auto& cue : cues) {
                switch (cue.kind) {
                case Kind::Hit:
                    // Robots and turrets shoot on Fire keys; a gun-carrying clip without one shoots on its Hit key.
                    if (gun && !clipFires) {
                        effects.push_back({ Effect::Kind::Fire });
                    } else if (!gun) {
                        effects.push_back({ Effect::Kind::Event, "weaponSwing" });
                        effects.push_back({ Effect::Kind::Event, "HitFrame" });
                    }
                    break;
                case Kind::Fire:
                case Kind::Release:
                    if (gun) {
                        effects.push_back({ Effect::Kind::Fire });
                    }
                    break;
                case Kind::Sound:
                    sound(profile.sounds, cue.value);
                    break;
                case Kind::Slot:
                    SlotSound(profile, cue.value, effects);
                    break;
                case Kind::Foot:
                    effects.push_back({ Effect::Kind::Event, cue.value });
                    SlotSound(profile, anim::FootSoundSlot(cue.value), effects);
                    break;
                case Kind::Cast:
                    SlotSound(profile, "Cast", effects);
                    effects.push_back({ Effect::Kind::Event, cue.value == "Left" ? "MLh_SpellFire_Event"
                        : cue.value == "Right" ? "MRh_SpellFire_Event" : "Voice_SpellFire_Event" });
                    break;
                case Kind::CameraShake:
                    effects.push_back({ Effect::Kind::Event, "CameraShake", cue.value });
                    break;
                case Kind::DeathStop:
                    effects.push_back({ Effect::Kind::Event, "DeathStop" });
                    break;
                default:
                    // Eject, Hold, Attach/Detach and prn: have no FO4 counterpart without a weapon graph; parsed, not replayed.
                    break;
                }
            }
        }

        // FO4 combat AI never chooses flight, so the bridge times takeoff and landing
        // (flight::Director) and swaps Actor::race to the Walks-only twin on the ground. The Flies race gets the flying-creature
        // combat controller, which holds ~2000 u standoff and never reaches melee. The race pointer is
        // written directly: SetRace reloads the 3D and resets combat.
        void Direct(RE::Actor& actor, const Profile& profile, ActorPlayback& state, float seconds)
        {
            const auto id = actor.GetFormID();
            const auto action = state.animator->ActionRole();
            const bool takingOff = action == Role::Takeoff;
            const bool airborne = actor.flyState != 0;
            auto pending = requests.find(id);
            // An order waits for the playing action: a takeoff cutting a breath at its inhale/exhale start drops the cast cue.
            if (!action && pending == requests.end()) {
                const auto* values = RE::ActorValue::GetSingleton();
                const float max = values && values->health ? actor.GetPermanentActorValue(*values->health) : 0;
                const float health = max > 0 ? actor.GetActorValue(*values->health) / max : 1;
                // Actor::CanFly (OG 0xD71C70) on the flying race; its actor value is health. Its graph variable Injured is false
                // without a graph. Driving a flight that CanFly refuses hung the game.
                const auto* flying = profile.flyingRace ? profile.flyingRace : actor.race;
                const bool canFly = flying && (flying->data.flags & 0x80) && actor.allowFlying && !actor.flightBlocked && health > 0;
                const bool indoors = actor.parentCell && actor.parentCell->IsInterior();
                static thread_local std::minstd_rand random{ std::random_device{}() };
                const auto held = flightHolds.find(id);
                const auto hold = held != flightHolds.end() ? std::optional{ held->second } : std::nullopt;
                const auto order = state.director.Update(seconds, actor.IsInCombat(), airborne, canFly && !indoors, health,
                    std::uniform_real_distribution<float>(0, 1)(random), {}, hold);
                if (order != flight::Order::None) {
                    pending = requests.try_emplace(id, Request{ order == flight::Order::TakeOff ? Role::Takeoff : Role::Land }).first;
                    spdlog::info("AnimationBridge: {:08X}: flight director: {} (fly state {}, health {:.0f}%, in combat {}, hold {})", id,
                        order == flight::Order::TakeOff ? "take off" : "land", static_cast<std::uint32_t>(actor.flyState), health * 100,
                        actor.IsInCombat(), hold ? *hold ? "air" : "ground" : "none");
                }
            } else {
                state.director.Wait(seconds);
            }
            const bool wantsAir = airborne || takingOff || (pending != requests.end() && pending->second.role == Role::Takeoff);
            if (!profile.groundRace) {
                return;
            }
            if (auto* race = wantsAir ? profile.flyingRace : profile.groundRace; actor.race != race) {
                actor.race = race;
                spdlog::info("AnimationBridge: {:08X}: flight director: race -> {}", id, race->GetFormEditorID());
            }
        }

        // FO4's own landing (Actor::StopFlight, at the end of a PathingRequestFlyLand) brings a flyer to its spot first; the director's
        // Land has no such path. So a living flyer's Land sinks it in flight clips, starts the land clip near the ground, and sends
        // FlightLanded / FlightLandEnd (fly state 0, gravity, ground clips) only at touchdown.
        constexpr float descentGlide = 300;  // max horizontal u/s while descending without a goal
        constexpr float descentGoalGlide = 1500;  // max horizontal u/s toward a landing goal

        // Skyrim dragons come down to fight: the goal is on the line from the target to the flyer, a
        // few reaches out, so it lands facing the target within bite and breath range instead of wherever it was circling.
        // shortcut: no navmesh check; the goal is beside the target, who stands on walkable ground. Pick a navmesh point if
        // landings end up inside rocks or water.
        std::optional<RE::NiPoint3> LandingGoal(RE::Actor& actor, const Profile& profile)
        {
            const auto target = actor.IsInCombat() ? actor.currentCombatTarget.get() : RE::NiPointer<RE::Actor>();
            if (!target || target.get() == &actor || target->IsDead(false)) {
                return std::nullopt;
            }
            const auto from = target->GetPosition(), to = actor.GetPosition();
            const float planar = std::hypot(to.x - from.x, to.y - from.y);
            const float standoff = std::max(3 * profile.reach, 512.0F);
            if (planar <= standoff) {
                return RE::NiPoint3{ to.x, to.y, from.z };
            }
            return RE::NiPoint3{ from.x + (to.x - from.x) * standoff / planar, from.y + (to.y - from.y) * standoff / planar, from.z };
        }

        void Descend(RE::Actor& actor, const Profile& profile, ActorPlayback& state, float seconds, std::vector<Effect>& effects)
        {
            const auto id = actor.GetFormID();
            if (!state.descending) {
                if (profile.flies) {
                    // The playback state was reset (re-bind, resurrection) mid-descent: drop its sink.
                    const std::lock_guard lock(moveMutex);
                    descents.erase(id);
                }
                return;
            }
            const auto stop = [&] {
                state.descending = false;
                const std::lock_guard lock(moveMutex);
                descents.erase(id);
            };
            if (actor.IsDead(false) || state.phase != Phase::Alive) {
                stop();
                return;
            }
            auto& animator = *state.animator;
            state.descentTime += seconds;
            state.landLeft -= state.landClip ? seconds : 0;
            const auto height = HeightAboveGround(actor, 20000);
            const auto step = flight::Descent(height, Flying(actor), state.landClip, state.landLeft, state.descentTime);
            if (step.touchdown) {
                stop();
                for (const auto flight : anim::FlightEndEvents(Role::Land)) {
                    effects.push_back({ Effect::Kind::Event, std::string(flight) });
                }
                spdlog::info("AnimationBridge: {:08X}: flight land: touchdown after {:.1f}s at {} u (fly state {}, z {:.0f}, target {}){}", id, state.descentTime,
                    height ? std::format("{:.0f}", *height) : "?", static_cast<std::uint32_t>(actor.flyState), actor.GetPositionZ(),
                    TargetDistance(actor), state.descentTime > flight::DescentSettings{}.timeout ? ", timed out" : "");
                return;
            }
            if (step.startLandClip) {
                if (const auto playing = animator.ActionRole(); playing && *playing != Role::Land) {
                    if (const auto end = anim::EndEvent(*playing); !end.empty()) {
                        effects.push_back({ Effect::Kind::Event, std::string(end) });
                    }
                }
                const auto* clip = animator.Request(Role::Land, StyleFor(actor, profile), "land") ? animator.ActionClip() : nullptr;
                state.landClip = true;
                state.landLeft = clip ? clip->stop - clip->start : 0;
                spdlog::info("AnimationBridge: {:08X}: flight land '{}' at {:.0f} u (z {:.0f}, target {})", id, clip ? clip->name : "no clip", *height,
                    actor.GetPositionZ(), TargetDistance(actor));
            } else if (!state.landClip && !state.approached && !animator.ActionRole()) {
                // The run-in (Skyrim mtlandverticalapproach, catalog attack_event "approach") once, when nothing else plays.
                state.approached = true;
                if (const auto approach = profile.clips->ForEvent(Role::Land, "approach");
                    approach && profile.clips->Info(*approach).role == Role::Land &&
                    animator.Request(Role::Land, StyleFor(actor, profile), "approach")) {
                    spdlog::info("AnimationBridge: {:08X}: flight land approach '{}' at {} u", id, animator.ActionClip()->name,
                        height ? std::format("{:.0f}", *height) : "?");
                }
            }
            const auto goal = LandingGoal(actor, profile);
            if (goal && !state.goalLogged) {
                state.goalLogged = true;
                spdlog::info("AnimationBridge: {:08X}: flight land goal ({:.0f}, {:.0f}) {:.0f} u from the flyer, {:.0f} u from the target {}; flyer at {} u (z {:.0f})",
                    id, goal->x, goal->y, std::hypot(goal->x - actor.GetPositionX(), goal->y - actor.GetPositionY()),
                    std::max(3 * profile.reach, 512.0F), TargetDistance(actor), height ? std::format("{:.0f}", *height) : "?", actor.GetPositionZ());
            }
            if (goal) {
                // Face the goal while gliding to it; the flight path's own heading would have it crab sideways.
                const auto position = actor.GetPosition();
                const float heading = actor.GetHeading();
                const float turn = Wrap(std::atan2(goal->x - position.x, goal->y - position.y) - heading);
                if (std::hypot(goal->x - position.x, goal->y - position.y) > 64 && std::abs(turn) > 0.02F) {
                    effects.push_back({ Effect::Kind::Heading, {}, {}, nullptr, 0, {}, heading + std::clamp(turn, -2 * seconds, 2 * seconds) });
                }
            }
            const std::lock_guard lock(moveMutex);
            descents[id] = { -step.sinkRate, height.value_or(std::numeric_limits<float>::max()), goal };
        }

        // Skyrim's ambushers wait in the furniture they are linked to until their script sets Variable01, which also ends their
        // sleep package. Graphless, nothing seats them there.
        bool Ambushing(RE::Actor& actor)
        {
            constexpr RE::TESFormID variable01 = 0x301;  // built into the engine, in no master
            const auto* waiting = RE::TESForm::GetFormByID<RE::ActorValueInfo>(variable01);
            return waiting && actor.GetActorValue(*waiting) == 0 && !actor.IsInCombat() && !actor.IsDead(false);
        }

        void LieDown(RE::Actor& actor, const Profile& profile, ActorPlayback& state, std::vector<Effect>& effects)
        {
            const auto* furniture = profile.rests.empty() || !Ambushing(actor) ? nullptr : actor.GetLinkedRef(nullptr);
            const auto* base = furniture && furniture->parentCell == actor.parentCell ? furniture->GetObjectReference() : nullptr;
            const auto rest = base ? profile.rests.find(base->GetFormID()) : profile.rests.end();
            constexpr float reach = 1024;  // one that already left for another place stays there
            if (rest == profile.rests.end() || furniture->GetPosition().GetDistance(actor.GetPosition()) > reach) {
                return;
            }
            state.rest = &rest->second;
            state.restPosition = furniture->GetPosition();
            state.restHeading = furniture->data.angle.z;
            state.animator->Rest(rest->second.idle);
            effects.push_back({ Effect::Kind::Position, {}, {}, nullptr, 0, state.restPosition });
            effects.push_back({ Effect::Kind::Heading, {}, {}, nullptr, 0, {}, state.restHeading });
            spdlog::info("AnimationBridge: {:08X}: rests in {:08X} on '{}'", actor.GetFormID(), furniture->GetFormID(), state.animator->ActionClip()->name);
        }

        void Play(RE::Actor& actor, const Profile& profile, float clock, std::vector<Effect>& effects)
        {
            auto* root = actor.Get3D();
            const auto id = actor.GetFormID();
            if (!root) {
                actors.erase(id);
                return;
            }
            auto& state = actors[id];
            if (state.failed && state.root.get() == root) {
                // Skeleton LOD or late attachment can add nodes under the same root; only then try again.
                if (const auto count = NamedNodes(root); count == state.failedNodes) {
                    return;
                } else {
                    spdlog::info("AnimationBridge: {:08X}: scene graph changed ({} -> {} named nodes); re-binding", id, state.failedNodes, count);
                    state.root.reset();
                }
            }
            const bool dead = actor.IsDead(false);
            if ((state.phase == Phase::Dead || state.phase == Phase::Dying) && !dead) {
                // Resurrect / ReanimateEffect: the graph's RemoveRagdollFromWorld never ran and the bodies are still dynamic. A fresh
                // state re-binds and re-adds the ragdoll keyframed (AddRagdoll preset 2) below.
                spdlog::info("AnimationBridge: {:08X}: resurrected; re-binding, ragdoll keyframed", id);
                state = {};
            }
            GraphState graph;
            graph.deathClip = profile.clips->Has(Role::Death);
            try {
                if (state.root.get() != root || state.profile != &profile) {
                    state = {};
                    state.root = RE::NiPointer<RE::NiAVObject>(root);
                    state.profile = &profile;
                    Bind(state);
                    effects.push_back({ Effect::Kind::AddRagdoll, {}, {}, nullptr, dead ? 1U : 2U });
                    state.world = actor.parentCell ? actor.parentCell->GetbhkWorld() : nullptr;
                    state.ragdollCheck = 1;
                    state.animator.emplace(*profile.clips, id);
                    state.lastPosition = actor.GetPosition();
                    state.lastHeading = actor.GetHeading();
                    if (profile.flies && profile.walks && !actor.allowFlying) {
                        // Actor::CanFly needs it; Papyrus Actor.SetAllowFlying(true) sets only this bit (OG 0x138A790). Skyrim's
                        // DragonActorScript did that call; vanilla FO4 vertibirds are always airborne (Flies without Walks).
                        actor.allowFlying = 1;
                        spdlog::info("AnimationBridge: {:08X}: flying race: allowFlying set (fly state {})", id, static_cast<std::uint32_t>(actor.flyState));
                    }
                    LieDown(actor, profile, state, effects);
                } else if (BonesChanged(state)) {
                    if (const auto restored = RestoreSweptBones(state, actor)) {
                        spdlog::info("AnimationBridge: {:08X}: {} bones swept off a live parent put back", id, restored);
                    }
                    if (BonesChanged(state)) {
                        spdlog::info("AnimationBridge: {:08X}: bones moved (dismemberment or a swapped part); re-binding", id);
                        LogBoneTree(state, id, "before re-bind");
                        for (const auto& bone : state.bones) {
                            if (!bone.node->parent) {
                                state.retired.push_back(bone.node);
                            }
                        }
                        Bind(state);
                        LogBoneTree(state, id, "after re-bind");
                    }
                } else if (state.partialNodes && ++state.partialCheck % 30 == 0) {
                    if (const auto count = NamedNodes(root); count != state.partialNodes) {
                        const auto before = state.bones.size();
                        const auto nodesBefore = state.partialNodes;
                        Bind(state);
                        spdlog::info("AnimationBridge: {:08X}: scene graph changed ({} -> {} named nodes, body parts attached); re-bound, {} -> {} clip bones", id,
                            nodesBefore, count, before, state.bones.size());
                    }
                }
                const void* middleHigh = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
                if (middleHigh != state.middleHigh) {
                    state.middleHigh = middleHigh;
                    if (middleHigh) {
                        effects.push_back({ Effect::Kind::Response });
                    }
                }
                const float seconds = state.hasClock ? std::clamp(clock - state.lastClock, 0.0F, 0.1F) : 0.0F;
                state.lastClock = clock;
                state.hasClock = std::isfinite(clock);
                state.phaseTime += seconds;
                {
                    // Keep the bridge's ragdoll in the cell's world (lost on world changes and after each getup; see FindRagdoll).
                    // Checked at once on a world change, else every second while the bodies are keyframed; a dynamic corpse or
                    // knockdown only on the world change.
                    const void* world = actor.parentCell ? actor.parentCell->GetbhkWorld() : nullptr;
                    const bool moved = world && world != state.world;
                    const bool keyframed = state.phase == Phase::Alive || state.phase == Phase::Recovering || state.phase == Phase::Dying;
                    state.ragdollCheck -= seconds;
                    if (moved || (keyframed && state.ragdollCheck <= 0)) {
                        effects.push_back({ Effect::Kind::EnsureRagdoll, moved ? "world changed" : "periodic check", {}, nullptr, keyframed ? 2U : 1U });
                        state.ragdollCheck = 1;
                    }
                    state.world = world ? world : state.world;
                }
                auto& animator = *state.animator;

                if (state.rest && (dead || state.phase != Phase::Alive || (state.waking && !animator.ActionRole()))) {
                    state.rest = nullptr;
                    state.waking = false;
                }
                if (state.rest && !state.waking) {
                    if (!Ambushing(actor)) {
                        state.waking = true;
                        animator.Wake(state.rest->exit);
                        spdlog::info("AnimationBridge: {:08X}: wakes on '{}'", id, animator.ActionClip()->name);
                    } else if (actor.GetPosition().GetDistance(state.restPosition) > 8) {
                        effects.push_back({ Effect::Kind::Position, {}, {}, nullptr, 0, state.restPosition });
                    }
                }

                if (const auto request = requests.find(id); request != requests.end()) {
                    const auto wanted = request->second;
                    requests.erase(request);
                    // The engine set attack (or recoil...) state when it accepted these; without their end event it waits forever
                    // (Actor::CanMeleeAttack needs meleeAttackState 0).
                    auto ended = wanted.dropped;
                    if (const auto playing = animator.ActionRole(); playing && !wanted.stop) {
                        ended.push_back(*playing);
                    }
                    for (const auto role : ended) {
                        // A cut reload transfers no rounds, as in a graph (reloadComplete comes 0.67 s before its end).
                        if (const auto end = anim::EndEvent(role); !end.empty() && role != Role::SpecialIdle && role != Role::Death && role != Role::Reload) {
                            effects.push_back({ Effect::Kind::Event, std::string(end) });
                        }
                        // A cut takeoff/landing still finishes its fly-state change, or the flight AI waits for it. A descent sends
                        // its landing at touchdown (Descend).
                        for (const auto flight : role == Role::Land && state.descending ? std::vector<std::string_view>{} : anim::FlightEndEvents(role)) {
                            effects.push_back({ Effect::Kind::Event, std::string(flight) });
                        }
                    }
                    bool started{};
                    if (wanted.stop && state.rest) {
                        started = true;
                    } else if (wanted.stop) {
                        // A stop ends its own kind only (IdleStop idles, ActionRightInterrupt attacks); dropping an attack on IdleStop
                        // would skip its attackStop.
                        const auto kind = [](Role role) { return role == Role::PowerAttack || role == Role::AttackRanged ? Role::Attack : role; };
                        if (const auto playing = animator.ActionRole(); playing && kind(*playing) == kind(wanted.role)) {
                            if (const auto end = anim::EndEvent(*playing); !end.empty() && *playing != Role::SpecialIdle) {
                                effects.push_back({ Effect::Kind::Event, std::string(end) });
                            }
                            if (*playing != Role::SpecialIdle) {
                                spdlog::info("AnimationBridge: {:08X}: {} '{}' stopped by the engine", id, anim::RoleName(*playing), animator.ActionClip()->name);
                            }
                            animator.StopAction();
                        }
                        if (wanted.role == Role::Hover) {
                            effects.push_back({ Effect::Kind::Event, "FlightCruising" });  // ActionHoverStop: hovering -> cruising
                        }
                        started = true;
                    } else if (wanted.role == Role::Knockdown && state.phase == Phase::Alive) {
                        started = true;
                        state.phase = Phase::Ragdoll;
                        state.phaseTime = 0;
                        state.still = 0;
                        state.lastPelvis = state.bones[state.pelvis].node->world.translate;
                        animator.StopAction();
                        effects.push_back({ Effect::Kind::Motion, {}, {}, nullptr, 1 });
                        if (wanted.magnitude > 0) {
                            effects.push_back({ Effect::Kind::Impulse, {}, {}, nullptr, 0, wanted.source, wanted.magnitude });
                        }
                        spdlog::info("AnimationBridge: {:08X}: knockdown: body set dynamic, impulse {:.1f}; pelvis at ({:.0f}, {:.0f}, {:.0f})", id, wanted.magnitude,
                            state.lastPelvis.x, state.lastPelvis.y, state.lastPelvis.z);
                    } else if (state.phase == Phase::Alive || state.phase == Phase::Recovering) {
                        // A flyer killed in the air has its death deferred (race FlightDeferKill) until FlightLandEnd: crash-land then.
                        // Health reads 0 of max 0 on a living dragon, so "health <= 0" alone picks the crash clip at
                        // full health. Crash only for a dead actor or a real zero of a real maximum.
                        const auto* values = RE::ActorValue::GetSingleton();
                        const float maxHealth = values && values->health ? actor.GetPermanentActorValue(*values->health) : 0;
                        const bool crash = wanted.role == Role::Land && Flying(actor) &&
                            (actor.IsDead(false) || (maxHealth > 0 && actor.GetActorValue(*values->health) <= 0));
                        const bool descend = wanted.role == Role::Land && Flying(actor) && !crash;
                        if (descend && !state.descending) {
                            state.descending = true;
                            state.landClip = false;
                            state.approached = false;
                            state.goalLogged = false;
                            state.descentTime = 0;
                            if (actor.flyState != 4) {
                                effects.push_back({ Effect::Kind::Event, "FlightLanding" });  // FlightLandingHandler: fly state 4
                            }
                        }
                        // Actor::StartFlight(state) sets any state but TAKEOFF itself before ActionFlyStart, so the actor
                        // is already airborne and gets no takeoff.
                        const bool airborne = wanted.role == Role::Takeoff && Flying(actor);
                        // An untagged request picks at random among all land clips, the crash clip included.
                        const std::string event = crash ? "crash" : wanted.role == Role::Land && wanted.event.empty() ? "land" : wanted.event;
                        if (wanted.fireIndex) {
                            // Set at clip start, not in DoAction: a playing burst keeps shooting its own gun until this clip replaces
                            // it, and StyleFor picks this gun's clip set.
                            fireIndices[id] = *wanted.fireIndex;
                        }
                        started = descend || (!airborne && !state.rest && animator.Request(wanted.role, StyleFor(actor, profile), event));
                        if (started) {
                            state.released = false;
                            state.ceaseFire = false;
                            state.clipFired = false;
                        }
                        // Start events (WeaponBeginDrawHandler/BeginSheathe, GetUpStartHandler, *SpellCastHandler). Draw and sheathe
                        // go out without a clip too: the request then ends at once with weaponDraw / weaponSheathe.
                        const bool equip = wanted.role == Role::Equip || wanted.role == Role::Unequip;
                        if (const auto begin = anim::StartEvent(wanted.role, started ? animator.ActionClip() : nullptr); !begin.empty() && (started || equip)) {
                            effects.push_back({ Effect::Kind::Event, std::string(begin) });
                        }
                        if (!airborne) {
                            for (const auto flight : anim::FlightStartEvents(wanted.role)) {
                                effects.push_back({ Effect::Kind::Event, std::string(flight) });
                            }
                        }
                        if (!anim::FlightStartEvents(wanted.role).empty() || !anim::FlightEndEvents(wanted.role).empty()) {
                            const auto* clip = animator.ActionClip();
                            const auto height = HeightAboveGround(actor, 20000);
                            spdlog::info("AnimationBridge: {:08X}: flight {} '{}' (fly state {}{}, z {:.0f}, {} u above ground, target {})", id, anim::RoleName(wanted.role),
                                descend ? "descend first" : started && clip ? clip->name : "no clip", static_cast<std::uint32_t>(actor.flyState),
                                crash ? ", crash" : "", actor.GetPositionZ(), height ? std::format("{:.0f}", *height) : "?", TargetDistance(actor));
                        }
                        if (started && (wanted.role == Role::Attack || wanted.role == Role::PowerAttack)) {
                            // AnticipateAttackHandler -> AnticipateMeleeAttack: lets the target block or dodge (the graph sends it before HitFrame).
                            effects.push_back({ Effect::Kind::Event, "preHitFrame" });
                        }
                        if (wanted.role == Role::Death && started) {
                            state.phase = Phase::Dying;
                            state.phaseTime = 0;
                            const auto* timer = RE::GameSettingCollection::GetSingleton()->GetSetting("fDyingTimer");
                            spdlog::info("AnimationBridge: {:08X}: death clip started (lifeState {}, fDyingTimer {:.1f}s)", id, static_cast<std::uint32_t>(actor.lifeState),
                                timer ? timer->GetFloat() : -1.0F);
                        } else if (wanted.role == Role::Death) {
                            // DoAction already told KillImpl a death anim runs, so KillImpl skips its own SetMotion(DYNAMIC).
                            effects.push_back({ Effect::Kind::Motion, {}, {}, nullptr, 1 });
                            EnterDead(state, id, "death clip did not start; bridge set the body dynamic");
                        }
                    }
                    if (!started && wanted.role != Role::Death && wanted.role != Role::SpecialIdle) {
                        // DoAction already accepted it (knocked down, getting up, or no clip at play time): end it so the engine's state clears.
                        if (const auto end = anim::EndEvent(wanted.role); !end.empty()) {
                            effects.push_back({ Effect::Kind::Event, std::string(end) });
                            spdlog::info("AnimationBridge: {:08X}: accepted {} never started; sent {}", id, anim::RoleName(wanted.role), end);
                        }
                        for (const auto flight : anim::FlightEndEvents(wanted.role)) {
                            effects.push_back({ Effect::Kind::Event, std::string(flight) });
                        }
                    }
                }
                if (const auto release = releases.find(id); release != releases.end()) {
                    // A released attack plays out its tail and sends attackStop at its end as usual; the next Request clears it.
                    state.released |= (release->second & 1) != 0;
                    // CalcRangedGunBurstFireTime sizes a burst for a graph that fires at once; an FNV clip spins up first (sentry bot
                    // Fire key at 1.2 s, release ~0.1 s after ActionFireAuto), so a release before the first shot leaves the burst
                    // to the clip.
                    state.ceaseFire |= (release->second & 1) != 0 && state.autoFire >= 0;
                    if ((release->second & 2) && animator.ActionRole() == Role::Block) {
                        animator.StopAction();
                    }
                    releases.erase(release);
                }

                // ACTOR_LIFE_STATE 1 = dying. AIProcess::UpdateHigh runs DoDeathStuff -> KillDying (SetMotion DYNAMIC) when
                // fDyingTimer runs out, which can be before a long clip ends; posing on would fight the ragdoll.
                if (state.phase == Phase::Dying && actor.lifeState == static_cast<std::uint32_t>(RE::ACTOR_LIFE_STATE::kDead)) {
                    EnterDead(state, id, "fDyingTimer ran out before the clip ended; engine KillDying");
                }
                if (dead && state.phase != Phase::Dying && state.phase != Phase::Dead) {
                    // Death without a clip: Actor::KillImpl already made the 3D dynamic; the ragdoll owns the bones.
                    EnterDead(state, id, state.phase == Phase::Ragdoll ? "died while knocked down" : "no death clip; KillImpl SetMotion");
                }
                if ((state.phase == Phase::Dead || state.phase == Phase::Ragdoll) && state.autoFire >= 0) {
                    effects.push_back({ Effect::Kind::StopFire });
                    state.autoFire = -1;
                }
                if (state.phase == Phase::Dead) {
                    LogRagdoll(state, id, effects);
                    PublishGraph(id, graph);
                    return;
                }

                if (state.phase == Phase::Ragdoll) {
                    const auto pelvis = state.bones[state.pelvis].node->world.translate;
                    const float speed = seconds > 0 ? pelvis.GetDistance(state.lastPelvis) / seconds : 0;
                    state.lastPelvis = pelvis;
                    state.still = speed < 8 ? state.still + seconds : 0;
                    // AIProcess::KnockParalyze (paralysis) sets knock state 3 and sends ActionKnockDown; UpdateKnockState keeps it
                    // there while paralysed, then GetUpFromKnock -> DoGetUp (no ragdoll: no ActionGetUp) walks it back to 0. Getting
                    // up before that would stand a paralysed creature up. The bridge's own knockdowns leave the state at 0.
                    // shortcut: 60 s cap in case a knock state never clears; raise it if a long paralysis is cut short.
                    const auto knock = static_cast<std::uint32_t>(actor.knockState);
                    const bool held = knock != 0 && knock != 6;  // 6 = getUp (GetUpStartImpl)
                    if (held && state.knockHeld == 0) {
                        spdlog::info("AnimationBridge: {:08X}: knockdown held down by the engine (knock state {}); getup waits for it", id, knock);
                    }
                    state.knockHeld = held ? state.knockHeld + std::max(seconds, 1e-4F) : 0;
                    if ((state.still > 0.75F || state.phaseTime > 6) && (!held || state.knockHeld > 60)) {
                        // The actor is moved under the settled pelvis; ancestors above every bound bone move with it, so take
                        // each bone's local against its parent's moved world, or the getup blend starts one offset away.
                        const auto origin = actor.GetPosition();
                        std::unordered_set<const RE::NiAVObject*> bound;
                        for (const auto& bone : state.bones) {
                            bound.insert(bone.node.get());
                        }
                        // A bound parent keeps its settled world (its own snapshot local compensates), so the walk starts at the parent itself.
                        const auto movesWithActor = [&](const RE::NiAVObject* node) {
                            for (auto* ancestor = node; ancestor; ancestor = ancestor->parent) {
                                if (bound.contains(ancestor)) {
                                    return false;
                                }
                            }
                            return true;
                        };
                        state.snapshot.clear();
                        for (const auto& bone : state.bones) {
                            if (!bone.node->parent) {
                                state.snapshot.push_back(ToPose(bone.node->local));
                                continue;
                            }
                            auto parent = ToNative(bone.node->parent->world);
                            if (movesWithActor(bone.node->parent)) {
                                parent.translate[0] += pelvis.x - origin.x;
                                parent.translate[1] += pelvis.y - origin.y;
                            }
                            state.snapshot.push_back(ToPose(ToEngine(anim::Relative(ToNative(bone.node->world), parent))));
                        }
                        spdlog::info("AnimationBridge: {:08X}: knockdown settled after {:.2f}s (still {:.2f}s); pelvis ({:.0f}, {:.0f}, {:.0f}), actor moved {:.0f}; getup {}",
                            id, state.phaseTime, state.still, pelvis.x, pelvis.y, pelvis.z, std::hypot(pelvis.x - origin.x, pelvis.y - origin.y),
                            profile.clips->Has(Role::GetUp) ? "clip" : "none, GetUpEnd only");
                        effects.push_back({ Effect::Kind::Motion, {}, {}, nullptr, 2 });
                        effects.push_back({ Effect::Kind::Position, {}, {}, nullptr, 0, { pelvis.x, pelvis.y, actor.GetPosition().z } });
                        state.phase = Phase::Recovering;
                        state.recover = 1;
                        // GetUpStartImpl (GetUpType answered 1): knock state getUp, char controller turned and placed at the actor. Its
                        // GetUpEnd twin clears the knock state (QueueActorClearKnock) and removes the ragdoll (re-added by EnsureRagdoll).
                        effects.push_back({ Effect::Kind::Event, "GetUpStart" });
                        if (!animator.Request(Role::GetUp, StyleFor(actor, profile))) {
                            effects.push_back({ Effect::Kind::Event, "GetUpEnd" });
                        }
                        state.lastPosition = { pelvis.x, pelvis.y, actor.GetPosition().z };
                    }
                    graph.busy = true;
                    PublishGraph(id, graph);
                    return;
                }

                const auto position = actor.GetPosition();
                const float heading = actor.GetHeading();
                const float dx = position.x - state.lastPosition.x;
                const float dy = position.y - state.lastPosition.y;
                const float travelled = std::hypot(dx, dy);
                const float measured = seconds > 0 ? travelled / seconds : 0;
                const float yawRate = seconds > 0 ? Wrap(heading - state.lastHeading) / seconds : 0;
                state.lastPosition = position;
                state.lastHeading = heading;
                const float forward = dx * std::sin(heading) + dy * std::cos(heading);
                const float lateral = dx * std::cos(heading) - dy * std::sin(heading);

                // Graphless actors may get no movement from the engine; once AI wants to move and the actor
                // stays put, the clips' accumulation-root motion moves it instead.
                const float desired = actor.GetDesiredSpeed();
                state.moveLogTime += seconds;
                state.moveLogDistance += travelled;
                state.moveLogForward += forward;
                state.moveLogLateral += lateral;
                state.moveLogYaw += yawRate * seconds;
                if (state.moveLogTime >= 1) {
                    std::optional<MoveSample> sample;
                    {
                        const std::lock_guard lock(moveMutex);
                        if (const auto found = moveSamples.find(id); found != moveSamples.end()) {
                            sample = found->second;
                            moveSamples.erase(found);
                        }
                    }
                    const float frames = sample && sample->frames ? static_cast<float>(sample->frames) : 1.0F;
                    if (desired > 1 || state.moveLogDistance > 1 || (sample && (sample->requested > 1 || sample->faceTarget))) {
                        spdlog::info("AnimationBridge: {:08X}: movement requested {:.0f} applied {:.0f} u/s (avg of {} bridge ticks), desired {:.0f}, displaced {:.0f} u in {:.2f}s "
                            "(forward {:.0f} right {:.0f} u/s); turn requested {:.2f} applied {:.2f} measured {:.2f} rad/s; base '{}' role {} root speed {:.0f} x rate {:.2f} = {:.0f} u/s, "
                            "{} base switches; action '{}' ({} ticks, move suppressed {}, turn suppressed {}), faced target {} ticks{}{}",
                            id, sample ? sample->requested / frames : 0.0F, sample ? sample->applied / frames : 0.0F, sample ? sample->frames : 0, desired,
                            state.moveLogDistance, state.moveLogTime, state.moveLogForward / state.moveLogTime, state.moveLogLateral / state.moveLogTime,
                            sample ? sample->turnRequested / frames : 0.0F, sample ? sample->turnApplied / frames : 0.0F, state.moveLogYaw / state.moveLogTime,
                            animator.BaseClip() ? animator.BaseClip()->name : "", anim::RoleName(animator.BaseRole()), animator.BaseSpeed(), animator.BaseRate(),
                            animator.BaseSpeed() * animator.BaseRate(), state.baseSwitches, animator.ActionClip() ? animator.ActionClip()->name : "",
                            sample ? sample->actionFrames : 0, sample ? sample->moveHeld : 0, sample ? sample->turnHeld : 0,
                            sample ? sample->faceTarget : 0, state.drive ? ", root-motion drive" : "",
                            profile.flies ? std::format("; fly state {} z {:.0f}", static_cast<std::uint32_t>(actor.flyState), actor.GetPositionZ()) : "");
                    }
                    if (actor.IsInCombat()) {
                        AttackQueries queries;
                        {
                            const std::lock_guard lock(queryMutex);
                            queries = std::exchange(attackQueries[id], {});
                        }
                        const auto target = actor.currentCombatTarget.get();
                        const auto toTarget = target ? target->GetPosition() - position : RE::NiPoint3{};
                        // CombatBehaviorGunFire::Enter fails without a loaded round (CheckAmmo) for the gun's equip index.
                        std::string guns;
                        if (const auto* process = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr) {
                            for (const auto& equipped : process->equippedItems) {
                                const auto* weapon = equipped.item.object ? equipped.item.object->As<RE::TESObjectWEAP>() : nullptr;
                                if (weapon && weapon->IsGunWeapon()) {
                                    // CanRangedAttack(index) also needs this gun's attack state 0, 13 or 17.
                                    const auto* data = static_cast<const RE::EquippedWeaponData*>(equipped.data.get());
                                    const auto [asked, allowed, aimed] = TakeGunQueries(id, equipped.equipIndex.index);
                                    guns += std::format(" {:08X}@{} loaded {} state {} (CanRangedAttack asked {} allowed {}, fire location {})",
                                        weapon->GetFormID(), equipped.equipIndex.index, actor.GetCurrentAmmoCount(equipped.equipIndex),
                                        data ? static_cast<int>(data->attackState) : -1, asked, allowed, aimed);
                                }
                            }
                        }
                        spdlog::info("AnimationBridge: {:08X}: attack gate: IsAttackReady asked {} refused {} ({}), meleeAttackState {}, target {:08X} at {:.0f} u "
                            "facing {:.2f} rad, reach {:.0f}; weapon drawn {}, guns{}", id, queries.asked, queries.refused,
                            state.gateReason.empty() ? "ready" : state.gateReason, static_cast<std::uint32_t>(actor.meleeAttackState),
                            target ? target->GetFormID() : 0, std::hypot(toTarget.x, toTarget.y),
                            target ? Wrap(std::atan2(toTarget.x, toTarget.y) - heading) : 0.0F, profile.reach, actor.GetWeaponMagicDrawn(),
                            guns.empty() ? " none" : guns);
                    }
                    state.moveLogTime = 0;
                    state.moveLogDistance = 0;
                    state.moveLogForward = 0;
                    state.moveLogLateral = 0;
                    state.moveLogYaw = 0;
                    state.baseSwitches = 0;
                }
                // The UpdateMovement detour moves bridged actors; root-motion drive is only the fallback without it: a
                // 0.5 s push against the target latches drive on for good and the clips move the actor on top of the tick.
                if (!movementHooked && !state.drive && seconds > 0) {
                    state.stalled = desired > 20 && measured < desired / 4 ? state.stalled + seconds : 0;
                    if (state.stalled > 0.5F) {
                        state.drive = true;
                        spdlog::info("AnimationBridge: {:08X}: engine is not moving it; driving locomotion from root motion", id);
                    }
                }

                if (profile.flies && profile.walks && state.phase == Phase::Alive && !dead && !state.descending) {
                    Direct(actor, profile, state, seconds);
                }
                Descend(actor, profile, state, seconds, effects);

                anim::Inputs inputs;
                inputs.seconds = seconds;
                // The bridge ticks out of step with the engine's position/heading updates, so raw per-tick rates alternate 0 / 2x.
                if (seconds > 0) {
                    const float smoothing = std::min(1.0F, seconds / 0.15F);
                    state.smoothForward += (forward / seconds - state.smoothForward) * smoothing;
                    state.smoothLateral += (lateral / seconds - state.smoothLateral) * smoothing;
                    state.smoothYaw += (yawRate - state.smoothYaw) * smoothing;
                }
                const float smoothSpeed = std::hypot(state.smoothForward, state.smoothLateral);
                inputs.speed = state.drive ? desired : smoothSpeed;
                inputs.lateral = state.smoothLateral;
                inputs.yawRate = state.smoothYaw;
                inputs.backward = smoothSpeed > 1 && state.smoothForward < -smoothSpeed / 2;
                inputs.driveLocomotion = state.drive;
                inputs.style = StyleFor(actor, profile);
                // FNV holds a drawn gun in its type's aim pose over idle and locomotion; graphless, nothing sends ActionAim for it,
                // and the rifle hangs from the weaponless mt arms between shots.
                if (actor.GetWeaponMagicDrawn() && EquippedGun(actor)) {
                    inputs.stance = Role::Aim;
                }
                const auto combatTarget = actor.IsInCombat() ? actor.currentCombatTarget.get() : RE::NiPointer<RE::Actor>();
                bool inReach{};
                if (auto* target = combatTarget.get(); target && target != &actor && !target->IsDead(false)) {
                    const auto toTarget = target->GetPosition() - position;
                    const float facing = Wrap(std::atan2(toTarget.x, toTarget.y) - heading);
                    const auto* gun = EquippedGun(actor);
                    const float range = gun ? std::max(profile.reach, gun->item.object->As<RE::TESObjectWEAP>()->weaponData.maxRange) : profile.reach;
                    inReach = std::hypot(toTarget.x, toTarget.y) <= range && std::abs(facing) < 0.6F;
                    // ActionFireSingle sends no release: only an automatic's burst holds an AttackLoop.
                    const auto* actionClip = animator.ActionClip();
                    const bool singleShotLoop = actionClip && anim::IsAttackLoop(*actionClip) &&
                                                !(gun && gun->item.object->As<RE::TESObjectWEAP>()->weaponData.flags.any(RE::WEAPON_FLAGS::kAutomatic));
                    inputs.sustain = inReach && !state.released && !singleShotLoop;
                }

                const auto baseBefore = animator.BaseRole();
                const auto output = animator.Update(inputs);
                state.baseSwitches += animator.BaseRole() != baseBefore;
                const auto& delta = output.rootDelta;
                {
                    // Hand root motion to the next movement tick; one the tick never took (dead, knocked down) moves the actor here.
                    std::optional<PendingMotion> stale;
                    const std::lock_guard lock(moveMutex);
                    if (const auto found = pendingMotion.find(id); found != pendingMotion.end()) {
                        stale = found->second;
                        pendingMotion.erase(found);
                    }
                    if (stale) {
                        effects.push_back({ Effect::Kind::Move, {}, {}, nullptr, 0, stale->delta, stale->seconds });
                    }
                    // In flight the movement controller's flight path places the actor (pitch included); clip travel would add to it.
                    if (state.waking) {
                        // Walked out by the engine, the actor would drop into the niche and stop at its ledge.
                        const auto turn = state.restHeading;
                        state.restPosition += { delta[0] * std::cos(turn) + delta[1] * std::sin(turn), -delta[0] * std::sin(turn) + delta[1] * std::cos(turn), 0 };
                        effects.push_back({ Effect::Kind::Position, {}, {}, nullptr, 0, state.restPosition });
                        effects.push_back({ Effect::Kind::Heading, {}, {}, nullptr, 0, {}, state.restHeading });
                    } else if (seconds > 0 && std::abs(delta[0]) + std::abs(delta[1]) > 1e-3F && !Flying(actor)) {
                        pendingMotion[id] = { { delta[0] * std::cos(heading) + delta[1] * std::sin(heading),
                                                  -delta[0] * std::sin(heading) + delta[1] * std::cos(heading), 0 },
                            seconds };
                    } else if (seconds > 0 && std::abs(output.rise) > 1e-3F && Flying(actor)) {
                        // The flight path places a flyer in the plane, but only a clip's root climbs it out of a takeoff (Skyrim
                        // mttakeoffvertical: 2048 u in 4 s). A descent's sink overrides it.
                        pendingMotion[id] = { { 0, 0, output.rise }, seconds };
                    }
                }
                // Turn clips carry their rotation on the accumulation root; it turns the actor only when the clips drive it.
                if (state.drive && std::abs(output.yawDelta) > 1e-4F) {
                    effects.push_back({ Effect::Kind::Heading, {}, {}, nullptr, 0, {}, heading - output.yawDelta });
                }

                for (std::size_t index = 0; index < state.bones.size(); ++index) {
                    auto& bone = state.bones[index];
                    auto pose = animator.Evaluate(bone.name, bone.held.value_or(bone.rest));
                    if (profile.holdsUnkeyed && animator.Keys(bone.name)) {
                        bone.held = pose;
                    }
                    if (state.phase == Phase::Recovering && index < state.snapshot.size()) {
                        pose = anim::Mix(state.snapshot[index], pose, 1 - state.recover);
                    }
                    bone.node->local = ToEngine(pose);
                }
                if (const auto& talk = profile.talk; talk && state.phase == Phase::Alive) {
                    constexpr float talkRange = 4096;
                    const auto* player = RE::PlayerCharacter::GetSingleton();
                    const auto open = player && position.GetDistance(player->GetPosition()) < talkRange
                                          ? MouthOpenness(actor, state, seconds, (talk->stop - talk->start) / talk->frequency)
                                          : std::nullopt;
                    if (open) {
                        const float time = anim::TalkTime(*talk, *open);
                        for (const auto& track : talk->tracks) {
                            const auto bone = std::ranges::find(state.bones, track.bone, &BoundBone::name);
                            if (bone == state.bones.end() || (track.priority == 255 ? 0 : track.priority) < animator.Priority(track.bone)) {
                                continue;
                            }
                            const auto sample = kf::SampleInPlace(*talk, track, time);
                            auto pose = ToPose(bone->node->local);
                            pose.translation = sample.translation.value_or(pose.translation);
                            pose.rotation = sample.rotation.value_or(pose.rotation);
                            pose.scale = sample.scale ? (*sample.scale)[0] : pose.scale;
                            bone->node->local = ToEngine(pose);
                        }
                    }
                }
                if (state.phase == Phase::Recovering) {
                    state.recover -= seconds / 0.4F;
                    if (state.recover <= 0 && !animator.ActionRole()) {
                        state.phase = Phase::Alive;
                    }
                }
                UnrotateLegacyGuns(actor, *root);
                RE::NiUpdateData update;
                root->Update(update);

                if (!state.lookChain.empty()) {
                    // Skyrim/FO4 BSLookAtModifier (RE of FO4 modifyInternal): one turn T, measured at the last chain bone and capped
                    // at lookLimit, is split across the chain in proportion to each bone's limit; each bone eases in at its own gain.
                    auto* look = LookTarget(actor);
                    // shortcut: aims at the target's origin plus a fixed eye height; use its head node if creatures need it.
                    const auto aim = look && look != &actor ? look->GetPosition() + RE::NiPoint3{ 0, 0, 96 } : RE::NiPoint3{};
                    const auto& profile = *state.profile;
                    float turn{};
                    bool on = look && look != &actor && !animator.ActionClip() && animator.HeadTrack();
                    if (on) {
                        const auto& last = *state.lookChain.back().second;
                        const auto& world = state.bones[state.lookChain.back().first].node->world;
                        const auto& m = world.rotate.entry;  // entries hold R^T, so R * f takes columns
                        const RE::NiPoint3 forward{ m[0].x * last.forward[0] + m[1].x * last.forward[1] + m[2].x * last.forward[2],
                            m[0].y * last.forward[0] + m[1].y * last.forward[1] + m[2].y * last.forward[2],
                            m[0].z * last.forward[0] + m[1].z * last.forward[1] + m[2].z * last.forward[2] };
                        const auto direction = aim - world.translate;
                        const float lengths = forward.Length() * direction.Length();
                        turn = lengths > 1e-6F ? std::acos(std::clamp(forward.Dot(direction) / lengths, -1.0F, 1.0F)) : 0.0F;
                        on = turn <= profile.lookLimit + profile.lookThreshold;
                        turn = std::min(turn, profile.lookLimit);
                    }
                    float limits{};
                    for (const auto& [index, bone] : state.lookChain) {
                        limits += bone->limit;
                    }
                    for (std::size_t link = 0; link < state.lookChain.size(); ++link) {
                        const auto& [index, bone] = state.lookChain[link];
                        auto& weight = state.lookWeights[link];
                        weight += ((on ? 1.0F : 0.0F) - weight) * std::min(1.0F, (on ? bone->onGain : bone->offGain) * seconds * 30);
                        auto* node = state.bones[index].node.get();
                        if (weight < 1e-3F || !node->parent || limits <= 0) {
                            continue;
                        }
                        const auto direction = aim - node->world.translate;
                        const float share = std::min(bone->limit, bone->limit / limits * turn);
                        node->local.rotate = ToMatrix(anim::AimLocal(ToNative(node->local).rotate, ToNative(node->parent->world).rotate,
                            bone->forward, { direction.x, direction.y, direction.z }, share, weight));
                        node->Update(update);
                    }
                } else if (state.head) {
                    auto* head = state.bones[*state.head].node.get();
                    float yaw{}, pitch{};
                    if (auto* look = LookTarget(actor); look && look != &actor && head->parent) {
                        // shortcut: aims at the target's origin plus a fixed eye height; use its head node if creatures need it.
                        const auto& eye = head->world.translate;
                        const auto aim = look->GetPosition() + RE::NiPoint3{ 0, 0, 96 } - eye;
                        yaw = std::clamp(Wrap(std::atan2(aim.x, aim.y) - heading), -1.2F, 1.2F);
                        pitch = std::clamp(std::atan2(aim.z, std::hypot(aim.x, aim.y)), -0.6F, 0.6F);
                    }
                    const float weight = animator.HeadTrack() ? 1.0F : 0.0F;
                    const float follow = std::min(1.0F, seconds * 5);
                    state.lookYaw += (yaw * weight - state.lookYaw) * follow;
                    state.lookPitch += (pitch * weight - state.lookPitch) * follow;
                    if (head->parent && std::abs(state.lookYaw) + std::abs(state.lookPitch) > 1e-3F) {
                        head->local.rotate = ToMatrix(anim::HeadTrackLocal(ToNative(head->local).rotate,
                            ToNative(head->parent->world).rotate, heading, state.lookYaw, state.lookPitch));
                        head->Update(update);
                    }
                }

                for (const auto& bone : state.bones) {
                    for (const auto& mirror : bone.mirrors) {
                        if (mirror->parent) {
                            mirror->local = ToEngine(anim::Relative(ToNative(bone.node->world), ToNative(mirror->parent->world)));
                            mirror->Update(update);
                        }
                    }
                }

                if (!state.sanityLogged) {
                    const auto origin = actor.GetPosition();
                    std::size_t shapes{};
                    std::string geometry = "none";
                    RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* shape) {
                        if (shapes++ == 0) {
                            const auto center = shape->worldBound.center - origin;
                            geometry = std::format("'{}' bound centre ({:.0f}, {:.0f}, {:.0f}) r {:.0f}{}", shape->name.c_str(), center.x, center.y,
                                center.z, shape->worldBound.fRadius, shape->GetAppCulled() ? " app-culled" : "");
                        }
                        return RE::BSVisitControl::kContinue;
                    });
                    state.sanityWait += seconds;
                    if (shapes > 0 || state.sanityWait > 5) {
                        state.sanityLogged = true;
                        const auto& pelvis = state.bones[state.pelvis].node->world.translate;
                        float mirrorError{};
                        for (const auto& bone : state.bones) {
                            for (const auto& mirror : bone.mirrors) {
                                mirrorError = std::max(mirrorError, (mirror->world.translate - bone.node->world.translate).Length());
                            }
                        }
                        std::string body = "no biped";
                        if (const auto& biped = actor.biped; biped) {
                            const auto& slot = *biped->GetBipObject(RE::BIPED_OBJECT::kBody);
                            body = std::format("ARMA {:08X} model '{}' 3D {}", slot.armorAddon ? slot.armorAddon->GetFormID() : 0,
                                slot.part ? slot.part->GetModel() : "", slot.partClone ? slot.partClone->name.c_str() : "none");
                            if (!slot.partClone && slot.part && *slot.part->GetModel()) {
                                // The engine attached nothing: read the model ourselves to tell a missing/unreadable file from an attach failure.
                                // Outside the model database: a demand that misses the cache loads the entry with our args, and the engine
                                // hands that root to the next actor 3D it loads (a plain node where the light update takes a BSFadeNode).
                                using Create = void (*)(RE::BSTSmartPointer<RE::BSResource::Stream>&, const char*,
                                    const RE::BSModelDB::DBTraits::ArgsType&, RE::NiPointer<RE::NiNode>&, std::uint32_t&);
                                static REL::Relocation<Create> create{ ids::CreateModel };
                                const char* path = slot.part->GetModel();
                                const auto file = _strnicmp(path, "meshes\\", 7) == 0 ? std::string(path) : std::string("Meshes\\") + path;
                                RE::BSTSmartPointer<RE::BSResource::Stream> stream;
                                const auto error = RE::BSResource::GetOrCreateStream(file.c_str(), stream);
                                RE::NiPointer<RE::NiNode> model;
                                std::uint32_t type{};
                                if (error == RE::BSResource::ErrorCode::kNone && stream) create(stream, file.c_str(), RE::BSModelDB::DBTraits::ArgsType{}, model, type);
                                fusionframework::files::Release(stream);
                                std::size_t modelShapes{};
                                if (model) {
                                    RE::BSVisit::TraverseScenegraphGeometries(model.get(), [&](RE::BSGeometry*) {
                                        ++modelShapes;
                                        return RE::BSVisitControl::kContinue;
                                    });
                                }
                                body += std::format(" (direct load: error {}, {} shapes)", std::to_underlying(error), model ? std::to_string(modelShapes) : "no node");
                            }
                        }
                        spdlog::info("AnimationBridge: {:08X}: pose after {:.1f}s: {} ({:.0f}, {:.0f}, {:.0f}) from actor; mirrors {} off their bone; {} shapes, first {}; body slot {}",
                            id, state.sanityWait, state.bones[state.pelvis].name, pelvis.x - origin.x, pelvis.y - origin.y, pelvis.z - origin.z,
                            mirrorError, shapes, geometry, body);
                    }
                } else if (state.limbsWait < 3 && (state.limbsWait += seconds) >= 3) {
                    // The extremities' settled pose in the actor's frame (x right, y forward, z up), to compare with offline replays.
                    const auto origin = actor.GetPosition();
                    const float facing = actor.data.angle.z;
                    std::string limbs;
                    for (const auto& bone : state.bones) {
                        const auto lower = Lower(bone.name);
                        const bool calf = lower.find("l calf") != std::string::npos;
                        if (!calf && lower.find("head") == std::string::npos && lower.find("l hand") == std::string::npos &&
                            lower.find("l foot") == std::string::npos) {
                            continue;
                        }
                        const auto offset = bone.node->world.translate - origin;
                        const float x = offset.x * std::cos(facing) - offset.y * std::sin(facing);
                        const float y = offset.x * std::sin(facing) + offset.y * std::cos(facing);
                        limbs += std::format(" | {} ({:.0f}, {:.0f}, {:.0f})", bone.name, x, y, offset.z);
                        if (calf) {
                            const auto& m = bone.node->local.rotate.entry;
                            limbs += std::format(" local rows [{:.2f} {:.2f} {:.2f}] [{:.2f} {:.2f} {:.2f}] [{:.2f} {:.2f} {:.2f}]", m[0].x, m[0].y,
                                m[0].z, m[1].x, m[1].y, m[1].z, m[2].x, m[2].y, m[2].z);
                        }
                    }
                    spdlog::info("AnimationBridge: {:08X}: limbs after 3s, base clip '{}' action '{}', look yaw {:.2f} pitch {:.2f}:{}", id, animator.BaseClip() ? animator.BaseClip()->name : "",
                        animator.ActionClip() ? animator.ActionClip()->name : "", state.lookYaw, state.lookPitch, limbs);
                    // The skin reads flattened bones from the tree's array, not from the nodes we pose.
                    RE::BSFlattenedBoneTree* flat{};
                    std::unordered_set<const RE::NiAVObject*> attached;
                    RE::BSVisit::TraverseScenegraphObjects(state.root.get(), [&](RE::NiAVObject* object) {
                        attached.insert(object);
                        auto* tree = flat ? nullptr : netimmerse_cast<RE::BSFlattenedBoneTree*>(object);
                        if (!tree) {
                            return RE::BSVisitControl::kContinue;
                        }
                        flat = tree;
                        int stale{}, withNode{};
                        float worst{};
                        std::string worstName;
                        for (std::int32_t i = 0; i < tree->boneCount; ++i) {
                            const auto& entry = tree->bone[i];
                            withNode += entry.node != nullptr;
                            for (const auto& bone : state.bones) {
                                if (_stricmp(bone.name.c_str(), entry.name.c_str()) != 0) {
                                    continue;
                                }
                                const float gap = (entry.world.translate - bone.node->world.translate).Length();
                                stale += gap > 1;
                                if (gap > worst) {
                                    worst = gap;
                                    worstName = bone.name;
                                }
                            }
                        }
                        spdlog::info("AnimationBridge: {:08X}: flattened tree '{}' {} bones ({} with nodes): {} posed bones off their array entry, worst '{}' {:.0f}",
                            id, tree->name.c_str(), tree->boneCount, withNode, stale, worstName, worst);
                        return RE::BSVisitControl::kContinue;
                    });
                    // What the rendered skin reads: BSSkin::Instance BoneA (+0x10) and BoneTransA (+0x28), BSTArray {buffer, capacity, size}.
                    // Both are raw and can outlive their nodes: read only what is in the actor's tree.
                    RE::BSVisit::TraverseScenegraphGeometries(state.root.get(), [&](RE::BSGeometry* geometry) {
                        const auto skin = reinterpret_cast<std::uintptr_t>(geometry->skinInstance.get());
                        if (!skin) {
                            return RE::BSVisitControl::kContinue;
                        }
                        const auto bones = *reinterpret_cast<RE::NiAVObject***>(skin + 0x10);
                        const auto boneCount = *reinterpret_cast<std::uint32_t*>(skin + 0x20);
                        const auto transforms = *reinterpret_cast<RE::NiTransform***>(skin + 0x28);
                        const auto transformCount = *reinterpret_cast<std::uint32_t*>(skin + 0x38);
                        int posed{}, mirrored{}, other{}, nulls{}, off{};
                        float worst{};
                        std::string worstName, others, nullInfo;
                        for (std::uint32_t i = 0; i < boneCount && i < 512; ++i) {
                            auto* node = bones[i];
                            if (!node) {
                                ++nulls;
                                const auto* target = i < transformCount ? transforms[i] : nullptr;
                                const auto address = reinterpret_cast<std::uintptr_t>(target);
                                const auto first = flat ? reinterpret_cast<std::uintptr_t>(&flat->bone[0].world) : 0;
                                const auto index = flat && address >= first ? (address - first) / sizeof(RE::BSFlattenedBoneTree::FlattenedBone) : 0;
                                if (!flat || !target || address < first || index >= static_cast<std::size_t>(flat->boneCount) ||
                                    (address - first) % sizeof(RE::BSFlattenedBoneTree::FlattenedBone) != 0) {
                                    if (nullInfo.size() < 600) {
                                        nullInfo += std::format(" [{} outside tree]", i);
                                    }
                                    continue;
                                }
                                const auto& entry = flat->bone[index];
                                float gap = -1;
                                for (const auto& bone : state.bones) {
                                    if (_stricmp(bone.name.c_str(), entry.name.c_str()) == 0) {
                                        gap = (entry.world.translate - bone.node->world.translate).Length();
                                    }
                                }
                                if (nullInfo.size() < 600) {
                                    nullInfo += std::format(" [{} -> '{}' node {} gap {:.0f}]", i, entry.name.c_str(), entry.node ? "yes" : "no", gap);
                                }
                                continue;
                            }
                            const BoundBone* match{};
                            bool asMirror{};
                            for (const auto& bone : state.bones) {
                                if (bone.node.get() == node) {
                                    match = &bone;
                                } else if (std::ranges::any_of(bone.mirrors, [&](const auto& m) { return m.get() == node; })) {
                                    match = &bone;
                                    asMirror = true;
                                }
                            }
                            if (!match) {
                                ++other;
                                if (others.size() < 200) {
                                    others += std::format(" '{}'", attached.contains(node) ? node->name.c_str() : "<not in the tree>");
                                }
                                continue;
                            }
                            ++(asMirror ? mirrored : posed);
                            if (i < transformCount && transforms[i]) {
                                const float gap = (transforms[i]->translate - match->node->world.translate).Length();
                                off += gap > 1;
                                if (gap > worst) {
                                    worst = gap;
                                    worstName = match->name;
                                }
                            }
                        }
                        spdlog::info("AnimationBridge: {:08X}: skin of '{}': {} bones ({} transforms): {} posed nodes, {} mirrors, {} null, {} other{}; {} transforms off the posed bone, worst '{}' {:.0f}; null entries:{}",
                            id, geometry->name.c_str(), boneCount, transformCount, posed, mirrored, nulls, other, others, off, worstName, worst, nullInfo);
                        return RE::BSVisitControl::kContinue;
                    });
                }

                for (const auto& property : animator.Properties()) {
                    if (const auto node = state.propertyNodes.find(property.track->node); node != state.propertyNodes.end()) {
                        ApplyProperty(node->second.get(), *property.track, property.value);
                    }
                }

                CueEffects(actor, profile, animator, output.cues, effects);
                StateSounds(actor, profile, animator, state, seconds, effects);
                UpdateFireOffsets(actor);
                FollowUpGunNodes(actor);
                // An FNV automatic keys only its first shot; the engine's AttackLoop fires the rest at the weapon's rate until the clip ended.
                const auto* gun = EquippedGun(actor);
                const auto* gunForm = gun ? gun->item.object->As<RE::TESObjectWEAP>() : nullptr;
                // An AttackLoop keys no shot at all (2ha rifles would fire nothing and keep every round): its first frame is the first.
                if (animator.ActionRole() == Role::AttackRanged && gun && !state.clipFired && anim::IsAttackLoop(*animator.ActionClip()) &&
                    std::ranges::none_of(effects, [](const Effect& effect) { return effect.kind == Effect::Kind::Fire; })) {
                    effects.push_back({ Effect::Kind::Fire });
                }
                if (animator.ActionRole() != Role::AttackRanged || state.ceaseFire || !gunForm ||
                    !gunForm->weaponData.flags.any(RE::WEAPON_FLAGS::kAutomatic)) {
                    if (state.autoFire >= 0) {
                        // The burst ended (release, clip end, death): Actor::SetAttackState would stop the loop leaving state 16.
                        effects.push_back({ Effect::Kind::StopFire });
                    }
                    state.autoFire = -1;
                } else {
                    const auto* ranged = gunForm->weaponData.rangedData;
                    const float interval = std::max(0.1F, ranged ? ranged->fireSeconds : 0.0F);
                    if (std::ranges::any_of(effects, [](const Effect& effect) { return effect.kind == Effect::Kind::Fire; })) {
                        state.autoFire = interval;
                    } else if (state.autoFire >= 0) {
                        for (state.autoFire -= seconds; state.autoFire <= 0; state.autoFire += interval) {
                            effects.push_back({ Effect::Kind::Fire });
                        }
                    }
                }
                if (output.finished) {
                    const auto end = anim::EndEvent(*output.finished);
                    if (!end.empty() && !(*output.finished == Role::Death && output.finishedHadDeathStop)) {
                        effects.push_back({ Effect::Kind::Event, std::string(end) });
                    }
                    for (const auto flight : *output.finished == Role::Land && state.descending ? std::vector<std::string_view>{}
                                                                                               : anim::FlightEndEvents(*output.finished)) {
                        effects.push_back({ Effect::Kind::Event, std::string(flight) });
                        const auto height = HeightAboveGround(actor, 20000);
                        spdlog::info("AnimationBridge: {:08X}: {} ended (fly state {}, z {:.0f}, {} u above ground): sent {}", id, anim::RoleName(*output.finished),
                            static_cast<std::uint32_t>(actor.flyState), actor.GetPositionZ(), height ? std::format("{:.0f}", *height) : "?", flight);
                    }
                    if (*output.finished == Role::Death) {
                        // DeathStop -> DeathStopHandler -> Actor::KillDying -> SetMotion(DYNAMIC); the keyframed bodies hold the last frame.
                        EnterDead(state, id, output.finishedHadDeathStop ? "clip's own DeathStop key" : "clip ended, DeathStop sent");
                    }
                }

                const auto action = animator.ActionRole();
                state.clipFired |= action == Role::AttackRanged &&
                    std::ranges::any_of(effects, [](const Effect& effect) { return effect.kind == Effect::Kind::Fire; });
                if (action == Role::AttackRanged && state.clipFired && state.phase == Phase::Alive && gun) {
                    graph.firedGun = gun->equipIndex.index;
                }

                graph.busy = state.rest || (action && anim::Busy(*action)) || state.phase == Phase::Recovering;
                // CanRangedAttack also asks IsAttackReady: a gun creature (sentry bot) has only attack_ranged clips.
                const bool hasAttack = profile.clips->Has(Role::Attack) || (gun && profile.clips->Has(Role::AttackRanged));
                graph.attackReady = !graph.busy && hasAttack;
                state.gateReason = graph.attackReady ? std::string()
                    : !hasAttack ? "no attack clip"
                    : state.phase == Phase::Recovering ? "getting up"
                    : state.rest ? "resting"
                    : std::format("busy with {} '{}'", anim::RoleName(*action), animator.ActionClip() ? animator.ActionClip()->name : "");
                graph.blocking = action == Role::Block;
                graph.mobile = inputs.style.variant != "hurt";
                graph.gun = gun != nullptr;
                graph.speed = inputs.speed;
                graph.base = animator.BaseRole();
                graph.action = action;
                graph.anchored = animator.Anchored();
                graph.clipSpeed = animator.BaseSpeed();
                graph.rate = animator.BaseRate();
                graph.yawRate = inputs.yawRate;
                graph.requiresDismount = state.phase != Phase::Alive || action == Role::Knockdown || action == Role::Death;
                PublishGraph(id, graph);
            } catch (const std::exception& error) {
                state.failed = true;
                state.failedNodes = NamedNodes(root);
                spdlog::error("AnimationBridge: Stopped {:08X} ({}): {}", id, profile.name, error.what());
            }
        }

        void RunEffects(RE::Actor& actor, const std::vector<Effect>& effects)
        {
            for (const auto& effect : effects) {
                switch (effect.kind) {
                case Effect::Kind::Event:
                    SendEvent(actor, effect.tag, effect.payload);
                    break;
                case Effect::Kind::Sound:
                    if (auto* audio = RE::BSAudioManager::GetSingleton()) {
                        RE::BSSoundHandle handle;
                        if (audio->GetSoundHandle(handle, effect.sound, 0.0F, 0x10)) {
                            handle.SetPosition(actor.GetPosition());
                            if (const auto* root = actor.Get3D()) {
                                handle.SetObjectToFollow(root);
                            }
                            handle.Play();
                        } else if (static std::unordered_set<RE::TESFormID> warned; warned.insert(effect.sound->GetFormID()).second) {
                            spdlog::warn("AnimationBridge: {:08X}: no sound handle for SNDR {:08X} (missing or undecodable audio file?)", actor.GetFormID(),
                                effect.sound->GetFormID());
                        }
                    }
                    break;
                case Effect::Kind::Fire:
                    FireGun(actor);
                    break;
                case Effect::Kind::StopFire:
                    StopGunSounds(actor);
                    break;
                case Effect::Kind::Motion:
                    if (auto* root = actor.Get3D()) {
                        WritePhysics(actor, [&] { SetMotion(root, effect.preset); });
                    }
                    break;
                case Effect::Kind::DeathMotion:
                    // KillImpl's graphless death path, which the bridge's ActionDeathWait answer skipped: notify, update, dynamic.
                    if (auto* root = actor.Get3D()) {
                        WritePhysics(actor, [&] {
                            using Fn = bool (*)(RE::TESObjectREFR&, bool);
                            static REL::Relocation<Fn> notify{ ids::NotifyDynamicMovement };
                            notify(actor, true);
                            RE::NiUpdateData update;
                            root->Update(update);
                            SetMotion(root, 1);
                        });
                    }
                    break;
                case Effect::Kind::AddRagdoll:
                    AddRagdoll(actor, effect.preset);
                    LogBodies(actor, effect.preset == 1 ? "added to world (dead: dynamic)" : "added to world (alive: keyframed)");
                    break;
                case Effect::Kind::LogBodies:
                    LogBodies(actor, effect.tag);
                    break;
                case Effect::Kind::EnsureRagdoll:
                    switch (FindRagdoll(actor)) {
                    case RagdollPlace::Missing: {
                        AddRagdoll(actor, effect.preset);
                        static std::unordered_map<RE::TESFormID, int> readded;  // RunEffects runs on the main thread only
                        if (const int count = ++readded[actor.GetFormID()]; count <= 5 || count % 50 == 0) {
                            LogBodies(actor, std::format("re-added #{} ({})", count, effect.tag));
                        }
                        break;
                    }
                    case RagdollPlace::OtherWorld:
                        // Actor::MoveHavok instances the bodies in the new world; until it has run they can't be added there.
                        spdlog::info("AnimationBridge: {:08X}: ragdoll still instanced in another world ({}); next check", actor.GetFormID(), effect.tag);
                        break;
                    default:
                        break;
                    }
                    break;
                case Effect::Kind::Position:
                    actor.SetPosition(effect.point, true);
                    break;
                case Effect::Kind::Move:
                    actor.Move(effect.value, effect.point, false);
                    break;
                case Effect::Kind::Heading:
                    actor.SetHeading(effect.value);
                    break;
                case Effect::Kind::Response:
                    SetResponse(actor);
                    break;
                case Effect::Kind::Impulse:
                    // DoKnockExplosion's own order: SetMotion, NiAVObject::Update, then the impulse from the source in Havok units.
                    if (auto* root = actor.Get3D()) {
                        WritePhysics(actor, [&] {
                            RE::NiUpdateData update;
                            root->Update(update);
                            using Fn = void (*)(RE::NiAVObject*, const float*, float, void*);
                            static REL::Relocation<Fn> impulse{ ids::AddExplosionImpulse };
                            constexpr float toHavok = 0.0142875F;  // the engine's game-unit -> Havok scale (OG and AE DoKnockExplosion)
                            alignas(16) const float source[4]{ effect.point.x * toHavok, effect.point.y * toHavok, effect.point.z * toHavok, 0 };
                            impulse(root, source, effect.value, nullptr);
                        });
                    }
                    break;
                }
            }
        }

        // UpdateMovement_Primary ticks the movement controller only for an actor with a graph manager (see GameIDs.h), so a
        // graphless actor never moves or turns. For a bridged one this runs the original's non-graph path itself: tick the
        // controller, publish the speed, then ModifyMovementData + tweener + ApplyMovementDelta. Knockdown, ragdoll and death
        // keep the original.
        void UpdateMovement(RE::Actor* actor, float seconds)
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> graph;
            void* controller = Find(actor) ? actor->movementController.get() : nullptr;
            if (!controller || !actor->currentProcess || seconds <= 0 || actor->IsDead(false) || actor->knockState != 0 ||
                actor->GetAnimationGraphManagerImpl(graph)) {
                originalUpdateMovement(actor, seconds);
                return;
            }
            struct alignas(16) SmallDelta  // MovementHandlerOutputDataSmallDelta (0x40)
            {
                RE::MovementData data;
                float timeDelta{};
            };
            SmallDelta delta{};
            RE::MovementTweenerOutputData tween{};
            using SmallDeltaFn = void (*)(void*, float, SmallDelta*, RE::MovementTweenerOutputData*);
            (*static_cast<SmallDeltaFn* const*>(controller))[7](controller, seconds, &delta, &tween);
            auto& out = delta.data;
            const auto ok = [](const RE::NiPoint3& point) { return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z); };
            if (!ok(out.movementRotation) || !ok(out.rotationSpeed) || !std::isfinite(out.movementSpeed)) {
                out = {};
            }
            // A steered flyer in takeoff or cruise (fly states 1, 2): the rider's heading and speed replace the controller's
            // output, and in cruise the rider's climb is added (the takeoff clip climbs by itself). The landing and its
            // descent keep their own motion. Left on the controller's output, a ridden dragon in a fight goes
            // 10 -> 1250 -> 16800 u/s in three seconds, and the cells streaming past crash the game.
            std::optional<flight::Steer> steer;
            const auto flyState = static_cast<std::uint32_t>(actor->flyState);
            if (flyState == 1 || flyState == 2) {
                const std::lock_guard lock(moveMutex);
                if (const auto found = flightSteers.find(actor->GetFormID()); found != flightSteers.end()) {
                    if (std::chrono::steady_clock::now() < found->second.until) {
                        steer = found->second.steer;
                    } else {
                        flightSteers.erase(found);
                    }
                }
            }
            if (steer) {
                out.movementSpeed = steer->speed;
                out.movementRotation = {};  // relative to its facing: straight ahead (a world heading flies it crabwise)
                out.rotationSpeed = { 0, 0, flight::SteerTurnRate(steer->heading, actor->GetHeading()) };
            }
            {
                // A graph in an idle state gives no locomotion, so a moving package waits for the IDLE (CutCake at a package's end).
                const std::shared_lock lock(graphMutex);
                if (const auto found = graphStates.find(actor->GetFormID()); found != graphStates.end() && found->second.anchored) {
                    out.movementSpeed = 0;
                    out.rotationSpeed = {};
                }
            }
            static REL::Relocation<void (*)(RE::AIProcess*, float)> setDesiredSpeed{ ids::SetDesiredSpeed };
            static REL::Relocation<void (*)(const RE::NiPoint3*, RE::NiPoint3*)> computeDirection{ ids::ComputeDirection };
            setDesiredSpeed(actor->currentProcess, out.movementSpeed);
            if (Flying(*actor)) {
                // The original's graph branch: a flyer also publishes heading, pitch and roll (and their rates) on its process.
                using SetFloat = void (*)(RE::AIProcess*, float);
                static REL::Relocation<SetFloat> setDirection{ ids::SetDirection }, setPitch{ ids::SetPitch },
                    setPitchSpeed{ ids::SetPitchRotationSpeed }, setRoll{ ids::SetRoll }, setRollSpeed{ ids::SetRollRotationSpeed },
                    setHeadingSpeed{ ids::SetHeadingRotationSpeed };
                setDirection(actor->currentProcess, out.movementRotation.z);
                setPitch(actor->currentProcess, out.movementRotation.x);
                setPitchSpeed(actor->currentProcess, out.rotationSpeed.x);
                setRoll(actor->currentProcess, out.movementRotation.y);
                setRollSpeed(actor->currentProcess, out.rotationSpeed.y);
                setHeadingSpeed(actor->currentProcess, out.rotationSpeed.z);
            }
            RE::NiPoint3 direction;
            computeDirection(&out.movementRotation, &direction);
            const float step = out.movementSpeed >= 5 ? out.movementSpeed * seconds : 0;
            RE::NiPoint3 move{ direction.x * step, direction.y * step, direction.z * step };
            RE::NiPoint3 turn{ out.rotationSpeed.x * seconds, out.rotationSpeed.y * seconds, out.rotationSpeed.z * seconds };
            actor->ModifyMovementData(seconds, move, turn);
            if (steer && flyState == 2) {
                move.z += steer->climb * seconds;
            }
            move += tween.velocity * seconds;
            turn += tween.rotationSpeed * seconds;
            const float applied = std::hypot(move.x, move.y) / seconds;
            std::optional<Role> action;
            {
                const std::shared_lock lock(graphMutex);
                if (const auto found = graphStates.find(actor->GetFormID()); found != graphStates.end()) {
                    action = found->second.action;
                }
            }
            const bool acting = action.has_value();
            float faced{};
            if (const auto target = actor->IsInCombat() ? actor->currentCombatTarget.get() : RE::NiPointer<RE::Actor>()) {
                const auto to = target->GetPosition() - actor->GetPosition();
                faced = anim::FaceTargetTurn(Wrap(std::atan2(to.x, to.y) - actor->GetHeading()), out.rotationSpeed.z, out.movementSpeed, action, seconds);
                turn.z += faced;
            }
            {
                const std::lock_guard lock(moveMutex);
                auto& sample = moveSamples[actor->GetFormID()];
                sample.requested += out.movementSpeed;
                sample.applied += applied;
                sample.turnRequested += out.rotationSpeed.z;
                sample.turnApplied += turn.z / seconds;
                sample.faceTarget += faced != 0;
                ++sample.frames;
                if (acting) {
                    ++sample.actionFrames;
                    sample.moveHeld += out.movementSpeed >= 5 && applied < 1;
                    sample.turnHeld += std::abs(out.rotationSpeed.z) > 0.05F && std::abs(turn.z / seconds) < 0.01F;
                }
                if (const auto found = pendingMotion.find(actor->GetFormID()); found != pendingMotion.end()) {
                    move += found->second.delta;
                    pendingMotion.erase(found);
                }
                if (const auto found = descents.find(actor->GetFormID()); found != descents.end()) {
                    // A landing flyer (Descend): the bridge's sink instead of the flight path's climb, never below ground. In combat
                    // it glides to its landing goal, timed to arrive as the sink ends; otherwise it slows the flight path's glide.
                    const auto& descent = found->second;
                    float rate = descent.rate;
                    if (descent.goal) {
                        const auto position = actor->GetPosition();
                        const RE::NiPoint3 to{ descent.goal->x - position.x, descent.goal->y - position.y, 0 };
                        const float distance = std::hypot(to.x, to.y);
                        // Far from the goal it sinks slower, so it reaches the goal before the ground.
                        const float glideTime = distance / descentGoalGlide;
                        if (glideTime > 0 && descent.height > 0 && descent.height < std::numeric_limits<float>::max()) {
                            rate = std::max(rate, -descent.height / glideTime);
                        }
                        const float timeLeft = rate < 0 ? std::max(descent.height / -rate, 0.25F) : 0.25F;
                        const float glide = std::min({ distance, descentGoalGlide * seconds, distance / timeLeft * seconds });
                        move.x = distance > 1 ? to.x / distance * glide : 0;
                        move.y = distance > 1 ? to.y / distance * glide : 0;
                    } else if (const float glide = std::hypot(move.x, move.y), cap = descentGlide * seconds; glide > cap) {
                        move.x *= cap / glide;
                        move.y *= cap / glide;
                    }
                    move.z = std::max(rate * seconds, -std::max(0.0F, descent.height));
                }
            }
            actor->ApplyMovementDelta(seconds, RE::NiPoint3A{ move.x, move.y, move.z }, turn);
        }

        // After Actor::UpdateMagic (fusionframework::actors::OnUpdateMagic).
        void UpdateActor(RE::Actor* actor, float)
        {
            const bool bridged = Find(actor) != nullptr;
            beasttail::Tick(actor, bridged);
            if (!bridged) {
                return;
            }
            const auto id = actor->GetFormID();
            {
                const std::lock_guard lock(playbackMutex);
                if (!queued.insert(id).second) {
                    return;
                }
            }
            F4SE::GetTaskInterface()->AddTask([handle = actor->GetHandle(), id] {
                const auto reference = handle.get();
                auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
                std::vector<Effect> effects;
                {
                    const std::lock_guard lock(playbackMutex);
                    queued.erase(id);
                    const auto* profile = Find(actor);
                    if (!profile) {
                        actors.erase(id);
                        return;
                    }
                    using Clock = float (*)(RE::ProcessLists*);
                    static REL::Relocation<Clock> clock{ ids::SystemTimeClock };
                    Play(*actor, *profile, clock(RE::ProcessLists::GetSingleton()), effects);
                }
                RunEffects(*actor, effects);
            });
        }

        bool RiderArmed(RE::Actor& mount)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->GetMountHandle().get().get() != &mount || !player->GetWeaponMagicDrawn()) {
                return false;
            }
            RE::BGSObjectInstance item{ nullptr, nullptr };
            player->GetEquippedItem(&item, RE::BGSEquipIndex{ 0 });
            const auto* weapon = item.object ? item.object->As<RE::TESObjectWEAP>() : nullptr;
            return weapon && weapon->weaponData.type != RE::WEAPON_TYPE::kHandToHand;
        }

        bool DoAction(void* mediator, ActionData* data)
        {
            auto* actor = data && data->ref ? data->ref->As<RE::Actor>() : nullptr;
            const auto* profile = Find(actor);
            const std::uint32_t action = data && data->action ? data->action->GetFormID() : 0;
            if (!profile || !action) {
                return originalDoAction(mediator, data);
            }
            using GetEvent = bool (*)(void*, ActionData*);
            using SetStates = void (*)(ActionData*);
            using SetStatesAfter = void (*)(ActionData*, bool);
            static REL::Relocation<GetEvent> getEvent{ ids::DoActionGetEvent };
            static REL::Relocation<SetStates> before{ ids::SetStatesBeforeAction };
            static REL::Relocation<SetStatesAfter> after{ ids::SetStatesAfterAction };

            const bool testOnly = (data->flags & 1) != 0;
            const bool interpreted = getEvent(mediator, data);
            const std::string event = data->output.animEvent.c_str() ? data->output.animEvent.c_str() : "";
            const auto log = [&](const char* result, std::optional<Role> role) {
                // Death, knockdown, getup and attacks always log (KillImpl's ActionDeathWait answer decides who ragdolls the
                // body; attacks are what combat is judged by). The rest log 5 times per actor, action and result, then every 50th:
                // per-frame retries (ActionSprintStart) would use up the budget in the first minute.
                const bool always = role && (*role == Role::Death || *role == Role::Knockdown || *role == Role::GetUp ||
                    ((*role == Role::Attack || *role == Role::PowerAttack || *role == Role::AttackRanged) && profile->clips->Has(*role)));
                int seen{};
                {
                    const std::lock_guard lock(queryMutex);
                    seen = ++actionLogCounts[(static_cast<std::uint64_t>(actor->GetFormID()) << 32) ^ (static_cast<std::uint64_t>(action) << 8) ^
                        (std::hash<std::string_view>{}(result) & 0xFF)];
                }
                if (always || seen <= 5 || seen % 50 == 0) {
                    spdlog::info("AnimationBridge: DoAction {:08X} action {:06X} event '{}' interpreted {} role {}: {} (#{})", actor->GetFormID(), action, event,
                        interpreted, role ? anim::RoleName(*role) : "-", result, seen);
                }
            };
            if (anim::IsPaired(event)) {
                log("paired, left to the engine", std::nullopt);
                return originalDoAction(mediator, data);
            }
            if (anim::IsIdleStop(action)) {
                const std::lock_guard lock(playbackMutex);
                requests.try_emplace(actor->GetFormID(), Request{ Role::SpecialIdle, {}, true });
                return true;
            }
            // Flying races that also walk: ActionHoverStop (Actor::StopHover) waits for FlightCruising; ActionLand (the char controller
            // touching ground) would cut the flight landing clip, whose end sends FlightLanded.
            constexpr std::uint32_t hoverStop = 0x03B4E6, landed = 0x0937F5;
            if ((action == hoverStop || action == landed) && profile->flies && profile->walks) {
                if (testOnly) {
                    data->flags = 2;
                    return true;
                }
                before(data);
                if (action == hoverStop) {
                    const std::lock_guard lock(playbackMutex);
                    requests.try_emplace(actor->GetFormID(), Request{ Role::Hover, {}, true });
                }
                after(data, true);
                log(action == hoverStop ? "hover stopped" : "landed, flight landing clip keeps playing", std::nullopt);
                return true;
            }
            // Actions a graph accepts without playing anything of its own (Fallout4.esm AACT ids).
            constexpr std::uint32_t sprintStart = 0x03B4A7, sprintStop = 0x013219, rightRelease = 0x013454, leftRelease = 0x013451,
                                    rightInterrupt = 0x013456;
            if (action == sprintStart && !profile->clips->Has(Role::Sprint)) {
                // Without a sprint clip, refuse it like a creature graph without sprint (vanilla behemoths never sprint).
                // Accepted, IsSprinting gives the movement type's sprint speed (troll 300 -> 600 u/s) and the run clip at 2.2x.
                bool first{};
                {
                    const std::lock_guard lock(queryMutex);
                    first = sprintRefused.insert(actor->GetFormID()).second;
                }
                if (first) {
                    spdlog::info("AnimationBridge: DoAction {:08X}: sprint refused (no sprint clip); further retries are not logged", actor->GetFormID());
                }
                return false;
            }
            if (action == sprintStart || action == sprintStop || action == rightRelease || action == leftRelease || action == rightInterrupt) {
                if (testOnly) {
                    data->flags = 2;
                    return true;
                }
                before(data);
                const auto id = actor->GetFormID();
                if (action == sprintStart || action == sprintStop) {
                    // MovementHandlerAgentSprintActionTrigger::DoSprintAction sends these every frame until Actor::UpdateSprinting has
                    // copied graph IsSprinting (id 11) into the sprint move-mode bit; that bit gives the movement type its sprint speeds.
                    const std::unique_lock lock(graphMutex);
                    graphStates[id].sprinting = action == sprintStart;
                } else {
                    const std::lock_guard lock(playbackMutex);
                    if (action == rightInterrupt) {
                        // CombatAnimation INTERRUPT_ATTACK (a charge attack whose target left the heading cone): cut it, send attackStop.
                        Request stop{ Role::Attack, {}, true };
                        if (const auto pending = requests.find(id); pending != requests.end() && !pending->second.stop) {
                            stop.dropped = std::move(pending->second.dropped);
                            stop.dropped.push_back(pending->second.role);
                        }
                        requests[id] = std::move(stop);
                    } else {
                        // STOP_ATTACK / STOP_FIRING / FIRE_RELEASE and STOP_BLOCK: end a held attack loop, lower the block.
                        releases[id] |= action == rightRelease ? 1 : 2;
                    }
                }
                after(data, true);
                log(action == sprintStart ? "sprinting" : action == sprintStop ? "sprint stopped"
                    : action == rightInterrupt ? "attack interrupted" : action == rightRelease ? "attack released" : "block released", std::nullopt);
                return true;
            }
            // A named IDLE (AIProcess::SetupSpecialIdle) plays the clip the catalog tags with its event, whatever action carries it.
            const auto tagged = data->output.animObjIdle ? profile->clips->ForEvent(Role::SpecialIdle, event) : std::nullopt;
            auto role = tagged ? std::optional(profile->clips->Info(*tagged).role) : anim::RoleForEvent(event);
            if (!role || !profile->clips->Has(*role)) {
                role = anim::RoleForAction(action);
                // What HasAction answered for (CombatBehaviorContextBlock sends START_BLOCK as ActionLeftAttack).
                if (const auto combat = anim::CanExecuteRole(action); combat && profile->clips->Has(*combat)) {
                    role = combat;
                }
            }
            // PlayerControls::DoAction sends the player's attack input to every action-interested actor, the mount included. A rider
            // with a drawn weapon attacks himself (Skyrim 1.6+ mounted combat); only a sheathed or unarmed rider's input is the horse's.
            if (role && (*role == Role::Attack || *role == Role::PowerAttack || *role == Role::AttackRanged) && RiderArmed(*actor)) {
                log("rider armed, left to the rider", role);
                return false;
            }
            if (role && GunMeleeWithoutClip(*actor, *profile, *role)) {
                log("refused: gun holder without a melee clip of its weapon type", role);
                return false;
            }
            // Draw/sheathe without a clip still has to complete: the request finds no clip and sends weaponDraw / weaponSheathe
            // (WeaponDrawHandler -> SetWeaponMagicDrawn), else combat re-sends ActionDraw every frame and never attacks.
            const bool playable = role && (profile->clips->Has(*role) || *role == Role::Knockdown || *role == Role::Equip || *role == Role::Unequip);
            if (!playable || (actor->IsDead(false) && *role != Role::Death)) {
                log("no clip", role);
                return originalDoAction(mediator, data);
            }
            if (testOnly) {
                data->flags = 2;
                return true;
            }
            // A named IDLE plays while moving too: the Animator anchors it and the actor holds still for it.
            if (*role == Role::SpecialIdle && (actor->IsInCombat() || (!tagged && actor->GetDesiredSpeed() > 1))) {
                // ActionIdle (013002) means "be idle" (the IDLE tree answers CyclicFreeze / CyclicCrossBlend). A special idle here
                // makes the actor busy, its end event PickNewIdle asks for the next ActionIdle, and combat AI never gets
                // IsAttackReady; while moving its in-place legs slide. Accepted with the base idle/locomotion instead.
                before(data);
                after(data, true);
                log("accepted, no special idle (in combat or moving)", role);
                return true;
            }
            if (*role == Role::Reload) {
                // Combat re-sends ActionReload every frame until the magazine fills; restarting the clip each time keeps its end
                // (reloadComplete) from ever coming: 5-round rifles run dry and their super mutants fight unarmed.
                const std::shared_lock lock(graphMutex);
                if (const auto found = graphStates.find(actor->GetFormID()); found != graphStates.end() && found->second.action == Role::Reload) {
                    before(data);
                    after(data, true);
                    log("accepted, reload already playing", role);
                    return true;
                }
            }
            if ((*role == Role::Attack || *role == Role::PowerAttack) && event.empty() && actor->race && actor->race->attackDataMap) {
                // No IDLE tree answered: name a race attack so SetStatesAfterAction finds attack data and starts the melee attack.
                for (const auto& [name, attack] : actor->race->attackDataMap->attackDataMap) {
                    const auto lower = Lower(name.c_str());
                    if (lower.starts_with(*role == Role::PowerAttack ? "attackpowerstart" : "attackstart")) {
                        data->output.animEvent = name;
                        break;
                    }
                }
            }
            std::string requestEvent = data->output.animEvent.c_str() ? data->output.animEvent.c_str() : "";
            if (*role == Role::Jump && requestEvent.empty()) {
                const std::shared_lock lock(graphMutex);
                const auto found = graphStates.find(actor->GetFormID());
                requestEvent = found == graphStates.end() ? anim::JumpEvent(0, false) : anim::JumpEvent(found->second.speed, found->second.sprinting);
            }
            before(data);
            bool enqueued = true;
            {
                const std::lock_guard lock(playbackMutex);
                Request request{ *role, std::move(requestEvent) };
                if (*role == Role::AttackRanged) {
                    request.fireIndex = static_cast<std::uint32_t>(data->data);
                }
                const auto pending = requests.find(actor->GetFormID());
                if (pending != requests.end() && !pending->second.stop && *role == Role::SpecialIdle) {
                    enqueued = false;  // an idle never displaces a queued attack (the attack would lose its attackStop)
                } else {
                    if (pending != requests.end() && !pending->second.stop) {
                        request.dropped = std::move(pending->second.dropped);
                        request.dropped.push_back(pending->second.role);
                    }
                    requests[actor->GetFormID()] = std::move(request);
                }
            }
            if (!enqueued) {
                after(data, true);
                log("accepted, not queued: another action is pending", role);
                return true;
            }
            if (anim::Busy(*role)) {
                const std::unique_lock lock(graphMutex);
                auto& graph = graphStates[actor->GetFormID()];
                graph.busy = true;
                graph.attackReady = false;
            }
            after(data, true);
            log(*role == Role::AttackRanged ? std::format("playing, equip index {}", data->data).c_str() : "playing", role);
            return true;
        }

        using RunActionGetFileFn = bool (*)(RE::Actor*, ActionData*, RE::BSFixedString*, bool);
        RunActionGetFileFn originalRunActionGetFile{};

        // AIProcess::SetupSpecialIdle (Papyrus PlayIdle, scenes, dialogue, packages) starts a named IDLE here, and this gives up at once
        // without a graph manager. A bridged actor's IDLE is run through DoAction instead of tested and sent to a graph, so the bridge
        // plays its clip and SetupSpecialIdle still sees it start (the script gets true). An IDLE no clip answers keeps the engine path.
        bool RunActionGetFile(RE::Actor* actor, ActionData* data, RE::BSFixedString* file, bool allowReleased)
        {
            const auto* idle = data ? data->output.animObjIdle : nullptr;
            const auto* profile = idle ? Find(actor) : nullptr;
            const std::string_view event = profile && data->output.animEvent.c_str() ? data->output.animEvent.c_str() : "";
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> graph;
            if (event.empty() || actor->GetAnimationGraphManagerImpl(graph)) {
                return originalRunActionGetFile(actor, data, file, allowReleased);
            }
            if (!profile->clips->ForEvent(Role::SpecialIdle, event)) {
                bool first{};
                {
                    const std::lock_guard lock(queryMutex);
                    first = actionLogCounts.emplace((static_cast<std::uint64_t>(actor->GetFormID()) << 32) ^ (static_cast<std::uint64_t>(idle->GetFormID()) << 8) ^ 0x5A, 1).second;
                }
                if (first) {
                    spdlog::info("AnimationBridge: {:08X}: IDLE {:08X} event '{}' names no clip (a catalog written before IDLE events needs a regen)",
                        actor->GetFormID(), idle->GetFormID(), event);
                }
                return originalRunActionGetFile(actor, data, file, allowReleased);
            }
            data->flags = 0;
            using DoIt = bool (*)(ActionData*);  // TESActionData::DoIt, vtable slot 5 on both runtimes
            return reinterpret_cast<DoIt>(static_cast<void**>(data->vtable)[5])(data);
        }

        // Knock explosions reach here through the task queue (AIProcess::KnockExplosion); for an actor without a graph ragdoll the engine only pushes the char
        // controller, so a bridged actor gets the bridge knockdown (dynamic body + the same explosion impulse) instead.
        void KnockExplosion(RE::AIProcess* process, RE::Actor* actor, const RE::NiPoint3* source, float magnitude)
        {
            using CanKnockDown = bool (*)(RE::Actor*, bool);
            static REL::Relocation<CanKnockDown> canKnockDown{ ids::CanKnockDown };
            // The engine body bails without a middle-high process before it asks CanKnockDown.
            if (!process || !process->middleHigh || !Find(actor) || !source || actor->IsDead(false) || !canKnockDown(actor, false)) {
                return originalKnockExplosion(process, actor, source, magnitude);
            }
            // In the air there is no floor to fall on: the dynamic body would drop out of the sky and kill whoever stands below.
            // 0x400 is the race flag Not Pushable. Skyrim gives it to its dragons: nothing knocks them over, perched or standing.
            if (Flying(*actor) || (actor->race && (actor->race->data.flags & 0x400) != 0)) {
                return;
            }
            spdlog::info("AnimationBridge: {:08X}: knock explosion, magnitude {:.1f}: bridge knockdown", actor->GetFormID(), magnitude);
            const std::lock_guard lock(playbackMutex);
            Request knockdown{ Role::Knockdown, {}, false, *source, magnitude };
            if (const auto pending = requests.find(actor->GetFormID()); pending != requests.end() && !pending->second.stop) {
                knockdown.dropped = std::move(pending->second.dropped);  // their end events still go out
                knockdown.dropped.push_back(pending->second.role);
            }
            requests[actor->GetFormID()] = std::move(knockdown);
        }

        using HasActionFn = bool (*)(void*, RE::TESObjectREFR*, RE::BGSAction*);
        HasActionFn originalHasAction{};

        // CombatAnimation::CanExecute asks whether the actor's IDLE tree has the action; a graphless race has no IDLE root, so block,
        // dodge and the flip throw are never chosen. A bridged actor answers from its clips; DoAction then plays the role.
        bool HasAction(void* manager, RE::TESObjectREFR* ref, RE::BGSAction* action)
        {
            if (originalHasAction(manager, ref, action)) {
                return true;
            }
            auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
            const auto* profile = Find(actor);
            const auto role = profile && action ? anim::CanExecuteRole(action->GetFormID()) : std::nullopt;
            if (!role || !profile->clips->Has(*role)) {
                return false;
            }
            bool first{};
            {
                const std::lock_guard lock(queryMutex);
                first = actionLogCounts.emplace((static_cast<std::uint64_t>(actor->GetFormID()) << 32) ^ (static_cast<std::uint64_t>(action->GetFormID()) << 8) ^ 0xA5, 1).second;
            }
            if (first) {
                spdlog::info("AnimationBridge: HasAction {:08X} action {:06X}: yes, {} clip (CombatAnimation::CanExecute)", actor->GetFormID(), action->GetFormID(),
                    anim::RoleName(*role));
            }
            return true;
        }

        // The 1.10.163 and 1.11.240 bodies use the same offsets (see GameIDs.h).
        struct CombatAttackData
        {
            RE::BGSAttackData* attack;  // 00
            RE::NiPoint3 vector;        // 08 root travel to the HitFrame, x actor scale
            RE::NiPoint3 translation;   // 14 root travel over the clip, x actor scale
            float distance;             // 20 |vector| unscaled; -1 = motion-driven
            float time;                 // 24 seconds to the HitFrame; <= 0 = never chosen
            float recovery[2];          // 28 AITimer
        };
        static_assert(sizeof(CombatAttackData) == 0x30);

        struct AttackArray  // BSTArray<CombatAttackData>
        {
            CombatAttackData* data;
            std::uint32_t capacity;
            std::uint32_t pad0C;
            std::uint32_t size;
            std::uint32_t pad14;
        };
        static_assert(sizeof(AttackArray) == 0x18);

        struct MeleeContext  // CombatBehaviorContextMelee head
        {
            AttackArray attacks;  // 00
            AttackArray charges;  // 18 charge attacks (flag 8): the charge clip's hit data
            std::uint32_t type;   // 30
            float reach;          // 34
            float minDistance;    // 38
            float maxDistance;    // 3C < 0: StartAttack / StartChargeAttack return null
        };

        // RemovePart takes a held weapon's parent for the weapon's own attach node (WeaponUtils::GetWeaponBoneName: FO4's WEAPON
        // holds nothing else) and detaches every child of it. Under a bone that sweeps the bone itself. A converted super
        // mutant's gun takes Bip01 R Hand's fingers and its Weapon node on every draw: freed skin bones stretch the mesh, the
        // new gun hangs from the detached Weapon node, and a later attach crashes on it. So when the weapon hangs from any
        // other node, it is detached from that node first, and RemovePart then queues only its own detach (a parentless clone
        // takes its simple path).
        using RemovePartFn = void (*)(RE::BipedAnim*, RE::BIPOBJECT*, bool);
        RemovePartFn originalRemovePart{};

        bool WeaponAttachNode(const RE::BSFixedString& name)
        {
            static constexpr std::array names{ "Weapon", "WeaponLeft", "WeaponSword", "WeaponDagger", "WeaponAxe", "WeaponMace", "WeaponBack", "WeaponBow" };
            return std::ranges::any_of(names, [&](const char* weapon) { return _stricmp(name.c_str(), weapon) == 0; });
        }

        void RemovePart(RE::BipedAnim* biped, RE::BIPOBJECT* object, bool queue)
        {
            auto* clone = object ? object->partClone.get() : nullptr;
            auto* parent = clone ? clone->parent : nullptr;
            const auto* form = object ? object->parent.object : nullptr;
            if (parent && form && form->GetFormType() == RE::ENUM_FORM_ID::kWEAP && !WeaponAttachNode(parent->name)) {
                const auto owner = biped ? biped->actorRef.get() : nullptr;
                spdlog::info("AnimationBridge: {:08X}: {:08X}'s 3D hangs from '{}' ({} children), not a weapon node; detached alone",
                    owner ? owner->GetFormID() : 0, form->GetFormID(), parent->name.c_str(), parent->children.size());
                parent->DetachChild(clone);  // the BIPOBJECT's partClone keeps it alive
            }
            originalRemovePart(biped, object, queue);
        }

        // Combat runs one Gun tree per race equip slot; each asks CanRangedAttack(its index), whose IsAttackReady half is one answer
        // for the whole actor. The bridge answers it false through every action clip, so the gatling's 3.3 s AttackSpin holds the
        // sentry bot's launcher off (25 gatling shots, 1 missile). Once the playing ranged clip has fired, another gun may
        // start; its DoAction replaces the clip. The engine's own state checks still apply.
        using CanRangedAttackFn = bool (*)(RE::Actor*, std::uint32_t);
        CanRangedAttackFn originalCanRangedAttack{};

        bool RangedAttackAllowed(RE::Actor* actor, std::uint32_t index)
        {
            const bool allowed = originalCanRangedAttack(actor, index);
            if (allowed || !actor || !actor->race || !races.contains(actor->race)) {
                return allowed;
            }
            {
                const std::shared_lock lock(graphMutex);
                const auto found = graphStates.find(actor->GetFormID());
                if (found == graphStates.end() || !found->second.firedGun || *found->second.firedGun == index) {
                    return false;
                }
            }
            if (actor->boolFlags.underlying() & 0x100000) {
                return false;
            }
            auto* process = actor->currentProcess ? actor->currentProcess->middleHigh : nullptr;
            if (!process) {
                return false;
            }
            for (const auto& equipped : process->equippedItems) {
                if (equipped.equipIndex.index == index && equipped.data) {
                    const auto state = static_cast<std::uint32_t>(static_cast<const RE::EquippedWeaponData*>(equipped.data.get())->attackState);
                    return state == 0 || state == 13 || state == 17;
                }
            }
            return false;
        }

        bool CanRangedAttack(RE::Actor* actor, std::uint32_t index)
        {
            const bool allowed = RangedAttackAllowed(actor, index);
            if (actor && actor->race && races.contains(actor->race)) {
                CountGunQuery(actor->GetFormID(), index, allowed ? GunQuery::Allowed : GunQuery::Asked);
            }
            return allowed;
        }

        // Combat aim (CombatProjectileAimController::CalculateFireLocation) and AIProcess::UpdateGunState place the muzzle from
        // EquippedWeaponData's per-stance fire location data, which the behaviour graph fills. Graphless, it is empty, the offset
        // is zero and the muzzle sits at the actor's feet. A missile (collision radius 16 >= fLargeProjectileSize) is checked
        // with a sphere cast from there that hits the ground at once, so CheckProjectileAim passes only when that hit was within
        // the explosion radius of the target: the sentry bot fires rockets only at 80-260 u. The bridge answers with
        // the fire node's offset in actor space (heading only, as ApplyActorRotation undoes it).
        bool GunFireLocation(RE::Actor& actor, std::uint32_t index, RE::NiPoint3& offset)
        {
            if (!actor.race || !races.contains(actor.race)) {
                return false;
            }
            const std::lock_guard lock(fireOffsetMutex);
            const auto found = fireOffsets.find((static_cast<std::uint64_t>(actor.GetFormID()) << 32) | index);
            if (found == fireOffsets.end()) {
                return false;
            }
            offset = found->second;
            CountGunQuery(actor.GetFormID(), index, GunQuery::Aimed);
            return true;
        }

        using GetAttackArrayFn = bool (*)(RE::Actor*, void*);
        GetAttackArrayFn originalGetAttackArray{};
        using CalculateAnimationDataFn = void (*)(MeleeContext*);
        CalculateAnimationDataFn originalCalculateAnimationData{};
        // The bridged actor the current CalculateAnimationData asked for its attack array (combat AI runs it on its own threads).
        thread_local RE::Actor* attackArrayActor{};
        std::unordered_set<RE::TESFormID> attackDataLogged;  // under queryMutex

        // GetAttackArray builds each attack's clip data from the race's behaviour project; a graphless race has none.
        bool GetAttackArray(RE::Actor* actor, void* array)
        {
            const bool found = originalGetAttackArray(actor, array);
            attackArrayActor = Find(actor) ? actor : nullptr;
            return found;
        }

        // The engine's own loop over the attacks (OG/AE CalculateAnimationData), fed from the bridge's clips instead of graph clip
        // data. Without it every attack keeps time 0 and fMaxAttackDistance < 0, so CombatBehaviorAttack, charge attacks and attacks
        // while moving never start; only the reach-gated special attack (ActionRightSyncAttack) does.
        void FillAttackData(RE::Actor& actor, const Profile& profile, MeleeContext& context)
        {
            static const auto* continuousTime = RE::GameSettingCollection::GetSingleton()->GetSetting("fCombatContinuousAttackTime");
            static const auto* chargeMinDistance = RE::GameSettingCollection::GetSingleton()->GetSetting("fCombatChargeAttackMinDistance");
            const auto style = StyleFor(actor, profile);
            constexpr float scale = 1;  // shortcut: actor scale ignored, as for the bridge's own root motion; scale both if creatures get scaled
            context.minDistance = std::numeric_limits<float>::max();
            context.maxDistance = -1;
            std::size_t timed{};
            std::string sample;
            for (std::uint32_t index = 0; index < context.attacks.size; ++index) {
                auto& entry = context.attacks.data[index];
                if (!entry.attack) {
                    continue;
                }
                const auto& data = entry.attack->data;
                const std::string event = entry.attack->event.c_str() ? entry.attack->event.c_str() : "";
                constexpr std::uint32_t powerAttackFlag = 4;  // ATKD flags: 2 bash, 4 power, 8 charge, 0x10 rotating, 0x20 continuous
                const auto role = anim::AttackRoleFor(event, (data.flags & powerAttackFlag) != 0, profile.clips->Has(Role::PowerAttack));
                if (GunMeleeWithoutClip(actor, profile, role)) {
                    continue;  // untimed: CombatBehaviorAttack never picks it
                }
                const auto timing = profile.clips->Timing(role, event, style);
                if (!timing) {
                    continue;
                }
                const float distance = std::hypot(timing->toHit[0], timing->toHit[1]);
                entry.time = (data.flags & 0x20) && continuousTime ? continuousTime->GetFloat() : timing->hitSeconds;
                entry.distance = distance;
                entry.vector = { timing->toHit[0] * scale, timing->toHit[1] * scale, 0 };
                entry.translation = { timing->total[0] * scale, timing->total[1] * scale, 0 };
                if (data.flags & 8) {
                    // Charge attack: the graph has a charge clip and an attack clip; one bridge clip stands for both.
                    for (std::uint32_t charge = 0; charge < context.charges.size; ++charge) {
                        if (context.charges.data[charge].attack == entry.attack) {
                            auto& chargeEntry = context.charges.data[charge];
                            chargeEntry.time = timing->hitSeconds;
                            chargeEntry.distance = distance;
                            chargeEntry.vector = entry.vector;
                            chargeEntry.translation = entry.translation;
                        }
                    }
                }
                if (entry.time > 0 && data.attackChance > 0) {
                    const float floor = (data.flags & 8) && chargeMinDistance ? chargeMinDistance->GetFloat() : 0.0F;
                    context.minDistance = std::min(context.minDistance, std::max(floor, distance));
                    context.maxDistance = std::max(context.maxDistance, distance);
                }
                ++timed;
                if (sample.empty()) {
                    sample = std::format("'{}' {} over {} clips: hit {:.2f}s, travel {:.0f} u", event, anim::RoleName(role), timing->clips,
                        timing->hitSeconds, distance);
                }
            }
            bool first{};
            {
                const std::lock_guard lock(queryMutex);
                first = attackDataLogged.insert(actor.GetFormID()).second;
            }
            if (first) {
                spdlog::info("AnimationBridge: {:08X}: combat attack data from clips: {} of {} attacks timed, distance {:.0f}..{:.0f}, reach {:.0f}; e.g. {}",
                    actor.GetFormID(), timed, context.attacks.size, timed ? context.minDistance : 0.0F, context.maxDistance, context.reach, sample);
            }
        }

        void CalculateAnimationData(MeleeContext* context)
        {
            attackArrayActor = nullptr;
            originalCalculateAnimationData(context);
            auto* actor = std::exchange(attackArrayActor, nullptr);
            // Recomputed only when the original asked for the array (equipment set changed, or nothing timed yet) and found nothing.
            if (const auto* profile = Find(actor); profile && context && context->maxDistance < 0) {
                FillAttackData(*actor, *profile, *context);
            }
        }

        enum Variable : std::uint32_t
        {
            kWantFullRagdoll = 10,
            kIsSprinting = 11,
            kIsBlocking = 12,
            kSyncSprintState = 14,
            kEquipOk = 20,
            kIsBusy = 21,
            kIsAttackReady = 26,
            kDisableAttackReady = 27,
            kAimHeadingMaxCCW = 29,
            kAimHeadingMaxCW = 30,
            kAimActive = 31,
            kAimEnabled = 32,
            kSupportedDeathAnim = 33
        };
        // Actor::IsPointInCurrentAimCone reads 29/30 in degrees, only while 31 and 32 are true; unanswered, the cone is 0 wide.
        constexpr float aimConeDegrees = 40;

        std::optional<GraphState> BridgedGraph(const RE::IAnimationGraphManagerHolder* holder)
        {
            const auto* actor = static_cast<const RE::Actor*>(static_cast<const RE::TESObjectREFR*>(holder));
            if (!actor->race || !races.contains(actor->race)) {
                return std::nullopt;
            }
            const std::shared_lock lock(graphMutex);
            const auto found = graphStates.find(actor->GetFormID());
            return found == graphStates.end() ? GraphState{} : found->second;
        }

        std::optional<bool> BoolVariable(const GraphState& graph, std::uint32_t id)
        {
            switch (id) {
            case kIsAttackReady:
                return graph.attackReady;
            case kDisableAttackReady:
            case kWantFullRagdoll:
                return false;
            case kIsBusy:
                return graph.busy;
            case kIsBlocking:
                return graph.blocking;
            case kEquipOk:
                return true;
            case kSupportedDeathAnim:
                return graph.deathClip;
            case kIsSprinting:
                return graph.sprinting;
            case kAimActive:
            case kAimEnabled:
                return graph.gun ? std::optional(true) : std::nullopt;
            default:
                return std::nullopt;
            }
        }

        std::optional<float> FloatVariable(const GraphState& graph, std::uint32_t id)
        {
            return graph.gun && (id == kAimHeadingMaxCCW || id == kAimHeadingMaxCW) ? std::optional(aimConeDegrees) : std::nullopt;
        }

        std::optional<std::int32_t> IntVariable(const GraphState& graph, std::uint32_t id)
        {
            return id == kSyncSprintState ? std::optional<std::int32_t>(graph.sprinting) : std::nullopt;
        }

        std::optional<std::uint32_t> VariableId(const RE::BSFixedString& name)
        {
            static const std::unordered_map<std::string, std::uint32_t> ids{ { "isattackready", kIsAttackReady },
                { "bdisableattackready", kDisableAttackReady }, { "isbusy", kIsBusy }, { "isblocking", kIsBlocking },
                { "bequipok", kEquipOk }, { "bsupporteddeathanim", kSupportedDeathAnim }, { "bwantfullragdoll", kWantFullRagdoll },
                { "issprinting", kIsSprinting }, { "isyncsprintstate", kSyncSprintState }, { "aimheadingmaxccw", kAimHeadingMaxCCW },
                { "aimheadingmaxcw", kAimHeadingMaxCW }, { "baimactive", kAimActive }, { "baimenabled", kAimEnabled } };
            const auto found = name.c_str() ? ids.find(Lower(name.c_str())) : ids.end();
            return found == ids.end() ? std::nullopt : std::optional(found->second);
        }

        template <class Key, class T>
        using Getter = bool (*)(const RE::IAnimationGraphManagerHolder*, Key, T&);
        Getter<std::uint32_t, float> originalIdFloat{};
        Getter<std::uint32_t, bool> originalIdBool{};
        Getter<std::uint32_t, std::int32_t> originalIdInt{};
        Getter<const RE::BSFixedString&, float> originalNameFloat{};
        Getter<const RE::BSFixedString&, std::int32_t> originalNameInt{};
        Getter<const RE::BSFixedString&, bool> originalNameBool{};

        void CountAttackQuery(const RE::IAnimationGraphManagerHolder* holder, bool ready)
        {
            const auto* actor = static_cast<const RE::Actor*>(static_cast<const RE::TESObjectREFR*>(holder));
            const std::lock_guard lock(queryMutex);
            auto& queries = attackQueries[actor->GetFormID()];
            ++queries.asked;
            queries.refused += !ready;
        }

        bool IdBool(const RE::IAnimationGraphManagerHolder* holder, std::uint32_t id, bool& out)
        {
            if (const auto graph = BridgedGraph(holder)) {
                if (const auto value = BoolVariable(*graph, id)) {
                    out = *value;
                    if (id == kIsAttackReady) {
                        CountAttackQuery(holder, out);
                    }
                    return true;
                }
            }
            return originalIdBool(holder, id, out);
        }

        bool NameBool(const RE::IAnimationGraphManagerHolder* holder, const RE::BSFixedString& name, bool& out)
        {
            if (const auto graph = BridgedGraph(holder)) {
                if (const auto id = VariableId(name)) {
                    if (const auto value = BoolVariable(*graph, *id)) {
                        out = *value;
                        return true;
                    }
                }
                if (name.c_str() && Lower(name.c_str()) == "bactormobilitynotfullycrippled") {
                    out = graph->mobile;
                    return true;
                }
                if (name.c_str() && Lower(name.c_str()) == "b21mountrequiresdismount") {
                    out = graph->requiresDismount;
                    return true;
                }
            }
            return originalNameBool(holder, name, out);
        }

        bool NameFloat(const RE::IAnimationGraphManagerHolder* holder, const RE::BSFixedString& name, float& out)
        {
            if (const auto graph = BridgedGraph(holder); graph && name.c_str()) {
                if (Lower(name.c_str()) == "speed") {
                    out = graph->speed;
                    return true;
                }
                if (const auto id = VariableId(name)) {
                    if (const auto value = FloatVariable(*graph, *id)) {
                        out = *value;
                        return true;
                    }
                }
            }
            return originalNameFloat(holder, name, out);
        }

        bool IdFloat(const RE::IAnimationGraphManagerHolder* holder, std::uint32_t id, float& out)
        {
            if (const auto graph = BridgedGraph(holder)) {
                if (const auto value = FloatVariable(*graph, id)) {
                    out = *value;
                    return true;
                }
            }
            return originalIdFloat(holder, id, out);
        }

        bool IdInt(const RE::IAnimationGraphManagerHolder* holder, std::uint32_t id, std::int32_t& out)
        {
            if (const auto graph = BridgedGraph(holder)) {
                if (const auto value = IntVariable(*graph, id)) {
                    out = *value;
                    return true;
                }
            }
            return originalIdInt(holder, id, out);
        }

        bool NameInt(const RE::IAnimationGraphManagerHolder* holder, const RE::BSFixedString& name, std::int32_t& out)
        {
            if (const auto graph = BridgedGraph(holder)) {
                if (const auto id = VariableId(name)) {
                    if (const auto value = IntVariable(*graph, *id)) {
                        out = *value;
                        return true;
                    }
                }
                if (name.c_str() && Lower(name.c_str()) == "getuptype") {
                    // GetUpStartImpl/GetUpEndImpl: 1 knockdown getup, 2 in water; 0 is the reanimate getup (sets the reanimating bit,
                    // PostReanimate). Unanswered, both read an uninitialised local.
                    auto* actor = const_cast<RE::Actor*>(static_cast<const RE::Actor*>(static_cast<const RE::TESObjectREFR*>(holder)));
                    out = actor->IsSwimming() ? 2 : 1;
                    return true;
                }
            }
            return originalNameInt(holder, name, out);
        }

        void PatchGraphVariables()
        {
            REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE::Actor[5] };
            // Slots 16-18 take a cached variable id, 19-21 a name (see GameIDs.h).
            originalIdFloat = reinterpret_cast<decltype(originalIdFloat)>(vtable.write_vfunc(16, IdFloat));
            originalIdBool = reinterpret_cast<decltype(originalIdBool)>(vtable.write_vfunc(17, IdBool));
            originalIdInt = reinterpret_cast<decltype(originalIdInt)>(vtable.write_vfunc(18, IdInt));
            originalNameFloat = reinterpret_cast<decltype(originalNameFloat)>(vtable.write_vfunc(19, NameFloat));
            originalNameInt = reinterpret_cast<decltype(originalNameInt)>(vtable.write_vfunc(20, NameInt));
            originalNameBool = reinterpret_cast<decltype(originalNameBool)>(vtable.write_vfunc(21, NameBool));
        }

        bool Hook(REL::VariantID id, void* detour, void** original, const char* name)
        {
            auto* address = reinterpret_cast<void*>(REL::Relocation<std::uintptr_t>{ id }.address());
            if (MH_CreateHook(address, detour, original) != MH_OK || MH_EnableHook(address) != MH_OK) {
                spdlog::error("AnimationBridge: Cannot install {} hook", name);
                return false;
            }
            return true;
        }

        bool Install()
        {
            if (!F4SE::GetTaskInterface()) {
                spdlog::error("AnimationBridge: F4SE task interface is unavailable");
                return false;
            }
            // The bridge's AE ids were verified on 1.11.240; 1.10.984's functions match them instruction for instruction.
            if (const auto runtime = REX::FModule::GetExecutingModule().GetFileVersion();
                runtime != F4SE::RUNTIME_1_10_163 && runtime != F4SE::RUNTIME_1_10_984 && runtime != F4SE::RUNTIME_1_11_240) {
                spdlog::warn("AnimationBridge: runtime {} unsupported (1.10.163, 1.10.984 and 1.11.240 only); nothing is hooked", runtime.string());
                return false;
            }
            LoadCatalogs();
            if (!loadedCatalogs) {
                spdlog::info("AnimationBridge: no catalog names a loaded plugin; nothing is hooked");
                return false;
            }
            const auto status = MH_Initialize();
            if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
                return false;
            }
            // Beast tails (TailBone chains on FO4 human NPCs) need no cataloged race, only a converted game's catalog.
            fusionframework::actors::OnUpdateMagic(UpdateActor);
            if (!fusionframework::actors::Install()) {
                spdlog::error("AnimationBridge: Cannot install Actor::UpdateMagic hook");
                return false;
            }
            if (races.empty()) {
                spdlog::info("AnimationBridge: No cataloged creatures are loaded; only beast tails are driven");
                return false;
            }
            if (!Hook(ids::DoAction, reinterpret_cast<void*>(DoAction), reinterpret_cast<void**>(&originalDoAction), "ActorMediator::DoAction")) {
                return false;
            }
            // Not fatal: without it bridged actors attack and react but never walk (root-motion drive is the fallback).
            movementHooked = Hook(ids::UpdateMovementPrimary, reinterpret_cast<void*>(UpdateMovement), reinterpret_cast<void**>(&originalUpdateMovement),
                "Actor::UpdateMovement_Primary");
            // Not fatal: without it explosions only push bridged actors, everything else still works.
            Hook(ids::DoKnockExplosion, reinterpret_cast<void*>(KnockExplosion), reinterpret_cast<void**>(&originalKnockExplosion),
                "AIProcess::DoKnockExplosion");
            // Not fatal: without it bridged creatures never block, dodge or flip-throw.
            Hook(ids::HasAction, reinterpret_cast<void*>(HasAction), reinterpret_cast<void**>(&originalHasAction), "TESIdleManager::HasAction");
            // Not fatal: without it scripts, scenes and packages never play a named IDLE on a bridged actor.
            Hook(ids::RunActionOnActorGetFile, reinterpret_cast<void*>(RunActionGetFile), reinterpret_cast<void**>(&originalRunActionGetFile),
                "BGSAnimationSystemUtils::RunActionOnActorGetFile");
            // Not fatal: without it a creature's second gun only fires between the first gun's clips.
            Hook(ids::CanRangedAttack, reinterpret_cast<void*>(CanRangedAttack), reinterpret_cast<void**>(&originalCanRangedAttack),
                "Actor::CanRangedAttack");
            // Not fatal: without it a weapon swap on a creature whose gun hangs from a bone sweeps that bone's children.
            Hook(ids::RemovePart, reinterpret_cast<void*>(RemovePart), reinterpret_cast<void**>(&originalRemovePart), "BipedAnim::RemovePart");
            // Not fatal: without it combat aims a bridged gun from the actor's feet (missiles only fire point blank).
            // Ahead of spells (100): a creature with a gun and a spell fires its gun from the muzzle.
            fusionframework::firelocation::Provide(0, GunFireLocation);
            // Not fatal: without them bridged melee falls back to the reach-gated special attack (ActionRightSyncAttack) only.
            if (Hook(ids::GetAttackArray, reinterpret_cast<void*>(GetAttackArray), reinterpret_cast<void**>(&originalGetAttackArray),
                    "Actor::GetAttackArray")) {
                Hook(ids::CalculateAnimationData, reinterpret_cast<void*>(CalculateAnimationData),
                    reinterpret_cast<void**>(&originalCalculateAnimationData), "CombatBehaviorContextMelee::CalculateAnimationData");
            }
            PatchGraphVariables();
            installed = true;
            spdlog::info("AnimationBridge: Ready: {} cataloged creature races", races.size());
            return true;
        }

        namespace api
        {
            // Published API, may be called on actor-update threads. As DoAction: a replaced pending action still sends its end event. Caller holds playbackMutex.
            void Queue(std::uint32_t id, Request request)
            {
                if (const auto pending = requests.find(id); pending != requests.end() && !pending->second.stop) {
                    request.dropped = std::move(pending->second.dropped);
                    request.dropped.push_back(pending->second.role);
                }
                requests[id] = std::move(request);
            }

            bool IsBridged(void* actor) { return Find(static_cast<RE::Actor*>(actor)) != nullptr; }

            bool GetProfile(void* actor, FusionAnimationBridgeProfile* out)
            {
                const auto* profile = Find(static_cast<RE::Actor*>(actor));
                if (!profile || !out) {
                    return false;
                }
                *out = { profile->flyingRace ? profile->flyingRace : static_cast<RE::Actor*>(actor)->race, profile->groundRace,
                    profile->reach, profile->flies, profile->walks };
                return true;
            }

            bool HasRole(void* actor, const char* name)
            {
                const auto* profile = Find(static_cast<RE::Actor*>(actor));
                const auto role = name ? anim::RoleFromName(name) : std::nullopt;
                return profile && role && profile->clips && profile->clips->Has(*role);
            }

            // Northern Fables casts a creature shout/spell by notifying the actor's graph (shoutStart, then its prepare event
            // shoutRelease, finish/interrupt events at the end). A bridged actor has none: the event picks the shout/cast clip
            // tagged with it (catalog `attack_event`), and any other event ends a playing cast.
            bool PlayEvent(void* target, const char* name)
            {
                auto* actor = static_cast<RE::Actor*>(target);
                const auto* profile = name ? Find(actor) : nullptr;
                if (!profile || !profile->clips) {
                    return false;
                }
                const std::string event = name;
                const auto id = actor->GetFormID();
                const std::lock_guard lock(playbackMutex);
                const auto playing = actors.find(id);
                const auto action = playing != actors.end() && playing->second.animator ? playing->second.animator->ActionRole() : std::nullopt;
                for (const auto role : { Role::Shout, Role::Cast }) {
                    if (const auto clip = profile->clips->ForEvent(role, event); clip && profile->clips->Info(*clip).role == role) {
                        if (action == Role::Takeoff) {
                            // As a graph in its takeoff state would: a breath that cuts the takeoff stops the climb ~500 u up.
                            spdlog::info("AnimationBridge: {:08X}: API event '{}' refused: taking off", id, event);
                            return false;
                        }
                        Queue(id, Request{ role, event });
                        spdlog::info("AnimationBridge: {:08X}: API event '{}' -> {}", id, event, anim::RoleName(role));
                        return true;
                    }
                }
                if (action == Role::Shout || action == Role::Cast) {
                    Queue(id, Request{ *action, {}, true });
                    spdlog::info("AnimationBridge: {:08X}: API event '{}' ends the {}", id, event, anim::RoleName(*action));
                    return true;
                }
                return false;
            }

            bool PlayRole(void* target, const char* name)
            {
                auto* actor = static_cast<RE::Actor*>(target);
                if (!HasRole(actor, name)) {
                    return false;
                }
                const auto role = *anim::RoleFromName(name);
                const std::lock_guard lock(playbackMutex);
                Queue(actor->GetFormID(), Request{ role });
                spdlog::info("AnimationBridge: {:08X}: API role {}", actor->GetFormID(), anim::RoleName(role));
                return true;
            }

            // Hand casting (src/tes/HandCasting.cpp): the cast clip whose first CastFire key is the hand (the voice plays a shout clip).
            bool PlayHandRole(void* target, int hand, int phase)
            {
                auto* actor = static_cast<RE::Actor*>(target);
                const auto* profile = hand >= 0 && hand <= 2 ? Find(actor) : nullptr;
                if (!profile || !profile->clips) {
                    return false;
                }
                const auto id = actor->GetFormID();
                const std::lock_guard lock(playbackMutex);
                if (phase == FUSIONAB_HAND_STOP) {
                    const auto playing = actors.find(id);
                    const auto action = playing != actors.end() && playing->second.animator ? playing->second.animator->ActionRole() : std::nullopt;
                    if (action != Role::Shout && action != Role::Cast) {
                        return false;
                    }
                    Queue(id, Request{ *action, {}, true });
                    return true;
                }
                const auto role = hand == 2 ? Role::Shout : Role::Cast;
                const std::string_view begin = hand == 0 ? "BeginCastLeft" : hand == 1 ? "BeginCastRight" : "BeginCastVoice";
                const auto& clips = profile->clips->Clips();
                for (std::size_t clip = 0; clip < clips.size(); ++clip) {
                    const auto& info = profile->clips->Info(clip);
                    if (info.role != role || anim::StartEvent(role, &clips[clip]) != begin) {
                        continue;
                    }
                    // shortcut: a clip with no attack_event is picked by style among all the role's clips, so another hand's
                    // clip can play; tag hand clips with attack_event BeginCastLeft/Right in the catalog when that matters.
                    Queue(id, Request{ role, info.event });
                    spdlog::info("AnimationBridge: {:08X}: API hand {} -> {} '{}'", id, hand, anim::RoleName(role), clips[clip].name);
                    return true;
                }
                return false;
            }

            bool Subscribe(FusionAnimationBridgeClipEvent callback, void* user)
            {
                if (!callback) {
                    return false;
                }
                const std::lock_guard lock(subscriberMutex);
                if (std::ranges::find(subscribers, std::pair{ callback, user }) == subscribers.end()) {
                    subscribers.emplace_back(callback, user);
                }
                return true;
            }

            void Unsubscribe(FusionAnimationBridgeClipEvent callback, void* user)
            {
                const std::lock_guard lock(subscriberMutex);
                std::erase(subscribers, std::pair{ callback, user });
            }

            bool SetFlightHold(void* target, int hold)
            {
                auto* actor = static_cast<RE::Actor*>(target);
                const auto* profile = Find(actor);
                if (!profile || !profile->flies || !profile->walks || hold < FUSIONAB_FLIGHT_FREE || hold > FUSIONAB_FLIGHT_GROUND) {
                    return false;
                }
                const std::lock_guard lock(playbackMutex);
                if (hold == FUSIONAB_FLIGHT_FREE) {
                    flightHolds.erase(actor->GetFormID());
                } else {
                    flightHolds.insert_or_assign(actor->GetFormID(), hold == FUSIONAB_FLIGHT_AIR);
                }
                spdlog::info("AnimationBridge: {:08X}: API flight hold {}", actor->GetFormID(), hold);
                return true;
            }

            bool SetFlightSteer(void* target, float heading, float speed, float climb)
            {
                auto* actor = static_cast<RE::Actor*>(target);
                const auto* profile = Find(actor);
                if (!profile || !profile->flies || !profile->walks || !std::isfinite(heading) || !std::isfinite(speed) || !std::isfinite(climb)) {
                    return false;
                }
                const std::lock_guard lock(moveMutex);
                flightSteers.insert_or_assign(actor->GetFormID(),
                    FlightSteer{ { heading, std::max(speed, 0.0F), climb }, std::chrono::steady_clock::now() + std::chrono::milliseconds(500) });
                return true;
            }

            bool GetLocomotion(void* target, FusionAnimationBridgeLocomotion* out)
            {
                auto* actor = static_cast<RE::Actor*>(target);
                if (!out || out->size < offsetof(FusionAnimationBridgeLocomotion, baseRole) || !Find(actor)) {
                    return false;
                }
                FusionAnimationBridgeLocomotion locomotion{ sizeof(FusionAnimationBridgeLocomotion) };
                {
                    const std::shared_lock lock(graphMutex);
                    const auto found = graphStates.find(actor->GetFormID());
                    const auto graph = found == graphStates.end() ? GraphState{} : found->second;
                    // Catalog role names are string literals, so the pointers stay valid.
                    locomotion.baseRole = anim::RoleName(graph.base).data();
                    locomotion.actionRole = graph.action ? anim::RoleName(*graph.action).data() : nullptr;
                    locomotion.speed = graph.speed;
                    locomotion.clipSpeed = graph.clipSpeed;
                    locomotion.rate = graph.rate;
                    locomotion.yawRate = graph.yawRate;
                    locomotion.sprinting = graph.sprinting;
                    locomotion.busy = graph.busy;
                }
                // A consumer built with an older (smaller) struct gets the fields it knows.
                const auto size = std::min<std::uint32_t>(out->size, sizeof(locomotion));
                std::memcpy(out, &locomotion, size);
                out->size = size;
                return true;
            }

            constexpr FusionAnimationBridgeAPI table{ sizeof(FusionAnimationBridgeAPI), IsBridged, GetProfile, HasRole, PlayEvent, PlayRole, Subscribe,
                Unsubscribe, PlayHandRole, GetLocomotion, SetFlightHold, SetFlightSteer, clips::SetOverride, clips::Play, clips::GetTextKeys, clips::SetTextKeys, clips::CreateIdle, clips::CopyOverrides, clips::GetSources };
        }

        void Message(F4SE::MessagingInterface::Message* message)
        {
            if (!message) {
                return;
            }
            if (message->type == F4SE::MessagingInterface::kGameDataReady && !installed) {
                clips::LoadTables();
                Install();
            } else if (message->type == F4SE::MessagingInterface::kPreLoadGame ||
                       message->type == F4SE::MessagingInterface::kNewGame) {
                {
                    const std::lock_guard lock(playbackMutex);
                    actors.clear();
                    queued.clear();
                    requests.clear();
                    flightHolds.clear();
                    releases.clear();
                }
                {
                    // Keyed by FormID too: another save's actor with the same ID would take the old root motion.
                    const std::lock_guard lock(moveMutex);
                    pendingMotion.clear();
                    descents.clear();
                    flightSteers.clear();
                }
                beasttail::Reset();
                const std::unique_lock lock(graphMutex);
                graphStates.clear();
            }
        }
    }

    void OnMessage(F4SE::MessagingInterface::Message* message) { Message(message); }
}

extern "C" __declspec(dllexport) const FusionAnimationBridgeAPI* FusionFramework_GetAnimationBridgeAPI()
{
    return &bridge::api::table;
}
