#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::core::backups {
    // Data/F4SE/Plugins and Documents/My Games/<game>/F4SE: a backup keeps each file under "Plugins/" or "F4SE/".
    struct Roots {
        std::filesystem::path plugins;
        std::filesystem::path f4se;
    };

    // Keeps UTF-8 letters, digits, spaces, '-' and '_', so a name cannot reach outside the backups folder; nullopt when
    // nothing is left or it is a Windows device name.
    std::optional<std::string> CleanName(std::string_view typed);
    std::filesystem::path FolderFor(const std::filesystem::path& backups, std::string_view cleanName);

    // An empty path asks for the plugin's display name. Other paths select a TOML key.
    std::string RegisteredLabel(std::string_view mod, const std::vector<std::string>& path);
    void NotifyReload(std::string_view mod = {});

    // Plugins/Fusion*.toml and B21_*.toml, F4FS.toml, Plugins/FusionUI/hud_layout.toml, F4SE/FusionMap/ui_settings.toml and
    // each registered Plugins/<id>.toml.
    bool IsSettingsFile(const std::filesystem::path& relative);

    struct Backup {
        std::string name;
        std::filesystem::file_time_type saved;
    };
    struct SettingValue {
        std::string key;
        std::optional<std::string> saved;
        std::optional<std::string> current;
        std::vector<std::string> path;
        bool Changed() const { return saved != current; }
    };
    struct StoredSettings {
        std::string mod;
        std::string file;
        std::vector<SettingValue> values;
        bool savedReadable = false;
        bool currentReadable = false;
    };
    std::vector<StoredSettings> Compare(const Roots& roots, const std::filesystem::path& backup);

    // Newest first. Folders whose name CleanName would change (the undo copy, a half-saved one) are left out.
    std::vector<Backup> List(const std::filesystem::path& backups);

    // Replaces what `backup` held only once every file is copied.
    bool Save(const Roots& roots, const std::filesystem::path& backup);
    bool SaveMod(const Roots& roots, const std::filesystem::path& backup, std::string_view mod);
    bool RemoveMod(const std::filesystem::path& backup, std::string_view mod);
    enum class LoadError { None, Empty, Unreadable, Invalid, UndoFailed, WriteFailed };
    struct LoadResult {
        LoadError error = LoadError::None;
        std::string file;
    };
    enum class SettingAction { Apply, Save, Remove };
    LoadResult EditSetting(const Roots& roots, const std::filesystem::path& backup, const std::filesystem::path& undo,
                           const std::filesystem::path& file, const std::vector<std::string>& path, SettingAction action);
    // Saves the current files to `undo` (which may be `backup` itself) first. Writes nothing when a backup file is
    // unreadable or invalid TOML, or the undo copy fails. Loading `undo` itself also deletes the settings files it lacks;
    // any other backup leaves files it lacks as they are.
    LoadResult Load(const Roots& roots, const std::filesystem::path& backup, const std::filesystem::path& undo,
                    std::string_view mod = {});
}
