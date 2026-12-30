#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

// The game has 2048 texture requests, and only the texture thread hands finished ones back. That thread also tells
// models that their textures are there, and a model can then ask for more: with none left it waits for itself.
namespace fusionfixes::texturerequests
{
    // New requests go through a ring of 4095 places that the texture thread empties too. The game's own 2048 fit beside
    // these, with some room for the lists of sharper versions.
    inline constexpr std::size_t kMaxExtra = 2000;

    // Only for the texture thread, which is also the one that finishes requests, so no lock.
    template <class Request, class InUse, class Make>
    Request* TakeExtra(std::vector<Request*>& a_extra, InUse a_inUse, Make a_make)
    {
        if (const auto idle = std::ranges::find_if_not(a_extra, a_inUse); idle != a_extra.end())
            return *idle;
        if (a_extra.size() >= kMaxExtra)
            return nullptr;
        return a_extra.emplace_back(a_make());
    }
}
