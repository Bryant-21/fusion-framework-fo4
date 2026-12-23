#pragma once

#include <functional>

namespace RE {
class TESObjectREFR;
}

namespace fusionframework::powerarmor::placement {

// A confirmed frame position. angleZ is DEGREES for Papyrus ObjectReference.SetAngle; the
// engine's SetAngleOnReference takes radians and the conversion stays inside this module.
struct Confirmed
{
    RE::TESObjectREFR* frame;
    RE::TESObjectREFR* token;
    float              x, y, z, angleZ;
};

using ConfirmFn = std::function<void(const Confirmed&)>;
using CancelFn = std::function<void(RE::TESObjectREFR* frame, RE::TESObjectREFR* token)>;

// Registers the input handler and the load-game watcher. Exactly one of the callbacks fires
// per session that opened; a session ended by a game load fires neither. Idempotent.
bool Install(ConfirmFn a_onConfirm, CancelFn a_onCancel);

// Requests placement of an enabled frame. Safe from the Papyrus VM thread: the session
// itself opens on the main thread once no menu is up. Returns false when already
// placing, not installed, or given a null reference; the caller keeps the frame where it is.
bool Begin(RE::TESObjectREFR* a_frame, RE::TESObjectREFR* a_token);

bool IsOpen();

} // namespace fusionframework::powerarmor::placement
