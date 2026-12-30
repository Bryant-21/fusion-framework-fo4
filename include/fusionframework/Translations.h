#pragma once
#include "fusionframework/Game.h"
#include "fusionframework/Paths.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace fusionframework::translations {

namespace detail {
    // FusionFramework.dll's Fusion Settings language: every DLL's tables follow it, so a mod's page in the Fusion
    // window switches with the framework's. Null without the framework (the game's sLanguage then).
    inline const char* FrameworkLanguage()
    {
        using Fn = const char* (*)();
        auto* module = ::GetModuleHandleW(L"FusionFramework.dll");
        const auto fn = module ? reinterpret_cast<Fn>(::GetProcAddress(module, "FusionFramework_TranslationsLanguage")) : nullptr;
        return fn ? fn() : nullptr;
    }

    // Bumped by the framework each time it reloads every table in another language.
    inline std::uint32_t FrameworkGeneration()
    {
        using Fn = std::uint32_t (*)();
        static const Fn fn = [] {
            auto* module = ::GetModuleHandleW(L"FusionFramework.dll");
            return module ? reinterpret_cast<Fn>(::GetProcAddress(module, "FusionFramework_TranslationsGeneration")) : nullptr;
        }();
        return fn ? fn() : 0;
    }

    inline std::string Lower(std::string_view text)
    {
        std::string out{text};
        std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    // Per DLL: each mod's lookups are cleared by its own Load and by a framework language switch.
    struct TextCache {
        std::mutex lock;
        std::unordered_map<std::string, std::string> text;
        std::uint32_t generation{};
    };
    inline TextCache& Cache()
    {
        static TextCache cache;
        return cache;
    }
}

// Fallout 4's sLanguage, lower case ("en", "de", "cn", ...).
inline std::string GameLanguage()
{
    const auto* setting = RE::GetINISetting("sLanguage:General");
    const auto language = detail::Lower(setting ? setting->GetString() : "en");
    return language.empty() ? "en" : language;
}

// The language tables load in: the Fusion Settings choice, or the game's when that is "auto" or absent.
inline std::string ActiveLanguage()
{
    const auto* chosen = detail::FrameworkLanguage();
    const auto language = detail::Lower(chosen ? chosen : "");
    return language.empty() || language == "auto" ? GameLanguage() : language;
}

// Adds Data/F4SE/Plugins/<table>_en.txt (required) and <table>_<language>.txt (optional) to the Scaleform
// translator; a later line replaces an earlier one, so a language table missing a key keeps the English.
// Loose tables, so the file can sit outside any archive. Call at kGameDataReady, on the main thread.
inline void Load(std::string_view table, std::string_view language = {})
{
    auto* manager = RE::BSScaleformManager::GetSingleton();
    auto* translator = manager ? manager->GetTranslator() : nullptr;
    if (!translator) {
        spdlog::error("translations: Scaleform translator unavailable at GameDataReady");
        return;
    }
    const auto load = [&](std::string_view code, bool required) {
        const auto relative = std::format("F4SE/Plugins/{}_{}.txt", table, code);
        const auto path = paths::GameRoot() / "Data" / relative;
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error)) {
            if (required) spdlog::error("translations: missing loose table {}", relative);
            return;
        }
        RE::BSResourceStreamParser stream(relative.c_str());
        if (!stream.Begin()) {
            spdlog::error("translations: cannot open loose table {}", relative);
            return;
        }
        RE::BSStreamParser<wchar_t> parser(&stream);
        const auto before = translator->translator.translationMap.size();
        {
            // Text reads the map under this lock.
            std::scoped_lock guard{detail::Cache().lock};
            translator->AddTranslations(&parser);
        }
        spdlog::info("translations: loaded {}; table entries {} -> {}", relative,
            before, translator->translator.translationMap.size());
    };
    const auto code = language.empty() ? ActiveLanguage() : detail::Lower(language);
    load("en", true);
    if (code != "en") load(code, false);
    translator->Release();
    // Text looked up before this table loaded fell back to English.
    std::scoped_lock guard{detail::Cache().lock};
    detail::Cache().text.clear();
}

namespace detail {
    // A different DLL may load this key later without changing our cache generation.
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
        if (const auto found = map.find(RE::BSFixedStringWCS{wideKey.c_str()}); found == map.end()) {
            translator->Release();
            return std::nullopt;
        } else {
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

// Movies that set text in fontconfig aliases ($MAIN_Font...) draw a $ key as missing glyphs in game when GFx translates
// it inside such a field, so movies receive the translated text instead.
inline std::string Translate(std::string_view key)
{
    return detail::Lookup(key, key).value_or(std::string{key});
}

// Changes when the loaded text does, so a client that keeps its own copies knows to fetch them again.
inline std::uint32_t Generation() { return detail::FrameworkGeneration(); }

// Native UI text: `key` ("$MOD_Name", or one of FO4's own "$KEY"s) in the active language, `english`
// when no loaded table has it. `modkit mod translate-ui` collects these calls into <table>_en.txt
// and machine-translates it, so both arguments must be string literals. Cached; any thread, though a key's first lookup
// off the game thread can race another DLL's Load (the lock is this DLL's).
inline std::string Text(std::string_view key, std::string_view english)
{
    auto& cache = detail::Cache();
    std::scoped_lock guard{cache.lock};
    if (const auto generation = detail::FrameworkGeneration(); generation != cache.generation) {
        cache.text.clear();
        cache.generation = generation;
    }
    if (const auto found = cache.text.find(std::string{key}); found != cache.text.end()) return found->second;
    auto text = detail::Lookup(key, english);
    if (!text) return std::string{english};
    return cache.text.emplace(key, std::move(*text)).first->second;
}

// `modkit mod translate-ui` keys a Text(english) call by this hash of its English.
inline std::string KeyOf(std::string_view english)
{
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto byte : english) {
        hash ^= static_cast<unsigned char>(byte);
        hash *= 1099511628211ull;
    }
    return std::format("$T_{:016X}", hash);
}

// Text keyed by its own English, for UI written as plain literals and for labels that arrive as data (another mod's
// setting names, binding sources). translate-ui collects the literals, and a table can carry the data labels by hand.
inline std::string Text(std::string_view english)
{
    return Text(KeyOf(english), english);
}

// A translated std::format pattern; one whose {} fields do not fit the arguments falls back to the English
// pattern instead of throwing mid-frame.
template <class... Args>
std::string Format(std::string_view english, const Args&... args)
{
    try {
        return std::vformat(Text(english), std::make_format_args(args...));
    } catch (const std::format_error&) {
        return std::vformat(english, std::make_format_args(args...));
    }
}

}
