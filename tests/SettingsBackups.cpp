#include "core/SettingsBackups.h"
#include "fusionframework/Config.h"

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
namespace backups = fusionui::core::backups;
namespace config = fusionframework::config;

void Check(bool condition)
{
    if (!condition) throw std::runtime_error("Settings backup check failed");
}

int main(int argc, char** argv)
{
    if (argc != 2) return 1;
    const fs::path root = argv[1];
    const backups::Roots roots{root / "plugins", root / "f4se"};
    const auto slot = root / "slot";
    const auto undo = root / "undo";
    const auto framework = roots.plugins / "FusionFramework.toml";
    const auto hud = roots.plugins / "FusionUI" / "hud_layout.toml";
    Check(config::WriteFile(framework, "[General]\nEnabled = true\nLevel = 2\n"));
    Check(config::WriteFile(hud, "[Layout]\nScale = 1.0\n"));
    Check(backups::Save(roots, slot));
    Check(config::WriteFile(framework, "[General]\nEnabled = false\nLevel = 2\nExtra = 3\n"));
    Check(config::WriteFile(hud, "[Layout]\nScale = 2.0\n"));
    const auto files = backups::Compare(roots, slot);
    const auto f = std::ranges::find(files, "FusionFramework", &backups::StoredSettings::mod);
    const auto h = std::ranges::find(files, "FusionHUD", &backups::StoredSettings::mod);
    Check(f != files.end() && h != files.end());
    const auto enabled = std::ranges::find(f->values, "General.Enabled", &backups::SettingValue::key);
    const auto level = std::ranges::find(f->values, "General.Level", &backups::SettingValue::key);
    const auto extra = std::ranges::find(f->values, "General.Extra", &backups::SettingValue::key);
    Check(enabled != f->values.end() && enabled->Changed());
    Check(level != f->values.end() && !level->Changed());
    Check(extra != f->values.end() && !extra->saved && extra->current);
    Check(backups::SaveMod(roots, slot, "FusionHUD"));
    Check(config::ReadFile(slot / "Plugins" / "FusionUI" / "hud_layout.toml")->find("2.0") != std::string::npos);
    Check(config::ReadFile(slot / "Plugins" / "FusionFramework.toml")->find("true") != std::string::npos);
    Check(!backups::SaveMod(roots, slot, "MissingMod"));
    Check(backups::Load(roots, slot, undo, "FusionFramework").error == backups::LoadError::None);
    Check(config::ReadFile(hud)->find("2.0") != std::string::npos);
    Check(config::ReadFile(framework)->find("true") != std::string::npos);
    Check(backups::Load(roots, undo, undo).error == backups::LoadError::None);
    Check(config::ReadFile(framework)->find("false") != std::string::npos);
    const auto relative = fs::path("Plugins/FusionFramework.toml");
    using Action = backups::SettingAction;
    const std::vector<std::string> enabledPath{"General", "Enabled"};
    Check(backups::EditSetting(roots, slot, undo, relative, enabledPath, Action::Apply).error == backups::LoadError::None);
    auto live = config::Document::Parse(*config::ReadFile(framework));
    Check(live.GetBool("General", "Enabled", false));
    Check(live.GetInt("General", "Extra", 0) == 3);
    Check(backups::Load(roots, undo, undo).error == backups::LoadError::None);
    Check(!config::Document::Parse(*config::ReadFile(framework)).GetBool("General", "Enabled", true));
    Check(backups::EditSetting(roots, slot, undo, relative, enabledPath, Action::Save).error == backups::LoadError::None);
    auto stored = config::Document::Parse(*config::ReadFile(slot / relative));
    Check(!stored.GetBool("General", "Enabled", true));
    Check(stored.GetInt("General", "Level", 0) == 2);
    Check(backups::EditSetting(roots, slot, undo, relative, enabledPath, Action::Remove).error == backups::LoadError::None);
    stored = config::Document::Parse(*config::ReadFile(slot / relative));
    Check(!stored.Has("General", "Enabled") && stored.Has("General", "Level"));
    Check(backups::EditSetting(roots, slot, undo, relative, {"General", "Extra"}, Action::Save).error == backups::LoadError::None);
    Check(config::Document::Parse(*config::ReadFile(slot / relative)).GetInt("General", "Extra", 0) == 3);
    Check(backups::EditSetting(roots, slot, undo, "../FusionFramework.toml", enabledPath, Action::Remove).error == backups::LoadError::Invalid);
    Check(backups::RemoveMod(slot, "FusionHUD"));
    Check(!fs::exists(slot / "Plugins/FusionUI/hud_layout.toml"));
    Check(fs::exists(slot / relative));
    Check(!backups::RemoveMod(slot, "MissingMod"));
    Check(config::WriteFile(slot / "Plugins" / "FusionFramework.toml", "broken = ["));
    Check(backups::Load(roots, slot, undo, "FusionFramework").error == backups::LoadError::Invalid);
    Check(config::ReadFile(framework)->find("false") != std::string::npos);
}
