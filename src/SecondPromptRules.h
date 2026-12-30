#pragma once
// The keys of the second activate prompt, as FO4's control map holds them.
#include <array>
#include <cstdint>

namespace fusionframework::activatechoices {
enum : int { kFollowsReload = -1, kNoKey = 255 };

struct PromptKeys {
    // By RE::INPUT_DEVICE: keyboard, mouse, gamepad.
    std::array<int, 3> device{kFollowsReload, kFollowsReload, kFollowsReload};

    constexpr bool Follows(std::size_t at) const { return device[at] == kFollowsReload; }
    bool operator==(const PromptKeys&) const = default;
};

// From two Hotkey codes (keyboard virtual key, mouse 256+, gamepad 266+; 0 unbound); each may be on any device, as the
// key capture takes any. `padButton` gives a gamepad code's button.
template <class PadButton>
constexpr PromptKeys KeysOf(int key, int pad, PadButton padButton)
{
    PromptKeys keys;
    for (const int code : {key, pad}) {
        if (code > 0 && code < kNoKey) keys.device = {code, kNoKey, keys.device[2]};
        else if (code >= 256 && code < 264) keys.device = {kNoKey, code - 256, keys.device[2]};
        else if (code >= 266) keys.device[2] = static_cast<int>(padButton(code));
    }
    return keys;
}

// Whether a button on `device` is the prompt's. One that follows Reload is known by its control, `isReload`.
constexpr bool IsPromptKey(const PromptKeys& keys, std::size_t device, int button, bool isReload)
{
    if (device >= keys.device.size()) return isReload;
    return keys.Follows(device) ? isReload : keys.device[device] == button;
}
}
