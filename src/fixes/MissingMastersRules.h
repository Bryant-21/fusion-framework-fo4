#pragma once

#include <cstddef>
#include <map>
#include <span>
#include <string>
#include <vector>

#include <string.h>

namespace fusionfixes::missingmasters {
    // The game refuses plugins with a newer header than this.
    inline constexpr float kNewestHeader = 1.0F;
    // More lines than this do not fit in the message.
    inline constexpr std::size_t kShown = 12;

    struct Plugin {
        const char* name;
        bool active;
        float header;
        std::vector<const char*> masters;
    };

    struct LeftOut {
        std::size_t plugin;
        const char* needs;
    };

    struct NameLess {
        bool operator()(const char* a_left, const char* a_right) const { return _stricmp(a_left, a_right) < 0; }
    };

    // The active plugins that cannot load, each with the first master that is absent, too new or refused itself. Plugins
    // that need each other pass, as in the game. An active plugin that is too new itself is not here: the game leaves it out
    // without refusing the others.
    inline std::vector<LeftOut> FindLeftOut(std::span<const Plugin> a_plugins)
    {
        std::map<const char*, std::size_t, NameLess> byName;
        for (std::size_t i = 0; i < a_plugins.size(); ++i)
            byName.try_emplace(a_plugins[i].name, i);

        std::vector<bool> tooNew(a_plugins.size());
        for (std::size_t i = 0; i < a_plugins.size(); ++i)
            tooNew[i] = a_plugins[i].header > kNewestHeader;

        std::vector<const char*> needs(a_plugins.size(), nullptr);
        for (bool changed = true; changed;) {
            changed = false;
            for (std::size_t i = 0; i < a_plugins.size(); ++i) {
                if (needs[i] || tooNew[i])
                    continue;
                for (const auto* master : a_plugins[i].masters) {
                    const auto found = byName.find(master);
                    if (found != byName.end() && !tooNew[found->second] && !needs[found->second])
                        continue;
                    needs[i] = master;
                    changed = true;
                    break;
                }
            }
        }

        std::vector<LeftOut> leftOut;
        for (std::size_t i = 0; i < a_plugins.size(); ++i)
            if (needs[i] && a_plugins[i].active)
                leftOut.push_back({ i, needs[i] });
        return leftOut;
    }

    // a_lines without those that do not fit in the message.
    inline std::string Shorten(std::span<const std::string> a_lines)
    {
        std::string text;
        for (std::size_t i = 0; i < a_lines.size() && i < kShown; ++i)
            text.append(text.empty() ? "" : "\n").append(a_lines[i]);
        if (a_lines.size() > kShown)
            text += "\n+ " + std::to_string(a_lines.size() - kShown);
        return text;
    }
}
