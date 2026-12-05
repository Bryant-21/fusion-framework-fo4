#pragma once
// One byte codec for an inventory stack's extra data: attached mods (legendary effects included), custom name and
// condition. Container networks key their mirrors on it and B21_TheBank stores it in its bank file, so the wire
// format is frozen: every byte written by a released version must keep decoding to the same item.
//
// Blob:   uint8 count, then per entry uint8 tag, uint8 subver, uint32 payload length, payload.
//         Unknown tags survive Decode/Encode untouched and Apply skips them.
// Tag 1 (object_instance), by subver:
//   1 / 2  uint16 itemIndex, uint16 count, then per mod: str plugin, uint32 local id, uint8 attach index, uint8 rank,
//          uint8 disabled; subver 2 adds str attach-point plugin, uint32 attach-point local id. A mod whose source is
//          gone is written with an empty plugin. (str = uint16 length + bytes.)
//   0x80   uint16 itemIndex, uint16 count, then per mod: uint32 runtime FormID, uint8 attach index, uint8 rank,
//          sorted by (index, FormID). Only means anything in the session that wrote it: never store it.
// Tag 2 (text_display), subver 1: str custom name (UTF-8).
// Tag 3 (health), subver 1: float condition.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace RE {
class ExtraDataList;
class TESBoundObject;
}

namespace fusionframework::stackextra {

struct Entry {
    std::uint8_t           tag    = 0;
    std::uint8_t           subver = 0;
    std::vector<std::byte> payload;

    bool operator==(const Entry&) const = default;
};

struct Blob {
    std::vector<Entry> entries;

    bool operator==(const Blob&) const = default;
};

namespace tag {
inline constexpr std::uint8_t object_instance = 1;
inline constexpr std::uint8_t text_display    = 2;
inline constexpr std::uint8_t health          = 3;
}

namespace subver {
inline constexpr std::uint8_t kPluginModsV1 = 1;
inline constexpr std::uint8_t kPluginMods   = 2;
inline constexpr std::uint8_t kRuntimeMods  = 0x80;
inline constexpr std::uint8_t kTextDisplay  = 1;
inline constexpr std::uint8_t kHealth       = 1;
}

// How EncodeLive names attached mods. kPlugin survives load-order changes and is the one to store. kRuntime is a
// stack identity: equal items give equal bytes and encode -> Apply -> encode returns the same bytes, so mods that do
// not resolve and `disabled` (which Apply cannot restore) are left off and the mod order is canonical.
enum class ModKeys : std::uint8_t { kPlugin, kRuntime };

namespace detail {
template <class T>
void Put(std::vector<std::byte>& out, const T& value)
{
    const auto* p = reinterpret_cast<const std::byte*>(&value);
    out.insert(out.end(), p, p + sizeof(T));
}

inline void PutStr(std::vector<std::byte>& out, std::string_view s)
{
    Put(out, static_cast<std::uint16_t>(s.size()));
    const auto* p = reinterpret_cast<const std::byte*>(s.data());
    out.insert(out.end(), p, p + s.size());
}

template <class T>
bool Get(std::span<const std::byte> src, std::size_t& i, T& out)
{
    if (i + sizeof(T) > src.size()) return false;
    std::memcpy(&out, src.data() + i, sizeof(T));
    i += sizeof(T);
    return true;
}

inline bool GetStr(std::span<const std::byte> src, std::size_t& i, std::string& out)
{
    std::uint16_t len = 0;
    if (!Get(src, i, len) || i + len > src.size()) return false;
    out.assign(reinterpret_cast<const char*>(src.data() + i), len);
    i += len;
    return true;
}
}

inline std::vector<std::byte> Encode(const Blob& blob)
{
    std::vector<std::byte> out;
    detail::Put(out, static_cast<std::uint8_t>(blob.entries.size()));
    for (const auto& e : blob.entries) {
        detail::Put(out, e.tag);
        detail::Put(out, e.subver);
        detail::Put(out, static_cast<std::uint32_t>(e.payload.size()));
        out.insert(out.end(), e.payload.begin(), e.payload.end());
    }
    return out;
}

inline std::optional<Blob> Decode(std::span<const std::byte> src)
{
    Blob         blob;
    std::size_t  i     = 0;
    std::uint8_t count = 0;
    if (!detail::Get(src, i, count)) return std::nullopt;
    blob.entries.reserve(count);
    for (std::uint8_t k = 0; k < count; ++k) {
        Entry         e;
        std::uint32_t len = 0;
        if (!detail::Get(src, i, e.tag) || !detail::Get(src, i, e.subver) || !detail::Get(src, i, len) ||
            len > src.size() - i)
            return std::nullopt;
        e.payload.assign(src.begin() + static_cast<std::ptrdiff_t>(i),
                         src.begin() + static_cast<std::ptrdiff_t>(i + len));
        i += len;
        blob.entries.push_back(std::move(e));
    }
    return blob;
}

// --- tag 1, plugin-keyed (subver 1 and 2) ---

struct PluginMod {
    std::string   plugin;  // empty: the source was not resolvable when written
    std::uint32_t localID  = 0;
    std::uint8_t  index    = 0;
    std::uint8_t  rank     = 0;
    std::uint8_t  disabled = 0;
    std::string   attachPlugin;
    std::uint32_t attachLocalID = 0;

    bool operator==(const PluginMod&) const = default;
};

struct PluginMods {
    std::uint16_t          itemIndex = 0;
    std::vector<PluginMod> mods;

    bool operator==(const PluginMods&) const = default;
};

// Writes subver 2, mods in the order given.
inline Entry EncodePluginMods(const PluginMods& value)
{
    Entry e{ tag::object_instance, subver::kPluginMods, {} };
    detail::Put(e.payload, value.itemIndex);
    detail::Put(e.payload, static_cast<std::uint16_t>(value.mods.size()));
    for (const auto& mod : value.mods) {
        detail::PutStr(e.payload, mod.plugin);
        detail::Put(e.payload, mod.localID);
        detail::Put(e.payload, mod.index);
        detail::Put(e.payload, mod.rank);
        detail::Put(e.payload, mod.disabled);
        detail::PutStr(e.payload, mod.attachPlugin);
        detail::Put(e.payload, mod.attachLocalID);
    }
    return e;
}

// Reads subver 1 or 2; nullopt for anything else, a short payload or trailing bytes.
inline std::optional<PluginMods> DecodePluginMods(const Entry& e)
{
    if (e.tag != tag::object_instance || (e.subver != subver::kPluginModsV1 && e.subver != subver::kPluginMods))
        return std::nullopt;
    PluginMods    out;
    std::size_t   i     = 0;
    std::uint16_t count = 0;
    if (!detail::Get<std::uint16_t>(e.payload, i, out.itemIndex) || !detail::Get<std::uint16_t>(e.payload, i, count))
        return std::nullopt;
    out.mods.reserve(count);
    for (std::uint16_t k = 0; k < count; ++k) {
        PluginMod mod;
        if (!detail::GetStr(e.payload, i, mod.plugin) || !detail::Get(e.payload, i, mod.localID) ||
            !detail::Get(e.payload, i, mod.index) || !detail::Get(e.payload, i, mod.rank) ||
            !detail::Get(e.payload, i, mod.disabled))
            return std::nullopt;
        if (e.subver >= subver::kPluginMods &&
            (!detail::GetStr(e.payload, i, mod.attachPlugin) || !detail::Get(e.payload, i, mod.attachLocalID)))
            return std::nullopt;
        out.mods.push_back(std::move(mod));
    }
    if (i != e.payload.size()) return std::nullopt;
    return out;
}

// --- tag 1, runtime-keyed (subver 0x80) ---

struct RuntimeMod {
    std::uint32_t objectID = 0;
    std::uint8_t  index    = 0;
    std::uint8_t  rank     = 0;

    bool operator==(const RuntimeMod&) const = default;
};

struct RuntimeMods {
    std::uint16_t           itemIndex = 0;
    std::vector<RuntimeMod> mods;

    bool operator==(const RuntimeMods&) const = default;
};

inline Entry EncodeRuntimeMods(RuntimeMods value)
{
    std::ranges::sort(value.mods, {}, [](const RuntimeMod& m) { return std::tie(m.index, m.objectID); });
    Entry e{ tag::object_instance, subver::kRuntimeMods, {} };
    detail::Put(e.payload, value.itemIndex);
    detail::Put(e.payload, static_cast<std::uint16_t>(value.mods.size()));
    for (const auto& mod : value.mods) {
        detail::Put(e.payload, mod.objectID);
        detail::Put(e.payload, mod.index);
        detail::Put(e.payload, mod.rank);
    }
    return e;
}

inline std::optional<RuntimeMods> DecodeRuntimeMods(const Entry& e)
{
    if (e.tag != tag::object_instance || e.subver != subver::kRuntimeMods) return std::nullopt;
    RuntimeMods   out;
    std::size_t   i     = 0;
    std::uint16_t count = 0;
    if (!detail::Get<std::uint16_t>(e.payload, i, out.itemIndex) || !detail::Get<std::uint16_t>(e.payload, i, count))
        return std::nullopt;
    out.mods.reserve(count);
    for (std::uint16_t k = 0; k < count; ++k) {
        RuntimeMod mod;
        if (!detail::Get(e.payload, i, mod.objectID) || !detail::Get(e.payload, i, mod.index) ||
            !detail::Get(e.payload, i, mod.rank))
            return std::nullopt;
        out.mods.push_back(mod);
    }
    if (i != e.payload.size()) return std::nullopt;
    return out;
}

// Every plugin + local id a stored blob needs (its mods and their attach points), to hide items whose plugins are
// gone. Empty bytes need nothing; nullopt when the blob is unreadable or carries a tag 1 that is not plugin-keyed.
inline std::optional<std::vector<std::pair<std::string, std::uint32_t>>> Dependencies(
    std::span<const std::byte> bytes)
{
    std::vector<std::pair<std::string, std::uint32_t>> deps;
    if (bytes.empty()) return deps;
    const auto blob = Decode(bytes);
    if (!blob) return std::nullopt;
    for (const auto& entry : blob->entries) {
        if (entry.tag != tag::object_instance) continue;
        auto mods = DecodePluginMods(entry);
        if (!mods) return std::nullopt;
        for (auto& mod : mods->mods) {
            if (!mod.plugin.empty()) deps.emplace_back(std::move(mod.plugin), mod.localID);
            if (!mod.attachPlugin.empty()) deps.emplace_back(std::move(mod.attachPlugin), mod.attachLocalID);
        }
    }
    return deps;
}

// --- live (FusionFramework.dll) ---

// Reads the stack's mods, custom name (only when one is set) and condition, in that entry order.
Blob EncodeLive(const RE::ExtraDataList& list, ModKeys keys);

// Adds what the blob describes to `out`; mods whose plugin is not loaded are skipped, unknown tags ignored.
void Apply(const Blob& blob, RE::ExtraDataList& out);

// Call after Apply on a new list: without ExtraInstanceData the applied mods never take effect on the item.
void RebuildInstanceData(RE::TESBoundObject& bound, RE::ExtraDataList& extras);

}  // namespace fusionframework::stackextra
