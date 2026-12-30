#include "core/SettingsBackups.h"

#include "fusionframework/Config.h"
#include "fusionframework/SettingsBackup.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <system_error>
#include <mutex>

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

        struct Registration {
            std::string name;
            std::map<std::pair<std::string, std::string>, std::string> labels;
            void (*reload)();
            bool operator==(const Registration&) const = default;
        };

        std::mutex registryMutex;
        std::map<std::string, Registration> registry;

        bool RegisteredFile(std::string_view file) {
            if (file.size() <= 5 || !SameText(file.substr(file.size() - 5), ".toml")) return false;
            file.remove_suffix(5);
            std::lock_guard lock(registryMutex);
            return std::ranges::any_of(registry, [&](const auto& item) { return SameText(file, item.first); });
        }

        fs::path LivePath(const Roots& roots, const fs::path& relative) {
            auto part = relative.begin();
            fs::path live = *part == "Plugins" ? roots.plugins : roots.f4se;
            for (++part; part != relative.end(); ++part) live /= *part;
            return live;
        }

        // nullopt when the folders could not be fully listed: a partial list would save a partial backup. A missing
        // optional file is no error, though MSVC's status() reports it as one.
        std::optional<std::vector<fs::path>> SettingsFiles(const Roots& roots) {
            std::vector<fs::path> files;
            std::error_code error;
            for (fs::directory_iterator it(roots.plugins, error), end; !error && it != end; it.increment(error)) {
                const auto relative = fs::path("Plugins") / it->path().filename();
                if (it->is_regular_file(error) && IsSettingsFile(relative)) files.push_back(relative);
            }
            if (error) return std::nullopt;
            for (const auto* relative : {"Plugins/FusionUI/hud_layout.toml", "F4SE/FusionMap/ui_settings.toml"}) {
                const auto status = fs::status(LivePath(roots, relative), error);
                if (status.type() == fs::file_type::not_found) continue;
                if (error) return std::nullopt;
                if (fs::is_regular_file(status)) files.emplace_back(relative);
            }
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

    using namespace fusionframework::backup;

    extern "C" __declspec(dllexport) Result FusionFramework_RegisterSettingsBackupV1(const FileV1* request) noexcept {
        try {
            if (!request || request->size < sizeof(FileV1) || !request->id || request->count > 4096 ||
                (request->count && !request->labels)) return Result::Rejected;
            const std::string id = request->id;
            if (id.empty() || id.size() > 96 || IsDeviceName(id) || SameText(id, "F4FS") || SameText(id.substr(0, 6), "Fusion") ||
                SameText(id.substr(0, 4), "B21_") ||
                id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos)
                return Result::Rejected;
            Registration entry{request->displayName ? request->displayName : id, {}, request->reload};
            for (std::uint32_t i = 0; i < request->count; ++i) {
                const auto& label = request->labels[i];
                if (!label.section || !label.key || !*label.key || !label.text || !*label.text ||
                    !entry.labels.emplace(std::make_pair(label.section, label.key), label.text).second)
                    return Result::Rejected;
            }
            std::lock_guard lock(registryMutex);
            for (const auto& [existing, registered] : registry)
                if (SameText(id, existing))
                    return id == existing && registered == entry ? Result::Registered : Result::Rejected;
            registry.emplace(id, std::move(entry));
            return Result::Registered;
        } catch (...) {
            return Result::Rejected;
        }
    }

    std::string RegisteredLabel(std::string_view mod, const std::vector<std::string>& path) {
        std::lock_guard lock(registryMutex);
        const auto it = std::ranges::find_if(registry, [&](const auto& item) { return SameText(mod, item.first); });
        if (it == registry.end()) return {};
        if (path.empty()) return it->second.name;
        if (path.size() > 2) return {};
        const auto label = it->second.labels.find({path.size() == 2 ? path.front() : "", path.back()});
        return label == it->second.labels.end() ? std::string{} : label->second;
    }

    void NotifyReload(std::string_view mod) {
        std::vector<void (*)()> callbacks;
        {
            std::lock_guard lock(registryMutex);
            for (const auto& [id, entry] : registry)
                if (entry.reload && (mod.empty() || SameText(mod, id))) callbacks.push_back(entry.reload);
        }
        for (auto reload : callbacks) {
            try { reload(); }
            catch (...) { spdlog::error("settings backup: plugin reload failed"); }
        }
    }

    bool IsSettingsFile(const fs::path& relative) {
        std::vector<std::string> parts;
        for (const auto& part : relative) parts.push_back(Utf8(part));
        if (parts.size() == 2 && parts[0] == "Plugins") {
            const auto& file = parts[1];
            if (RegisteredFile(file)) return true;
            if (SameText(file, "F4FS.toml")) return true;  // Fusion Shaders
            const auto named = [&](std::string_view prefix) {
                return file.size() > prefix.size() + 5 && SameText(file.substr(0, prefix.size()), prefix) &&
                       SameText(file.substr(file.size() - 5), ".toml");
            };
            return named("Fusion") || named("B21_");
        }
        const auto is = [&](std::string_view root, std::string_view folder, std::string_view file) {
            return parts.size() == 3 && parts[0] == root && SameText(parts[1], folder) && SameText(parts[2], file);
        };
        return is("Plugins", "FusionUI", "hud_layout.toml") || is("F4SE", "FusionMap", "ui_settings.toml");
    }

    namespace {
        using Key = std::vector<std::string>;
        using Values = std::map<Key, std::string>;

        void CollectValues(const cfg::Value& value, const Key& prefix, Values& values) {
            if (!value.is_table()) {
                if (!prefix.empty()) {
                    auto copy = value;
                    copy.comments().clear();
                    values.emplace(prefix, toml::format(copy));
                }
                return;
            }
            for (const auto& [key, child] : value.as_table()) {
                const auto name = std::string{key};
                auto path = prefix;
                path.push_back(name);
                CollectValues(child, path, values);
            }
        }

        std::string DisplayKey(const Key& path) {
            std::string result;
            for (const auto& part : path) {
                if (!result.empty()) result += '.';
                result += part;
            }
            return result;
        }

        const cfg::Value* FindValue(const cfg::Value& root, const Key& path) {
            const auto* value = &root;
            for (const auto& part : path) {
                if (!value->is_table()) return nullptr;
                const auto& table = value->as_table();
                const auto it = table.find(part);
                if (it == table.end()) return nullptr;
                value = &it->second;
            }
            return value;
        }

        bool EditValue(cfg::Value& root, const Key& path, const cfg::Value* replacement) {
            if (path.empty()) return false;
            auto* parent = &root;
            for (std::size_t i = 0; i + 1 < path.size(); ++i) {
                if (!parent->is_table()) return false;
                auto& table = parent->as_table();
                auto it = table.find(path[i]);
                if (it == table.end()) {
                    if (!replacement) return false;
                    table.emplace_back(path[i], cfg::Value(toml::ordered_table{}));
                    it = table.find(path[i]);
                }
                parent = &it->second;
            }
            if (!parent->is_table()) return false;
            auto& table = parent->as_table();
            if (!replacement) {
                const auto it = table.find(path.back());
                if (it == table.end() || it->second.is_table()) return false;
                table.erase(it);
                return true;
            }
            if (replacement->is_table()) return false;
            auto it = table.find(path.back());
            if (it == table.end()) table.emplace_back(path.back(), *replacement);
            else {
                if (it->second.is_table()) return false;
                auto comments = it->second.comments();
                it->second = *replacement;
                it->second.comments() = std::move(comments);
            }
            return true;
        }

        std::string Owner(const fs::path& relative) {
            auto part = relative.begin();
            ++part;
            if (part == relative.end()) return Utf8(relative);
            if (std::next(part) != relative.end()) return *part == "FusionUI" ? "FusionHUD" : Utf8(*part);
            return Utf8(part->stem());
        }

        bool ReadValues(const fs::path& file, Values& values) {
            const auto text = cfg::ReadFile(file);
            if (!text) return false;
            std::string error;
            const auto document = cfg::Document::TryParse(*text, &error, Utf8(file.filename()));
            if (!error.empty()) return false;
            CollectValues(document.Root(), {}, values);
            return true;
        }
    }

    std::vector<StoredSettings> Compare(const Roots& roots, const fs::path& backup) {
        std::map<std::string, fs::path> paths;
        std::error_code error;
        for (fs::recursive_directory_iterator it(backup, error), end; !error && it != end; it.increment(error)) {
            std::error_code typeError;
            const auto relative = it->path().lexically_relative(backup);
            if (it->is_regular_file(typeError) && IsSettingsFile(relative)) paths.emplace(Utf8(relative), relative);
        }
        if (const auto live = SettingsFiles(roots))
            for (const auto& relative : *live) paths.emplace(Utf8(relative), relative);
        std::vector<StoredSettings> result;
        for (const auto& [name, relative] : paths) {
            StoredSettings entry{Owner(relative), name};
            Values saved, current;
            entry.savedReadable = ReadValues(backup / relative, saved);
            entry.currentReadable = ReadValues(LivePath(roots, relative), current);
            std::map<Key, SettingValue> values;
            for (const auto& [key, value] : saved) values[key] = {DisplayKey(key), value, std::nullopt, key};
            for (const auto& [key, value] : current) {
                auto& item = values[key];
                item.key = DisplayKey(key);
                item.path = key;
                item.current = value;
            }
            for (auto& [key, value] : values) entry.values.push_back(std::move(value));
            result.push_back(std::move(entry));
        }
        return result;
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

    namespace {
        bool Publish(const fs::path& staging, const fs::path& backup) {
            auto previous = backup;
            previous += L".old";
            std::error_code error;
            fs::remove_all(previous, error);
            const bool replacing = fs::exists(backup, error);
            if (!error && replacing) fs::rename(backup, previous, error);
            if (!error) fs::rename(staging, backup, error);
            if (error) {
                spdlog::error("settings backup: could not save {} ({})", Utf8(backup), error.message());
                std::error_code restoreError;
                if (replacing && !fs::exists(backup, restoreError)) fs::rename(previous, backup, restoreError);
                fs::remove_all(staging, restoreError);
                return false;
            }
            fs::remove_all(previous, error);
            return true;
        }
    }

    bool Save(const Roots& roots, const fs::path& backup) {
        const auto files = SettingsFiles(roots);
        if (!files) {
            spdlog::error("settings backup: could not list the settings files; {} not saved", Utf8(backup));
            return false;
        }
        auto staging = backup;
        staging += L".saving";
        std::error_code error;
        fs::remove_all(staging, error);
        fs::create_directories(staging, error);
        if (error) return false;
        for (const auto& relative : *files) {
            const auto text = cfg::ReadFile(LivePath(roots, relative));
            if (!text || !cfg::WriteFile(staging / relative, *text)) {
                spdlog::error("settings backup: could not copy {} into {}", Utf8(relative), Utf8(backup));
                fs::remove_all(staging, error);
                return false;
            }
        }
        return Publish(staging, backup);
    }

    bool SaveMod(const Roots& roots, const fs::path& backup, std::string_view mod) {
        if (mod.empty()) return false;
        const auto live = SettingsFiles(roots);
        if (!live) return false;
        std::vector<std::pair<fs::path, std::string>> files;
        for (const auto& relative : *live) {
            if (Owner(relative) != mod) continue;
            auto text = cfg::ReadFile(LivePath(roots, relative));
            if (!text) return false;
            files.emplace_back(relative, std::move(*text));
        }
        if (files.empty()) return false;
        std::error_code error;
        if (!fs::is_directory(backup, error) || error) return false;
        for (fs::recursive_directory_iterator it(backup, error), end; !error && it != end; it.increment(error)) {
            if (it->is_symlink(error) || error) return false;
        }
        if (error) return false;
        auto staging = backup;
        staging += L".saving";
        fs::remove_all(staging, error);
        if (error) return false;
        fs::copy(backup, staging, fs::copy_options::recursive, error);
        if (error) return false;
        for (fs::recursive_directory_iterator it(staging, error), end; !error && it != end; it.increment(error)) {
            if (!it->is_regular_file(error)) continue;
            const auto relative = it->path().lexically_relative(staging);
            if (IsSettingsFile(relative) && Owner(relative) == mod) fs::remove(it->path(), error);
        }
        if (!error) {
            for (const auto& [relative, text] : files) {
                if (!cfg::WriteFile(staging / relative, text)) {
                    error = std::make_error_code(std::errc::io_error);
                    break;
                }
            }
        }
        if (error) {
            std::error_code cleanup;
            fs::remove_all(staging, cleanup);
            return false;
        }
        return Publish(staging, backup);
    }

    bool RemoveMod(const fs::path& backup, std::string_view mod) {
        if (mod.empty()) return false;
        std::error_code error;
        if (!fs::is_directory(backup, error) || error || fs::is_symlink(backup, error)) return false;
        for (fs::recursive_directory_iterator it(backup, error), end; !error && it != end; it.increment(error))
            if (it->is_symlink(error) || error) return false;
        if (error) return false;
        auto staging = backup;
        staging += L".saving";
        fs::remove_all(staging, error);
        if (error) return false;
        fs::copy(backup, staging, fs::copy_options::recursive, error);
        if (error) return false;
        bool removed = false;
        std::vector<fs::path> files;
        for (fs::recursive_directory_iterator it(staging, error), end; !error && it != end; it.increment(error)) {
            const auto relative = it->path().lexically_relative(staging);
            if (it->is_regular_file(error) && IsSettingsFile(relative) && Owner(relative) == mod) files.push_back(it->path());
        }
        if (!error) for (const auto& file : files) {
            removed |= fs::remove(file, error);
            if (error) break;
        }
        if (error || !removed) {
            std::error_code cleanup;
            fs::remove_all(staging, cleanup);
            return false;
        }
        return Publish(staging, backup);
    }

    LoadResult EditSetting(const Roots& roots, const fs::path& backup, const fs::path& undo,
                           const fs::path& file, const Key& path, SettingAction action) {
        if (!IsSettingsFile(file) || path.empty()) return {LoadError::Invalid, Utf8(file)};
        const auto savedPath = backup / file;
        const auto livePath = LivePath(roots, file);
        std::error_code ec;
        if (fs::is_symlink(backup, ec)) return {LoadError::Invalid, Utf8(file)};
        auto cursor = backup;
        for (const auto& part : file) {
            cursor /= part;
            if (fs::is_symlink(cursor, ec)) return {LoadError::Invalid, Utf8(file)};
        }
        const auto read = [](const fs::path& p, cfg::Document& doc) {
            const auto text = cfg::ReadFile(p);
            if (!text) return LoadError::Unreadable;
            std::string error;
            doc = cfg::Document::TryParse(*text, &error, Utf8(p.filename()));
            return error.empty() ? LoadError::None : LoadError::Invalid;
        };
        cfg::Document saved, live;
        auto error = read(savedPath, saved);
        if (action == SettingAction::Save && !fs::exists(savedPath, ec) && !ec) error = LoadError::None;
        if (error != LoadError::None) return {error, Utf8(file)};
        if (action != SettingAction::Remove) {
            error = read(livePath, live);
            if (error != LoadError::None) return {error, Utf8(file)};
        }
        const auto* replacement = action == SettingAction::Apply ? FindValue(saved.Root(), path) :
                                  action == SettingAction::Save ? FindValue(live.Root(), path) : nullptr;
        if (action != SettingAction::Remove && !replacement) return {LoadError::Empty, Utf8(file)};
        auto& target = action == SettingAction::Apply ? live : saved;
        if (!EditValue(target.Root(), path, replacement)) return {LoadError::Invalid, Utf8(file)};
        if (action == SettingAction::Apply && !Save(roots, undo)) return {LoadError::UndoFailed, {}};
        if (!cfg::WriteFile(action == SettingAction::Apply ? livePath : savedPath, target.Serialize()))
            return {LoadError::WriteFailed, Utf8(file)};
        return {};
    }

    LoadResult Load(const Roots& roots, const fs::path& backup, const fs::path& undo, std::string_view mod) {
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
            if (!mod.empty() && Owner(relative) != mod) continue;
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
        // The undo copy holds every settings file there was, so loading it also removes the ones a load added since.
        std::vector<fs::path> added;
        if (backup == undo && mod.empty()) {
            const auto live = SettingsFiles(roots);
            if (!live) return {LoadError::Unreadable, {}};
            for (const auto& relative : *live) {
                // An undo snapshot from before registration cannot establish that the plugin file was absent.
                if (RegisteredFile(Utf8(relative.filename()))) continue;
                const auto path = LivePath(roots, relative);
                // Windows paths match without regard to case: an exact match would delete a file this load restores.
                if (std::ranges::none_of(files, [&](const File& file) { return SameText(Utf8(file.live), Utf8(path)); })) added.push_back(path);
            }
        }
        // Undoing snapshots into a side folder, so a failed undo keeps the only copy of the settings it restores.
        auto snapshot = undo;
        if (backup == undo) snapshot += L".next";
        if (!Save(roots, snapshot)) return {LoadError::UndoFailed, {}};
        LoadResult result;
        for (const auto& file : files)
            if (!cfg::WriteFile(file.live, file.text) && result.error == LoadError::None) result = {LoadError::WriteFailed, Utf8(file.live.filename())};
        for (const auto& path : added)
            if (!fs::remove(path, error) && error && result.error == LoadError::None) result = {LoadError::WriteFailed, Utf8(path.filename())};
        if (snapshot != undo) {
            std::error_code swapError;
            if (result.error != LoadError::None) {
                fs::remove_all(snapshot, swapError);
                return result;
            }
            fs::remove_all(undo, swapError);
            if (!swapError) fs::rename(snapshot, undo, swapError);
            if (swapError) spdlog::error("settings backup: undone, but the copy for undoing that could not be kept ({})", swapError.message());
        }
        return result;
    }
}
