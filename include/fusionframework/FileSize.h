#pragma once
// How long a file of the game is, loose or packed. Header-only, so it works with every FusionFramework.dll.
#include <RE/Fallout.h>
#include <REX/FModule.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace fusionframework::files {
// CommonLib's own release misses the reference count on 1.11.x, where a wider size moves it back, and the stream leaks.
inline void Release(RE::BSTSmartPointer<RE::BSResource::Stream>& stream)
{
    using Stream = RE::BSResource::Stream;
    auto*& held = reinterpret_cast<Stream*&>(stream);
    if (!held) return;
    const std::size_t place = REX::FModule::IsRuntimeAE() ? 0x10 : 0x0C;
    std::atomic_ref count{*reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::byte*>(held) + place)};
    constexpr std::uint32_t one = Stream::kRefCountBeg;
    if (((count.fetch_sub(one) - one) & Stream::kRefCountMask) == 0) delete held;
    held = nullptr;
}

// Never opens the file: a stream closed before all of it is read frees memory its background read still writes to.
inline std::optional<std::uint32_t> Size(const char* path)
{
    RE::BSTSmartPointer<RE::BSResource::Stream> stream;
    const auto error = RE::BSResource::GetOrCreateStream(path, stream);
    if (!stream) return {};
    const auto size = stream->totalSize;  // still the packed size for a compressed file of a BSA archive
    Release(stream);
    return error == RE::BSResource::ErrorCode::kNone ? std::optional{size} : std::nullopt;
}
}
