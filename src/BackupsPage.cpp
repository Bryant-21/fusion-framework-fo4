#include "core/SettingsBackups.h"
#include "fusionframework/Config.h"
#include "fusionframework/Paths.h"

#include "fusionui/FusionUI.h"
#include "fusionui/fo4/Hud.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Localization.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <string>
#include <vector>

namespace fusionframework::backupspage {
namespace {
namespace backups = fusionui::core::backups;
namespace fs = std::filesystem;
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using fusionui::localization::Format;
using fusionui::localization::Text;

// Beside the F4SE logs, outside the game's Data folder: a mod manager's overwrite cleanup or a mod reinstall keeps them.
fs::path Folder() { return paths::DataDir("Fusion") / "Backups"; }
fs::path UndoFolder() { return Folder() / ".undo"; }
backups::Roots Roots() { return { paths::GameRoot() / "Data" / "F4SE" / "Plugins", paths::LogDir() }; }

std::string LocalTime(std::time_t time, const char* format)
{
    std::tm local{};
    localtime_s(&local, &time);
    std::array<char, 32> text{};
    return { text.data(), std::strftime(text.data(), text.size(), format, &local) };
}

std::string Saved(fs::file_time_type saved)
{
    return LocalTime(std::chrono::system_clock::to_time_t(std::chrono::clock_cast<std::chrono::system_clock>(saved)), "%Y-%m-%d %H:%M");
}

class Page final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        if (ImGui::GetTime() >= nextList_) Refresh();
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("fusionBackups", { -theme::Px(24), -theme::Px(16) });
        w::Title(Text("Backups"));
        w::Muted(Text("Save every Fusion setting, including the HUD layout and the map's settings, and load it back later."));
        if (!status_.empty()) w::Callout(status_, tone_);

        w::Heading(Text("Save a backup"));
        if (fillName_) {
            const auto stamp = LocalTime(std::time(nullptr), "%Y-%m-%d %H-%M");
            name_[stamp.copy(name_.data(), name_.size() - 1)] = '\0';
            fillName_ = false;
        }
        ImGui::SetNextItemWidth(-theme::Px(120));
        ImGui::InputTextWithHint("##backupName", Text("Backup name").c_str(), name_.data(), name_.size());
        ImGui::SameLine(0, theme::Px(8));
        const auto clean = backups::CleanName(name_.data());
        if (w::Primary(Text("Save").c_str(), clean.has_value(), { -1, 0 })) {
            // Asked of the file system, so a name differing only in case still counts as the backup it would replace.
            std::error_code error;
            if (fs::exists(backups::FolderFor(Folder(), *clean), error)) {
                pending_ = *clean;
                ImGui::OpenPopup("##replaceBackup");
            } else {
                Save(*clean);
            }
        }
        w::Tooltip(Text("Letters, digits, spaces, - and _ only.").c_str());

        if (hasUndo_) {
            if (w::Button(Text("Undo last load").c_str()))
                Load(UndoFolder(), Text("Your settings from before the last load are back."));
            w::Tooltip(Text("Puts back the settings you had before you last loaded a backup.").c_str());
            ImGui::SameLine(0, theme::Px(8));
        }
        if (w::Button(Text("Reload settings").c_str())) {
            Reread();
            Report(Text("Settings reloaded.") + ' ' + Text("Most settings change at once; the ones marked Restart take effect the next time you start the game."),
                   w::Tone::Ok);
        }
        w::Tooltip(Text("Reads every Fusion settings file again, after you edited one outside the game.").c_str());

        w::Heading(Text("Saved backups"), static_cast<int>(list_.size()));
        if (list_.empty()) w::EmptyState(Text("No backups yet."));
        const char* open = nullptr;
        if (!list_.empty() && ImGui::BeginTable("##backups", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_NoSavedSettings)) {
            ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("saved", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("actions", ImGuiTableColumnFlags_WidthFixed);
            for (const auto& backup : list_) {
                ImGui::PushID(backup.name.c_str());
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(backup.name.c_str());
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                w::Muted(Saved(backup.saved));
                ImGui::TableNextColumn();
                if (w::Button(Text("Load").c_str())) {
                    open = "##loadBackup";
                    pending_ = backup.name;
                }
                ImGui::SameLine(0, theme::Px(8));
                if (w::Danger(Text("Delete").c_str())) {
                    open = "##deleteBackup";
                    pending_ = backup.name;
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (open) ImGui::OpenPopup(open);

        Confirm("##replaceBackup", Text("Replace backup?"),
                Format("A backup named {} already exists. Replace it with your current settings?", pending_), Text("Replace"),
                [&] { Save(pending_); });
        Confirm("##loadBackup", Text("Load backup?"),
                Format("Your current Fusion settings are replaced by {}. Undo last load puts them back.", pending_), Text("Load"),
                [&] { Load(backups::FolderFor(Folder(), pending_), Format("Loaded {}.", pending_)); });
        Confirm("##deleteBackup", Text("Delete backup?"), Format("{} is deleted for good.", pending_), Text("Delete"), [&] {
            std::error_code error;
            fs::remove_all(backups::FolderFor(Folder(), pending_), error);
            Report(error ? Format("Could not delete {}.", pending_) : Format("Deleted {}.", pending_), error ? w::Tone::Error : w::Tone::Ok);
        });
        ImGui::EndChild();
    }

private:
    template <class Action>
    static void Confirm(const char* id, const std::string& title, const std::string& text, const std::string& yes, Action&& action)
    {
        if (!w::BeginConfirm(id, title, text)) return;
        if (w::Danger(yes.c_str())) {
            action();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(0, theme::Px(8));
        if (w::Button(Text("Cancel").c_str())) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    void Refresh()
    {
        list_ = backups::List(Folder());
        std::error_code error;
        hasUndo_ = fs::exists(UndoFolder(), error);
        nextList_ = ImGui::GetTime() + 1.0;
    }

    void Report(std::string text, w::Tone tone)
    {
        status_ = std::move(text);
        tone_ = tone;
        nextList_ = 0;
    }

    void Save(const std::string& name)
    {
        if (backups::Save(Roots(), backups::FolderFor(Folder(), name))) {
            Report(Format("Saved {}.", name), w::Tone::Ok);
            fillName_ = true;
        } else {
            Report(Format("Could not save {}. FusionFramework.log says why.", name), w::Tone::Error);
        }
    }

    static void Reread()
    {
        fusionframework::config::Reload();
        backups::NotifyReload();
        // The HUD layers keep the saved layout in memory.
        fusionui::fo4::hud::layout::SetFile(fusionui::fo4::hud::layout::File());
    }

    void Load(const fs::path& folder, const std::string& done)
    {
        using backups::LoadError;
        const auto result = backups::Load(Roots(), folder, UndoFolder());
        switch (result.error) {
        case LoadError::None:
            Report(done + ' ' + Text("Most settings change at once; the ones marked Restart take effect the next time you start the game."),
                   w::Tone::Ok);
            break;
        case LoadError::Empty: Report(Text("That backup holds no Fusion settings. Nothing was changed."), w::Tone::Error); break;
        case LoadError::Unreadable: Report(Format("{} could not be read. Nothing was changed.", result.file), w::Tone::Error); break;
        case LoadError::Invalid:
            Report(Format("{} in that backup is damaged. Nothing was changed.", result.file), w::Tone::Error);
            break;
        case LoadError::UndoFailed:
            Report(Text("Your current settings could not be kept for Undo, so nothing was changed."), w::Tone::Error);
            break;
        case LoadError::WriteFailed:
            Report(Format("{} could not be written. Undo last load puts your settings back.", result.file), w::Tone::Error);
            break;
        }
        if (result.error == LoadError::None || result.error == LoadError::WriteFailed) Reread();
    }

    std::array<char, 96> name_{};
    bool fillName_ = true;
    std::vector<backups::Backup> list_;
    bool hasUndo_ = false;
    double nextList_ = 0;
    std::string pending_;
    std::string status_;
    w::Tone tone_ = w::Tone::Ok;
};
Page page;
}

void RegisterPage()
{
    fusionui::Register(page, { .name = "FusionFrameworkBackups", .settings = true, .settingsLabel = "Backups",
                               .settingsIcon = fusionui::modern::icon::Copy, .settingsCategory = "Fusion Setup" });
}
}
