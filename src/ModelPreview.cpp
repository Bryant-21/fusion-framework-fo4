#include "fusionframework/Game.h"
#include "fusionframework/ModelPreview.h"
#include "fusionframework/ModelPreviewRules.h"
#include "fusionframework/Hooks.h"
#include "GameIDs.h"

#include <RE/B/BSGraphics.h>
#include <RE/B/BSModelDB.h>
#include <RE/B/BSTriShape.h>
#include <RE/I/Interface3D.h>
#include <RE/I/Inventory3DManager.h>
#include <RE/N/NiCamera.h>
#include <RE/N/NiCloningProcess.h>
#include <RE/N/NiUpdateData.h>
#include <chrono>
#include <cmath>
#include <mutex>
#include <span>

#undef near

namespace fusionframework {
namespace {
// LoadedInventoryModel (the same 0xA0 layout in 1.11.221): spModel, the placement
// interpolator's Finish and bFinished, pLightOffsetNode and pRenderCamera. Until bFinished the
// manager rewrites the model's rotation and translation (and the light node's) every frame.
struct LoadedModel {
    std::byte pad0[0x10];
    RE::NiAVObject* model;
    std::byte pad1[0x48];
    RE::NiPoint3 finishPosition;
    RE::NiQuaternion finishRotation;
    std::byte pad2[0x08];
    bool finished;
    std::byte pad3[0x03];
    RE::NiAVObject* lightOffset;
    std::byte pad4[0x08];
    RE::NiCamera* camera;
};
static_assert(offsetof(LoadedModel, model) == 0x10 && offsetof(LoadedModel, finishPosition) == 0x60 &&
              offsetof(LoadedModel, finishRotation) == 0x6C && offsetof(LoadedModel, finished) == 0x84 &&
              offsetof(LoadedModel, lightOffset) == 0x88 && offsetof(LoadedModel, camera) == 0x98 &&
              sizeof(LoadedModel) == 0xA0);

// CommonLib's Inventory3DManager puts loadedModels at +28 (it lacks the padding after modelScale);
// LoadedModelsA is at +30 with its size at +40, in OG and AE.
std::span<LoadedModel> LoadedModels(RE::Inventory3DManager& manager)
{
    const auto array = reinterpret_cast<std::uintptr_t>(&manager) + 0x30;
    return { *reinterpret_cast<LoadedModel**>(array), *reinterpret_cast<const std::uint32_t*>(array + 0x10) };
}

// With bUseBoundForScale the manager centres the model's bound on the screen point, radius * z / 100
// from the camera: 6 radii keeps any item clear of the camera before the pose scales it.
constexpr float kRewardDepth = 600.0F;
constexpr float kRewardSize = 0.30F;
// The reward model stays up 138 frames at 30 fps and turns once in that time.
constexpr float kSpinSeconds = 138.0F / 30.0F;
constexpr float kTurn = 6.2831853F;
constexpr std::uint64_t kAppCulled = 1;  // NiAVObject flag bit 0
// A rowboat's bound (about 150) still lit in play; a 650 fishing boat did not.
constexpr float kLitRadius = 150.0F;

// The manager's own quaternion-to-matrix conversion: the transpose of the usual rotation.
RE::NiMatrix3 Rotation(const RE::NiQuaternion& q)
{
    RE::NiMatrix3 m;
    m.entry[0] = { 1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y + q.w * q.z), 2 * (q.x * q.z - q.w * q.y), 0 };
    m.entry[1] = { 2 * (q.x * q.y - q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z + q.w * q.x), 0 };
    m.entry[2] = { 2 * (q.x * q.z + q.w * q.y), 2 * (q.y * q.z - q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y), 0 };
    return m;
}

// The manager's own bound (nsInventory3DManager::CalcWorldBound): it puts this bound's centre on the
// screen point and keeps it there while turning. NiAVObject::worldBound also counts lights, particles
// and sight glows, so fitting to it scaled items off that point and to the wrong size.
RE::NiBound ItemBound(RE::NiAVObject* model)
{
    // A skinned shape takes its bound from its bones, and an update reaches it before the bones that come after it. After one
    // update the bound is still where the model stood before: an outfit shown again was measured there and filled the screen.
    RE::NiUpdateData update;
    model->Update(update);
    using Calc = void (*)(RE::NiAVObject*, RE::NiBound&);
    static REL::Relocation<Calc> calc{ids::InventoryPreview::CalcWorldBound};
    RE::NiBound bound{};
    calc(model, bound);
    return bound;
}

// VatsEffectControl's targets: a BSTArray of VatsEffectTarget smart pointers (data at +0, size at +0x10), each target's
// reference count at its +0. AddTarget restarts the outline's burst, two floats at +0xBC (OG 163 and AE 240 alike).
std::uintptr_t VatsControl()
{
    static REL::Relocation<std::uintptr_t> array{ids::InventoryPreview::VatsTargets};
    return array.address();
}
std::span<void* const> VatsTargets()
{
    return { *reinterpret_cast<void* const* const*>(VatsControl()), *reinterpret_cast<const std::uint32_t*>(VatsControl() + 0x10) };
}
float* VatsBurst() { return reinterpret_cast<float*>(VatsControl() + 0xBC); }

// The workshop icon baker also brings furniture and statics, whose particle emitter shapes crash the bound pass.
// A skipped shape only leaves the bound.
using BoundGeometry = std::uint32_t (*)(void*, RE::BSGeometry*);
BoundGeometry originalBoundGeometry{};

modelpreview::BufferCopy Copy(const RE::BSGraphics::Buffer* buffer)
{
    return buffer ? modelpreview::BufferCopy{true, buffer->data != nullptr, buffer->invalidCpuData} : modelpreview::BufferCopy{};
}

std::uint32_t SkipUnreadableGeometry(void* bound, RE::BSGeometry* geometry)
{
    auto* shape = geometry ? geometry->IsTriShape() : nullptr;
    const auto* data = shape ? static_cast<const RE::BSGraphics::TriShape*>(shape->rendererData) : nullptr;
    if (data && modelpreview::BoundPassReadsNull(Copy(data->vertexBuffer), Copy(data->indexBuffer))) return 0;
    return originalBoundGeometry(bound, geometry);
}

void GuardBoundPass()
{
    static const bool installed = fusionframework::hooks::Install(
        fusionframework::hooks::Hook{ids::InventoryPreview::SetupBoundGeometry, reinterpret_cast<void*>(&SkipUnreadableGeometry),
            reinterpret_cast<void**>(&originalBoundGeometry)},
        "model previews: bound pass guard (a model with a particle emitter shape can crash)");
    (void)installed;
}

std::mutex previewsMutex;
std::vector<const RE::Interface3D::Renderer*> previews;
using RenderOffscreen = void (*)(RE::Interface3D::Renderer*);
RenderOffscreen originalRenderOffscreen{};

bool IsPreview(const RE::Interface3D::Renderer* renderer)
{
    const std::scoped_lock lock(previewsMutex);
    return std::ranges::find(previews, renderer) != previews.end();
}

void RenderPreviewFullSize(RE::Interface3D::Renderer* renderer)
{
    if (!IsPreview(renderer)) return originalRenderOffscreen(renderer);
    const modelpreview::FullSize full{*RE::BSGraphics::RenderTargetManager::GetSingleton()};
    originalRenderOffscreen(renderer);
}

void InstallFullSizeDraw()
{
    static const bool installed = fusionframework::hooks::Install(
        fusionframework::hooks::Hook{RE::ID::Interface3D::RenderPrepassesAndMenus, reinterpret_cast<void*>(&RenderPreviewFullSize),
            reinterpret_cast<void**>(&originalRenderOffscreen)},
        "model previews: full-size draw (an upscaler shrinks them towards the top left)");
    (void)installed;
}

const char* SearchNodeName(const char* name, const char* text)
{
    static REL::Relocation<const char* (*)(const char*, const char*)> search{ids::InventoryPreview::BSstristr};
    return modelpreview::SearchName(name, text, search.get());
}

// Inventory items name every node; the statics the workshop icon baker brings may not.
void GuardNameSearches()
{
    static const bool installed = [] {
        using namespace ids::InventoryPreview;
        const auto search = REL::Relocation<std::uintptr_t>{BSstristr}.address();
        std::vector<std::uintptr_t> sites;
        for (const auto walk : {CalcWorldBoundNodes, SetupNodes})
            for (const auto offset : REX::FModule::IsRuntimeOG() ? kNameSearchOg : kNameSearchAe)
                sites.push_back(REL::Relocation<std::uintptr_t>{walk}.address() + offset);
        for (const auto site : sites) {
            std::int32_t displacement;
            std::memcpy(&displacement, reinterpret_cast<const void*>(site + 1), sizeof(displacement));
            if (*reinterpret_cast<const std::uint8_t*>(site) == 0xE8 && site + 5 + displacement == search) continue;
            spdlog::error("Model previews: name search guard unavailable; a model with an unnamed node can crash");
            return false;
        }
        static REL::Trampoline trampoline{"FusionFramework_ModelPreview"};
        trampoline.create(64);
        for (const auto site : sites) trampoline.write_call<5>(site, &SearchNodeName);
        return true;
    }();
    (void)installed;
}
}

KeepVatsTargets::KeepVatsTargets()
{
    for (auto* target : VatsTargets()) {
        if (!target) continue;
        _InterlockedIncrement(static_cast<volatile long*>(target));
        targets_.push_back(target);
    }
    std::copy_n(VatsBurst(), 2, burst_);
}

KeepVatsTargets::~KeepVatsTargets()
{
    static REL::Relocation<void (*)(void* const*)> add{ids::InventoryPreview::VatsAddTarget};
    static REL::Relocation<void (*)(void*)> destroy{ids::InventoryPreview::VatsTargetDestroy};
    bool restored = false;
    for (auto* target : targets_) {
        if (const auto now = VatsTargets(); std::ranges::find(now, target) == now.end()) {
            add(&target);
            restored = true;
        }
        // As VatsEffectControl::ClearTargets frees a target nobody holds.
        if (_InterlockedDecrement(static_cast<volatile long*>(target)) == 0) {
            destroy(target);
            RE::free(target);
        }
    }
    if (restored) std::copy_n(burst_, 2, VatsBurst());
}

struct ModelPreview::Impl {
    alignas(RE::Inventory3DManager) std::byte storage[sizeof(RE::Inventory3DManager)]{};
    RE::Inventory3DManager* manager{};
    RE::Interface3D::Renderer* renderer{};
    RE::TESBoundObject* shown{};
    const RE::ExtraDataList* shownExtra{};
    RE::NiAVObject* posed{};
    float rewardSize{kRewardSize};
    std::chrono::steady_clock::time_point spinTime;

    Impl(const char* rendererName, RE::UI_DEPTH_PRIORITY depth)
    {
        GuardBoundPass();
        GuardNameSearches();
        InstallFullSizeDraw();
        RE::BSModelDB::DBTraits::ArgsType args{};
        args.prepareAfterLoad = args.performProcess = args.createFadeNode = args.loadTextures = true;
        RE::NiPointer<RE::NiNode> source;
        if (RE::BSModelDB::Demand("Interface/Objects/HUDGlassFlat.nif", &source, args) != RE::BSResource::ErrorCode::kNone || !source) return;
        RE::NiCloningProcess cloning{};
        cloning.copyType = RE::NiCloningProcess::CopyType::kCopyExact;
        cloning.scale = {1, 1, 1};
        RE::NiPointer<RE::NiObject> clone{source->CreateClone(cloning)};
        source->ProcessClone(cloning);
        auto* root = clone ? clone->IsNode() : nullptr;
        if (!root) return;
        const RE::BSFixedString name{rendererName};
        using namespace RE::Interface3D;
        // Keep the movie in its own layer so preview post-effects cannot tint the UI.
        renderer = Renderer::Create(name, depth, 0, true);
        if (!renderer) return;
        {
            const std::scoped_lock lock(previewsMutex);
            previews.push_back(renderer);
        }
        const auto& view = renderer->nativeAspect->viewFrustum;
        root->local.translate = {0, 350, 0};
        // A NiTransform's scale is uniform; its matrix reaches the shader as it is.
        root->local.rotate.entry[0].x = modelpreview::PlaneWidthScale(view.right, view.top);
        RE::NiUpdateData update;
        root->Update(update);
        renderer->MainScreen_SetBackgroundMode(BackgroundMode::kLive);
        // The draw clears the scene's depth. Before anti-aliasing the bokeh depth of field still has to read it, and took
        // every pixel for the sky: weathers that blur the sky (London's fog) blurred the whole screen.
        renderer->MainScreen_SetPostAA(true);
        renderer->MainScreen_SetScreenAttached3D(root);
        renderer->Offscreen_Set3D(root);
        renderer->Offscreen_SetRenderTargetSize(OffscreenMenuSize::kFullFrame);
        renderer->Offscreen_SetDisplayMode(ScreenMode::kScreenAttached, nullptr, "Materials\\Interface\\HUDGlassFlat.BGEM");
        renderer->MainScreen_EnableScreenAttached3DMasking("HUDShadow", nullptr);
        renderer->Offscreen_SetPostEffect(PostEffect::kNone);
        renderer->Enable(true);
        using Construct = RE::Inventory3DManager* (*)(void*);
        static REL::Relocation<Construct> construct{ids::InventoryPreview::Construct};
        manager = construct(storage);
        manager->str3DRendererName = name;
        manager->centerOnBoundCenter = true;
        manager->disableInputUserCount = 1;
        manager->Begin3D();
        manager->SetModelScreenPosition({0.5F, 0.41F, 1.0F}, true);
        manager->SetModelScale(0.20F);
        spdlog::info("{} model preview initialized", rendererName);
    }
    ~Impl()
    {
        if (manager) {
            manager->End3D();
            using Destroy = void (*)(RE::Inventory3DManager*);
            static REL::Relocation<Destroy> destroy{ids::InventoryPreview::Destroy};
            destroy(manager);
        }
        if (renderer) {
            {
                const std::scoped_lock lock(previewsMutex);
                std::erase(previews, renderer);
            }
            renderer->Disable();
            renderer->Release();
        }
    }
    // Scales the model about its bound centre, which the manager has put on the screen point.
    static void Scale(LoadedModel& entry, float ratio)
    {
        auto* model = entry.model;
        const auto bound = ItemBound(model);
        const auto* parent = model->parent;
        const auto pivot = parent ? parent->world.rotate.Transpose() * (bound.center - parent->world.translate) * (1 / parent->world.scale) : bound.center;
        model->local.translate = pivot + (model->local.translate - pivot) * ratio;
        model->local.scale *= ratio;
        if (entry.lightOffset) entry.lightOffset->local.translate = model->local.translate;
        RE::NiUpdateData update;
        model->Update(update);
    }
    bool Capture(LoadedModel& entry)
    {
        auto* model = entry.model;
        if (!entry.camera) return false;
        model->local.translate = entry.finishPosition;
        model->local.rotate = Rotation(entry.finishRotation);
        if (entry.lightOffset) entry.lightOffset->local.translate = entry.finishPosition;
        RE::NiUpdateData update;
        model->Update(update);
        auto bound = ItemBound(model);
        const auto& frustum = entry.camera->viewFrustum;
        // The manager stands a bound-placed model its radius times the depth from the camera, but the renderer's lights
        // (fInventoryMenuLight*) are fixed points with a fixed reach: a model past kLitRadius (a boat, a settlement
        // structure) stood beyond them and drew black. It is brought in along its line of sight to where a model of that
        // radius stands; Scale then fits it.
        if (!frustum.ortho && bound.fRadius > kLitRadius) {
            const auto shift = (bound.center - entry.camera->world.translate) * (kLitRadius / bound.fRadius - 1);
            const auto* parent = model->parent;
            model->local.translate += parent ? parent->world.rotate.Transpose() * shift * (1 / parent->world.scale) : shift;
            model->Update(update);
            bound = ItemBound(model);
        }
        const float halfHeight = (frustum.top - frustum.bottom) / 2;
        const float distance = frustum.ortho ? 1.0F : (bound.center - entry.camera->world.translate).Length();
        const float size = bound.fRadius / (distance * halfHeight);
        if (!(size > 0) || !std::isfinite(size)) return false;
        float depthScale = 1;
        if (!frustum.ortho) {
            const auto& depth = entry.camera->worldToCam[3];
            const float nearest = bound.center.x * depth[0] + bound.center.y * depth[1] +
                bound.center.z * depth[2] + depth[3] - rewardSize * distance * halfHeight;
            if (!(nearest > 0) || !std::isfinite(nearest)) return false;
            // Small armor's radius-based placement can lie entirely inside the UI camera's near plane.
            depthScale = std::max(1.0F, (frustum.near + 1) / nearest);
            const auto shift = (bound.center - entry.camera->world.translate) * (depthScale - 1);
            const auto* parent = model->parent;
            model->local.translate += parent ? parent->world.rotate.Transpose() * shift * (1 / parent->world.scale) : shift;
            model->Update(update);
        }
        Scale(entry, rewardSize / size * depthScale);
        entry.finished = true;
        return true;
    }
    void Resize(float size)
    {
        const auto models = LoadedModels(*manager);
        if (posed && !models.empty() && models.back().model == posed && size != rewardSize) Scale(models.back(), size / rewardSize);
        rewardSize = size;
    }
    // A freshly loaded model draws at the manager's own, much larger size until Capture scales it: it stays culled
    // until then, or it flashes oversized for the frames between its load and its pose.
    void HideUnposed()
    {
        const auto models = LoadedModels(*manager);
        if (!models.empty() && models.back().model && models.back().model != posed) models.back().model->flags.flags |= kAppCulled;
    }
    void Pose()
    {
        const auto models = LoadedModels(*manager);
        if (models.empty()) { posed = nullptr; return; }
        auto& entry = models.back();
        if (!entry.model) return;
        const auto now = std::chrono::steady_clock::now();
        if (entry.model != posed) {
            // Still the outgoing item's model.
            if (manager->loadTask) return;
            if (!Capture(entry)) {
                entry.model->flags.flags |= kAppCulled;
                return;
            }
            entry.model->flags.flags &= ~kAppCulled;
            posed = entry.model;
        } else {
            // The Pip-Boy's own turn: it pivots on the bound without lights, particles and sight glows
            // (nsInventory3DManager::CalcWorldBound) and re-centres every step, so nothing orbits.
            // Capped so a pause or hitch does not jump the turn.
            const RE::NiPoint2 turn{ std::min(std::chrono::duration<float>(now - spinTime).count(), 0.1F) * kTurn / kSpinSeconds, 0 };
            using Rotate = void (*)(RE::Inventory3DManager*, const RE::NiPoint2*);
            static REL::Relocation<Rotate> rotate{ids::InventoryPreview::RotateModel};
            rotate(manager, &turn);
        }
        spinTime = now;
    }
};

// The engine loads an item's model into a plain reference. Given an actor's base it builds only the skeleton, and mods that
// take any reference with such a base for an Actor (Classic Holstered Weapons) crash on it.
bool Loadable(const RE::TESBoundObject* item) { return item && !item->Is(RE::ENUM_FORM_ID::kNPC_, RE::ENUM_FORM_ID::kLVLN); }

ModelPreview::ModelPreview() = default;
ModelPreview::~ModelPreview() = default;
void ModelPreview::Display()
{
    if (!impl_ || !impl_->manager) return;
    const KeepVatsTargets keep;
    using Display = void (*)(RE::Inventory3DManager*);
    static REL::Relocation<Display> display{RE::ID::Inventory3DManager::Display};
    display(impl_->manager);
    // Reward previews are placed by Pose; a model the display just finished loading is not yet.
    if (impl_->manager->useBoundForScale) impl_->HideUnposed();
}
bool ModelPreview::Show(RE::TESBoundObject* item, const RE::ExtraDataList* extra, float x, float y,
                   const char* rendererName, RE::UI_DEPTH_PRIORITY depth, float screenSize, bool)
{
    if (!std::isfinite(screenSize) || screenSize <= 0 || screenSize > 1) return false;
    if (!Loadable(item)) {
        Close();
        return false;
    }
    const KeepVatsTargets keep;
    if (!impl_) {
        impl_ = std::make_unique<Impl>(rendererName, depth);
        // Centred on and placed by the model's bound, so weapons, armor and power armor come out alike.
        if (impl_->manager) impl_->manager->useBoundForScale = true;
    }
    if (!impl_->manager) return false;
    impl_->Resize(screenSize);
    impl_->renderer->Enable(true);
    impl_->manager->SetModelScreenPosition({x, y, kRewardDepth}, true);
    if (impl_->shown != item || impl_->shownExtra != extra) {
        using Load = void (*)(RE::Inventory3DManager*, RE::TESForm*, const RE::ExtraDataList*, std::uint32_t);
        static REL::Relocation<Load> load{RE::ID::Inventory3DManager::LoadInventoryItem};
        load(impl_->manager, item, extra, 1);
        impl_->shown = item;
        impl_->shownExtra = extra;
        // The manager keeps recent models and puts one it shows again back at its own scale, under the same pointer.
        impl_->posed = nullptr;
    }
    impl_->Pose();
    const auto models = LoadedModels(*impl_->manager);
    return !models.empty() && models.back().model && models.back().model == impl_->posed;
}
RE::NiAVObject* ModelPreview::PollModel(RE::TESBoundObject* item, const RE::ExtraDataList* extra, const char* rendererName)
{
    if (!Loadable(item)) return nullptr;
    const KeepVatsTargets keep;
    if (!impl_) impl_ = std::make_unique<Impl>(rendererName, RE::UI_DEPTH_PRIORITY::kStandard3DModel);
    if (!impl_->manager) return nullptr;
    Hide();
    if (impl_->shown != item || impl_->shownExtra != extra) {
        impl_->manager->ClearModel();
        using Load = void (*)(RE::Inventory3DManager*, RE::TESForm*, const RE::ExtraDataList*, std::uint32_t);
        static REL::Relocation<Load> load{RE::ID::Inventory3DManager::LoadInventoryItem};
        load(impl_->manager, item, extra, 1);
        impl_->shown = item;
        impl_->shownExtra = extra;
    }
    Display();
    Hide();
    if (impl_->manager->loadTask) return nullptr;
    const auto models = LoadedModels(*impl_->manager);
    return models.empty() ? nullptr : models.back().model;
}
void ModelPreview::Close()
{
    const KeepVatsTargets keep;
    impl_.reset();
}
void ModelPreview::Unload()
{
    if (!impl_ || !impl_->manager) return;
    const KeepVatsTargets keep;
    impl_->manager->ClearModel();
    impl_->shown = nullptr;
    impl_->shownExtra = nullptr;
}
void ModelPreview::Hide() { if (impl_ && impl_->renderer) impl_->renderer->Disable(); }
}
