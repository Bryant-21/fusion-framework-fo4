#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bridge::kf
{
    template <std::size_t N>
    using Value = std::array<float, N>;

    template <std::size_t N>
    struct Key
    {
        float time{};
        Value<N> value{};
        Value<N> forward{};
        Value<N> backward{};
    };

    template <std::size_t N>
    struct Channel
    {
        std::optional<Value<N>> constant;
        std::vector<Key<N>> keys;
        std::vector<Value<N>> controls;
        std::uint32_t interpolation{ 1 };
        float start{};
        float stop{};
    };

    struct Track
    {
        std::string bone;
        std::uint8_t priority{};
        Channel<3> translation;
        Channel<4> rotation;
        std::array<Channel<1>, 3> euler;
        Channel<1> scale;
    };

    struct Event
    {
        float time{};
        std::string text;
    };

    struct Pose
    {
        std::optional<Value<3>> translation;
        std::optional<Value<4>> rotation;
        std::optional<Value<1>> scale;
    };

    // A non-bone controller (KF NiVisController, NiMaterialColorController, ...). Boolean channels hold 0/1 step keys.
    struct PropertyTrack
    {
        enum class Kind : std::uint8_t
        {
            Visibility,
            EmissiveColor,
            EmittanceMult,
            Alpha,
            TranslateU,
            TranslateV,
            ScaleU,
            ScaleV,
            Rotate,
            Emitter
        };
        Kind kind{};
        std::string node;
        Channel<1> scalar;
        Channel<3> color;  // EmissiveColor only
    };

    // NiControllerSequence cycle type.
    enum class Cycle : std::uint32_t
    {
        Loop,
        Reverse,
        Clamp
    };

    struct Clip
    {
        std::string name;
        std::string accumulationRoot;
        float start{};
        float stop{};
        float frequency{ 1 };
        Cycle cycle{ Cycle::Clamp };  // a clip not read from a .kf (b21clip, hold pose) plays once
        std::size_t ignoredControllers{};
        std::optional<Channel<1>> headTrack;
        std::vector<Track> tracks;
        std::vector<Event> events;
        std::vector<PropertyTrack> properties;
    };

    // Every NiControllerSequence root in the file (multi-sequence KFs carry several).
    std::vector<Clip> ParseAll(std::span<const std::byte> bytes);
    std::vector<Clip> LoadAll(const std::filesystem::path& path);
    // Parses the first sequence root only.
    Clip Parse(std::span<const std::byte> bytes);
    Clip Load(const std::filesystem::path& path);
    Value<3> SampleProperty(const PropertyTrack& track, float time);
    Pose Sample(const Track& track, float time);
    std::optional<float> SampleHeadTrack(const Clip& clip, float time);
    Pose SampleInPlace(const Clip& clip, const Track& track, float time);
    Value<4> Slerp(Value<4> left, Value<4> right, float fraction);
    Value<4> Normalize(Value<4> quaternion);
    std::array<Value<3>, 3> GamebryoRotation(const Value<4>& quaternion);
}
