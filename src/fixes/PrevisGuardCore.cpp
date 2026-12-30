#include "PrevisGuardCore.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace fusionfixes::previsguard {
    using namespace fusionframework::pluginfile;

    namespace {
        constexpr std::uint32_t kPartialForm = 0x4000;
        constexpr std::uint32_t kLocTypeWorkshop = 0x0234F1;
        constexpr std::uint32_t kLocTypeWorkshopSettlement = 0x083C9A;
        constexpr std::size_t kHeightsSize = 4 + 33 * 33;  // the bytes after them are padding
        constexpr int kMaxDepth = 16;
        // The Creation Kit's rounding of an object nobody moved.
        constexpr float kPlaceTolerance = 1e-3F;
        constexpr float kScaleTolerance = 1e-4F;

        // Editor data, links and ownership: nothing the merged scenery shows. An enable parent (XESP) is not among them.
        constexpr std::array kHarmless{ Tag("EDID"), Tag("XLKR"), Tag("XLRT"), Tag("XLRL"), Tag("XLYR"), Tag("XRFG"),
            Tag("XOWN"), Tag("XRNK"), Tag("XAPD"), Tag("XAPR") };

        using Field = std::pair<std::uint32_t, std::vector<std::uint8_t>>;

        bool Near(float a_left, float a_right, float a_tolerance)
        {
            return a_left == a_right || std::abs(a_left - a_right) <= a_tolerance;
        }

        struct Entry {
            std::uint32_t tag;
            std::uint32_t flags;  // of a group: its label
            std::uint32_t id;     // of a group: its type
            bool group;
            std::uint16_t date;
            Bytes body;
        };

        Entry Next(Bytes a_bytes, std::size_t& a_at)
        {
            const auto tag = Value<std::uint32_t>(a_bytes, a_at);
            const std::size_t size = Value<std::uint32_t>(a_bytes, a_at + 4);
            const bool group = tag == Tag("GRUP");
            const std::size_t whole = group ? size : size + 24;
            if (whole < 24 || whole > a_bytes.size() - a_at)
                throw std::runtime_error("a record runs past its group");
            const Entry entry{ tag, Value<std::uint32_t>(a_bytes, a_at + 8), Value<std::uint32_t>(a_bytes, a_at + 12), group,
                Value<std::uint16_t>(a_bytes, a_at + 16), a_bytes.subspan(a_at + 24, whole - 24) };
            a_at += whole;
            return entry;
        }

        std::string Name(std::uint32_t a_tag)
        {
            return { reinterpret_cast<const char*>(&a_tag), 4 };
        }

        // In steps of 8 units above the record's offset: each value is the difference to the one before it, a row's first
        // to the first of the row before.
        std::array<float, 33 * 33> Heights(Bytes a_data)
        {
            std::array<float, 33 * 33> heights{};
            float row = Value<float>(a_data);
            for (std::size_t y = 0; y < 33; ++y) {
                row += static_cast<float>(static_cast<std::int8_t>(a_data[4 + y * 33]));
                float height = row;
                heights[y * 33] = height;
                for (std::size_t x = 1; x < 33; ++x)
                    heights[y * 33 + x] = height += static_cast<float>(static_cast<std::int8_t>(a_data[4 + y * 33 + x]));
            }
            return heights;
        }

        constexpr std::size_t kNumberSize = 8;
    }

    bool Covers(std::span<const std::uint8_t> a_newer, std::span<const std::uint8_t> a_older)
    {
        if (a_newer.size() < kHeightsSize || a_older.size() < kHeightsSize)
            return false;
        return std::ranges::equal(Heights(a_newer), Heights(a_older), std::greater_equal{});
    }

    std::string_view PluginFolder(std::string_view a_path)
    {
        const auto file = a_path.find_last_of("\\/");
        if (file == a_path.npos)
            return {};
        const auto folder = a_path.substr(0, file).find_last_of("\\/");
        return folder == a_path.npos ? std::string_view{} : a_path.substr(folder + 1, file - folder - 1);
    }

    std::optional<std::string> LightName(std::string_view a_path)
    {
        const auto slash = a_path.find_last_of("\\/");
        const auto at = slash == a_path.npos ? 0 : slash + 1;
        const auto number = a_path.substr(at, kNumberSize);
        // 00IIINNN: the light plugin's place, then the cell's own number.
        if (number.size() != kNumberSize || number.find_first_not_of("0123456789abcdefABCDEF") != number.npos ||
            !number.starts_with("00") || number.substr(2, 3) == "000")
            return std::nullopt;
        std::string name{ a_path };
        name.replace(at + 2, 3, "000");
        return name;
    }

    struct Judge::Version {
        std::vector<std::uint32_t> names;
        std::uint32_t flags = 0;
        std::optional<Key> base;
        std::array<float, 6> place{};
        bool placed = false;
        float scale = 1;
        std::vector<std::uint8_t> script;
        std::vector<std::uint8_t> heights;
        std::vector<Field> others;
    };

    Judge::Judge(std::vector<std::filesystem::path> a_plugins) : plugins_(std::move(a_plugins))
    {
        for (std::uint32_t i = 0; i < plugins_.size(); ++i)
            byName_.emplace(Lower(plugins_[i].filename().string()), i);
    }

    std::optional<std::uint32_t> Judge::Find(const std::string& a_filename) const
    {
        const auto found = byName_.find(Lower(a_filename));
        return found == byName_.end() ? std::nullopt : std::optional{ found->second };
    }

    std::optional<Key> Judge::Resolve(const File& a_file, std::uint32_t a_id)
    {
        const auto index = a_id >> 24;
        return index < a_file.names.size() ? std::optional{ Key{ a_file.names[index], a_id & 0xFFFFFF } } : std::nullopt;
    }

    void Judge::Read(std::uint32_t a_plugin)
    {
        auto& file = files_.emplace_back();
        try {
            file.mapped = std::make_unique<MappedFile>(plugins_[a_plugin]);
            const auto all = file.mapped->All();
            if (all.empty() || Value<std::uint32_t>(all) != Tag("TES4"))
                throw std::runtime_error("cannot be read");
            const std::size_t size = Value<std::uint32_t>(all, 4);
            if (size > all.size() - 24)
                throw std::runtime_error("truncated header");
            Fields(all.subspan(24, size), [&](std::uint32_t tag, Bytes data) {
                if (tag != Tag("MAST"))
                    return;
                const auto master = Find({ data.begin(), std::ranges::find(data, 0) });
                if (!master)
                    throw std::runtime_error("has a master that is not loaded");
                file.names.push_back(*master);
            });
            file.names.push_back(a_plugin);
            Walk(file, all.subspan(24 + size), 0, 0);
        } catch (const std::exception& e) {
            file.error = plugins_[a_plugin].filename().string() + ": " + e.what();
        }
        if (file.cells.empty())
            file.mapped.reset();
    }

    void Judge::Walk(File& a_file, Bytes a_bytes, std::uint32_t a_topGroup, int a_depth)
    {
        if (a_depth > kMaxDepth)
            throw std::runtime_error("groups nested too deep");
        for (std::size_t at = 0; at < a_bytes.size();) {
            const auto [tag, flags, id, group, date, body] = Next(a_bytes, at);
            if (group && id == 0) {
                if (flags == Tag("WRLD") || flags == Tag("CELL") || flags == Tag("LCTN"))
                    Walk(a_file, body, flags, a_depth + 1);
            } else if (group && id == 6) {
                if (const auto key = Resolve(a_file, flags))
                    a_file.cells[*key].children = body;
            } else if (group) {
                Walk(a_file, body, a_topGroup, a_depth + 1);
            } else if (const auto key = Resolve(a_file, id)) {
                if (tag == Tag("CELL"))
                    a_file.cells[*key].record = Record{ flags, date, body };
                else if (tag == Tag("LCTN"))
                    Location(a_file, *key, { flags, date, body });
            }
        }
    }

    void Judge::Location(const File& a_file, const Key& a_key, const Record& a_record)
    {
        const auto fallout4 = Find("Fallout4.esm");
        Fields(unpack_(a_record.flags, a_record.body), [&](std::uint32_t tag, Bytes data) {
            if (tag != Tag("KWDA"))
                return;
            for (std::size_t at = 0; at + 4 <= data.size(); at += 4) {
                const auto keyword = Resolve(a_file, Value<std::uint32_t>(data, at));
                if (keyword && fallout4 == keyword->plugin && (keyword->id == kLocTypeWorkshop || keyword->id == kLocTypeWorkshopSettlement))
                    workshops_.insert(a_key);
            }
        });
    }

    void Judge::List(const File& a_file, Bytes a_children, Objects& a_objects, int a_depth)
    {
        if (a_depth > kMaxDepth)
            throw std::runtime_error("groups nested too deep");
        for (std::size_t at = 0; at < a_children.size();) {
            const auto entry = Next(a_children, at);
            if (entry.group)
                List(a_file, entry.body, a_objects, a_depth + 1);
            else if (entry.tag == Tag("LAND"))
                a_objects.ground = Record{ entry.flags, entry.date, entry.body };
            else if (const auto key = entry.tag == Tag("REFR") ? Resolve(a_file, entry.id) : std::nullopt)
                a_objects.references[*key] = { entry.flags, entry.date, entry.body };
        }
    }

    const Judge::Record* Judge::Find(const File& a_file, Cell& a_cell, const std::optional<Key>& a_reference)
    {
        if (!a_cell.objects) {
            Objects objects;
            List(a_file, a_cell.children, objects, 0);
            a_cell.objects = std::move(objects);
        }
        if (!a_reference)
            return a_cell.objects->ground ? &*a_cell.objects->ground : nullptr;
        const auto found = a_cell.objects->references.find(*a_reference);
        return found == a_cell.objects->references.end() ? nullptr : &found->second;
    }

    Judge::Version Judge::Parse(const File& a_file, const Record& a_record)
    {
        Version version{ .names = a_file.names, .flags = a_record.flags & ~kCompressed };
        Fields(unpack_(a_record.flags, a_record.body), [&](std::uint32_t tag, Bytes data) {
            if (tag == Tag("NAME") && data.size() >= 4) {
                version.base = Resolve(a_file, Value<std::uint32_t>(data));
            } else if (tag == Tag("DATA") && data.size() >= 24) {
                for (std::size_t i = 0; i < 6; ++i)
                    version.place[i] = Value<float>(data, 4 * i);
                version.placed = true;
            } else if (tag == Tag("XSCL") && data.size() >= 4) {
                version.scale = Value<float>(data);
            } else if (tag == Tag("VMAD")) {
                version.script.assign(data.begin(), data.end());
            } else if (tag == Tag("VHGT") && data.size() >= kHeightsSize) {
                version.heights.assign(data.begin(), data.begin() + kHeightsSize);
            } else if (!std::ranges::contains(kHarmless, tag)) {
                version.others.emplace_back(tag, std::vector(data.begin(), data.end()));
            }
        });
        std::ranges::stable_sort(version.others, {}, &Field::first);
        return version;
    }

    std::string Judge::Difference(const Version& a_old, const Version& a_new, bool a_ground, bool a_allowScripts)
    {
        if (a_old.flags != a_new.flags)
            return "its flags changed (deleted, disabled or another)";
        if (a_ground)
            return a_old.heights == a_new.heights ? "" : "the ground has new heights";
        if (!a_old.base || a_old.base != a_new.base)
            return "it has another base object";
        if (!a_old.placed || !a_new.placed)
            return "it has no position";
        for (std::size_t i = 0; i < 6; ++i)
            if (!Near(a_old.place[i], a_new.place[i], kPlaceTolerance))
                return i < 3 ? "it was moved" : "it was turned";
        if (!Near(a_old.scale, a_new.scale, kScaleTolerance))
            return "it has another scale";
        if (!a_allowScripts && a_old.script != a_new.script)
            return "it has another script";
        // The rest is compared as stored, and the FormIDs in it mean the same only while the master lists start the same.
        const auto shared = std::min(a_old.names.size(), a_new.names.size());
        if ((!a_old.others.empty() || !a_new.others.empty()) && !std::equal(a_old.names.begin(), a_old.names.begin() + shared, a_new.names.begin()))
            return "the plugins number their masters differently";
        const auto [before, after] = std::ranges::mismatch(a_old.others, a_new.others);
        if (before != a_old.others.end() || after != a_new.others.end())
            return "its field " + Name(before != a_old.others.end() ? before->first : after->first) + " changed";
        return {};
    }

    bool Judge::ReadNext()
    {
        if (files_.size() >= plugins_.size())
            return false;
        Read(static_cast<std::uint32_t>(files_.size()));
        return true;
    }

    std::vector<Judge::Change> Judge::Newer(const Key& a_cell, std::uint16_t a_bakeDate)
    {
        while (ReadNext()) {}
        std::unordered_map<Key, Change, KeyHash> last;
        std::unordered_map<Key, std::uint16_t, KeyHash> dates;
        std::optional<Change> ground;
        std::uint16_t groundDate = 0;
        for (std::uint32_t i = 0; i < files_.size(); ++i) {
            if (!files_[i].error.empty())
                throw std::runtime_error(files_[i].error);
            const auto cell = files_[i].cells.find(a_cell);
            if (cell == files_[i].cells.end())
                continue;
            static_cast<void>(Find(files_[i], cell->second, std::nullopt));
            for (const auto& [key, record] : cell->second.objects->references) {
                last[key] = { i, key };
                dates[key] = record.date;
            }
            if (cell->second.objects->ground) {
                ground = Change{ i, std::nullopt };
                groundDate = cell->second.objects->ground->date;
            }
        }
        const auto newer = [&](std::uint16_t a_date) { return !a_date || a_date > a_bakeDate; };
        std::vector<Change> changes;
        for (const auto& [key, change] : last)
            if (newer(dates[key]))
                changes.push_back(change);
        if (ground && newer(groundDate))
            changes.push_back(*ground);
        return changes;
    }

    bool Judge::InSettlement(const File& a_file, const Record& a_cell)
    {
        bool workshop = false;
        Fields(unpack_(a_cell.flags, a_cell.body), [&](std::uint32_t tag, Bytes data) {
            if (tag != Tag("XLCN") || data.size() < 4)
                return;
            const auto location = Resolve(a_file, Value<std::uint32_t>(data));
            workshop = location && workshops_.contains(*location);
        });
        return workshop;
    }

    bool Judge::Settlement(const Key& a_cell)
    {
        while (ReadNext()) {}
        return std::ranges::any_of(files_, [&](const File& a_file) {
            const auto cell = a_file.cells.find(a_cell);
            return cell != a_file.cells.end() && cell->second.record && InSettlement(a_file, *cell->second.record);
        });
    }

    Answer Judge::Ask(const Question& a_question)
    {
        if (a_question.plugin >= plugins_.size())
            return { false, "its plugin is unknown" };
        while (files_.size() <= a_question.plugin)
            ReadNext();
        try {
            // Which version the bake saw is not on record, so all of them have to agree.
            std::vector<Version> versions;
            bool own = false;
            // The first plugin that brings this bake made it; later ones with the same date carry a copy.
            std::optional<std::uint32_t> baker;
            std::size_t baked = 0;  // versions the baker saw
            for (std::uint32_t i = 0; i <= a_question.plugin; ++i) {
                auto& file = files_[i];
                if (!file.error.empty())
                    return { false, file.error };
                const auto cell = file.cells.find(a_question.cell);
                if (cell == file.cells.end())
                    continue;
                if (const auto& record = cell->second.record) {
                    std::uint16_t date = 0;
                    Fields(unpack_(record->flags, record->body), [&](std::uint32_t tag, Bytes data) {
                        if (tag == Tag("PCMB") && data.size() >= 2)
                            date = Value<std::uint16_t>(data);
                    });
                    if (date == a_question.bakeDate && !baker)
                        baker = i;
                    if (date > a_question.bakeDate)
                        return { false, "an older bake lies over the one from " + plugins_[i].filename().string() };
                    if (InSettlement(file, *record))
                        return { false, "it belongs to a settlement" };
                }
                if (const auto* record = Find(file, cell->second, a_question.reference)) {
                    if (record->flags & kPartialForm)
                        return { false, "a partial record" };
                    versions.push_back(Parse(file, *record));
                    if (i < a_question.plugin && (!baker || *baker == i))
                        baked = versions.size();
                    own = i == a_question.plugin;
                }
            }
            if (!own)
                return { false, "the newer record was not found" };
            if (versions.size() < 2)
                return { false, "no earlier plugin has it" };
            const auto& last = versions.back();
            const auto earlier = std::span{ versions }.first(versions.size() - 1);
            std::string why;
            for (const auto& version : earlier)
                if (why = Difference(version, last, !a_question.reference, a_question.allowScripts); !why.empty())
                    break;
            if (why.empty())
                return { true, "saved again without a visible change" };
            if (!a_question.reference) {
                if (!a_question.allowGround || last.heights.empty() ||
                    std::ranges::any_of(earlier, [&](const Version& v) { return v.flags != last.flags; }))
                    return { false, std::move(why) };
                if (std::ranges::all_of(earlier, [&](const Version& v) { return Covers(last.heights, v.heights); }))
                    return { true, "the ground was only raised" };
                return { true, why + "; only its visibility data is lost", {}, true };
            }
            if (!a_question.allowChanges)
                return { false, std::move(why) };
            if (!baker || *baker == a_question.plugin || !baked)
                return { false, why + ", and which version was baked is not known" };
            const auto& old = versions[baked - 1];
            if (!old.base || !old.placed)
                return { false, why + ", and the baked version has no position" };
            const bool stands = old.flags == last.flags && old.base == last.base && old.scale == last.scale && last.placed &&
                std::ranges::equal(old.place, last.place, [](float a, float b) { return Near(a, b, kPlaceTolerance); });
            return { true, why + "; it leaves the merged scenery", Baked{ *old.base, old.place, old.scale, stands } };
        } catch (const std::exception& e) {
            return { false, e.what() };
        }
    }
}
