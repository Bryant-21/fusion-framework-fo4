#pragma once
// Which newer plugin records leave a cell's merged scenery and visibility data valid. File reads only.
#include "../PluginFile.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fusionfixes::previsguard {
    // A form, whichever plugin names it: its owner's place in the load order, and the local FormID.
    struct Key {
        std::uint32_t plugin = 0;
        std::uint32_t id = 0;
        bool operator==(const Key&) const = default;
    };

    struct KeyHash {
        std::size_t operator()(const Key& a_key) const noexcept
        {
            return std::hash<std::uint64_t>{}((static_cast<std::uint64_t>(a_key.plugin) << 32) | a_key.id);
        }
    };

    struct Question {
        std::uint32_t plugin = 0;  // whose record is newer than the bake
        Key cell;
        std::optional<Key> reference;  // none: the cell's ground
        std::uint16_t bakeDate = 0;    // of the cell record in use
        bool allowScripts = false;
        bool allowChanges = false;  // a changed object may leave the merged scenery instead
        bool allowGround = false;   // new heights cost at most the visibility data
    };

    // Where an object stood, and as what, when the bake was made.
    struct Baked {
        Key base;
        std::array<float, 6> place{};
        float scale = 1;
        bool stands = false;  // still there, looking the same: no view opens behind it
    };

    struct Answer {
        bool keep = false;
        std::string why;
        std::optional<Baked> leaves{};  // the cell keeps its bake without this object
        bool visibilityLost = false;    // the merged scenery is still right, the visibility data is not
    };

    // Whether ground of the newer heights hides at least what the older ground hid. Both are VHGT data.
    [[nodiscard]] bool Covers(std::span<const std::uint8_t> a_newer, std::span<const std::uint8_t> a_older);

    // The path of a merged mesh of a light plugin's cell with the cell's number as it is in the plugin file, which is how the
    // file was named. None when the number has nothing of the load order in it.
    [[nodiscard]] std::optional<std::string> LightName(std::string_view a_path);
    // The plugin's folder in such a path; empty without one.
    [[nodiscard]] std::string_view PluginFolder(std::string_view a_path);

    class Judge {
    public:
        // Every active plugin in load order.
        explicit Judge(std::vector<std::filesystem::path> a_plugins);

        [[nodiscard]] std::optional<std::uint32_t> Find(const std::string& a_filename) const;
        [[nodiscard]] Answer Ask(const Question& a_question);
        struct Change {
            std::uint32_t plugin = 0;
            std::optional<Key> reference;  // none: the ground
        };
        // The objects and the ground of a cell whose last record is newer than its bake, or has no date. Throws when a plugin
        // cannot be read.
        [[nodiscard]] std::vector<Change> Newer(const Key& a_cell, std::uint16_t a_bakeDate);
        // Whether any plugin puts the cell in a settlement. Scrap mods use the game's rule there on purpose.
        [[nodiscard]] bool Settlement(const Key& a_cell);
        // Lists the cells of one more plugin, the slow part of a first question; false when all are read.
        bool ReadNext();

    private:
        struct Record {
            std::uint32_t flags = 0;
            std::uint16_t date = 0;
            fusionframework::pluginfile::Bytes body;
        };
        struct Objects {
            std::unordered_map<Key, Record, KeyHash> references;
            std::optional<Record> ground;
        };
        struct Cell {
            std::optional<Record> record;
            fusionframework::pluginfile::Bytes children;
            std::optional<Objects> objects;  // read when first asked for
        };
        struct File {
            std::unique_ptr<fusionframework::pluginfile::MappedFile> mapped;
            std::vector<std::uint32_t> names;  // the plugin each FormID's top byte means, the file itself last
            std::unordered_map<Key, Cell, KeyHash> cells;
            std::string error;
        };
        struct Version;

        [[nodiscard]] static std::optional<Key> Resolve(const File& a_file, std::uint32_t a_id);
        void Read(std::uint32_t a_plugin);
        void Walk(File& a_file, fusionframework::pluginfile::Bytes a_bytes, std::uint32_t a_topGroup, int a_depth);
        bool InSettlement(const File& a_file, const Record& a_cell);
        void Location(const File& a_file, const Key& a_key, const Record& a_record);
        static void List(const File& a_file, fusionframework::pluginfile::Bytes a_children, Objects& a_objects, int a_depth);
        [[nodiscard]] static const Record* Find(const File& a_file, Cell& a_cell, const std::optional<Key>& a_reference);
        [[nodiscard]] Version Parse(const File& a_file, const Record& a_record);
        [[nodiscard]] static std::string Difference(const Version& a_old, const Version& a_new, bool a_ground, bool a_allowScripts);

        std::vector<std::filesystem::path> plugins_;
        std::unordered_map<std::string, std::uint32_t> byName_;
        std::vector<File> files_;  // read so far
        std::unordered_set<Key, KeyHash> workshops_;
        fusionframework::pluginfile::Unpacker unpack_;
    };
}
