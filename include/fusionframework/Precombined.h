#pragma once
// Objects the game merged into their cell's precombined meshes: hiding one, and letting everything through its share of
// the cell's merged collision, with the cell keeping its precombines and previs. FusionFramework.dll holds the state, so
// mods working in the same cell share one mask over its collision and one read of its meshes. Main thread.
// The parts it is built from, for a mod that keeps its own books: fusionframework/PrecombinedParts.h.
#include <RE/Fallout.h>

#include <string_view>

namespace fusionframework::precombined {

// Whether the game draws `ref` as part of its cell's precombined meshes (Disable() then hides nothing).
bool Combined(const RE::TESObjectREFR& ref);

// Hides `ref`, which the game draws as part of its cell's precombined meshes, found by its record's bounds. Its collision
// lets everything through at once; its drawn copy goes a few frames later, once the meshes are read back. Kept in the
// FusionFramework co-save and done again whenever its cell loads, for as long as `owner` (a plugin file name, such as
// "B21_Vehicles.esp") is in the load order. False, with nothing changed, when its share of the cell's collision is not found.
// For broad objects, camera visibility through the opening follows the drawn copy's removal and restoration.
bool Hide(RE::TESObjectREFR& ref, std::string_view owner);
// Undoes Hide.
void Show(RE::TESFormID ref);
bool Hidden(RE::TESFormID ref);
}
