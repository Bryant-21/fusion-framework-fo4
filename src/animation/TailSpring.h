#pragma once

#include "Animator.h"

#include <vector>

// Spring-damped tail chain for converted beast-race tails (TailBone01..N) worn on FO4's human skeleton, which has no tail.
// Angles are swings of each bone off its authored rest pose (the skin's binds): `side` about the actor's up axis (+ = tip
// towards the actor's +X), `pitch` about its lateral axis (+ = tip down for a tail pointing back along -Y). There is no
// gravity term: with no motion the chain returns to the rest curve.
namespace bridge::tail
{
    struct Params
    {
        float stiffness{ 60 };      // root bone, 1/s^2
        float tipLoosen{ 0.5F };    // the tip bone's stiffness is stiffness * (1 - tipLoosen)
        float dampingRatio{ 0.45F };
        float sideLimit{ 0.3F };    // radians per bone (5 bones: about 86 degrees at the tip)
        float pitchLimit{ 0.12F };  // radians per bone (about 34 degrees at the tip)
        float yawGain{ 0.35F };     // whole-chain side swing per rad/s of yaw rate
        float lateralGain{ 0.0008F };  // whole-chain side swing per u/s^2 of lateral acceleration
        float verticalGain{ 0.0005F }; // whole-chain pitch per u/s^2 of vertical acceleration
        float idleAmplitude{ 0.08F };  // radians per bone (about 23 degrees of sway at the tip)
        float idleHz{ 0.45F };
        float idlePhase{ 0.7F };       // radians of lag per bone down the chain
    };

    struct Bone
    {
        float side{};
        float pitch{};
        float sideVelocity{};
        float pitchVelocity{};
    };

    // In the actor's model frame (FO4: +Y forward, +Z up).
    struct Input
    {
        float seconds{};
        float time{};           // idle sway clock
        float yawRate{};        // rad/s, counter-clockwise about +Z
        float lateralAccel{};   // u/s^2 along +X
        float verticalAccel{};  // u/s^2 along +Z
    };

    // Steps the springs (dt capped at 1/30 s, 120 Hz substeps). Returns false when a value went non-finite; the chain is then
    // back at rest.
    bool Step(std::vector<Bone>& bones, const Params& params, const Input& input);

    // Pelvis motion -> spring input: finite differences of the pelvis position and the model heading, low-passed and capped.
    struct Motion
    {
        kf::Value<3> position{};
        kf::Value<3> velocity{};
        kf::Value<3> accel{};
        float yaw{};
        float yawRate{};
        float time{};
        int history{};
        bool restarted{};  // the last Sense dropped the history (teleport, long gap, non-finite input)
    };

    // `model` maps the actor's model axes to world (native layout, column vectors).
    Input Sense(Motion& motion, const kf::Value<3>& pelvis, const std::array<kf::Value<3>, 3>& model, float seconds);

    // Rest data of a chain whose bones and pelvis are given in one common space (the skeleton root's).
    struct Chain
    {
        std::vector<anim::Native> rel;  // rel[0]: pelvis -> bone 0, rel[i]: bone i-1 -> bone i
        std::vector<kf::Value<3>> up;       // the model up axis in each bone's rest frame
        std::vector<kf::Value<3>> lateral;  // the model +X axis in each bone's rest frame
    };

    Chain MakeChain(const anim::Native& pelvisRest, const std::vector<anim::Native>& boneRest);

    // World transforms of the chain's bones for a pelvis world transform and the spring angles.
    std::vector<anim::Native> Pose(const anim::Native& pelvisWorld, const Chain& chain, const std::vector<Bone>& bones);

    bool Finite(const anim::Native& transform);

    // FO4 applies NiMatrix3 entries transposed: NiTransform::operator* (1.10.155 PDB) computes p' = sum_j p[j] * entry[j] and
    // (A * B).entry = B.entry * A.entry. The column-vector rotation this file's math uses is transpose(entry).
    std::array<kf::Value<3>, 3> Transposed(const std::array<kf::Value<3>, 3>& m);
    // The engine's NiTransform::operator* on raw entries, for tests.
    anim::Native EngineCompose(const anim::Native& parentRaw, const anim::Native& localRaw);
}
