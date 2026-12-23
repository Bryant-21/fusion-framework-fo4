#include "Scan.h"

#include <libdeflate.h>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>

namespace fusionframework::lightlod {
namespace {
using Bytes = std::span<const std::uint8_t>;
constexpr std::uint32_t kDeleted = 0x20, kPersistent = 0x400, kInitiallyDisabled = 0x800, kIgnored = 0x1000, kCompressed = 0x40000;
constexpr std::uint8_t kCellHasWater = 0x02;  // CELL DATA
constexpr std::size_t kMaxUnpacked = 16u << 20;
constexpr int kMaxDepth = 16;
// shortcut: a placed water plane wider than this many cells is not checked; list it per row if a mod needs one.
constexpr std::int32_t kMaxWaterPlaneCells = 128;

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

std::string Lower(std::string text)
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

struct Entry {
    PlacedLight light;  // or a placed water plane
    bool keep = false;
    bool water = false;
    bool persistent = false;
    float heading = 0;
    float scale = 1;
};
using CellKey = std::tuple<std::uint32_t, std::int32_t, std::int32_t>;  // world, grid x, grid y

struct Table {
    FormMap<Entry> refs;
    std::map<CellKey, CellWater> cells;
    std::size_t references = 0;
    std::set<std::uint32_t> plugins;  // that define something in refs
};

using Names = std::unordered_map<std::string, std::uint32_t>;

class Reader {
public:
    Reader(const Load& load, const Names& names, std::uint32_t own, Table& table, std::stop_token stop) :
        load_(load), names_(names), own_(own), table_(table), stop_(std::move(stop)), file_(load.plugins[own])
    {
    }

    void Run()
    {
        const auto all = file_.All();
        if (all.empty()) throw std::runtime_error("cannot be read");
        if (Value<std::uint32_t>(all) != Tag("TES4")) throw std::runtime_error("is not a plugin");
        const std::size_t size = Value<std::uint32_t>(all, 4);
        if (size > all.size() - 24) throw std::runtime_error("truncated header");
        Fields(all.subspan(24, size), [&](std::uint32_t tag, Bytes data) {
            if (tag != Tag("MAST") || masters_.size() >= 255) return;
            const auto found = names_.find(Lower({data.begin(), std::ranges::find(data, 0)}));
            masters_.push_back(found == names_.end() ? FormKey::kNone : found->second);
        });
        masters_.push_back(own_);
        const auto masters = [&](std::uint32_t plugin) { return std::ranges::contains(masters_, plugin); };
        // A reference appears once per plugin, so only one an earlier plugin listed can have moved out of the worlds.
        outside_ = std::ranges::any_of(table_.plugins, masters);
        // Without a listed reference's plugin or a world's among its masters, a plugin cannot place or move anything listed.
        if (outside_ || std::ranges::any_of(load_.worlds, [&](const ScannedWorld& w) { return masters(w.key.plugin); }))
            Walk(all.subspan(24 + size), kNothing, 0);
    }

private:
    // What a group is to the scan, or the index of the world it belongs to.
    static constexpr int kNothing = -1, kWorlds = -2, kOutside = -3;

    FormKey Resolve(std::uint32_t id) const
    {
        const auto index = id >> 24;
        return index < masters_.size() && masters_[index] != FormKey::kNone ? FormKey{masters_[index], id & 0xFFFFFF} : FormKey{};
    }

    int Group(std::uint32_t label, std::uint32_t kind, int parent) const
    {
        if (kind == 0) return label == Tag("WRLD") ? kWorlds : outside_ && label == Tag("CELL") ? kOutside : kNothing;
        if (kind != 1) return parent;
        const auto world = std::ranges::find(load_.worlds, Resolve(label), &ScannedWorld::key);
        return world != load_.worlds.end() ? static_cast<int>(world - load_.worlds.begin()) : outside_ ? kOutside : kNothing;
    }

    void Walk(Bytes bytes, int place, int depth)
    {
        if (depth > kMaxDepth) throw std::runtime_error("groups nested too deep");
        std::size_t at = 0;
        while (at < bytes.size() && !stop_.stop_requested()) {
            const auto tag = Value<std::uint32_t>(bytes, at);
            const std::size_t size = Value<std::uint32_t>(bytes, at + 4);
            const auto flags = Value<std::uint32_t>(bytes, at + 8), id = Value<std::uint32_t>(bytes, at + 12);
            const bool group = tag == Tag("GRUP");
            const std::size_t whole = group ? size : size + 24;
            if (whole < 24 || whole > bytes.size() - at) throw std::runtime_error("a record runs past its group");
            const auto body = bytes.subspan(at + 24, whole - 24);
            at += whole;
            if (group) {
                if (const int inside = Group(flags, id, place); inside != kNothing) Walk(body, inside, depth + 1);
            } else if (place == kOutside) {
                if (tag == Tag("REFR")) MovedOut(flags, id);
            } else if (place >= 0 && tag == Tag("CELL")) {
                Cell(place, flags, body);
            } else if (place >= 0 && tag == Tag("REFR")) {
                Reference(place, flags, id, body);
            }
        }
    }

    Bytes Unpacked(std::uint32_t flags, Bytes body)
    {
        if (!(flags & kCompressed)) return body;
        const std::size_t size = Value<std::uint32_t>(body);
        if (size > kMaxUnpacked) throw std::runtime_error("compressed record too large");
        unpacked_.resize(size);
        if (libdeflate_zlib_decompress(inflater_.get(), body.data() + 4, body.size() - 4, unpacked_.data(), size, nullptr) != LIBDEFLATE_SUCCESS)
            throw std::runtime_error("bad compressed record");
        return unpacked_;
    }

    void Cell(int world, std::uint32_t flags, Bytes body)
    {
        if (flags & (kIgnored | kDeleted)) return;
        CellWater water{};
        std::optional<std::pair<std::int32_t, std::int32_t>> grid;
        Fields(Unpacked(flags, body), [&](std::uint32_t tag, Bytes data) {
            if (tag == Tag("DATA") && !data.empty()) water.hasWater = (data[0] & kCellHasWater) != 0;
            else if (tag == Tag("XCLW") && data.size() >= 4) water.height = Value<float>(data);
            else if (tag == Tag("XCLC") && data.size() >= 8) grid.emplace(Value<std::int32_t>(data), Value<std::int32_t>(data, 4));
        });
        // The world's persistent cell has no grid.
        if (grid) table_.cells[{static_cast<std::uint32_t>(world), grid->first, grid->second}] = water;
    }

    void Reference(int world, std::uint32_t flags, std::uint32_t id, Bytes body)
    {
        if (flags & kIgnored) return;
        ++table_.references;
        Entry entry{};
        auto& light = entry.light;
        light.ref = Resolve(id);
        if (!light.ref) return;
        light.world = static_cast<std::uint32_t>(world);
        bool placed = false;
        Fields(Unpacked(flags, body), [&](std::uint32_t tag, Bytes data) {
            if (tag == Tag("NAME") && data.size() >= 4) {
                light.base = Resolve(Value<std::uint32_t>(data));
            } else if (tag == Tag("DATA") && data.size() >= 12) {
                for (int i = 0; i < 3; ++i) light.pos[i] = Value<float>(data, 4 * i);
                placed = std::isfinite(light.pos[0]) && std::isfinite(light.pos[1]) && std::isfinite(light.pos[2]);
                if (const float heading = data.size() >= 24 ? Value<float>(data, 20) : 0; std::isfinite(heading)) entry.heading = heading;
            } else if (tag == Tag("XSCL") && data.size() >= 4) {
                if (const float scale = Value<float>(data); std::isfinite(scale) && scale > 0) entry.scale = scale;
            } else if (tag == Tag("XESP") && data.size() >= 5) {
                light.parent = Resolve(Value<std::uint32_t>(data));
                light.parentOpposite = (Value<std::uint8_t>(data, 4) & 1) != 0;
            } else if (tag == Tag("XRDS") && data.size() >= 4) {
                if (const float radius = Value<float>(data); std::isfinite(radius) && radius > 0) light.radius = radius;
            }
        });
        const bool isLight = load_.lights.contains(light.base);
        entry.water = !isLight && load_.waters.contains(light.base);
        auto found = table_.refs.find(light.ref);
        if (found == table_.refs.end()) {
            if (!isLight && !entry.water) return;
            found = table_.refs.try_emplace(light.ref).first;
            table_.plugins.insert(light.ref.plugin);
        }
        entry.persistent = (flags & kPersistent) != 0;
        light.startsOff = (flags & kInitiallyDisabled) != 0;
        // The last writer decides: an override that deletes or rebases the reference takes it out.
        entry.keep = (isLight || entry.water) && placed && !(flags & kDeleted) &&
                     (!light.startsOff || (isLight && (light.parent || entry.persistent)));
        found->second = entry;
    }

    void MovedOut(std::uint32_t flags, std::uint32_t id)
    {
        if (flags & kIgnored) return;
        if (const auto found = table_.refs.find(Resolve(id)); found != table_.refs.end()) found->second.keep = false;
    }

    struct FreeInflater {
        void operator()(libdeflate_decompressor* inflater) const { libdeflate_free_decompressor(inflater); }
    };

    const Load& load_;
    const Names& names_;
    std::uint32_t own_;
    Table& table_;
    std::stop_token stop_;
    MappedFile file_;
    std::vector<std::uint32_t> masters_;
    bool outside_ = false;
    std::vector<std::uint8_t> unpacked_;
    std::unique_ptr<libdeflate_decompressor, FreeInflater> inflater_{libdeflate_alloc_decompressor()};
};

struct Plane {
    PlacedWater water;
    const Entry* entry;
};
}

ScanResult ScanPlacedLights(const Load& load, std::stop_token stop)
{
    ScanResult result;
    Table table;
    Names names;
    for (std::uint32_t i = 0; i < load.plugins.size(); ++i) names.emplace(Lower(load.plugins[i].filename().string()), i);
    for (std::uint32_t i = 0; i < load.plugins.size() && !stop.stop_requested(); ++i) {
        try {
            Reader(load, names, i, table, stop).Run();
        } catch (const std::exception& e) {
            if (result.error.empty()) result.error = load.plugins[i].filename().string() + ": " + e.what();
        }
    }
    if (stop.stop_requested()) return result;

    std::vector<Plane> planes;
    std::map<CellKey, std::vector<std::size_t>> planesOver;
    for (const auto& [key, entry] : table.refs) {
        if (!entry.keep || !entry.water) continue;
        const auto& at = entry.light;
        const PlacedWater plane{{at.pos[0], at.pos[1], at.pos[2]}, entry.heading, entry.scale, load.waters.at(at.base)};
        const auto corners = WaterCorners(plane);
        const auto [x0, x1] = std::ranges::minmax(corners, {}, [](const auto& c) { return c[0]; });
        const auto [y0, y1] = std::ranges::minmax(corners, {}, [](const auto& c) { return c[1]; });
        const std::int32_t west = CellGrid(x0[0]), east = CellGrid(x1[0]), south = CellGrid(y0[1]), north = CellGrid(y1[1]);
        if (east - west >= kMaxWaterPlaneCells || north - south >= kMaxWaterPlaneCells) continue;
        for (auto x = west; x <= east; ++x)
            for (auto y = south; y <= north; ++y) planesOver[{at.world, x, y}].push_back(planes.size());
        planes.push_back({plane, &entry});
    }
    for (auto& [key, entry] : table.refs) {
        if (!entry.keep || entry.water) continue;
        auto& light = entry.light;
        // By position, as the engine places a persistent reference.
        const CellKey at{light.world, CellGrid(light.pos[0]), CellGrid(light.pos[1])};
        const auto cell = table.cells.find(at);
        bool under = cell != table.cells.end() && UnderWater(light.pos[2], cell->second, load.worlds[light.world].water);
        // Water with an enable parent, or persistent, can be switched off while playing (a drained quarry).
        const Entry* switchable = nullptr;
        if (const auto listed = planesOver.find(at); !under && listed != planesOver.end()) {
            for (const auto i : listed->second) {
                if (!UnderPlacedWater(light.pos, planes[i].water)) continue;
                const auto* water = planes[i].entry;
                under = !water->light.parent && !water->persistent;
                if (under) break;
                if (!switchable) switchable = water;
            }
        }
        if (under) {
            ++result.underwater;
            continue;
        }
        if (switchable) {
            light.water = switchable->light.ref;
            light.waterParent = switchable->light.parent;
            light.waterParentOpposite = switchable->light.parentOpposite;
            ++result.drainable;
        }
        result.lights.push_back(light);
    }
    result.references = table.references;
    std::ranges::sort(result.lights, {}, [](const PlacedLight& l) { return std::pair(l.ref.plugin, l.ref.id); });
    return result;
}
}
