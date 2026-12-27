#include "core/SettingsBackups.h"
#include "fusionframework/Config.h"
#include "fusionframework/SettingsBackup.h"

#include <filesystem>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
namespace backups = fusionui::core::backups;
namespace config = fusionframework::config;

namespace api = fusionframework::backup;
extern "C" api::Result FusionFramework_RegisterSettingsBackupV1(const api::FileV1*) noexcept;

void Check(bool condition)
{
    if (!condition) throw std::runtime_error("Settings backup check failed");
}

int main(int argc, char** argv)
{
    if (argc != 2) return 1;
    const fs::path root = argv[1];
    if (!fs::create_directories(root)) return 2;
    const backups::Roots roots{root / "plugins", root / "f4se"};
    const auto slot = root / "slot";
    const auto undo = root / "undo";
    const auto framework = roots.plugins / "FusionFramework.toml";
    Check(config::WriteFile(framework, "Value = 1\n"));
    const auto external = roots.plugins / "ExamplePlugin.toml";
    const auto file = fs::path("Plugins/ExamplePlugin.toml");
    Check(config::WriteFile(external, "[UI]\nEnabled = true\nScale = 3\n"));
    Check(config::WriteFile(roots.plugins / "Unregistered.toml", "Hidden = true\n"));
    Check(!backups::IsSettingsFile(file));
    Check(backups::Save(roots, undo));
    static int reloads = 0;
    std::string title = "$Example_Toggle";
    const api::Label labels[]{{"UI", "Enabled", title.c_str()}};
    api::FileV1 request{sizeof(api::FileV1), "ExamplePlugin", "$Example_Name", labels, 1, [] {
        if (backups::IsSettingsFile("Plugins/ExamplePlugin.toml")) ++reloads;
    }};
    const auto reg = FusionFramework_RegisterSettingsBackupV1;
    Check(reg(nullptr) == api::Result::Rejected);
    for (const auto* id : {"", "CON", "..", "../Escape", "Foo/Bar", "C:bad", "Other.toml", "FusionHUD", "F4FS"}) {
        auto invalid = request;
        invalid.id = id;
        Check(reg(&invalid) == api::Result::Rejected);
    }
    auto invalid = request;
    invalid.size = 0;
    Check(reg(&invalid) == api::Result::Rejected);
    invalid = request;
    invalid.labels = nullptr;
    Check(reg(&invalid) == api::Result::Rejected);
    const api::Label duplicates[]{labels[0], labels[0]};
    invalid.labels = duplicates;
    invalid.count = 2;
    Check(reg(&invalid) == api::Result::Rejected);
    Check(!backups::IsSettingsFile(file));
    Check(reg(&request) == api::Result::Registered && reg(&request) == api::Result::Registered);
    auto alias = request;
    alias.id = "exampleplugin";
    Check(reg(&alias) == api::Result::Rejected);
    request.displayName = "$Other";
    Check(reg(&request) == api::Result::Rejected);
    title[1] = 'X';
    Check(backups::RegisteredLabel("ExamplePlugin", {}) == "$Example_Name");
    Check(backups::RegisteredLabel("exampleplugin", {"UI", "Enabled"}) == "$Example_Toggle");
    Check(backups::RegisteredLabel("ExamplePlugin", {"Else", "Enabled"}).empty());
    Check(backups::IsSettingsFile("Plugins/exampleplugin.TOML"));
    Check(!backups::IsSettingsFile("Plugins/sub/ExamplePlugin.toml"));
    Check(backups::Load(roots, undo, undo).error == backups::LoadError::None && fs::exists(external));
    Check(backups::Save(roots, slot));
    Check(fs::exists(slot / file) && !fs::exists(slot / "Plugins/Unregistered.toml"));
    Check(config::WriteFile(external, "[UI]\nEnabled = false\n"));
    Check(backups::Load(roots, slot, undo).error == backups::LoadError::None);
    const auto restored = config::ReadFile(external);
    Check(restored && restored->find("true") != std::string::npos && restored == config::ReadFile(slot / file));
    backups::NotifyReload("FusionHUD");
    Check(reloads == 0);
    backups::NotifyReload("ExamplePlugin");
    backups::NotifyReload();
    Check(reloads == 2);
    Check(backups::Load(roots, undo, undo).error == backups::LoadError::None);
    Check(config::ReadFile(external)->find("false") != std::string::npos);
    Check(config::WriteFile(slot / file, "broken = ["));
    Check(config::WriteFile(framework, "Value = 2\n"));
    Check(backups::Load(roots, slot, undo).error == backups::LoadError::Invalid);
    Check(config::ReadFile(framework)->find("Value = 2") != std::string::npos);
}
