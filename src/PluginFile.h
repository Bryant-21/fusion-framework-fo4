#pragma once
// Plugin files (ESM, ESP, ESL) read in place, without the game's own file objects and their cursors.
#include <libdeflate.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace fusionframework::pluginfile {
using Bytes = std::span<const std::uint8_t>;
constexpr std::uint32_t kCompressed = 0x40000;
constexpr std::size_t kMaxUnpacked = 16u << 20;

constexpr std::uint32_t Tag(const char (&s)[5])
{
    return static_cast<std::uint8_t>(s[0]) | static_cast<std::uint8_t>(s[1]) << 8 | static_cast<std::uint8_t>(s[2]) << 16 |
           static_cast<std::uint32_t>(static_cast<std::uint8_t>(s[3])) << 24;
}

template <class T>
T Value(Bytes bytes, std::size_t at = 0)
{
    if (at + sizeof(T) > bytes.size()) throw std::runtime_error("truncated record");
    T value;
    std::memcpy(&value, bytes.data() + at, sizeof(T));
    return value;
}

template <class F>
void Fields(Bytes bytes, F&& visit)
{
    std::size_t at = 0;
    std::uint32_t extended = 0;
    while (at < bytes.size()) {
        const auto tag = Value<std::uint32_t>(bytes, at);
        const std::size_t size = extended ? extended : Value<std::uint16_t>(bytes, at + 4);
        at += 6;
        if (size > bytes.size() - at) throw std::runtime_error("truncated field");
        extended = tag == Tag("XXXX") ? Value<std::uint32_t>(bytes, at) : 0;
        if (tag != Tag("XXXX")) visit(tag, bytes.subspan(at, size));
        at += size;
    }
}

inline std::string Lower(std::string text)
{
    for (auto& c : text)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return text;
}

struct CloseFile {
    void operator()(void* handle) const { ::CloseHandle(handle); }
};
struct Unmap {
    void operator()(const void* view) const { ::UnmapViewOfFile(view); }
};

// Read in place: a walk touches little more than the record headers of the groups it skips.
class MappedFile {
public:
    explicit MappedFile(const std::filesystem::path& path)
    {
        auto* file = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                   OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
        const std::unique_ptr<void, CloseFile> closeFile(file);
        LARGE_INTEGER size{};
        if (!::GetFileSizeEx(file, &size) || size.QuadPart < 24) return;
        const std::unique_ptr<void, CloseFile> mapping(::CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr));
        if (!mapping) return;
        view_.reset(static_cast<const std::uint8_t*>(::MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0, 0)));
        if (view_) size_ = static_cast<std::size_t>(size.QuadPart);
    }

    Bytes All() const { return {view_.get(), size_}; }

private:
    std::unique_ptr<const std::uint8_t, Unmap> view_;
    std::size_t size_ = 0;
};

// The result stays valid until the next call.
class Unpacker {
public:
    Bytes operator()(std::uint32_t flags, Bytes body)
    {
        if (!(flags & kCompressed)) return body;
        const std::size_t size = Value<std::uint32_t>(body);
        if (size > kMaxUnpacked) throw std::runtime_error("compressed record too large");
        unpacked_.resize(size);
        if (libdeflate_zlib_decompress(inflater_.get(), body.data() + 4, body.size() - 4, unpacked_.data(), size, nullptr) != LIBDEFLATE_SUCCESS)
            throw std::runtime_error("bad compressed record");
        return unpacked_;
    }

private:
    struct FreeInflater {
        void operator()(libdeflate_decompressor* inflater) const { libdeflate_free_decompressor(inflater); }
    };

    std::vector<std::uint8_t> unpacked_;
    std::unique_ptr<libdeflate_decompressor, FreeInflater> inflater_{libdeflate_alloc_decompressor()};
};
}
