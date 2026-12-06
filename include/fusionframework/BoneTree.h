#pragma once
// BSFlattenedBoneTree's node passes (NiAVObject vtable slots 0x30..0x32: UpdateDownwardPass,
// UpdateSelectedDownwardPass, UpdateRigidDownwardPass), shared by every B21 mod that poses bones. Each pass ends with
// the bone array's update, so after it every bone's world is this frame's. FusionFramework.dll writes the three slots
// once, with the first listener, and calls whatever they held before (the engine, or a mod that wrote them earlier).
// Any thread the engine updates the skeleton on: listeners keep their own locks.
#include <cstdint>

namespace RE {
class BSFlattenedBoneTree;
class NiUpdateData;
}

namespace fusionframework::bonetree {
// The pass's own arguments.
using Listener = void (*)(RE::BSFlattenedBoneTree& tree, RE::NiUpdateData& data, std::uint32_t flags);
// Ahead of the engine's pass: put back what the last pass changed. Ascending `order`, registration order within one.
void BeforePass(std::int32_t order, Listener listener);
// After the engine's pass: pose bones over this frame's worlds. Ascending `order`, so a higher order poses last.
void AfterPass(std::int32_t order, Listener listener);
}
