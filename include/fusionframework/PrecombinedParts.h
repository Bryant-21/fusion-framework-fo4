#pragma once
// What fusionframework/Precombined.h is built from, for a mod that keeps its own books (B21_DestructibleWorld): finding
// an object in its cell's merged meshes, hiding its bytes there, and masking triangles of the cell's merged collision.
// FusionFramework.dll holds the state (one mask per cell, one read of each mesh). Main thread.
#include "fusionframework/Precombined.h"
#include "fusionframework/precombined/Baked.h"

#include <d3d11.h>
#include <winrt/base.h>
#undef ERROR

#include <future>
#include <memory>
#include <optional>
#include <vector>

namespace fusionframework::precombined {
// Bytes of a GPU buffer changed to hide an object, as they were.
struct Edit {
    winrt::com_ptr<ID3D11Buffer> buffer;
    std::uint32_t offset = 0;
    std::vector<std::byte> original;
    std::vector<std::byte> hidden;
};

// What an object is drawn with.
struct Look {
    Aabb bounds;
    std::vector<DrawnShape> shapes;
    // Every instanced copy at its spot, also those of another size (a tree's levels take a slot more than they need).
    bool everyCopy = false;
    // No shapes are known: it is found by `bounds` alone (FindBoxBlocks, and instanced copies anywhere inside them).
    bool byBounds = false;
};

struct Mesh;

// Finding one object in its cell's merged meshes. Poll until it answers.
class Search {
public:
    Search(const RE::TESObjectCELL& cell, const Place& place, Look look);
    // False while meshes are still on their way from the GPU.
    bool Done();
    // Empty when the object is drawn by none of the cell's meshes.
    std::vector<Edit> Take() { return std::move(edits_); }
    bool Found() const { return !edits_.empty(); }

private:
    struct Input;
    Place place_;
    std::shared_ptr<Input> input_;
    std::vector<std::shared_ptr<Mesh>> meshes_;
    std::future<std::vector<Edit>> found_;
    std::vector<Edit> edits_;
    bool done_ = false;
};

void Hide(std::span<const Edit> edits);
void Show(std::span<const Edit> edits);

// Whether the cell's merged meshes are in and uploaded.
bool Ready(const RE::TESObjectCELL& cell);
// What the cell draws its merged objects with; another list, another set of buffers.
std::vector<const void*> Roots(const RE::TESObjectCELL& cell);

// A cell's merged collision mesh, if it has one and it is in the world.
struct Merged {
    RE::NiPointer<RE::NiAVObject> node;
    RE::bhkNPCollisionObject* object = nullptr;
    // An hknpCompressedMeshShape: MeshIndex reads which of its triangles are whose.
    const RE::hknpShape* mesh = nullptr;
    Vec3 origin;
};
std::optional<Merged> MergedOf(const RE::TESObjectCELL& cell);

// Lets everything through the named triangles of a cell's merged mesh, or stops it again. A triangle a hidden reference
// (Hide above) holds open stays open.
bool SetPassable(const RE::TESObjectCELL& cell, std::span<const std::uint32_t> keys, bool passable);
// The same for an object with a body of its own among the cell's precombined models, where it stood at `place` and
// within `around`. False when there is none.
bool SetBodyPassable(const RE::TESObjectCELL& cell, const Place& place, const Aabb& around, bool passable);
}
