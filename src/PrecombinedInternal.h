#pragma once
#include "fusionframework/precombined/PreVis.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace F4SE { class SerializationInterface; }

namespace fusionframework::precombined::internal {
inline bool devObjectTables = false;
// [Precombines] bPeopleBehindOpenings and bLargeInteriors, asked again every second.
inline std::atomic<bool> movingThings{};
void SetWideInteriors(bool on);

// An object that stands in its cell's merged meshes as an older plugin had it, while a newer one loads by itself.
struct Baked {
    std::uint32_t ref = 0, cell = 0, base = 0;
    Place place;
};
// Any thread. The old copy goes a few frames after its cell is there. Its collision and the view it blocked follow only
// while the object itself is not standing there any more. Never saved: whoever asks does so again in each session.
void HideBaked(const Baked& baked);
void ForgetBaked(std::uint32_t cell);
// Main thread, once a frame: starts what the two above asked for.
void TakeBaked();
// Main thread, once a frame: a log line every half minute while a view is open.
void Report(float delta);
// What one opening costs the camera's pass, milliseconds. The pass walks every object once however few are open, so with only
// a few the measured time says nothing about one more, and a guess stands in.
constexpr float CostOfOne(unsigned opened, unsigned micros)
{
    constexpr unsigned kEnough = 16;
    return opened >= kEnough && micros ? static_cast<float>(micros) / static_cast<float>(opened) / 1000 : 0.02F;
}
float OpeningCost();
void InstallVisibility();
// The openings the world camera can see into; none while nothing is open.
void OpenViews(std::vector<previs::Cone>& cones);
bool RestoreOwned(std::uint32_t ref, const char* owner);
// Starts the once-a-frame work (reading meshes back, freeing masks, hiding again), the first time there is any.
void Wake();
// Once a frame: reads back what the GPU has finished, and forgets meshes the game let go.
void UpdateMeshes();

void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
}
