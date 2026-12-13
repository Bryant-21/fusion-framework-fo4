#pragma once

namespace fusionframework::modelpreview {
// What BSGraphics::CreateTriShapeDataAccess reads of one of a shape's buffers.
struct BufferCopy {
    bool exists{};
    bool cpuData{};
    bool invalidCpuData{};
};

// CreateTriShapeDataAccess always reads the index buffer, and takes the CPU copies when the index buffer has a valid one;
// it then hands back the vertex copy even when there is none. A particle emitter shape (EmitGeo_*, its positions in
// BSPositionData) has triangles and no vertex data, so Inventory3DManager's bound pass read its vertices through null.
constexpr bool BoundPassReadsNull(BufferCopy vertices, BufferCopy indices)
{
    if (!indices.exists) return true;
    const bool cpuCopies = indices.cpuData && !indices.invalidCpuData && !(vertices.exists && vertices.invalidCpuData);
    return cpuCopies && !(vertices.exists && vertices.cpuData);
}

// BSFixedString returns null for an unnamed node, and BSstristr reads through it.
template <class Search>
constexpr const char* SearchName(const char* name, const char* text, Search search)
{
    return name ? search(name, text) : nullptr;
}

// HUDGlassFlat.nif is a 16:9 plane that just fills the UI camera's view on a 16:9 screen. The preview is drawn at the
// screen's aspect, and that camera keeps its height while its width follows the aspect, so the plane has to as well:
// left at 16:9 it squeezed the model, and moved it towards the centre, on a wider screen.
constexpr float PlaneWidthScale(float viewHalfWidth, float viewHalfHeight)
{
    return viewHalfWidth / viewHalfHeight / (16.0F / 9.0F);
}

// An upscaler's dynamic resolution, on from DrawWorld::Begin to Imagespace, kept an off-screen picture to its target's top left.
template <class Targets>
class FullSize {
public:
    explicit FullSize(Targets& targets) :
        targets_(targets), width_(targets.GetDynamicWidthRatio()), height_(targets.GetDynamicHeightRatio()),
        active_(targets.IsDynamicResolutionCurrentlyActivated()), viewport_(targets.IsUsingDynamicResolutionViewportAsDefaultViewport())
    {
        targets_.SetDynamicResolutionState(1, 1, false);
        targets_.SetUseDynamicResolutionViewportAsDefaultViewport(false);
    }
    ~FullSize()
    {
        targets_.SetDynamicResolutionState(width_, height_, active_);
        targets_.SetUseDynamicResolutionViewportAsDefaultViewport(viewport_);
    }
    FullSize(const FullSize&) = delete;
    FullSize& operator=(const FullSize&) = delete;

private:
    Targets& targets_;
    float width_, height_;
    bool active_, viewport_;
};
}
