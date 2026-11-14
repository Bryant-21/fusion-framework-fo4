#pragma once
// Compiled into each consumer (fusionframework_use()); hooks through hooks::Install with the plugin's own MinHook.

namespace RE { class Actor; }

namespace fusionframework::actors {
using Callback = void (*)(RE::Actor* actor, float seconds);

// Per actor, per frame (game time: paused with the game): Actor::RestoreHealth when Actor::UpdateMagic calls it,
// after the native restore. Calls with no elapsed time are skipped. UpdateMagic runs on parallel actor-update job
// threads, not the main thread; these callbacks are serialized, one at a time across all threads.
void OnUpdate(Callback callback);
// Every Actor::RestoreHealth call, whoever makes it, after the native restore.
void OnRestoreHealth(Callback callback);
// Every Actor::UpdateMagic call, after the native update, unserialized on the actor-update job threads; `seconds` is
// UpdateMagic's own argument (0 on the per-frame path).
void OnUpdateMagic(Callback callback);
// Load time only: register, then install. Installs only the hooks a registered callback still lacks;
// false when the hooks failed (logged).
bool Install();
}
