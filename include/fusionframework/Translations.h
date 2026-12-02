#pragma once
#include "fusionframework/Game.h"
#include "fusionframework/Paths.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace fusionframework::translations {

namespace detail {
    // Per DLL: each mod's lookups are cleared by its own Load.
    struct TextCache {
        std::mutex lock;
        std::unordered_map<std::string, std::string> text;
    };
    inline TextCache& Cache()
    {
        static TextCache cache;
        return cache;
    }
}

// Adds Data/F4SE/Plugins/<table>_en.txt (required) and the selected language table to Scaleform.
// `auto` follows Fallout 4's sLanguage; a configured language overrides it for this plugin only.
inline void Load(std::string_view table, std::string_view languageOverride = "auto")
{
    auto* manager = RE::BSScaleformManager::GetSingleton();
    auto* translator = manager ? manager->GetTranslator() : nullptr;
    if (!translator) {
        spdlog::error("translations: Scaleform translator unavailable at GameDataReady");
        return;
    }
    const auto load = [&](std::string_view language, bool required) {
        const auto relative = std::format("F4SE/Plugins/{}_{}.txt", table, language);
        const auto path = paths::GameRoot() / "Data" / relative;
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error)) {
            if (required) spdlog::error("translations: missing loose table {}", path.string());
            return false;
        }
        RE::BSResourceStreamParser stream(relative.c_str());
        if (!stream.Begin()) {
            spdlog::error("translations: cannot open loose table {}", relative);
            return false;
        }
        RE::BSStreamParser<wchar_t> parser(&stream);
        const auto before = translator->translator.translationMap.size();
        translator->AddTranslations(&parser);
        spdlog::info("translations: loaded {}; table entries {} -> {}", relative,
            before, translator->translator.translationMap.size());
        return true;
    };
    load("en", true);
    std::string language{languageOverride};
    auto normalized = language;
    std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    if (normalized.empty() || normalized == "auto") {
        language.clear();
        if (const auto* setting = RE::GetINISetting("sLanguage:General")) language = setting->GetString();
        normalized = language;
        std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
    }
    if (!normalized.empty() && normalized != "en") {
        if (normalized == "zh" || normalized == "zh-cn" || normalized == "zh_cn" ||
            normalized == "zh_hans" || normalized == "zh-hans") {
            if (!load(language, false)) load("zhhans", false);
        } else {
            load(language, false);
        }
    }
    translator->Release();
    // Text looked up before this table loaded fell back to English.
    std::scoped_lock guard{detail::Cache().lock};
    detail::Cache().text.clear();
}

namespace detail {
    // Nullopt while the translator is unavailable; the key's entry or `fallback` otherwise.
    inline std::optional<std::string> Lookup(std::string_view key, std::string_view fallback)
    {
        auto* manager = RE::BSScaleformManager::GetSingleton();
        auto* translator = manager ? manager->GetTranslator() : nullptr;
        if (!translator) return std::nullopt;
        std::string result{fallback};
        const auto wideCount = ::MultiByteToWideChar(CP_UTF8, 0, key.data(), static_cast<int>(key.size()), nullptr, 0);
        std::wstring wideKey(static_cast<std::size_t>(std::max(wideCount, 0)), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, key.data(), static_cast<int>(key.size()), wideKey.data(), wideCount);
        const auto& map = translator->translator.translationMap;
        if (const auto found = map.find(RE::BSFixedStringWCS{wideKey.c_str()}); found != map.end()) {
            const std::wstring_view value{found->second.c_str(), found->second.size()};
            const auto count = ::WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (count > 0) {
                result.assign(static_cast<std::size_t>(count), '\0');
                ::WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), count, nullptr, nullptr);
            }
        }
        translator->Release();
        return result;
    }
}

// Movies that set text in fontconfig aliases ($MAIN_Font...) draw a $ key GFx translates inside
// such a field as missing glyphs in game, so movies receive the translated text instead.
inline std::string Translate(std::string_view key)
{
    return detail::Lookup(key, key).value_or(std::string{key});
}

// Native UI text: `key` ("$MOD_Name", or one of FO4's own "$KEY"s) in the game's language, `english`
// when no loaded table has it. `modkit mod translate-ui` collects these calls into <table>_en.txt
// and machine-translates it, so both arguments must be string literals. Cached; any thread.
inline std::string Text(std::string_view key, std::string_view english)
{
    auto& cache = detail::Cache();
    std::scoped_lock guard{cache.lock};
    if (const auto found = cache.text.find(std::string{key}); found != cache.text.end()) return found->second;
    auto text = detail::Lookup(key, english);
    if (!text) return std::string{english};
    return cache.text.emplace(key, std::move(*text)).first->second;
}

// Text without a manually assigned key uses a stable key derived from its English fallback.
// This is useful for data-driven labels such as the built-in crosshair catalog.
inline std::string Text(std::string_view english)
{
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto byte : english) {
        hash ^= static_cast<unsigned char>(byte);
        hash *= 1099511628211ull;
    }
    return Text(std::format("$FF_{:016X}", hash), english);
}

}
