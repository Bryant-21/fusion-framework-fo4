#include "KfClip.h"
#include "fusionframework/Config.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <type_traits>

namespace bridge::kf
{
    namespace
    {
        class Reader
        {
        public:
            explicit Reader(std::span<const std::byte> bytes) : data(bytes) {}

            template <class T>
            T Read()
            {
                static_assert(std::is_trivially_copyable_v<T>);
                const auto bytes = Take(sizeof(T));
                T value;
                std::memcpy(&value, bytes.data(), sizeof(T));
                return value;
            }

            std::span<const std::byte> Take(std::size_t count)
            {
                if (count > data.size() - cursor) {
                    throw std::runtime_error("Truncated KF block");
                }
                const auto bytes = data.subspan(cursor, count);
                cursor += count;
                return bytes;
            }

            std::uint32_t Count(std::size_t elementBytes = 1)
            {
                const auto count = Read<std::uint32_t>();
                if (count > Remaining() / elementBytes) {
                    throw std::runtime_error("Invalid KF array size");
                }
                return count;
            }

            std::string String()
            {
                const auto count = Count();
                const auto bytes = Take(count);
                return { reinterpret_cast<const char*>(bytes.data()), count };
            }

            std::size_t Remaining() const { return data.size() - cursor; }

        private:
            std::span<const std::byte> data;
            std::size_t cursor{};
        };

        struct Block
        {
            std::string type;
            std::span<const std::byte> bytes;
        };

        const Block& GetBlock(const std::vector<Block>& blocks, std::int32_t index, std::string_view type)
        {
            if (index < 0 || static_cast<std::size_t>(index) >= blocks.size() || blocks[index].type != type) {
                throw std::runtime_error("Invalid KF link to " + std::string(type));
            }
            return blocks[index];
        }

        std::string GetString(const std::vector<std::string>& strings, std::uint32_t index)
        {
            if (index == UINT32_MAX) {
                return {};
            }
            if (index >= strings.size()) {
                throw std::runtime_error("Invalid KF string index");
            }
            return strings[index];
        }

        template <std::size_t N>
        std::optional<Value<N>> ReadConstant(Reader& reader)
        {
            const auto value = reader.Read<Value<N>>();
            for (const auto component : value) {
                if (!std::isfinite(component) || std::abs(component) > 1e30F) {
                    return std::nullopt;
                }
            }
            return value;
        }

        // Hermite tangents per segment for TBC keys, rescaled for uneven key spacing.
        template <std::size_t N>
        void KochanekBartels(Channel<N>& channel, const std::vector<Value<3>>& tbc)
        {
            auto& keys = channel.keys;
            for (std::size_t index = 0; index < keys.size(); ++index) {
                const auto& before = keys[index == 0 ? index : index - 1];
                const auto& after = keys[index + 1 < keys.size() ? index + 1 : index];
                const auto [tension, bias, continuity] = tbc[index];
                const float spanIn = keys[index].time - before.time;
                const float spanOut = after.time - keys[index].time;
                const float total = spanIn + spanOut;
                for (std::size_t component = 0; component < N; ++component) {
                    float in = keys[index].value[component] - before.value[component];
                    float out = after.value[component] - keys[index].value[component];
                    if (index == 0) {
                        in = out;
                    } else if (index + 1 == keys.size()) {
                        out = in;
                    }
                    const float scale = (1 - tension) / 2;
                    float outgoing = scale * ((1 + bias) * (1 + continuity) * in + (1 - bias) * (1 - continuity) * out);
                    float incoming = scale * ((1 + bias) * (1 - continuity) * in + (1 - bias) * (1 + continuity) * out);
                    if (index > 0 && index + 1 < keys.size() && total > 0) {
                        outgoing *= 2 * spanOut / total;
                        incoming *= 2 * spanIn / total;
                    }
                    keys[index].forward[component] = outgoing;
                    keys[index].backward[component] = incoming;
                }
            }
        }

        template <std::size_t N>
        void ReadKeys(Reader& reader, Channel<N>& channel, bool rotation = false,
            std::uint32_t count = UINT32_MAX, std::uint32_t interpolation = UINT32_MAX)
        {
            if (count == UINT32_MAX) {
                count = reader.Count(sizeof(float) * (N + 1));
            }
            if (count == 0) {
                return;
            }
            const auto type = interpolation == UINT32_MAX ? reader.Read<std::uint32_t>() : interpolation;
            if (type < 1 || type > 5 || type == 4) {
                throw std::runtime_error("Unsupported KF key interpolation " + std::to_string(type));
            }
            // Quadratic quaternion keys carry no tangents (nif.xml QuatKey); TBC keys carry tension, bias, continuity.
            const bool tangents = type == 2 && !rotation;
            std::vector<Value<3>> tbc;
            channel.interpolation = type == 5 ? 5 : rotation ? 1 : type == 1 ? 1 : 2;
            channel.keys.reserve(count);
            for (std::uint32_t index = 0; index < count; ++index) {
                Key<N> key;
                key.time = reader.Read<float>();
                key.value = reader.Read<Value<N>>();
                if (tangents) {
                    key.forward = reader.Read<Value<N>>();
                    key.backward = reader.Read<Value<N>>();
                }
                if (type == 3) {
                    tbc.push_back(reader.Read<Value<3>>());
                }
                if (!std::isfinite(key.time) || (!channel.keys.empty() && key.time <= channel.keys.back().time)) {
                    throw std::runtime_error("KF key times must increase");
                }
                for (const auto value : key.value) {
                    if (!std::isfinite(value) || std::abs(value) > 1e30F) {
                        throw std::runtime_error("Invalid KF key value");
                    }
                }
                channel.keys.push_back(key);
            }
            if (type == 3 && !rotation) {
                KochanekBartels(channel, tbc);
            }
        }

        template <std::size_t N>
        void ReadSpline(Channel<N>& channel, std::uint32_t handle, float offset, float halfRange,
            const std::vector<std::int16_t>& compact, std::uint32_t count, float start, float stop)
        {
            if (handle == 0xFFFF || handle == UINT32_MAX) {
                return;
            }
            if (count < 4 || handle > compact.size() || count > (compact.size() - handle) / N ||
                !std::isfinite(offset) || !std::isfinite(halfRange) || !std::isfinite(start) || !std::isfinite(stop) || stop <= start) {
                throw std::runtime_error("Invalid compact B-spline channel");
            }
            channel.start = start;
            channel.stop = stop;
            channel.controls.resize(count);
            for (std::uint32_t point = 0; point < count; ++point) {
                for (std::size_t component = 0; component < N; ++component) {
                    channel.controls[point][component] = offset + halfRange *
                        (static_cast<float>(compact[handle + point * N + component]) / 32767.0F);
                }
            }
        }

        template <std::size_t N>
        void ReadSpline(Channel<N>& channel, std::uint32_t handle, const std::vector<float>& full, std::uint32_t count, float start, float stop)
        {
            if (handle == 0xFFFF || handle == UINT32_MAX) {
                return;
            }
            if (count < 4 || handle > full.size() || count > (full.size() - handle) / N ||
                !std::isfinite(start) || !std::isfinite(stop) || stop <= start) {
                throw std::runtime_error("Invalid B-spline channel");
            }
            channel.start = start;
            channel.stop = stop;
            channel.controls.resize(count);
            for (std::uint32_t point = 0; point < count; ++point) {
                for (std::size_t component = 0; component < N; ++component) {
                    channel.controls[point][component] = full[handle + point * N + component];
                }
            }
        }

        Track ReadTrack(const std::vector<Block>& blocks, std::int32_t index, std::string bone)
        {
            if (index < 0 || static_cast<std::size_t>(index) >= blocks.size()) {
                throw std::runtime_error("Invalid KF interpolator index");
            }
            const auto& block = blocks[index];
            Reader reader(block.bytes);
            Track track;
            track.bone = std::move(bone);
            // BSRotAccumTransfInterpolator only adds runtime rotation accumulation to the same serialized data.
            if (block.type == "NiTransformInterpolator" || block.type == "BSRotAccumTransfInterpolator") {
                track.translation.constant = ReadConstant<3>(reader);
                track.rotation.constant = ReadConstant<4>(reader);
                track.scale.constant = ReadConstant<1>(reader);
                const auto link = reader.Read<std::int32_t>();
                if (link >= 0) {
                    Reader keys(GetBlock(blocks, link, "NiTransformData").bytes);
                    const auto rotationCount = keys.Read<std::uint32_t>();
                    if (rotationCount) {
                        const auto interpolation = keys.Read<std::uint32_t>();
                        if (interpolation == 4) {
                            for (auto& axis : track.euler) {
                                ReadKeys(keys, axis);
                            }
                        } else {
                            ReadKeys(keys, track.rotation, true, rotationCount, interpolation);
                        }
                    }
                    ReadKeys(keys, track.translation);
                    ReadKeys(keys, track.scale);
                }
            } else if (block.type == "NiBSplineCompTransformInterpolator") {
                const auto start = reader.Read<float>();
                const auto stop = reader.Read<float>();
                const auto splineLink = reader.Read<std::int32_t>();
                const auto basisLink = reader.Read<std::int32_t>();
                track.translation.constant = ReadConstant<3>(reader);
                track.rotation.constant = ReadConstant<4>(reader);
                track.scale.constant = ReadConstant<1>(reader);
                const auto translationHandle = reader.Read<std::uint32_t>();
                const auto rotationHandle = reader.Read<std::uint32_t>();
                const auto scaleHandle = reader.Read<std::uint32_t>();
                const auto translationOffset = reader.Read<float>();
                const auto translationRange = reader.Read<float>();
                const auto rotationOffset = reader.Read<float>();
                const auto rotationRange = reader.Read<float>();
                const auto scaleOffset = reader.Read<float>();
                const auto scaleRange = reader.Read<float>();
                if (splineLink < 0 || basisLink < 0) {
                    return track;  // constants only
                }
                Reader basis(GetBlock(blocks, basisLink, "NiBSplineBasisData").bytes);
                const auto count = basis.Read<std::uint32_t>();
                Reader spline(GetBlock(blocks, splineLink, "NiBSplineData").bytes);
                const auto fullCount = spline.Count(sizeof(float));
                spline.Take(fullCount * sizeof(float));
                const auto compactCount = spline.Count(sizeof(std::int16_t));
                std::vector<std::int16_t> compact(compactCount);
                const auto compactBytes = spline.Take(compactCount * sizeof(std::int16_t));
                std::memcpy(compact.data(), compactBytes.data(), compactBytes.size());
                ReadSpline(track.translation, translationHandle, translationOffset, translationRange, compact, count, start, stop);
                ReadSpline(track.rotation, rotationHandle, rotationOffset, rotationRange, compact, count, start, stop);
                ReadSpline(track.scale, scaleHandle, scaleOffset, scaleRange, compact, count, start, stop);
            } else if (block.type == "NiBSplineTransformInterpolator") {
                const auto start = reader.Read<float>();
                const auto stop = reader.Read<float>();
                const auto splineLink = reader.Read<std::int32_t>();
                const auto basisLink = reader.Read<std::int32_t>();
                track.translation.constant = ReadConstant<3>(reader);
                track.rotation.constant = ReadConstant<4>(reader);
                track.scale.constant = ReadConstant<1>(reader);
                const auto translationHandle = reader.Read<std::uint32_t>();
                const auto rotationHandle = reader.Read<std::uint32_t>();
                const auto scaleHandle = reader.Read<std::uint32_t>();
                if (splineLink < 0 || basisLink < 0) {
                    return track;  // constants only
                }
                Reader basis(GetBlock(blocks, basisLink, "NiBSplineBasisData").bytes);
                const auto count = basis.Read<std::uint32_t>();
                Reader spline(GetBlock(blocks, splineLink, "NiBSplineData").bytes);
                std::vector<float> full(spline.Count(sizeof(float)));
                const auto fullBytes = spline.Take(full.size() * sizeof(float));
                std::memcpy(full.data(), fullBytes.data(), fullBytes.size());
                ReadSpline(track.translation, translationHandle, full, count, start, stop);
                ReadSpline(track.rotation, rotationHandle, full, count, start, stop);
                ReadSpline(track.scale, scaleHandle, full, count, start, stop);
            } else {
                throw std::runtime_error("Unsupported transform interpolator: " + block.type);
            }
            return track;
        }

        // NiBSplineComp{Float,Point3}Interpolator: start, stop, spline link, basis link, value, handle, offset, half range.
        template <std::size_t N>
        Channel<N> ReadCompactSpline(const std::vector<Block>& blocks, Reader& reader)
        {
            const auto start = reader.Read<float>();
            const auto stop = reader.Read<float>();
            const auto splineLink = reader.Read<std::int32_t>();
            const auto basisLink = reader.Read<std::int32_t>();
            Channel<N> channel;
            channel.constant = ReadConstant<N>(reader);
            const auto handle = reader.Read<std::uint32_t>();
            const auto offset = reader.Read<float>();
            const auto halfRange = reader.Read<float>();
            if (splineLink < 0 || basisLink < 0) {
                return channel;
            }
            Reader basis(GetBlock(blocks, basisLink, "NiBSplineBasisData").bytes);
            const auto count = basis.Read<std::uint32_t>();
            Reader spline(GetBlock(blocks, splineLink, "NiBSplineData").bytes);
            const auto fullCount = spline.Count(sizeof(float));
            spline.Take(fullCount * sizeof(float));
            std::vector<std::int16_t> compact(spline.Count(sizeof(std::int16_t)));
            const auto compactBytes = spline.Take(compact.size() * sizeof(std::int16_t));
            std::memcpy(compact.data(), compactBytes.data(), compactBytes.size());
            ReadSpline(channel, handle, offset, halfRange, compact, count, start, stop);
            return channel;
        }

        std::optional<Channel<1>> ReadFloat(const std::vector<Block>& blocks, std::int32_t index)
        {
            if (index < 0 || static_cast<std::size_t>(index) >= blocks.size()) {
                return std::nullopt;
            }
            Reader reader(blocks[index].bytes);
            if (blocks[index].type == "NiBSplineCompFloatInterpolator") {
                return ReadCompactSpline<1>(blocks, reader);
            }
            if (blocks[index].type != "NiFloatInterpolator") {
                return std::nullopt;
            }
            Channel<1> channel;
            channel.constant = ReadConstant<1>(reader);
            if (const auto link = reader.Read<std::int32_t>(); link >= 0) {
                Reader keys(GetBlock(blocks, link, "NiFloatData").bytes);
                ReadKeys(keys, channel);
            }
            return channel;
        }

        std::optional<Channel<3>> ReadPoint3(const std::vector<Block>& blocks, std::int32_t index)
        {
            if (index < 0 || static_cast<std::size_t>(index) >= blocks.size()) {
                return std::nullopt;
            }
            Reader reader(blocks[index].bytes);
            if (blocks[index].type == "NiBSplineCompPoint3Interpolator") {
                return ReadCompactSpline<3>(blocks, reader);
            }
            if (blocks[index].type != "NiPoint3Interpolator") {
                return std::nullopt;
            }
            Channel<3> channel;
            channel.constant = ReadConstant<3>(reader);
            if (const auto link = reader.Read<std::int32_t>(); link >= 0) {
                Reader keys(GetBlock(blocks, link, "NiPosData").bytes);
                ReadKeys(keys, channel);
            }
            return channel;
        }

        // NiBoolInterpolator: byte value + NiBoolData (a byte key group); stored as 0/1 step keys.
        std::optional<Channel<1>> ReadBool(const std::vector<Block>& blocks, std::int32_t index)
        {
            if (index < 0 || static_cast<std::size_t>(index) >= blocks.size() ||
                (blocks[index].type != "NiBoolInterpolator" && blocks[index].type != "NiBoolTimelineInterpolator")) {
                return std::nullopt;
            }
            Reader reader(blocks[index].bytes);
            Channel<1> channel;
            channel.constant = Value<1>{ reader.Read<std::uint8_t>() ? 1.0F : 0.0F };
            channel.interpolation = 5;
            if (const auto link = reader.Read<std::int32_t>(); link >= 0) {
                Reader keys(GetBlock(blocks, link, "NiBoolData").bytes);
                const auto count = keys.Count(sizeof(float) + 1);
                if (count == 0) {
                    return channel;
                }
                const auto type = keys.Read<std::uint32_t>();
                const std::size_t extra = type == 2 ? 2 : type == 3 ? 12 : 0;
                for (std::uint32_t entry = 0; entry < count; ++entry) {
                    Key<1> key;
                    key.time = keys.Read<float>();
                    key.value = { keys.Read<std::uint8_t>() ? 1.0F : 0.0F };
                    keys.Take(extra);
                    if (!std::isfinite(key.time) || (!channel.keys.empty() && key.time <= channel.keys.back().time)) {
                        throw std::runtime_error("KF key times must increase");
                    }
                    channel.keys.push_back(key);
                }
            }
            return channel;
        }

        std::optional<PropertyTrack> ReadProperty(const std::vector<Block>& blocks, std::int32_t interpolator, std::string node,
            const std::string& controller, const std::string& controllerId)
        {
            using Kind = PropertyTrack::Kind;
            PropertyTrack track;
            track.node = std::move(node);
            std::optional<Channel<1>> scalar;
            if (controller == "NiVisController") {
                track.kind = Kind::Visibility;
                scalar = ReadBool(blocks, interpolator);
            } else if (controller == "NiPSysEmitterCtlr" || controller == "BSPSysMultiTargetEmitterCtlr") {
                // The same controller's float birth-rate channel is not replayed; the bool channel gates emission.
                track.kind = Kind::Emitter;
                scalar = ReadBool(blocks, interpolator);
            } else if (controller == "NiMaterialColorController" && controllerId == "SELF_ILLUM") {
                const auto color = ReadPoint3(blocks, interpolator);
                if (!color) {
                    return std::nullopt;
                }
                track.kind = Kind::EmissiveColor;
                track.color = *color;
                return track;
            } else if (controller == "BSMaterialEmittanceMultController") {
                track.kind = Kind::EmittanceMult;
                scalar = ReadFloat(blocks, interpolator);
            } else if (controller == "NiAlphaController") {
                track.kind = Kind::Alpha;
                scalar = ReadFloat(blocks, interpolator);
            } else if (controller == "NiTextureTransformController") {
                // The id is "<map>-<slot>-TT_<op>"; the corpus only animates the base map (0-0).
                static constexpr std::array<std::pair<std::string_view, Kind>, 5> ops{ {
                    { "TT_TRANSLATE_U", Kind::TranslateU }, { "TT_TRANSLATE_V", Kind::TranslateV },
                    { "TT_SCALE_U", Kind::ScaleU }, { "TT_SCALE_V", Kind::ScaleV }, { "TT_ROTATE", Kind::Rotate } } };
                const auto op = std::find_if(ops.begin(), ops.end(), [&](const auto& entry) { return controllerId.ends_with(entry.first); });
                if (op == ops.end()) {
                    return std::nullopt;
                }
                track.kind = op->second;
                scalar = ReadFloat(blocks, interpolator);
            }
            if (!scalar) {
                return std::nullopt;
            }
            track.scalar = *scalar;
            return track;
        }

        template <std::size_t N>
        Value<N> Spline(const Channel<N>& channel, float time)
        {
            const auto count = static_cast<int>(channel.controls.size());
            const float position = std::clamp((time - channel.start) / (channel.stop - channel.start), 0.0F, 1.0F) * (count - 3);
            const int span = std::min(static_cast<int>(position) + 3, count - 1);
            const auto knot = [count](int index) {
                return static_cast<float>(std::clamp(index - 3, 0, count - 3));
            };
            std::array<Value<N>, 4> values;
            for (int index = 0; index < 4; ++index) {
                values[index] = channel.controls[span - 3 + index];
            }
            for (int level = 1; level <= 3; ++level) {
                for (int index = 3; index >= level; --index) {
                    const int control = span - 3 + index;
                    const float alpha = (position - knot(control)) / (knot(control + 4 - level) - knot(control));
                    for (std::size_t component = 0; component < N; ++component) {
                        values[index][component] = std::lerp(values[index - 1][component], values[index][component], alpha);
                    }
                }
            }
            return values[3];
        }

        template <std::size_t N>
        std::optional<Value<N>> Evaluate(const Channel<N>& channel, float time)
        {
            if (!channel.controls.empty()) {
                return Spline(channel, time);
            }
            if (channel.keys.empty()) {
                return channel.constant;
            }
            const auto next = std::upper_bound(channel.keys.begin(), channel.keys.end(), time,
                [](float value, const Key<N>& key) { return value < key.time; });
            if (next == channel.keys.begin()) {
                return next->value;
            }
            if (next == channel.keys.end()) {
                return channel.keys.back().value;
            }
            const auto& previous = *(next - 1);
            if (channel.interpolation == 5) {
                return previous.value;
            }
            const float fraction = (time - previous.time) / (next->time - previous.time);
            if constexpr (N == 4) {
                return Slerp(previous.value, next->value, fraction);
            }
            Value<N> value;
            for (std::size_t component = 0; component < N; ++component) {
                if (channel.interpolation == 2) {
                    const float square = fraction * fraction;
                    const float cube = square * fraction;
                    value[component] = (2 * cube - 3 * square + 1) * previous.value[component] +
                        (cube - 2 * square + fraction) * previous.forward[component] +
                        (-2 * cube + 3 * square) * next->value[component] +
                        (cube - square) * next->backward[component];
                } else {
                    value[component] = std::lerp(previous.value[component], next->value[component], fraction);
                }
            }
            return value;
        }
    }

    Value<4> Normalize(Value<4> quaternion)
    {
        float square{};
        for (const auto value : quaternion) {
            square += value * value;
        }
        if (!std::isfinite(square) || square < 1e-12F) {
            throw std::runtime_error("Invalid KF quaternion");
        }
        const float reciprocal = 1 / std::sqrt(square);
        for (auto& value : quaternion) {
            value *= reciprocal;
        }
        return quaternion;
    }

    Value<4> Slerp(Value<4> left, Value<4> right, float fraction)
    {
        left = Normalize(left);
        right = Normalize(right);
        float dot{};
        for (std::size_t index = 0; index < 4; ++index) {
            dot += left[index] * right[index];
        }
        if (dot < 0) {
            dot = -dot;
            for (auto& value : right) {
                value = -value;
            }
        }
        float first = 1 - fraction;
        float second = fraction;
        if (dot < 0.9995F) {
            const float angle = std::acos(std::clamp(dot, -1.0F, 1.0F));
            const float denominator = std::sin(angle);
            first = std::sin(first * angle) / denominator;
            second = std::sin(second * angle) / denominator;
        }
        Value<4> value;
        for (std::size_t index = 0; index < 4; ++index) {
            value[index] = first * left[index] + second * right[index];
        }
        return Normalize(value);
    }

    std::array<Value<3>, 3> GamebryoRotation(const Value<4>& quaternion)
    {
        const auto [w, x, y, z] = quaternion;
        return {{
            { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w) },
            { 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w) },
            { 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) }
        }};
    }

    Pose Sample(const Track& track, float time)
    {
        Pose pose{ Evaluate(track.translation, time), Evaluate(track.rotation, time), Evaluate(track.scale, time) };
        if (std::any_of(track.euler.begin(), track.euler.end(), [](const auto& axis) { return !axis.keys.empty(); })) {
            const float x = Evaluate(track.euler[0], time).value_or(Value<1>{ 0 })[0] / 2;
            const float y = Evaluate(track.euler[1], time).value_or(Value<1>{ 0 })[0] / 2;
            const float z = Evaluate(track.euler[2], time).value_or(Value<1>{ 0 })[0] / 2;
            const float cx = std::cos(x), sx = std::sin(x);
            const float cy = std::cos(y), sy = std::sin(y);
            const float cz = std::cos(z), sz = std::sin(z);
            pose.rotation = Value<4>{ cx * cy * cz + sx * sy * sz, sx * cy * cz - cx * sy * sz,
                cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz };
        }
        if (pose.rotation) {
            pose.rotation = Normalize(*pose.rotation);
        }
        return pose;
    }

    std::optional<float> SampleHeadTrack(const Clip& clip, float time)
    {
        if (!clip.headTrack) {
            return std::nullopt;
        }
        const auto value = Evaluate(*clip.headTrack, time);
        return value ? std::optional((*value)[0]) : std::nullopt;
    }

    Pose SampleInPlace(const Clip& clip, const Track& track, float time)
    {
        if (track.bone == clip.accumulationRoot) {
            return { Value<3>{ 0, 0, 0 }, Value<4>{ 1, 0, 0, 0 }, Value<1>{ 1 } };
        }
        auto pose = Sample(track, time);
        if ((track.bone == "Bip01 NonAccum" || (!clip.accumulationRoot.empty() && track.bone == clip.accumulationRoot + " NonAccum")) && pose.translation) {
            if (const auto initial = Sample(track, clip.start).translation) {
                (*pose.translation)[0] = (*initial)[0];
                (*pose.translation)[1] = (*initial)[1];
            }
        }
        return pose;
    }

    namespace
    {
        Clip ParseSequence(const std::vector<Block>& blocks, const std::vector<std::string>& strings, std::int32_t rootIndex)
        {
            Reader sequence(GetBlock(blocks, rootIndex, "NiControllerSequence").bytes);
            Clip clip;
            clip.name = GetString(strings, sequence.Read<std::uint32_t>());
            const auto controlledCount = sequence.Count(29);
            sequence.Read<std::uint32_t>();
            for (std::uint32_t index = 0; index < controlledCount; ++index) {
                const auto interpolator = sequence.Read<std::int32_t>();
                sequence.Read<std::int32_t>();
                const auto priority = sequence.Read<std::uint8_t>();
                auto bone = GetString(strings, sequence.Read<std::uint32_t>());
                const auto property = GetString(strings, sequence.Read<std::uint32_t>());
                const auto controller = GetString(strings, sequence.Read<std::uint32_t>());
                const auto controllerId = GetString(strings, sequence.Read<std::uint32_t>());
                sequence.Read<std::uint32_t>();
                if (controller == "NiTransformController" && property.empty()) {
                    clip.tracks.push_back(ReadTrack(blocks, interpolator, std::move(bone)));
                    clip.tracks.back().priority = priority;
                } else if (controller == "NiFloatExtraDataController" && controllerId == "HeadTrack" && !clip.headTrack) {
                    clip.headTrack = ReadFloat(blocks, interpolator);
                } else if (auto track = ReadProperty(blocks, interpolator, std::move(bone), controller, controllerId)) {
                    clip.properties.push_back(std::move(*track));
                } else {
                    // Specular colour, refraction, morph and particle-modifier controllers are not replayed.
                    ++clip.ignoredControllers;
                }
            }
            sequence.Read<float>();
            const auto textKeyIndex = sequence.Read<std::int32_t>();
            clip.cycle = static_cast<Cycle>(sequence.Read<std::uint32_t>());
            clip.frequency = sequence.Read<float>();
            clip.start = sequence.Read<float>();
            clip.stop = sequence.Read<float>();
            sequence.Read<std::int32_t>();
            clip.accumulationRoot = GetString(strings, sequence.Read<std::uint32_t>());
            if (!std::isfinite(clip.start) || !std::isfinite(clip.stop) || clip.stop <= clip.start ||
                !std::isfinite(clip.frequency) || clip.frequency <= 0 || (clip.tracks.empty() && clip.properties.empty())) {
                throw std::runtime_error("Invalid KF sequence timing or empty pose");
            }
            if (textKeyIndex >= 0) {
                Reader text(GetBlock(blocks, textKeyIndex, "NiTextKeyExtraData").bytes);
                text.Read<std::uint32_t>();
                const auto count = text.Count(sizeof(float) + sizeof(std::uint32_t));
                for (std::uint32_t index = 0; index < count; ++index) {
                    const auto time = text.Read<float>();
                    clip.events.push_back({ time, GetString(strings, text.Read<std::uint32_t>()) });
                }
            }
            return clip;
        }
    }

    Value<3> SampleProperty(const PropertyTrack& track, float time)
    {
        if (track.kind == PropertyTrack::Kind::EmissiveColor) {
            return Evaluate(track.color, time).value_or(Value<3>{ 1, 1, 1 });
        }
        return { Evaluate(track.scalar, time).value_or(Value<1>{ 0 })[0], 0, 0 };
    }

    std::vector<Clip> ParseAll(std::span<const std::byte> bytes)
    {
        Reader reader(bytes);
        std::string header;
        for (int index = 0; index < 100; ++index) {
            const auto character = reader.Read<char>();
            if (character == '\n') {
                break;
            }
            header.push_back(character);
        }
        if (header != "Gamebryo File Format, Version 20.2.0.7" || reader.Read<std::uint32_t>() != 0x14020007 ||
            reader.Read<std::uint8_t>() != 1 || reader.Read<std::uint32_t>() != 11) {
            throw std::runtime_error("Expected a little-endian Fallout NV KF (20.2.0.7, user 11)");
        }
        const auto blockCount = reader.Count(sizeof(std::uint32_t));
        // FO3/FNV ship clips exported by older tool builds (BS 21-33); animation blocks are unchanged across them.
        if (const auto bsVersion = reader.Read<std::uint32_t>(); bsVersion < 21 || bsVersion > 34) {
            throw std::runtime_error("Expected a Fallout 3/NV BS version 21-34, found " + std::to_string(bsVersion));
        }
        for (int index = 0; index < 3; ++index) {
            reader.Take(reader.Read<std::uint8_t>());
        }
        const auto typeCount = reader.Read<std::uint16_t>();
        std::vector<std::string> types;
        for (std::uint16_t index = 0; index < typeCount; ++index) {
            types.push_back(reader.String());
        }
        std::vector<std::uint16_t> typeIndices(blockCount);
        for (auto& value : typeIndices) {
            value = reader.Read<std::uint16_t>();
            if (value >= types.size()) {
                throw std::runtime_error("Invalid KF block type");
            }
        }
        std::vector<std::uint32_t> sizes(blockCount);
        for (auto& value : sizes) {
            value = reader.Read<std::uint32_t>();
        }
        const auto stringCount = reader.Count(sizeof(std::uint32_t));
        reader.Read<std::uint32_t>();
        std::vector<std::string> strings;
        for (std::uint32_t index = 0; index < stringCount; ++index) {
            strings.push_back(reader.String());
        }
        const auto groupCount = reader.Count(sizeof(std::uint32_t));
        reader.Take(groupCount * sizeof(std::uint32_t));
        std::vector<Block> blocks;
        for (std::uint32_t index = 0; index < blockCount; ++index) {
            blocks.push_back({ types[typeIndices[index]], reader.Take(sizes[index]) });
        }
        const auto rootCount = reader.Count(sizeof(std::int32_t));
        std::vector<Clip> clips;
        std::string failure;
        for (std::uint32_t root = 0; root < rootCount; ++root) {
            const auto rootIndex = reader.Read<std::int32_t>();
            if (rootIndex < 0 || static_cast<std::size_t>(rootIndex) >= blocks.size() || blocks[rootIndex].type != "NiControllerSequence") {
                continue;
            }
            // A bad secondary sequence (scene prop, empty pose) must not hide the file's usable ones.
            try {
                clips.push_back(ParseSequence(blocks, strings, rootIndex));
            } catch (const std::runtime_error& error) {
                failure = error.what();
            }
        }
        if (clips.empty()) {
            throw std::runtime_error(failure.empty() ? "KF has no NiControllerSequence root" : failure);
        }
        return clips;
    }

    std::vector<Clip> LoadAll(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        if (!input) {
            throw std::runtime_error("Cannot open KF: " + fusionframework::config::Utf8(path));
        }
        const auto length = input.tellg();
        if (length <= 0 || length > 16 * 1024 * 1024) {
            throw std::runtime_error("Invalid KF file size");
        }
        std::vector<std::byte> bytes(static_cast<std::size_t>(length));
        input.seekg(0);
        if (!input.read(reinterpret_cast<char*>(bytes.data()), length)) {
            throw std::runtime_error("Cannot read KF: " + fusionframework::config::Utf8(path));
        }
        return ParseAll(bytes);
    }

    Clip Parse(std::span<const std::byte> bytes)
    {
        return ParseAll(bytes).front();
    }

    Clip Load(const std::filesystem::path& path)
    {
        return LoadAll(path).front();
    }
}
