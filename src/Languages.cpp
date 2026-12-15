#include "ConfigText.h"
#include "FrameworkToml.h"
#include "fusionframework/Game.h"
#include "fusionframework/Paths.h"
#include "fusionframework/Translations.h"
#include "kit/Localization.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace fusionframework::languages {
namespace {
std::mutex lock;
std::set<std::string> interned;  // Pointers handed out by the export stay valid for the process.
const char* chosen = "auto";
std::atomic<std::uint32_t> generation{0};

const char* Intern(std::string_view code)
{
    std::scoped_lock guard{lock};
    return interned.emplace(translations::detail::Lower(code)).first->c_str();
}

std::string Chosen()
{
    std::scoped_lock guard{lock};
    return chosen;
}

std::filesystem::path PluginsDir() { return paths::GameRoot() / "Data" / "F4SE" / "Plugins"; }

// Every <Table>_en.txt in Data/F4SE/Plugins that is a translation table (UTF-16LE with a BOM, as the game reads
// them), so another mod's readme_en.txt is left alone: the tables any mod loads with translations::Load.
std::vector<std::string> Tables()
{
    std::vector<std::string> tables;
    std::error_code error;
    for (std::filesystem::directory_iterator it(PluginsDir(), error), end; !error && it != end; it.increment(error)) {
        const auto& entry = *it;
        const auto name = paths::AnsiName(entry.path().filename());
        if (name.size() <= 7 || !name.ends_with("_en.txt")) continue;
        char bom[2]{};
        std::ifstream(entry.path(), std::ios::binary).read(bom, 2);
        if (bom[0] == '\xFF' && bom[1] == '\xFE') tables.push_back(name.substr(0, name.size() - 7));
    }
    return tables;
}

std::vector<std::string> Available()
{
    std::vector<std::string> codes{"en"};
    std::error_code error;
    for (std::filesystem::directory_iterator it(PluginsDir(), error), end; !error && it != end; it.increment(error)) {
        const auto& entry = *it;
        const auto name = paths::AnsiName(entry.path().filename());
        constexpr std::string_view prefix = "FusionFramework_";
        if (!name.starts_with(prefix) || !name.ends_with(".txt")) continue;
        const auto code = translations::detail::Lower(name.substr(prefix.size(), name.size() - prefix.size() - 4));
        if (code != "en" && !code.empty()) codes.push_back(code);
    }
    std::sort(codes.begin() + 1, codes.end());
    return codes;
}

void Choose(std::string_view language)
{
    const auto* code = Intern(language);
    {
        std::scoped_lock guard{lock};
        chosen = code;
    }
    FrameworkToml().Update([&](config::Document& doc) { doc.Set("Localization", "sLanguage", std::string{code}); });
    // The Scaleform translator is the game's: it changes on the main thread, between the frames that read it.
    auto* tasks = F4SE::GetTaskInterface();
    const auto reload = [] {
        const auto active = translations::ActiveLanguage();
        for (const auto& table : Tables()) translations::Load(table, active);
        generation.fetch_add(1);
        spdlog::info("languages: tables reloaded in {}", active);
    };
    if (tasks) tasks->AddTask(reload);
    else reload();
}
}

void Init()
{
    const auto saved = FrameworkToml().Load().GetString("Localization", "sLanguage", "auto");
    const auto* code = Intern(saved.empty() ? "auto" : saved);
    {
        std::scoped_lock guard{lock};
        chosen = code;
    }
    fusionui::localization::Install({
        // A label another mod registered may be a "$Key" of its own table.
        .text = [](std::string_view english) { return english.starts_with('$') ? translations::Text(english, english) : translations::Text(english); },
        .languages = Available,
        .chosen = Chosen,
        .choose = Choose,
        .active = [] { return translations::ActiveLanguage(); },
    });
    configtext::SetTranslator([](std::string_view english) { return translations::Text(english); });
}
}

extern "C" __declspec(dllexport) const char* FusionFramework_TranslationsLanguage()
{
    std::scoped_lock guard{fusionframework::languages::lock};
    return fusionframework::languages::chosen;
}

extern "C" __declspec(dllexport) std::uint32_t FusionFramework_TranslationsGeneration()
{
    return fusionframework::languages::generation.load();
}
