#include "fusionframework/Game.h"
#include "fusionframework/PapyrusCompat.h"
#include "../GameIDs.h"
#include "GameplayInput.h"
#include "PlacementPrompts.h"
#include "Placement.h"
#include "Text.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Task.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionframework/InputHandlers.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <numbers>
#include <optional>
#include <utility>

// Workshop-style placement for a deployed power armor frame: a ticker
// thread posts to F4SE's main-thread task queue, so everything below Tick() runs on the game's
// main thread alongside the MenuControls input handler and the load-game sink.
//
// The object being positioned is the real frame rather than a preview STAT: its armor pieces
// only render on the frame's own skeleton. The session moves the frame's saved location and
// loaded 3D each tick and hands the final coordinates back to Papyrus, which re-parents the
// frame with MoveTo; a cancelled session hands the frame back to be stored again.

namespace fusionframework::powerarmor::placement {
namespace {

constexpr float kRotateDegreesPerSecond{ 90.0F };
constexpr float kDefaultDistance{ 250.0F };
// Pulled closer, the frame entered the crosshair's activation reach (fActivatePickLength, 150) and
// a menu opened over the session, which closed it. 220 keeps its near side (a bounds corner reaches
// 51 units from its origin) out of reach at any rotation.
constexpr float kMinDistance{ 220.0F };
constexpr float kMaxDistance{ 600.0F };
constexpr int   kMaxGroundCasts{ 32 };
// The ground ray starts this far above the player's feet, or under the ceiling over the player if
// that is lower; the ceiling probe starts inside the player's own capsule, which it ignores.
constexpr float kGroundCastHeight{ 256.0F };
constexpr float kCeilingProbeStart{ 64.0F };
constexpr auto  kTickInterval{ std::chrono::milliseconds{ 16 } };
// The token is dropped from the Pip-Boy, so the request normally arrives while a menu is up.
// The session opens once the menu closes, or gives the frame back after this long.
constexpr auto  kPendingTimeout{ std::chrono::seconds{ 30 } };

constexpr float kRadiansToDegrees{ 180.0F / std::numbers::pi_v<float> };
constexpr float kDegreesToRadians{ std::numbers::pi_v<float> / 180.0F };


constexpr const char*   kPreviewShaderPlugin{ "Fallout4.esm" };
constexpr std::uint32_t kPreviewShaderID{ 0x183AFB };  // HologramShaunFXS: edge glow only, no sound
constexpr float         kPreviewShaderFullTime{ 22.0F };
constexpr const char*   kPlacedSound{ "UIWorkshopModeItemPutDownMetal3Large" };

ConfirmFn g_onConfirm;
CancelFn  g_onCancel;
bool      g_installed{ false };

std::atomic<bool> g_open{ false };
std::atomic<bool> g_pending{ false };

std::mutex                            g_pendingLock;
RE::ObjectRefHandle                   g_pendingFrame;
RE::ObjectRefHandle                   g_pendingToken;
std::chrono::steady_clock::time_point g_pendingSince;

RE::ObjectRefHandle g_frame;
RE::ObjectRefHandle g_token;
RE::TESObjectCELL*  g_cellAtOpen{ nullptr };
std::uint32_t       g_worldspaceAtOpen{ 0 };

float        g_rotationDegrees{ 0.0F };
float        g_rotateLeft{ 0.0F };
float        g_rotateRight{ 0.0F };
float        g_holdDistance{ kDefaultDistance };
float        g_lastYawDegrees{ 0.0F };
auto         g_lastTick = std::chrono::steady_clock::now();
bool         g_lastValid{ false };
bool         g_validityReported{ false };
RE::NiPoint3 g_lastHit;

// Disabling the wheel's ZoomIn/ZoomOut in SessionInput does not stop the
// camera, so kWheelZoom is switched off at the engine while placing. SessionInput reads the raw
// event, so the wheel still adjusts distance.
RE::BSTSmartPointer<RE::BSInputEnableLayer> g_wheelZoomLock;

// Identity of the loaded 3D the green shader was applied to; compared, never dereferenced.
RE::NiAVObject* g_tinted3D{ nullptr };

// menuMode/itemMenuMode count open menus and
// Main::freezeTime is the engine's pause flag.
bool IsBlocked()
{
    auto* ui = RE::UI::GetSingleton();
    if (ui && (ui->menuMode > 0 || ui->itemMenuMode.load_unchecked() > 0 || fusionui::fo4::menurefs::IsOpen("WorkshopMenu"))) {
        return true;
    }
    auto* main = RE::Main::GetSingleton();
    return main && main->freezeTime;
}

float NormalizeDegrees(float a_degrees)
{
    const float wrapped = std::fmod(a_degrees, 360.0F);
    return wrapped < 0.0F ? wrapped + 360.0F : wrapped;
}

float CurrentYawDegrees()
{
    auto*       player = RE::PlayerCharacter::GetSingleton();
    const float facing = player ? player->data.angle.z * kRadiansToDegrees : 0.0F;
    return NormalizeDegrees(facing + g_rotationDegrees);
}

std::uint32_t WorldspaceOf(const RE::TESObjectCELL* a_cell)
{
    return (a_cell && !a_cell->IsInterior() && a_cell->worldSpace) ? a_cell->worldSpace->GetFormID()
                                                                   : std::uint32_t{ 0 };
}

struct SiteVerdict
{
    RE::NiPoint3 point{};
    bool         valid{ false };
    const char*  reason{ "no player" };
};

bool IsPartOf(const RE::NiAVObject* a_object, const RE::NiAVObject* a_root)
{
    for (auto* node = a_object; node; node = node->parent) {
        if (node == a_root) {
            return true;
        }
    }
    return false;
}

// Height of the first Static/AnimStatic/Terrain/Ground hit on a vertical segment. The frame's own
// collision stands at the hold point, so hits on it are stepped past: stopping on it put the frame
// on its own head one tick and back on the ground the next, so it flickered.
std::optional<float> PickHeight(RE::TESObjectCELL* a_cell, RE::NiPoint3 a_start, const RE::NiPoint3& a_end,
                                const RE::NiAVObject* a_frame3D)
{
    const float step = a_end.z < a_start.z ? -1.0F : 1.0F;
    for (int cast = 0; cast < kMaxGroundCasts && (a_end.z - a_start.z) * step > 0.0F; ++cast) {
        RE::bhkPickData pick;
        pick.SetStartEnd(a_start, a_end);
        pick.allowFailedPicks = false;
        pick.customCollideLayers =
            (1ULL << std::to_underlying(RE::COL_LAYER::kStatic)) |
            (1ULL << std::to_underlying(RE::COL_LAYER::kAnimStatic)) |
            (1ULL << std::to_underlying(RE::COL_LAYER::kTerrain)) |
            (1ULL << std::to_underlying(RE::COL_LAYER::kGround));
        (void)a_cell->Pick(pick);
        const float rayLength = pick.castQuery.m_ray.m_direction.w;
        if (pick.pickFailed || !pick.result.hitResult.val() || !std::isfinite(rayLength) ||
            rayLength <= 0.0F) {
            return std::nullopt;
        }
        const float fraction = pick.result.fraction.val() / rayLength;
        if (!std::isfinite(fraction) || fraction < 0.0F || fraction > 1.0F) {
            return std::nullopt;
        }
        const float hitZ = a_start.z + (a_end.z - a_start.z) * fraction;
        if (a_frame3D && IsPartOf(pick.GetNiAVObject(), a_frame3D)) {
            a_start.z = hitZ + step;
            continue;
        }
        return hitZ;
    }
    return std::nullopt;
}

// Interiors are allowed: the only rule is loaded ground under the hold point.
// Indoors a ray from 256 above the player started on the roof or the floor above and stood the
// frame there, so the ground ray starts just under whatever is over the player's head.
SiteVerdict EvaluateSite(const RE::NiAVObject* a_frame3D)
{
    SiteVerdict verdict{};

    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) {
        return verdict;
    }

    const float        yaw = player->data.angle.z;
    const RE::NiPoint3 origin = player->data.location;
    verdict.point = RE::NiPoint3{ origin.x + std::sin(yaw) * g_holdDistance,
                                  origin.y + std::cos(yaw) * g_holdDistance, origin.z };

    verdict.reason = "no loaded ground";
    auto* cell = player->parentCell;
    if (!cell || !cell->IsAttached() || !cell->GetbhkWorld()) {
        return verdict;
    }

    float top = origin.z + kGroundCastHeight;
    if (const auto ceiling = PickHeight(cell, { origin.x, origin.y, origin.z + kCeilingProbeStart },
                                        { origin.x, origin.y, top }, a_frame3D)) {
        top = *ceiling - 1.0F;
    }
    const auto ground = PickHeight(cell, { verdict.point.x, verdict.point.y, top },
                                   { verdict.point.x, verdict.point.y, origin.z - 1024.0F }, a_frame3D);
    if (!ground) {
        return verdict;
    }
    verdict.point.z = *ground;
    verdict.valid = true;
    verdict.reason = "ok";
    return verdict;
}

void SuppressWheelZoom()
{
    auto* manager = RE::BSInputEnableManager::GetSingleton();
    if (manager && !g_wheelZoomLock) {
        manager->AllocateNewLayer(g_wheelZoomLock, "FusionFrameworkPowerArmorPlacement");
    }
    if (!g_wheelZoomLock) {
        spdlog::warn("pa placement: no input enable layer; the wheel also zooms the camera");
        return;
    }
    manager->EnableUserEvent(g_wheelZoomLock->layerID, RE::UserEvents::USER_EVENT_FLAG::kWheelZoom,
                             false, RE::UserEvents::SENDER_ID::kMenu);
}

RE::TESEffectShader* PreviewShader()
{
    static RE::TESEffectShader* const shader = [] {
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* found =
            data ? fusionframework::forms::LookupForm<RE::TESEffectShader>(kPreviewShaderID, kPreviewShaderPlugin) : nullptr;
        if (!found) {
            spdlog::warn("pa placement: preview shader {:06X} not found in {}; placing untinted",
                         kPreviewShaderID, kPreviewShaderPlugin);
        }
        return found;
    }();
    return shader;
}

bool IsPowerArmorFrame(const RE::ObjectRefHandle& a_handle)
{
    const auto  ref = a_handle.get();
    const auto* base = ref ? ref->GetObjectReference() : nullptr;
    return base && base->Is(RE::ENUM_FORM_ID::kFURN);
}

template <class Matches>
void FinishTint(Matches a_matches)
{
    auto* shader = PreviewShader();
    auto* lists = RE::ProcessLists::GetSingleton();
    if (!shader || !lists) {
        return;
    }
    lists->ForEachShaderEffect([&](RE::ShaderReferenceEffect* a_effect) {
        if (!a_effect->finished && a_effect->effectData == shader && a_matches(a_effect->target)) {
            a_effect->finished = true;
            // A finished effect only starts to fade once these pass the shader's full-alpha time (20 s).
            a_effect->age += kPreviewShaderFullTime;
            a_effect->alphaTimer += kPreviewShaderFullTime;
            a_effect->effectShaderAge += kPreviewShaderFullTime;
        }
        return RE::BSContainer::ForEachResult::kContinue;
    });
}

void StopTint()
{
    g_tinted3D = nullptr;
    FinishTint([](const RE::ObjectRefHandle& a_target) { return a_target == g_frame; });
}

// A ShaderReferenceEffect keeps the 3D it was applied to, so a rebuilt frame needs a fresh one.
void EnsureTint(RE::TESObjectREFR* a_frame, RE::NiAVObject* a_root)
{
    if (a_root == g_tinted3D) {
        return;
    }
    StopTint();
    g_tinted3D = a_root;
    if (auto* shader = PreviewShader(); shader && !a_frame->ApplyEffectShader(shader)) {
        spdlog::warn("pa placement: preview shader did not apply to frame {:08X}", a_frame->GetFormID());
    }
}

void ShowHint()
{
    placementhud::Show(i18n::Text("Power Armor"), i18n::Text("Walk and look to position"), placementhud::BasePrompts());
}

// The frame's bones carry NP physics bodies (bhkPhysicsSystem). Moving the root node alone, as the
// a static preview would, left them posed where the frame was enabled, and
// Update3DPosition's bhkWorld warp does not reach them: the frame flickered between both places.
// Papyrus SetPosition resets them with this after moving the 3D, so the tick does the same.
void ResetPhysics(RE::NiAVObject* a_root)
{
    static REL::Relocation<void (*)(RE::NiAVObject*, bool)> resetSim{ ids::PowerArmor::ResetSim };
    resetSim(a_root, true);
}

struct PendingRefs
{
    RE::ObjectRefHandle frame;
    RE::ObjectRefHandle token;
};

PendingRefs TakePending()
{
    const std::lock_guard lock{ g_pendingLock };
    PendingRefs           refs{ g_pendingFrame, g_pendingToken };
    g_pendingFrame.reset();
    g_pendingToken.reset();
    g_pending.store(false);
    return refs;
}

void Close()
{
    if (!g_open.exchange(false)) {
        return;
    }
    g_wheelZoomLock.reset();
    placementhud::Hide();
    StopTint();
    if (auto* controls = RE::ControlMap::GetSingleton()) {
        controls->PopInputContext(RE::UserEvents::INPUT_CONTEXT_ID::kWorkshop);
    }
    g_frame.reset();
    g_token.reset();
    g_cellAtOpen = nullptr;
    spdlog::info("pa placement: closed");
}

void Cancel(RE::TESObjectREFR* a_frame, RE::TESObjectREFR* a_token, const char* a_why)
{
    Close();
    spdlog::info("pa placement: cancelled ({})", a_why);
    if (g_onCancel) {
        g_onCancel(a_frame, a_token);
    }
}

void CancelOpen(const char* a_why)
{
    const auto frame = g_frame.get();
    const auto token = g_token.get();
    Cancel(frame.get(), token.get(), a_why);
}

void Confirm()
{
    if (!g_lastValid) {
        placementhud::Status(i18n::Text("You cannot place your Power Armor here."));
        return;
    }
    const auto      frame = g_frame.get();
    const auto      token = g_token.get();
    const Confirmed result{ frame.get(), token.get(), g_lastHit.x, g_lastHit.y, g_lastHit.z,
                            g_lastYawDegrees };
    Close();
    RE::UIUtils::PlayMenuSound(kPlacedSound);
    spdlog::info("pa placement: confirmed at ({:.0f}, {:.0f}, {:.0f}) yaw {:.0f}", result.x,
                 result.y, result.z, result.angleZ);
    if (g_onConfirm) {
        g_onConfirm(result);
    }
}

void OpenPending()
{
    const auto refs = TakePending();
    const auto frame = refs.frame.get();
    const auto token = refs.token.get();
    auto*      player = RE::PlayerCharacter::GetSingleton();
    auto*      controls = RE::ControlMap::GetSingleton();
    if (!frame || frame->IsDeleted() || !player || !player->parentCell || !controls) {
        Cancel(frame.get(), token.get(), "frame or player unavailable");
        return;
    }

    g_frame = refs.frame;
    g_token = refs.token;
    g_cellAtOpen = player->parentCell;
    g_worldspaceAtOpen = WorldspaceOf(g_cellAtOpen);
    g_rotationDegrees = 0.0F;
    g_rotateLeft = 0.0F;
    g_rotateRight = 0.0F;
    g_holdDistance = kDefaultDistance;
    g_lastTick = std::chrono::steady_clock::now();
    g_lastValid = false;
    g_validityReported = false;
    g_lastHit = RE::NiPoint3{};

    controls->PushInputContext(RE::UserEvents::INPUT_CONTEXT_ID::kWorkshop);
    SuppressWheelZoom();
    g_open.store(true);
    ShowHint();
    spdlog::info("pa placement: opened for frame {:08X} in {}", frame->GetFormID(),
                 g_worldspaceAtOpen ? "exterior" : "interior");
}

void Tick()
{
    if (g_pending.load() && !g_open.load()) {
        if (IsBlocked() || !gameplayinput::Available()) {
            if (std::chrono::steady_clock::now() - g_pendingSince > kPendingTimeout) {
                const auto refs = TakePending();
                const auto frame = refs.frame.get();
                const auto token = refs.token.get();
                Cancel(frame.get(), token.get(), "menu stayed open");
            }
            return;
        }
        OpenPending();
    }
    if (!g_open.load()) {
        return;
    }

    if (IsBlocked()) {
        std::string menus;
        if (auto* ui = RE::UI::GetSingleton()) {
            for (const auto& menu : ui->menuStack) {
                if (menu) {
                    menus += std::format("{}{}", menus.empty() ? "" : ", ", menu->menuName.c_str());
                }
            }
        }
        spdlog::info("pa placement: menus open: {}", menus);
        CancelOpen("menu opened");
        return;
    }

    auto*      player = RE::PlayerCharacter::GetSingleton();
    const auto frame = g_frame.get();
    if (!player || !frame || frame->IsDeleted()) {
        CancelOpen("frame or player lost");
        return;
    }
    auto* cell = player->parentCell;
    if (WorldspaceOf(cell) != g_worldspaceAtOpen || (g_worldspaceAtOpen == 0 && cell != g_cellAtOpen)) {
        CancelOpen("left the area");
        return;
    }

    const auto  now = std::chrono::steady_clock::now();
    const float elapsed = std::min(std::chrono::duration<float>(now - g_lastTick).count(), 0.1F);
    g_lastTick = now;
    g_rotationDegrees = NormalizeDegrees(
        g_rotationDegrees + (g_rotateRight - g_rotateLeft) * kRotateDegreesPerSecond * elapsed);

    const auto verdict = EvaluateSite(frame->Get3D());
    if (!g_validityReported || verdict.valid != g_lastValid) {
        g_validityReported = true;
        spdlog::info("pa placement: site {} ({}) at ({:.0f}, {:.0f}, {:.0f})",
                     verdict.valid ? "valid" : "invalid", verdict.reason, verdict.point.x,
                     verdict.point.y, verdict.point.z);
    }
    g_lastValid = verdict.valid;
    g_lastHit = verdict.point;
    g_lastYawDegrees = CurrentYawDegrees();

    frame->SetLocationOnReference(g_lastHit);
    const RE::NiPoint3 angles{ 0.0F, 0.0F, g_lastYawDegrees * kDegreesToRadians };
    frame->SetAngleOnReference(angles);
    if (auto* root = frame->Get3D()) {
        // The reference setters record save-state changes; they do not move the loaded 3D.
        root->local.translate = g_lastHit;
        root->local.rotate.FromEulerAnglesXYZ(angles);
        ResetPhysics(root);
        RE::NiUpdateData update;
        root->Update(update);
        EnsureTint(frame.get(), root);
    }
}

// Started on the first Begin and left running: while nothing is pending or open the loop is
// two atomic loads per interval, and stopping the thread from a task it posted would deadlock.
void StartTicker()
{
    static std::once_flag ticking;
    std::call_once(ticking, [] { fusionframework::task::Every(kTickInterval, [] { return g_open.load() || g_pending.load(); }, Tick); });
}

class SessionInput : public RE::BSInputEventUser
{
public:
    static SessionInput* GetSingleton()
    {
        static SessionInput singleton;
        return std::addressof(singleton);
    }

    bool ShouldHandleEvent(const RE::InputEvent* a_event) override
    {
        return g_open.load() && a_event && a_event->eventType == RE::INPUT_EVENT_TYPE::kButton;
    }

    void OnButtonEvent(const RE::ButtonEvent* a_event) override
    {
        if (!a_event || !g_open.load()) {
            return;
        }

        const auto& event = a_event->QRawUserEvent();
        if (event == "LTrigger" || event == "RTrigger") {
            (event == "LTrigger" ? g_rotateLeft : g_rotateRight) = a_event->QAnalogValue();
        } else if (event == "Accept" || event == "Activate") {
            if (a_event->QJustPressed()) {
                Confirm();
            }
        } else if (event == "Cancel" || event == "UIMenuCancel" || event == "CloseMenu") {
            if (a_event->QJustPressed()) {
                CancelOpen("cancelled by player");
            }
        } else if (event == "ZoomIn" || event == "ZoomOut") {
            if (a_event->QPressed()) {
                g_holdDistance = std::clamp(
                    g_holdDistance + (event == "ZoomIn" ? -20.0F : 20.0F), kMinDistance, kMaxDistance);
            }
        } else {
            return;
        }
        const_cast<RE::ButtonEvent*>(a_event)->disabled = true;
    }
};

// A loaded save carries its own frame state, so neither callback fires.
class LoadWatch : public RE::BSTEventSink<RE::TESLoadGameEvent>
{
public:
    static LoadWatch* GetSingleton()
    {
        static LoadWatch singleton;
        return std::addressof(singleton);
    }

    RE::BSEventNotifyControl ProcessEvent(
        const RE::TESLoadGameEvent&,
        RE::BSTEventSource<RE::TESLoadGameEvent>*) override
    {
        (void)TakePending();
        Close();
        // A game saved while placing restores the tint with no session left to end it.
        FinishTint(IsPowerArmorFrame);
        return RE::BSEventNotifyControl::kContinue;
    }
};

} // namespace

bool Install(ConfirmFn a_onConfirm, CancelFn a_onCancel)
{
    g_onConfirm = std::move(a_onConfirm);
    g_onCancel = std::move(a_onCancel);
    if (g_installed) {
        return true;
    }

    auto* menuControls = RE::MenuControls::GetSingleton();
    auto* loadGameSource = RE::TESLoadGameEvent::GetEventSource();
    if (!menuControls || !loadGameSource) {
        spdlog::error("pa placement: MenuControls or load-game events unavailable; NOT installed");
        return false;
    }

    fusionframework::input::Register(SessionInput::GetSingleton());
    loadGameSource->RegisterSink(LoadWatch::GetSingleton());

    g_installed = true;
    spdlog::info("pa placement: installed");
    return true;
}

bool Begin(RE::TESObjectREFR* a_frame, RE::TESObjectREFR* a_token)
{
    if (!g_installed || !a_frame || !a_token) {
        return false;
    }
    if (g_open.load() || g_pending.load()) {
        return false;
    }
    {
        const std::lock_guard lock{ g_pendingLock };
        g_pendingFrame = a_frame->GetHandle();
        g_pendingToken = a_token->GetHandle();
        g_pendingSince = std::chrono::steady_clock::now();
    }
    g_pending.store(true);
    StartTicker();
    spdlog::info("pa placement: requested for frame {:08X}", a_frame->GetFormID());
    return true;
}

bool IsOpen()
{
    return g_open.load() || g_pending.load();
}

} // namespace fusionframework::powerarmor::placement
