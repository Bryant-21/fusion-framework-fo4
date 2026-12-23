#pragma once

namespace fusionframework::tes::childlod {
// kGameDataReady: hooks only when a converted plugin defines a child worldspace that draws its parent's LOD, or a
// worldspace with its own LOD and a map offset.
void Install();
}
