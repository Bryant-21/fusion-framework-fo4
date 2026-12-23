#pragma once
#include <memory>
#include <vector>
#include <RE/U/UI_DEPTH_PRIORITY.h>
namespace RE { class TESBoundObject; class ExtraDataList; class NiAVObject; }
// A model shown on screen as the Pip-Boy and the container menus show an item: the game's Inventory3DManager on an
// Interface3D renderer of its own, centred on and sized by the model's bound, turning slowly. Any TESBoundObject but an
// actor's base, furniture and statics too. Main thread.
namespace fusionframework {
    // Interface3D::Renderer::Offscreen_Set3D and Inventory3DManager::UnloadModel clear every VATS target but leave the
    // outline effect on, and the workshop highlights a Modify pick only when the pick changes: an offscreen model froze
    // the outline on screen. Puts back the targets cleared during its scope.
    class KeepVatsTargets {
    public:
        KeepVatsTargets();
        ~KeepVatsTargets();
        KeepVatsTargets(const KeepVatsTargets&) = delete;
        KeepVatsTargets& operator=(const KeepVatsTargets&) = delete;

    private:
        std::vector<void*> targets_;
        float burst_[2]{};
    };

    // Main thread.
    class ModelPreview {
    public:
        ModelPreview();
        ~ModelPreview();
        // At (x, y), the screen's share from its top left, its bound `screenSize` of the screen's height across. True once
        // the model is loaded and placed. Call Display after it every frame it shows. postAA is ignored: a preview always
        // draws after anti-aliasing and depth of field.
        bool Show(RE::TESBoundObject* item, const RE::ExtraDataList* extra, float x, float y, const char* rendererName,
                  RE::UI_DEPTH_PRIORITY depth, float screenSize, bool postAA = false);
        void Display();
        void Hide();
        void Close();
        // The item's loaded model for the icon renderer, never drawn; null until it has loaded.
        RE::NiAVObject* PollModel(RE::TESBoundObject* item, const RE::ExtraDataList* extra, const char* rendererName);
        // Drops the polled model but keeps the renderer: building one per icon stuttered large containers.
        void Unload();

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
