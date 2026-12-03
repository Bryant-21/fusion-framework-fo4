#pragma once
// Clip twins (ClipSwap.cpp, include/fusionframework/ClipSwap.h): which file stands in for a clip. Engine-free, so the
// host tests (tests/animation/ClipSwapTests.cpp) cover it.

#include <algorithm>
#include <span>
#include <string>
#include <string_view>

namespace bridge::clipswap
{
    inline std::string Lower(std::string_view text)
    {
        std::string out(text);
        std::ranges::transform(out, out.begin(), [](char c) { return c == '/' ? '\\' : static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); });
        return out;
    }

    // A clip's file in one of its subgraph's animation folders: "<folder>\<stem>.hkx", lower case. The engine takes the
    // first folder that has it (LoadAppropriateDataFunctor).
    inline std::string ClipFile(std::string_view folder, std::string_view stem, std::string_view suffix = {})
    {
        auto out = Lower(folder);
        while (out.ends_with('\\')) {
            out.pop_back();
        }
        return out + "\\" + Lower(stem) + Lower(suffix) + ".hkx";
    }

    // A clip's stem from the clip generator's animation name (any folder, any extension), lower case.
    inline std::string StemOf(std::string_view animationName)
    {
        const auto slash = animationName.find_last_of("\\/");
        auto name = animationName.substr(slash == std::string_view::npos ? 0 : slash + 1);
        return Lower(name.substr(0, name.rfind('.')));
    }

    // An annotation's event name: "SoundPlay.X" is event SoundPlay (BShkbUtils::ConvertAnimationAnnotations).
    inline std::string_view EventOf(std::string_view annotation)
    {
        return annotation.substr(0, annotation.find('.'));
    }

    inline bool SameName(std::string_view a, std::string_view b)
    {
        return a.size() == b.size() && Lower(a) == Lower(b);
    }

    // The first of `required` the original clip has and its twin lacks: that twin would leave its hand without the event
    // (a reload without ReloadComplete never loads the gun). Empty when the twin may play.
    inline std::string_view MissingEvent(std::span<const std::string> original, std::span<const std::string> twin, std::span<const std::string> required)
    {
        const auto has = [](std::span<const std::string> annotations, std::string_view event) {
            return std::ranges::any_of(annotations, [&](const std::string& annotation) { return SameName(EventOf(annotation), event); });
        };
        for (const auto& event : required) {
            if (has(original, event) && !has(twin, event)) {
                return event;
            }
        }
        return {};
    }
}
