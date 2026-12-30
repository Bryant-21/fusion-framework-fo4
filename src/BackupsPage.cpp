#include "BackupLabels.h"
#include "game/KeybindingsRuntime.h"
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
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" std::uint32_t FusionFramework_TranslationsGeneration();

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
            const auto details = Text("Details");
            const auto load = Text("Load");
            const auto remove = Text("Delete");
            const float buttonWidth = std::max({ImGui::CalcTextSize(details.c_str()).x, ImGui::CalcTextSize(load.c_str()).x,
                                                ImGui::CalcTextSize(remove.c_str()).x}) + theme::Px(32);
            const float dateWidth = ImGui::CalcTextSize("0000-00-00 00:00").x + theme::Px(12);
            const float actionsWidth = buttonWidth * 3 + theme::Px(8) * 2;
            ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("saved", ImGuiTableColumnFlags_WidthFixed, dateWidth);
            ImGui::TableSetupColumn("actions", ImGuiTableColumnFlags_WidthFixed, actionsWidth);
            for (const auto& backup : list_) {
                ImGui::PushID(backup.name.c_str());
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(backup.name.c_str());
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                const auto saved = Saved(backup.saved);
                ImGui::PushStyleColor(ImGuiCol_Text, theme::Muted);
                ImGui::TextUnformatted(saved.c_str());
                ImGui::PopStyleColor();
                ImGui::TableNextColumn();
                if (w::Button(details.c_str(), true, {buttonWidth, 0})) {
                    if (selected_ == backup.name) {
                        selected_.clear();
                        labels_.clear();
                        details_.clear();
                    } else {
                        selected_ = backup.name;
                        RefreshDetails();
                    }
                }
                ImGui::SameLine(0, theme::Px(8));
                if (w::Button(load.c_str(), true, {buttonWidth, 0})) {
                    open = "##loadBackup";
                    pending_ = backup.name;
                }
                ImGui::SameLine(0, theme::Px(8));
                if (w::Danger(remove.c_str(), true, {buttonWidth, 0})) {
                    open = "##deleteBackup";
                    pending_ = backup.name;
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (!selected_.empty()) {
            const auto generation = FusionFramework_TranslationsGeneration();
            if (generation != labelGeneration_) {
                labels_.clear();
                labelGeneration_ = generation;
            }
            w::Heading(Text("Stored settings"));
            ImGui::TextUnformatted(selected_.c_str());
            ImGui::Checkbox(Text("Only show saved settings").c_str(), &savedOnly_);
            ImGui::SameLine(0, theme::Px(16));
            ImGui::Checkbox(Text("Only show changed settings").c_str(), &changedOnly_);
            ImGui::SameLine(0, theme::Px(16));
            if (w::Button(Text("Refresh").c_str())) RefreshDetails();
            if (details_.empty()) w::EmptyState(Text("No settings files found."));
            std::map<std::string, std::vector<const backups::StoredSettings*>> mods;
            for (const auto& entry : details_) {
                if (savedOnly_ && !entry.savedReadable) continue;
                if (changedOnly_ && std::ranges::none_of(entry.values, &backups::SettingValue::Changed)) continue;
                mods[entry.mod].push_back(&entry);
            }
            if (mods.empty() && !details_.empty()) w::EmptyState(Text("No settings match the filters."));
            for (const auto& [mod, files] : mods) {
                ImGui::PushID(mod.c_str());
                std::size_t saved = 0, current = 0, changed = 0;
                bool hasSaved = false, hasCurrent = false;
                for (const auto* file : files) {
                    hasSaved |= file->savedReadable;
                    hasCurrent |= file->currentReadable;
                    for (const auto& value : file->values) {
                        saved += value.saved.has_value();
                        current += value.current.has_value();
                        changed += value.Changed();
                    }
                }
                const bool expanded = ImGui::TreeNode("##mod", "%s  (%zu / %zu, %zu %s)", mod.c_str(), saved, current, changed,
                                                      Text("changed").c_str());
                ImGui::SameLine(0, theme::Px(12));
                if (w::Button(Text("Load mod settings").c_str(), hasSaved)) {
                    pending_ = selected_;
                    pendingMod_ = mod;
                    open = "##loadMod";
                }
                ImGui::SameLine(0, theme::Px(8));
                if (w::Button(Text("Save mod settings").c_str(), hasCurrent)) {
                    pending_ = selected_;
                    pendingMod_ = mod;
                    open = "##saveMod";
                }
                ImGui::SameLine(0, theme::Px(8));
                if (w::Danger(Text("Remove").c_str(), hasSaved)) {
                    pending_ = selected_;
                    pendingMod_ = mod;
                    open = "##removeMod";
                }
                if (expanded) {
                    for (const auto* file : files) {
                        ImGui::PushID(file->file.c_str());
                        w::Muted(file->file);
                        if (!file->savedReadable || !file->currentReadable)
                            w::Muted(Text("A settings file is missing or could not be read."));
                        if (ImGui::BeginTable("##values", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_NoSavedSettings)) {
                            ImGui::TableSetupColumn(Text("Setting").c_str(), ImGuiTableColumnFlags_WidthStretch, 1.5f);
                            ImGui::TableSetupColumn(Text("Saved").c_str(), ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn(Text("Current").c_str(), ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed, theme::Px(240));
                            ImGui::TableHeadersRow();
                            for (const auto& value : file->values) {
                                if (savedOnly_ && !value.saved) continue;
                                if (changedOnly_ && !value.Changed()) continue;
                                ImGui::TableNextRow();
                                ImGui::TableNextColumn();
                                const auto& label = Label(*file, value);
                                ImGui::TextWrapped("%s", label.c_str());
                                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                                    ImGui::SetTooltip("%s", value.key.c_str());
                                ImGui::TableNextColumn();
                                ImGui::TextWrapped("%s", value.saved ? value.saved->c_str() : "—");
                                ImGui::TableNextColumn();
                                if (value.Changed()) ImGui::PushStyleColor(ImGuiCol_Text, theme::Accent);
                                ImGui::TextWrapped("%s", value.current ? value.current->c_str() : "—");
                                if (value.Changed()) ImGui::PopStyleColor();
                                ImGui::TableNextColumn();
                                ImGui::PushID(&value);
                                const auto queue = [&](backups::SettingAction action) {
                                    pending_ = selected_;
                                    pendingFile_ = file->file;
                                    pendingPath_ = value.path;
                                    pendingLabel_ = label;
                                    pendingAction_ = action;
                                    open = "##editSetting";
                                };
                                if (w::Button(Text("Apply").c_str(), value.saved.has_value())) queue(backups::SettingAction::Apply);
                                ImGui::SameLine(0, theme::Px(4));
                                if (w::Button(Text("Save").c_str(), value.current.has_value())) queue(backups::SettingAction::Save);
                                ImGui::SameLine(0, theme::Px(4));
                                if (w::Danger(Text("Remove").c_str(), value.saved.has_value())) queue(backups::SettingAction::Remove);
                                ImGui::PopID();
                            }
                            ImGui::EndTable();
                        }
                        ImGui::PopID();
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
        }
        if (open) ImGui::OpenPopup(open);

        Confirm("##replaceBackup", Text("Replace backup?"),
                Format("A backup named {} already exists. Replace it with your current settings?", pending_), Text("Replace"),
                [&] { Save(pending_); });
        Confirm("##loadBackup", Text("Load backup?"),
                Format("Your current Fusion settings are replaced by {}. Undo last load puts them back.", pending_), Text("Load"),
                [&] { Load(backups::FolderFor(Folder(), pending_), Format("Loaded {}.", pending_)); });
        Confirm("##loadMod", Text("Load mod settings?"),
                Format("Replace the current settings for {} from this backup?", pendingMod_), Text("Load"),
                [&] { Load(backups::FolderFor(Folder(), pending_), Format("Loaded {}.", pendingMod_), pendingMod_); });
        Confirm("##saveMod", Text("Save mod settings?"),
                Format("Replace the saved settings for {} in this backup?", pendingMod_), Text("Save"), [&] {
            const bool saved = backups::SaveMod(Roots(), backups::FolderFor(Folder(), pending_), pendingMod_);
            Report(saved ? Format("Saved {}.", pendingMod_) : Format("Could not save {}.", pendingMod_),
                   saved ? w::Tone::Ok : w::Tone::Error);
            RefreshDetails();
        });
        Confirm("##removeMod", Text("Remove"), Format("Remove the saved settings for {} from this backup?", pendingMod_),
                Text("Remove"), [&] {
            const bool ok = backups::RemoveMod(backups::FolderFor(Folder(), pending_), pendingMod_);
            Report(ok ? Format("Deleted {}.", pendingMod_) : Format("Could not save {}.", pendingMod_),
                   ok ? w::Tone::Ok : w::Tone::Error);
            RefreshDetails();
        });
        Confirm("##editSetting", Text("Setting"),
                Format("Confirm this action for {}?", pendingLabel_),
                pendingAction_ == backups::SettingAction::Apply ? Text("Apply") :
                pendingAction_ == backups::SettingAction::Save ? Text("Save") : Text("Remove"), [&] {
            const auto result = backups::EditSetting(Roots(), backups::FolderFor(Folder(), pending_), UndoFolder(),
                                                     pendingFile_, pendingPath_, pendingAction_);
            if (result.error == backups::LoadError::None) {
                if (pendingAction_ == backups::SettingAction::Apply) Reread();
                const auto message = pendingAction_ == backups::SettingAction::Apply ? Format("Loaded {}.", pendingLabel_) :
                                     pendingAction_ == backups::SettingAction::Save ? Format("Saved {}.", pendingLabel_) :
                                     Format("Deleted {}.", pendingLabel_);
                Report(message, w::Tone::Ok);
            } else {
                Report(Format("Could not save {}.", pendingLabel_), w::Tone::Error);
            }
            RefreshDetails();
        });
        Confirm("##deleteBackup", Text("Delete backup?"), Format("{} is deleted for good.", pending_), Text("Delete"), [&] {
            std::error_code error;
            fs::remove_all(backups::FolderFor(Folder(), pending_), error);
            Report(error ? Format("Could not delete {}.", pending_) : Format("Deleted {}.", pending_), error ? w::Tone::Error : w::Tone::Ok);
        });
        ImGui::EndChild();
    }

private:
    const std::string& Label(const backups::StoredSettings& file, const backups::SettingValue& value)
    {
        auto [it, added] = labels_.try_emplace(&value);
        if (!added) return it->second;
        if (file.mod == "FusionUI" && value.path.size() == 2 && value.path[0] == "Hotkeys")
            it->second = fusionui::game::KeybindingsRuntime::HotkeyLabel(value.path[1]);
        if (it->second.empty()) it->second = labels::Setting(file, value);
        return it->second;
    }

    void RefreshDetails()
    {
        labels_.clear();
        if (!selected_.empty()) details_ = backups::Compare(Roots(), backups::FolderFor(Folder(), selected_));
    }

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
        if (!selected_.empty() && std::ranges::none_of(list_, [&](const auto& item) { return item.name == selected_; })) {
            selected_.clear();
            labels_.clear();
            details_.clear();
        }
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
            if (selected_ == name) RefreshDetails();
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

    void Load(const fs::path& folder, const std::string& done, std::string_view mod = {})
    {
        using backups::LoadError;
        const auto result = backups::Load(Roots(), folder, UndoFolder(), mod);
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
        RefreshDetails();
    }

    std::array<char, 96> name_{};
    bool fillName_ = true;
    std::vector<backups::Backup> list_;
    std::string selected_;
    std::string pendingMod_;
    std::string pendingFile_, pendingLabel_;
    std::vector<std::string> pendingPath_;
    backups::SettingAction pendingAction_ = backups::SettingAction::Apply;
    bool savedOnly_ = true;
    bool changedOnly_ = false;
    std::vector<backups::StoredSettings> details_;
    std::unordered_map<const backups::SettingValue*, std::string> labels_;
    std::uint32_t labelGeneration_{};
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
