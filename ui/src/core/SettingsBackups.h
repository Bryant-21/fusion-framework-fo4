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

    // Built-in settings and explicitly registered Plugins/<id>.toml files.
    bool IsSettingsFile(const std::filesystem::path& relative);

    struct Backup {
        std::string name;
        std::filesystem::file_time_type saved;
    };
    // Newest first. Folders whose name CleanName would change (the undo copy, a half-saved one) are left out.
    std::vector<Backup> List(const std::filesystem::path& backups);

    // Replaces what `backup` held only once every file is copied.
    bool Save(const Roots& roots, const std::filesystem::path& backup);
    enum class LoadError { None, Empty, Unreadable, Invalid, UndoFailed, WriteFailed };
    struct LoadResult {
        LoadError error = LoadError::None;
        std::string file;
    };
    // Saves the current files to `undo` (which may be `backup` itself) first. Writes nothing when a backup file is
    // unreadable or invalid TOML, or the undo copy fails. Loading `undo` itself also deletes the settings files it lacks;
    // any other backup leaves files it lacks as they are.
    LoadResult Load(const Roots& roots, const std::filesystem::path& backup, const std::filesystem::path& undo);
}
