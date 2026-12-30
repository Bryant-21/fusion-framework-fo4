#include "fusionframework/Game.h"
#include "TailRuntime.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "TailSpring.h"

#undef ERROR
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <format>
#include <cstddef>
#include <memory>
#include <mutex>
#include <numbers>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// FO4's human skeleton has no tail. A converted beast tail keeps its TailBone01..N skin bones; BipedAnim::AttachSkinnedObject
// attaches every skin bone the skeleton lacks to the skeleton root (OG/AE: NiNode::AttachChild in the bone-resolve loop), so
// they are real nodes there at their rest pose. This springs them from the pelvis each frame.
namespace bridge::beasttail
{
    namespace ids = fusionframework::ids::AnimationBridge;

    namespace
    {
        // BSSkin::Instance / BSSkin::BoneData (the AE bone-resolve loop writes the same offsets). `bones` and `boneWorlds` are raw
        // and never cleared: a shape that outlives one of its bones (a body overlay shares the skin of the part it was copied
        // from) lists freed nodes. A bone is only compared with nodes found in the actor's tree, never read through the skin.
        template <class T>
        struct RawArray
        {
            T* data;
            std::uint32_t capacity;
            std::uint32_t pad0;
            std::uint32_t size;
            std::uint32_t pad1;
        };
        static_assert(sizeof(RawArray<void*>) == 0x18);
        struct BoundTransform
        {
            RE::NiBound bound;
            RE::NiTransform transform;  // skin space -> bone space (inverse bind)
        };
        static_assert(sizeof(BoundTransform) == 0x50);
        struct SkinBoneData
        {
            void* vtable;
            std::uint64_t refCount;
            RawArray<BoundTransform> data;
        };
        struct SkinInstance
        {
            void* vtable;
            std::uint64_t refCount;
            RawArray<RE::NiAVObject*> bones;              // null for a flattened-tree bone
            RawArray<const RE::NiTransform*> boneWorlds;  // what the skin reads
            SkinBoneData* boneData;
        };
        static_assert(offsetof(SkinInstance, bones) == 0x10 && offsetof(SkinInstance, boneWorlds) == 0x28 && offsetof(SkinInstance, boneData) == 0x40);

        constexpr float rescanSeconds = 2;
        constexpr std::size_t maxBones = 10;

        struct Live
        {
            RE::NiPointer<RE::NiAVObject> root;
            RE::NiPointer<RE::BSGeometry> shape;
            RE::NiPointer<RE::NiAVObject> pelvisOwner;  // the pelvis bone or the flattened tree it is folded into
            const RE::NiTransform* pelvis{};
            std::vector<RE::NiPointer<RE::NiAVObject>> bones;
            tail::Chain chain;
            std::vector<tail::Bone> springs;
            tail::Motion motion;
            float lastClock{};
            bool restOnly{};
            std::unordered_set<std::string_view> resets;  // logged once per actor
            // Per-second log: largest swing off rest, tip displacement, pelvis speed and yaw rate; a written tip local that
            // changed before the next tick means something else wrote the bone.
            float logTime{};
            float maxSwing{};
            float maxTip{};
            float maxSpeed{};
            float maxYawRate{};
            int frames{};
            int overwritten{};
            bool wrote{};
            RE::NiPoint3 writtenTip;
        };

        struct Entry
        {
            const RE::NiAVObject* root{};
            float lastScan{ -1e9F };  // SystemTimeClock
            bool queued{};
            std::unique_ptr<Live> live;
            std::string lastReport;
        };

        std::mutex mutex;
        std::unordered_map<RE::TESFormID, Entry> entries;

        // Actor::UpdateMagic's afDelta is 0 on the per-frame path (it then measures from Actor::fLastUpdate itself), so the
        // tail keeps its own time from the clock UpdateMagic reads.
        float Now()
        {
            using Clock = float (*)(RE::ProcessLists*);
            static REL::Relocation<Clock> clock{ ids::SystemTimeClock };
            return clock(RE::ProcessLists::GetSingleton());
        }

        // FusionFramework.toml [AnimationBridge] bTailRestPoseOnly writes the authored rest curve with no spring (tells a
        // rest-pose error from a spring error). Read each time a chain is found.
        bool RestPoseOnly()
        {
            return fusionframework::FrameworkToml().LoadShared()->GetBool("AnimationBridge", "bTailRestPoseOnly", false);
        }

        bool ScanDue(const Entry& entry, const RE::NiAVObject* root, float now)
        {
            return entry.root != root || now - entry.lastScan >= rescanSeconds || now < entry.lastScan;
        }

        anim::Native ToNative(const RE::NiTransform& transform)
        {
            anim::Native native;
            for (std::size_t row = 0; row < 3; ++row) {
                native.rotate[row] = { transform.rotate[row].x, transform.rotate[row].y, transform.rotate[row].z };
            }
            native.rotate = tail::Transposed(native.rotate);  // engine entries -> column-vector rotation
            native.translate = { transform.translate.x, transform.translate.y, transform.translate.z };
            native.scale = transform.scale;
            return native;
        }

        RE::NiTransform ToEngine(const anim::Native& native)
        {
            const auto m = tail::Transposed(native.rotate);
            return { { m[0][0], m[0][1], m[0][2], 0, m[1][0], m[1][1], m[1][2], 0, m[2][0], m[2][1], m[2][2], 0 },
                { native.translate[0], native.translate[1], native.translate[2] }, native.scale };
        }

        using Nodes = std::vector<RE::NiAVObject*>;

        // "" for a bone that is neither one of `nodes` nor folded into `flat`.
        const char* BoneName(const SkinInstance& skin, std::uint32_t index, const Nodes& nodes, const RE::BSFlattenedBoneTree* flat)
        {
            if (const auto* node = skin.bones.data[index]) {
                return std::ranges::contains(nodes, node) ? node->name.c_str() : "";
            }
            const auto address = reinterpret_cast<std::uintptr_t>(skin.boneWorlds.data[index]);
            const auto first = flat ? reinterpret_cast<std::uintptr_t>(&flat->bone[0].world) : 0;
            if (!flat || address < first || (address - first) % sizeof(RE::BSFlattenedBoneTree::FlattenedBone) != 0 ||
                (address - first) / sizeof(RE::BSFlattenedBoneTree::FlattenedBone) >= static_cast<std::size_t>(flat->boneCount)) {
                return "";
            }
            return flat->bone[(address - first) / sizeof(RE::BSFlattenedBoneTree::FlattenedBone)].name.c_str();
        }

        bool TailName(const char* name)
        {
            return name && _strnicmp(name, "TailBone", 8) == 0;
        }

        bool MentionsTail(const char* name)
        {
            const std::string_view text = name ? name : "";
            return std::search(text.begin(), text.end(), "tail", "tail" + 4, [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == b;
            }) != text.end();
        }

        std::unique_ptr<Live> Discover(RE::NiAVObject* root, std::string& report)
        {
            RE::BSFlattenedBoneTree* flat{};
            Nodes nodes;  // the tail bones and the pelvis
            bool tail = false;
            RE::BSVisit::TraverseScenegraphObjects(root, [&](RE::NiAVObject* object) {
                if (TailName(object->name.c_str())) {
                    report += std::format(" node '{}' under '{}';", object->name.c_str(), object->parent ? object->parent->name.c_str() : "<none>");
                    nodes.push_back(object);
                    tail = true;
                } else if (_stricmp(object->name.c_str(), "Pelvis_skin") == 0) {
                    nodes.push_back(object);
                }
                if (!flat) {
                    flat = netimmerse_cast<RE::BSFlattenedBoneTree*>(object);
                }
                return RE::BSVisitControl::kContinue;
            });
            if (!tail) {
                return nullptr;
            }
            std::unique_ptr<Live> live;
            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* shape) {
                const auto* skin = reinterpret_cast<const SkinInstance*>(shape->skinInstance.get());
                const std::uint32_t listed = skin ? std::min<std::uint32_t>(skin->bones.size, 128) : 0;
                const auto listedName = [&](std::uint32_t i) { return i < skin->boneWorlds.size ? BoneName(*skin, i, nodes, flat) : ""; };
                bool tailBones = false;
                for (std::uint32_t i = 0; i < listed; ++i) {
                    tailBones |= TailName(listedName(i));
                }
                const bool interesting = tailBones || MentionsTail(shape->name.c_str());
                const auto reject = [&](std::string_view why) {
                    if (interesting) {
                        std::string bones;
                        for (std::uint32_t i = 0; i < listed; ++i) {
                            const char* name = listedName(i);
                            bones += std::format(" {}({})", *name ? name : "?", skin->bones.data[i] ? "node" : "flat");
                        }
                        report += std::format(" shape '{}' bones [{} ] rejected: {};", shape->name.c_str(), bones, why);
                    }
                    return RE::BSVisitControl::kContinue;
                };
                if (!skin) {
                    return reject("no skin instance");
                }
                if (!skin->boneData || skin->boneWorlds.size != skin->bones.size || skin->boneData->data.size != skin->bones.size) {
                    return reject(std::format("array sizes bones {} worlds {} data {}", skin->bones.size, skin->boneWorlds.size,
                        skin->boneData ? skin->boneData->data.size : 0));
                }
                std::array<int, maxBones> tailIndex;
                tailIndex.fill(-1);
                int pelvis = -1;
                for (std::uint32_t i = 0; i < skin->bones.size; ++i) {
                    const char* name = BoneName(*skin, i, nodes, flat);
                    if (_stricmp(name, "Pelvis_skin") == 0) {
                        pelvis = static_cast<int>(i);
                    } else if (std::strlen(name) == 10 && _strnicmp(name, "TailBone", 8) == 0 && skin->bones.data[i]) {
                        const int number = std::atoi(name + 8);
                        if (number >= 1 && number <= static_cast<int>(maxBones)) {
                            tailIndex[number - 1] = static_cast<int>(i);
                        }
                    }
                }
                if (tailIndex[0] < 0) {
                    return reject("no attached TailBone01");
                }
                if (pelvis < 0) {
                    return reject(flat ? "no Pelvis_skin" : "no Pelvis_skin (no flattened tree found)");
                }
                live = std::make_unique<Live>();
                live->root.reset(root);
                live->shape.reset(shape);
                auto* pelvisNode = skin->bones.data[pelvis];
                live->pelvisOwner.reset(pelvisNode ? pelvisNode : flat);
                live->pelvis = pelvisNode ? &pelvisNode->world : skin->boneWorlds.data[pelvis];
                const auto rest = [&](int index) { return anim::Relative({}, ToNative(skin->boneData->data.data[index].transform)); };
                std::vector<anim::Native> boneRest;
                for (const int index : tailIndex) {
                    if (index < 0) {
                        break;
                    }
                    live->bones.emplace_back(skin->bones.data[index]);
                    boneRest.push_back(rest(index));
                }
                live->chain = tail::MakeChain(rest(pelvis), boneRest);
                live->springs.resize(live->bones.size());
                return RE::BSVisitControl::kStop;
            });
            return live;
        }

        bool Valid(const Live& live, RE::Actor& actor)
        {
            if (actor.Get3D(false) != live.root.get() || !live.shape->parent) {
                return false;
            }
            for (const auto& bone : live.bones) {
                if (!bone->parent) {
                    return false;
                }
            }
            return true;
        }

        void Step(RE::TESFormID id, Live& live, float seconds)
        {
            const auto pelvis = ToNative(*live.pelvis);
            const auto input = tail::Sense(live.motion, pelvis.translate, ToNative(live.root->world).rotate, seconds);
            if (live.wrote && (live.bones.back()->local.translate - live.writtenTip).Length() > 0.01F) {
                ++live.overwritten;
            }
            const char* reset = live.motion.restarted ? "motion history restarted (teleport, gap or bad sample)" : nullptr;
            if (!live.restOnly && !tail::Step(live.springs, tail::Params{}, input)) {
                reset = "spring went non-finite; back at rest";
            }
            auto worlds = tail::Pose(pelvis, live.chain, live.springs);
            if (!std::all_of(worlds.begin(), worlds.end(), [](const auto& world) { return tail::Finite(world); })) {
                // Never hand the engine a non-finite bone: it ends up in the actor's bound and culls the whole actor.
                std::fill(live.springs.begin(), live.springs.end(), tail::Bone{});
                worlds = tail::Pose(pelvis, live.chain, live.springs);
                reset = "pose went non-finite; back at rest";
                if (!std::all_of(worlds.begin(), worlds.end(), [](const auto& world) { return tail::Finite(world); })) {
                    reset = "pelvis transform is non-finite; tail left alone";
                    worlds.clear();
                }
            }
            if (reset && live.resets.insert(reset).second) {
                spdlog::info("AnimationBridge: {:08X}: tail {}", id, reset);
            }
            for (std::size_t index = 0; index < worlds.size(); ++index) {
                auto& bone = *live.bones[index];
                const auto local = anim::Relative(worlds[index], ToNative(bone.parent->world));
                if (!tail::Finite(local)) {
                    continue;
                }
                bone.local = ToEngine(local);
                bone.world = ToEngine(worlds[index]);
            }
            live.wrote = !worlds.empty();
            live.writtenTip = live.bones.back()->local.translate;

            for (const auto& spring : live.springs) {
                live.maxSwing = std::max({ live.maxSwing, std::abs(spring.side), std::abs(spring.pitch) });
            }
            if (!worlds.empty()) {
                const auto rest = tail::Pose(pelvis, live.chain, std::vector<tail::Bone>(live.springs.size()));
                float tip = 0;
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    tip += (worlds.back().translate[axis] - rest.back().translate[axis]) * (worlds.back().translate[axis] - rest.back().translate[axis]);
                }
                live.maxTip = std::max(live.maxTip, std::sqrt(tip));
            }
            const auto& v = live.motion.velocity;
            live.maxSpeed = std::max(live.maxSpeed, std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
            live.maxYawRate = std::max(live.maxYawRate, std::abs(input.yawRate));
            ++live.frames;
            live.logTime += seconds;
            if (live.logTime >= 1) {
                spdlog::info("AnimationBridge: {:08X}: tail {} frames, max swing {:.3f} rad, tip {:.1f} u off rest, pelvis {:.0f} u/s, yaw {:.2f} rad/s, "
                          "overwritten {}{}",
                    id, live.frames, live.maxSwing, live.maxTip, live.maxSpeed, live.maxYawRate, live.overwritten,
                    live.restOnly ? " (rest_pose_only)" : "");
                live.logTime = live.maxSwing = live.maxTip = live.maxSpeed = live.maxYawRate = 0;
                live.frames = live.overwritten = 0;
            }
        }

        // Runs on the main thread only. The entry's state is moved out so Discover and Step run without the mutex that
        // Tick takes from the parallel actor-update threads; `queued` stays set meanwhile, which keeps Tick and the
        // 4096-entry cleanup away from it. Returns false when the entry should be dropped.
        bool Process(RE::TESFormID id, const RE::ObjectRefHandle& handle, Entry& entry)
        {
            entry.queued = false;
            const auto reference = handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* root = actor ? actor->Get3D(false) : nullptr;
            if (!root) {
                return false;
            }
            const float now = Now();
            if (entry.live && !Valid(*entry.live, *actor)) {
                entry.live.reset();
                entry.lastScan = -1e9F;
            }
            if (!entry.live) {
                if (!ScanDue(entry, root, now)) {
                    return true;
                }
                entry.root = root;
                entry.lastScan = now;
                static bool scanned = false;
                if (!std::exchange(scanned, true)) {
                    spdlog::info("AnimationBridge: Beast tails: first 3D scan ({:08X})", id);
                }
                std::string report;
                entry.live = Discover(root, report);
                if (!report.empty() && report != entry.lastReport) {
                    spdlog::info("AnimationBridge: {:08X} '{}' tail scan:{}", id, actor->GetDisplayFullName(), report);
                }
                entry.lastReport = std::move(report);
                if (!entry.live) {
                    return true;
                }
                entry.live->restOnly = RestPoseOnly();
                spdlog::info("AnimationBridge: {:08X} '{}': tail chain of {} bones on Pelvis_skin{}", id, actor->GetDisplayFullName(), entry.live->bones.size(),
                    entry.live->restOnly ? " (rest_pose_only: no spring)" : "");
                entry.live->lastClock = now;
                return true;
            }
            const float seconds = now - entry.live->lastClock;
            entry.live->lastClock = now;
            if (seconds > 0) {
                Step(id, *entry.live, seconds);
            }
            return true;
        }

        void RunTask(RE::TESFormID id, const RE::ObjectRefHandle& handle)
        {
            Entry work;
            {
                const std::lock_guard lock(mutex);
                const auto found = entries.find(id);
                if (found == entries.end()) {
                    return;
                }
                work = std::move(found->second);
                found->second.queued = true;
                found->second.root = work.root;
                found->second.lastScan = work.lastScan;
            }
            const bool keep = Process(id, handle, work);
            const std::lock_guard lock(mutex);
            const auto found = entries.find(id);
            if (found == entries.end()) {
                return;
            }
            if (keep) {
                found->second = std::move(work);
            } else {
                entries.erase(found);
            }
        }
    }

    void Tick(RE::Actor* actor, bool bridged)
    {
        if (!actor) {
            return;
        }
        static std::atomic_bool logged{};
        if (!bridged && !logged.exchange(true)) {
            spdlog::info("AnimationBridge: Beast tails: ticking non-bridged actors ({:08X} first)", actor->GetFormID());
        }
        const auto* root = actor->Get3D(false);
        const auto id = actor->GetFormID();
        if (!root) {
            // A live entry holds the unloaded 3D; its task finds no root and drops it on the main thread.
            const std::lock_guard lock(mutex);
            const auto found = entries.find(id);
            if (found == entries.end() || !found->second.live || found->second.queued) {
                return;
            }
            found->second.queued = true;
        } else {
            const std::lock_guard lock(mutex);
            // shortcut: entries of tail-less actors that unloaded linger until the map grows; then they are dropped.
            if (entries.size() > 4096) {
                std::erase_if(entries, [](const auto& item) { return !item.second.live && !item.second.queued; });
            }
            auto& entry = entries[id];
            const bool scan = !entry.live && ScanDue(entry, root, Now());
            if (entry.queued || (!entry.live && !scan)) {
                return;
            }
            entry.queued = true;
        }
        F4SE::GetTaskInterface()->AddTask([id, handle = actor->GetHandle()] { RunTask(id, handle); });
    }

    void Reset()
    {
        // A task queued before the reset finds no entry and does nothing; the old 3D is released outside the lock.
        decltype(entries) old;
        const std::lock_guard lock(mutex);
        old.swap(entries);
    }
}
