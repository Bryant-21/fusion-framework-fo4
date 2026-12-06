#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Backups of every Fusion settings file, made and loaded from the Fusion Settings Backups page. Engine-free, so the
// tests run it on temp folders.
namespace fusionui::core::backups {
    // Data/F4SE/Plugins and Documents/My Games/<game>/F4SE: a backup keeps each file under "Plugins/" or "F4SE/".
    struct Roots {
        std::filesystem::path plugins;
        std::filesystem::path f4se;
    };

    // UTF-8 letters, digits, spaces, '-' and '_' only, so a name can never reach outside the backups folder; nullopt
    // when nothing usable is left or the name is a Windows device name.
    std::optional<std::string> CleanName(std::string_view typed);
    std::filesystem::path FolderFor(const std::filesystem::path& backups, std::string_view cleanName);

    // Plugins/Fusion*.toml, Plugins/FusionUI/hud_layout.toml and F4SE/FusionMap/ui_settings.toml.
    bool IsSettingsFile(const std::filesystem::path& relative);

    struct Backup {
        std::string name;
        std::filesystem::file_time_type saved;
    };
    // Newest first. Folders whose name CleanName would change (the undo copy, a half-saved one) are left out.
    std::vector<Backup> List(const std::filesystem::path& backups);

    // Copies every settings file there is into `backup`, replacing what it held only once all are copied.
    bool Save(const Roots& roots, const std::filesystem::path& backup);
    enum class LoadError { None, Empty, Unreadable, Invalid, UndoFailed, WriteFailed };
    struct LoadResult {
        LoadError error = LoadError::None;
        std::string file;  // the file it is about, when there is one
    };
    // Saves the current files to `undo` (which may be `backup` itself), then writes the backup's files back, each
    // replaced in one step. Writes nothing when a file in the backup is unreadable or not valid TOML, or the undo copy
    // fails. Settings files the backup lacks are left as they are.
    LoadResult Load(const Roots& roots, const std::filesystem::path& backup, const std::filesystem::path& undo);
}
