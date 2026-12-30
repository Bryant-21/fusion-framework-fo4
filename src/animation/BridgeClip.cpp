#include "BridgeClip.h"
#include "fusionframework/Config.h"

#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <type_traits>

namespace bridge::clip
{
    namespace
    {
        thread_local std::string lastError;

        constexpr std::uint8_t Absent = 0;
        constexpr std::uint8_t Constant = 1;
        constexpr std::uint8_t Sampled = 2;

        class Reader
        {
        public:
            explicit Reader(std::span<const std::byte> bytes) : data(bytes) {}

            template <class T>
            T Read()
            {
                static_assert(std::is_trivially_copyable_v<T>);
                T value;
                std::memcpy(&value, Take(sizeof(T)).data(), sizeof(T));
                return value;
            }

            std::span<const std::byte> Take(std::size_t count)
            {
                if (count > data.size() - cursor) {
                    throw std::runtime_error("Truncated b21clip");
                }
                const auto bytes = data.subspan(cursor, count);
                cursor += count;
                return bytes;
            }

            std::string String()
            {
                const auto count = Read<std::uint16_t>();
                const auto bytes = Take(count);
                return { reinterpret_cast<const char*>(bytes.data()), count };
            }

            bool AtEnd() const { return cursor == data.size(); }

        private:
            std::span<const std::byte> data;
            std::size_t cursor{};
        };

        template <std::size_t N, class Sample>
        kf::Channel<N> ReadChannel(Reader& reader, std::uint8_t mode, const std::vector<float>& times, Sample sample)
        {
            kf::Channel<N> channel;
            channel.interpolation = 1;
            channel.stop = times.back();
            if (mode == Constant) {
                kf::Value<N> value;
                for (auto& component : value) {
                    component = reader.Read<float>();
                }
                channel.constant = value;
            } else if (mode == Sampled) {
                channel.keys.reserve(times.size());
                for (const float time : times) {
                    channel.keys.push_back({ time, sample(reader) });
                }
            } else if (mode != Absent) {
                throw std::runtime_error("Invalid b21clip channel mode");
            }
            return channel;
        }

        template <std::size_t N>
        kf::Value<N> Floats(Reader& reader)
        {
            kf::Value<N> value;
            for (auto& component : value) {
                component = reader.Read<float>();
                if (!std::isfinite(component)) {
                    throw std::runtime_error("Non-finite b21clip value");
                }
            }
            return value;
        }
    }

    kf::Clip Parse(std::span<const std::byte> bytes)
    {
        Reader reader(bytes);
        const auto magic = reader.Take(4);
        if (std::memcmp(magic.data(), "B21C", 4) != 0) {
            throw std::runtime_error("Not a b21clip");
        }
        kf::Clip clip;
        clip.stop = reader.Read<float>();
        const auto frames = reader.Read<std::uint32_t>();
        if (!std::isfinite(clip.stop) || clip.stop <= 0 || frames < 2 || frames > bytes.size()) {
            throw std::runtime_error("Invalid b21clip timing");
        }
        std::vector<float> times(frames);
        for (std::uint32_t index = 0; index < frames; ++index) {
            times[index] = clip.stop * static_cast<float>(index) / static_cast<float>(frames - 1);
        }
        clip.accumulationRoot = reader.String();
        const auto trackCount = reader.Read<std::uint16_t>();
        clip.tracks.reserve(trackCount);
        for (std::uint16_t index = 0; index < trackCount; ++index) {
            kf::Track track;
            track.bone = reader.String();
            const auto translation = reader.Read<std::uint8_t>();
            const auto rotation = reader.Read<std::uint8_t>();
            const auto scale = reader.Read<std::uint8_t>();
            track.translation = ReadChannel<3>(reader, translation, times, Floats<3>);
            track.rotation = ReadChannel<4>(reader, rotation, times, [](Reader& source) {
                kf::Value<4> value;
                for (auto& component : value) {
                    component = static_cast<float>(source.Read<std::int16_t>()) / 32767.0F;
                }
                return kf::Normalize(value);
            });
            track.scale = ReadChannel<1>(reader, scale, times, Floats<1>);
            clip.tracks.push_back(std::move(track));
        }
        const auto eventCount = reader.Read<std::uint16_t>();
        for (std::uint16_t index = 0; index < eventCount; ++index) {
            const auto time = reader.Read<float>();
            clip.events.push_back({ time, reader.String() });
        }
        if (!reader.AtEnd()) {
            throw std::runtime_error("Trailing bytes after b21clip");
        }
        if (clip.tracks.empty()) {
            throw std::runtime_error("b21clip has no tracks");
        }
        return clip;
    }

    std::optional<kf::Clip> Load(const std::filesystem::path& path)
    {
        try {
            std::ifstream input(path, std::ios::binary | std::ios::ate);
            if (!input) {
                throw std::runtime_error("Cannot open b21clip: " + fusionframework::config::Utf8(path));
            }
            const auto length = input.tellg();
            if (length <= 0 || length > 16 * 1024 * 1024) {
                throw std::runtime_error("Invalid b21clip file size: " + fusionframework::config::Utf8(path));
            }
            std::vector<std::byte> bytes(static_cast<std::size_t>(length));
            input.seekg(0);
            if (!input.read(reinterpret_cast<char*>(bytes.data()), length)) {
                throw std::runtime_error("Cannot read b21clip: " + fusionframework::config::Utf8(path));
            }
            auto clip = Parse(bytes);
            clip.name = fusionframework::config::Utf8(path.stem());
            return clip;
        } catch (const std::exception& error) {
            lastError = error.what();
            return std::nullopt;
        }
    }

    const std::string& LastError()
    {
        return lastError;
    }
}
