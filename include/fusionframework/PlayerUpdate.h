#pragma once
// PlayerCharacter::Update (vtable slot 0xCF), once a frame while the game runs, shared by every B21 mod.
// FusionFramework.dll writes the slot once, with the first listener, and calls whatever it held before (the engine,
// or a third-party mod that wrote it earlier); a mod that writes it later chains this as usual. Main thread.
#include <cstdint>

namespace RE { class PlayerCharacter; }

namespace fusionframework::player {
// The engine's own arguments: the player and the frame's delta in seconds.
using Listener = void (*)(RE::PlayerCharacter* player, float delta);
// Ahead of the engine's update. Listeners run in ascending `order`; equal orders in registration order.
void BeforeUpdate(std::int32_t order, Listener listener);
// After the engine's update.
void OnUpdate(std::int32_t order, Listener listener);
}
