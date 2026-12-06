#include "core/SettingsBackups.h"

#include "fusionframework/Config.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cctype>
#include <functional>
#include <system_error>

namespace fusionui::core::backups {
    namespace {
        namespace fs = std::filesystem;
        namespace cfg = fusionframework::config;

        // Keeps a backup's deepest path well under MAX_PATH.
        constexpr std::size_t kMaxNameBytes = 64;

        bool SameText(std::string_view a, std::string_view b) {
            return std::ranges::equal(a, b, [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
        }

        std::string Utf8(const fs::path& path) {
            const auto text = path.generic_u8string();
            return {text.begin(), text.end()};
        }

        bool IsDeviceName(std::string_view name) {
            for (const auto device : {"CON", "PRN", "AUX", "NUL"})
                if (SameText(name, device)) return true;
            return name.size() == 4 && (SameText(name.substr(0, 3), "COM") || SameText(name.substr(0, 3), "LPT")) && name[3] >= '1' &&
                   name[3] <= '9';
        }

        fs::path LivePath(const Roots& roots, const fs::path& relative) {
            auto part = relative.begin();
            fs::path live = *part == "Plugins" ? roots.plugins : roots.f4se;
            for (++part; part != relative.end(); ++part) live /= *part;
            return live;
        }

        std::vector<fs::path> SettingsFiles(const Roots& roots) {
            std::vector<fs::path> files;
            std::error_code error;
            for (fs::directory_iterator it(roots.plugins, error), end; !error && it != end; it.increment(error)) {
                std::error_code typeError;
                const auto relative = fs::path("Plugins") / it->path().filename();
                if (it->is_regular_file(typeError) && IsSettingsFile(relative)) files.push_back(relative);
            }
            for (const auto* relative : {"Plugins/FusionUI/hud_layout.toml", "F4SE/FusionMap/ui_settings.toml"})
                if (fs::is_regular_file(LivePath(roots, relative), error)) files.emplace_back(relative);
            return files;
        }
    }

    std::optional<std::string> CleanName(std::string_view typed) {
        std::string name;
        for (const char c : typed) {
            const auto byte = static_cast<unsigned char>(c);
            if (byte >= 0x80 || std::isalnum(byte) || c == ' ' || c == '-' || c == '_') name += c;
        }
        if (name.size() > kMaxNameBytes) {
            auto end = kMaxNameBytes;
            while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) --end;  // never split a UTF-8 character
            name.resize(end);
        }
        const auto first = name.find_first_not_of(' ');
        if (first == std::string::npos) return std::nullopt;
        name = name.substr(first, name.find_last_not_of(' ') - first + 1);
        if (IsDeviceName(name)) return std::nullopt;
        return name;
    }

    fs::path FolderFor(const fs::path& backups, std::string_view cleanName) {
        return backups / fs::path(std::u8string(cleanName.begin(), cleanName.end()));
    }

    bool IsSettingsFile(const fs::path& relative) {
        std::vector<std::string> parts;
        for (const auto& part : relative) parts.push_back(Utf8(part));
        if (parts.size() == 2 && parts[0] == "Plugins") {
            const auto& file = parts[1];
            return file.size() > 11 && SameText(file.substr(0, 6), "Fusion") && SameText(file.substr(file.size() - 5), ".toml");
        }
        const auto is = [&](std::string_view root, std::string_view folder, std::string_view file) {
            return parts.size() == 3 && parts[0] == root && SameText(parts[1], folder) && SameText(parts[2], file);
        };
        return is("Plugins", "FusionUI", "hud_layout.toml") || is("F4SE", "FusionMap", "ui_settings.toml");
    }

    std::vector<Backup> List(const fs::path& backups) {
        std::vector<Backup> list;
        std::error_code error;
        for (fs::directory_iterator it(backups, error), end; !error && it != end; it.increment(error)) {
            std::error_code itemError;
            if (!it->is_directory(itemError)) continue;
            auto name = Utf8(it->path().filename());
            if (CleanName(name) != name) continue;
            list.push_back({std::move(name), it->last_write_time(itemError)});
        }
        std::ranges::sort(list, std::greater{}, &Backup::saved);
        return list;
    }

    bool Save(const Roots& roots, const fs::path& backup) {
        auto staging = backup;
        staging += L".saving";
        std::error_code error;
        fs::remove_all(staging, error);
        fs::create_directories(staging, error);
        for (const auto& relative : SettingsFiles(roots)) {
            const auto text = cfg::ReadFile(LivePath(roots, relative));
            if (!text || !cfg::WriteFile(staging / relative, *text)) {
                spdlog::error("settings backup: could not copy {} into {}", Utf8(relative), Utf8(backup));
                fs::remove_all(staging, error);
                return false;
            }
        }
        fs::remove_all(backup, error);
        fs::rename(staging, backup, error);
        if (error) spdlog::error("settings backup: could not save {} ({})", Utf8(backup), error.message());
        return !error;
    }

    LoadResult Load(const Roots& roots, const fs::path& backup, const fs::path& undo) {
        struct File {
            fs::path live;
            std::string text;
        };
        std::vector<File> files;
        std::error_code error;
        for (fs::recursive_directory_iterator it(backup, error), end; !error && it != end; it.increment(error)) {
            std::error_code typeError;
            if (!it->is_regular_file(typeError)) continue;
            const auto relative = it->path().lexically_relative(backup);
            const auto name = Utf8(relative);
            if (!IsSettingsFile(relative)) {
                spdlog::warn("settings backup: skipped {}, not a Fusion settings file", name);
                continue;
            }
            const auto text = cfg::ReadFile(it->path());
            if (!text) return {LoadError::Unreadable, name};
            std::string parseError;
            cfg::Document::TryParse(*text, &parseError, name);
            if (!parseError.empty()) {
                spdlog::error("settings backup: {} is not valid TOML; nothing loaded\n{}", name, parseError);
                return {LoadError::Invalid, name};
            }
            files.push_back({LivePath(roots, relative), *text});
        }
        // A folder only partly listed would load only part of the backup.
        if (error) return {LoadError::Unreadable, Utf8(backup.filename())};
        if (files.empty()) return {LoadError::Empty, {}};
        if (!Save(roots, undo)) return {LoadError::UndoFailed, {}};
        LoadResult result;
        for (const auto& file : files)
            if (!cfg::WriteFile(file.live, file.text) && result.error == LoadError::None) result = {LoadError::WriteFailed, Utf8(file.live.filename())};
        return result;
    }
}
