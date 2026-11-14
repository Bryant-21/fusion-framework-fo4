#include "TailSpring.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace bridge::tail
{
    namespace
    {
        void Spring(float& angle, float& velocity, float target, float limit, float stiffness, float damping, float dt)
        {
            velocity += (stiffness * (target - angle) - damping * velocity) * dt;
            angle += velocity * dt;
            if (angle > limit || angle < -limit) {
                angle = std::clamp(angle, -limit, limit);
                velocity = 0;
            }
        }

        // Native layout (column vectors): rotation of `angle` radians about the unit `axis`.
        std::array<kf::Value<3>, 3> AxisAngle(const kf::Value<3>& axis, float angle)
        {
            const float c = std::cos(angle), s = std::sin(angle), t = 1 - c;
            const float x = axis[0], y = axis[1], z = axis[2];
            return { { { t * x * x + c, t * x * y - s * z, t * x * z + s * y },
                { t * x * y + s * z, t * y * y + c, t * y * z - s * x },
                { t * x * z - s * y, t * y * z + s * x, t * z * z + c } } };
        }

        // The model-frame `axis` in the frame whose rotation (local -> model) is `rotate`.
        kf::Value<3> ToLocal(const std::array<kf::Value<3>, 3>& rotate, const kf::Value<3>& axis)
        {
            kf::Value<3> local{};
            for (std::size_t column = 0; column < 3; ++column) {
                for (std::size_t row = 0; row < 3; ++row) {
                    local[column] += rotate[row][column] * axis[row];
                }
            }
            return local;
        }
    }

    bool Step(std::vector<Bone>& bones, const Params& params, const Input& input)
    {
        if (bones.empty() || !(input.seconds > 0)) {
            return true;
        }
        const float count = static_cast<float>(bones.size());
        const float side = -(params.yawGain * input.yawRate + params.lateralGain * input.lateralAccel) / count;
        const float pitch = params.verticalGain * input.verticalAccel / count;
        const float seconds = std::min(input.seconds, 1.0F / 30);
        const int steps = static_cast<int>(std::ceil(seconds * 120));
        const float dt = seconds / static_cast<float>(steps);
        for (std::size_t index = 0; index < bones.size(); ++index) {
            auto& bone = bones[index];
            const float along = bones.size() > 1 ? static_cast<float>(index) / (count - 1) : 0;
            const float stiffness = params.stiffness * (1 - params.tipLoosen * along);
            const float damping = 2 * params.dampingRatio * std::sqrt(stiffness);
            const float idle = params.idleAmplitude *
                std::sin(2 * std::numbers::pi_v<float> * params.idleHz * input.time - params.idlePhase * static_cast<float>(index));
            for (int step = 0; step < steps; ++step) {
                Spring(bone.side, bone.sideVelocity, side + idle, params.sideLimit, stiffness, damping, dt);
                Spring(bone.pitch, bone.pitchVelocity, pitch, params.pitchLimit, stiffness, damping, dt);
            }
        }
        for (const auto& bone : bones) {
            if (!std::isfinite(bone.side) || !std::isfinite(bone.pitch) || !std::isfinite(bone.sideVelocity) || !std::isfinite(bone.pitchVelocity)) {
                std::fill(bones.begin(), bones.end(), Bone{});
                return false;
            }
        }
        return true;
    }

    Input Sense(Motion& motion, const kf::Value<3>& pelvis, const std::array<kf::Value<3>, 3>& model, float seconds)
    {
        Input input;
        motion.restarted = false;
        if (!(seconds > 0)) {
            return input;
        }
        const float yaw = std::atan2(model[1][1], model[0][1]);  // the model +Y (forward) axis in world, counter-clockwise
        bool finite = std::isfinite(yaw);
        float jump = 0;
        for (std::size_t axis = 0; axis < 3; ++axis) {
            finite &= std::isfinite(pelvis[axis]);
            jump += (pelvis[axis] - motion.position[axis]) * (pelvis[axis] - motion.position[axis]);
        }
        // A teleport, a long gap (cull, menu, hitch) or a bad sample restarts the history; the springs keep easing back.
        if (!finite || seconds > 0.25F || jump > 100 * 100) {
            motion.restarted = motion.history > 0;
            motion.history = 0;
        }
        if (!finite) {
            return input;
        }
        // Derivatives over a floored step: two updates in one frame must not divide by ~0.
        const float dt = std::max(seconds, 1.0F / 120);
        const float blend = std::min(1.0F, seconds / 0.06F);
        kf::Value<3> velocity{};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            velocity[axis] = (pelvis[axis] - motion.position[axis]) / dt;
        }
        if (motion.history >= 1) {
            const float rate = std::remainder(yaw - motion.yaw, 2 * std::numbers::pi_v<float>) / dt;
            motion.yawRate += (std::clamp(rate, -8.0F, 8.0F) - motion.yawRate) * blend;
        } else {
            motion.yawRate = 0;
        }
        if (motion.history >= 2) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                const float accel = std::clamp((velocity[axis] - motion.velocity[axis]) / dt, -3000.0F, 3000.0F);
                motion.accel[axis] += (accel - motion.accel[axis]) * blend;
            }
        } else {
            motion.accel = {};
        }
        motion.position = pelvis;
        motion.velocity = motion.history >= 1 ? velocity : kf::Value<3>{};
        motion.yaw = yaw;
        motion.history = std::min(motion.history + 1, 2);
        motion.time += std::min(seconds, 0.25F);
        // The world acceleration in the model frame.
        const auto component = [&](std::size_t axis) {
            return model[0][axis] * motion.accel[0] + model[1][axis] * motion.accel[1] + model[2][axis] * motion.accel[2];
        };
        input.seconds = seconds;
        input.time = motion.time;
        input.yawRate = motion.yawRate;
        input.lateralAccel = component(0);
        input.verticalAccel = component(2);
        return input;
    }

    std::array<kf::Value<3>, 3> Transposed(const std::array<kf::Value<3>, 3>& m)
    {
        return { { { m[0][0], m[1][0], m[2][0] }, { m[0][1], m[1][1], m[2][1] }, { m[0][2], m[1][2], m[2][2] } } };
    }

    anim::Native EngineCompose(const anim::Native& parent, const anim::Native& local)
    {
        anim::Native result;
        for (std::size_t k = 0; k < 3; ++k) {
            for (std::size_t c = 0; c < 3; ++c) {
                result.rotate[k][c] = 0;
                for (std::size_t j = 0; j < 3; ++j) {
                    result.rotate[k][c] += local.rotate[k][j] * parent.rotate[j][c];
                }
            }
            float rotated = 0;
            for (std::size_t j = 0; j < 3; ++j) {
                rotated += local.translate[j] * parent.rotate[j][k];
            }
            result.translate[k] = parent.translate[k] + parent.scale * rotated;
        }
        result.scale = parent.scale * local.scale;
        return result;
    }

    bool Finite(const anim::Native& transform)
    {
        bool finite = std::isfinite(transform.scale);
        for (std::size_t row = 0; row < 3; ++row) {
            finite &= std::isfinite(transform.translate[row]);
            for (std::size_t column = 0; column < 3; ++column) {
                finite &= std::isfinite(transform.rotate[row][column]);
            }
        }
        return finite;
    }

    Chain MakeChain(const anim::Native& pelvisRest, const std::vector<anim::Native>& boneRest)
    {
        Chain chain;
        const anim::Native* parent = &pelvisRest;
        for (const auto& rest : boneRest) {
            chain.rel.push_back(anim::Relative(rest, *parent));
            chain.up.push_back(ToLocal(rest.rotate, { 0, 0, 1 }));
            chain.lateral.push_back(ToLocal(rest.rotate, { 1, 0, 0 }));
            parent = &rest;
        }
        return chain;
    }

    std::vector<anim::Native> Pose(const anim::Native& pelvisWorld, const Chain& chain, const std::vector<Bone>& bones)
    {
        std::vector<anim::Native> worlds;
        worlds.reserve(chain.rel.size());
        anim::Native parent = pelvisWorld;
        for (std::size_t index = 0; index < chain.rel.size(); ++index) {
            auto world = anim::Compose(parent, chain.rel[index]);
            if (index < bones.size()) {
                anim::Native swing;
                swing.rotate = anim::Compose({ AxisAngle(chain.up[index], bones[index].side) },
                    { AxisAngle(chain.lateral[index], bones[index].pitch) }).rotate;
                world = anim::Compose(world, swing);
            }
            worlds.push_back(world);
            parent = world;
        }
        return worlds;
    }
}
