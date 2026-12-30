#include <F4SE/F4SE.h>
#include <RE/Fallout.h>

#include "game/Host.h"
#include "fusionframework/Version.h"
#include "core/GameTasks.h"
#include "core/MenuSound.h"
#include "game/GameState.h"
#include "game/InputCapture.h"
#include "game/RenderHooks.h"
#include "game/Tasks.h"
#include "game/PauseSettings.h"
#include "game/KeybindingsRuntime.h"
#include "game/PerfRuntime.h"
#include "perf/PerfHost.h"
#include "fusionui/Paths.h"
#include "fusionui/Tasks.h"
#include "fusionui/fo4/MenuRefs.h"
#include "fusionui/modern/Theme.h"

#include <spdlog/spdlog.h>

#include <cfloat>

#include <algorithm>
#include <cstring>
#include <utility>

namespace fusionui::game {
    namespace {
        FUSIONUI_ClientId ApiRegister(const FUSIONUI_ClientDesc* desc) noexcept {
            return desc ? Host::Get().RegisterClient(*desc) : 0;
        }
        std::uint32_t ApiOpen(FUSIONUI_ClientId id) noexcept { return Host::Get().Open(id) ? 1u : 0u; }
        void ApiClose(FUSIONUI_ClientId id) noexcept { Host::Get().Close(id); }
        std::uint32_t ApiOpenOver(FUSIONUI_ClientId id) noexcept { return Host::Get().Open(id, true) ? 1u : 0u; }
        std::uint32_t ApiIsOpen(FUSIONUI_ClientId id) noexcept { return Host::Get().IsOpen(id) ? 1u : 0u; }
        std::uint32_t ApiAvailable() noexcept { return Host::Get().Available() ? 1u : 0u; }
        std::uint32_t ApiActiveDevice() noexcept { return Host::Get().ActiveDevice(); }
        void ApiSetCursor(float x, float y) noexcept { Host::Get().SetCursor(x, y); }
        void ApiClaimPointer(FUSIONUI_ClientId id, float x0, float y0, float x1, float y1) noexcept {
            Host::Get().ClaimPointer(id, x0, y0, x1, y1);
        }
        void ApiSetPausesGame(FUSIONUI_ClientId id, std::uint32_t pausesGame) noexcept {
            Host::Get().SetPausesGame(id, pausesGame != 0);
        }
        void ApiQueueGameTask(void* user, FUSIONUI_TaskCallback run, FUSIONUI_TaskCallback destroy) noexcept {
            QueueLocalGameTask(core::OwnedGameTask(user, run, destroy));
        }
        std::uint32_t ApiSettingsPanels(FUSIONUI_SettingsPanel* panels, std::uint32_t capacity) noexcept {
            return Host::Get().SettingsPanels(panels, capacity);
        }
        std::uint32_t ApiOpenSettings(FUSIONUI_ClientId id) noexcept { return Host::Get().OpenSettings(id) ? 1u : 0u; }
        const char* ApiSettingsCategory(FUSIONUI_ClientId id) noexcept { return Host::Get().SettingsCategory(id); }
        void ApiSettingsSetIndex(FUSIONUI_ClientId id, const FUSIONUI_SettingsEntry* entries, std::uint32_t count) noexcept {
            try { Host::Get().SetSettingsIndex(id, entries, count); } catch (...) {}
        }
        std::uint32_t ApiSettingsSearch(const char* query, FUSIONUI_SettingsHit* out, std::uint32_t capacity) noexcept {
            try { return Host::Get().SearchSettings(query, out, capacity); } catch (...) { return 0; }
        }
        std::uint32_t ApiSettingsJump(FUSIONUI_ClientId id, const char* page, const char* label) noexcept {
            try { return Host::Get().JumpToSetting(id, page, label) ? 1u : 0u; } catch (...) { return 0; }
        }
        std::uint32_t ApiSettingsTakeJump(FUSIONUI_ClientId id, FUSIONUI_SettingsHit* out) noexcept {
            return out && Host::Get().TakeSettingsJump(id, *out) ? 1u : 0u;
        }
        std::uint32_t ApiRegisterKeybindings(const FUSIONUI_KeybindingProvider* provider) noexcept {
            try { return provider && KeybindingsRuntime::Register(*provider) ? 1u : 0u; }
            catch (...) { return 0; }
        }

        // A modal shown under a loading screen would take the game state mid-load: the world comes back
        // black and the UI cannot close. A load or the main menu therefore closes the focused modal.
        // The pause menu only hides it (Host::MenusChanged), to come back when the menu closes.
        class BlockingMenuWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            static BlockingMenuWatch* Get() { static BlockingMenuWatch watch; return &watch; }
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& e,
                                                  RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (e.menuName == RE::MainMenu::MENU_NAME) GameState::SetAtTitle(e.opening);
                if (e.menuName == RE::PauseMenu::MENU_NAME) {
                    GameState::SetPauseMenu(e.opening);
                    Host::Get().MenusChanged();
                }
                if (!e.opening) return RE::BSEventNotifyControl::kContinue;
                if (e.menuName == RE::LoadingMenu::MENU_NAME) Host::Get().CloseFocusedModal("loading screen");
                else if (e.menuName == RE::MainMenu::MENU_NAME) Host::Get().CloseFocusedModal("main menu");
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        float ClientWidth(float fallback, float& height) {
            RECT client{};
            if (auto* window = RenderHooks::Window(); window && ::GetClientRect(window, &client) && client.right > 0 &&
                                                      client.bottom > 0) {
                height = static_cast<float>(client.bottom - client.top);
                return static_cast<float>(client.right - client.left);
            }
            return fallback;
        }
    }

    const FUSIONUI_HostApi* HostApiTable() {
        static const FUSIONUI_HostApi table = [] {
            FUSIONUI_HostApi t{sizeof(FUSIONUI_HostApi), FUSIONUI_ABI_VERSION, &ApiRegister, &ApiOpen, &ApiClose,
                            &ApiIsOpen, &ApiAvailable, &ApiActiveDevice, &ApiSetCursor, &ApiSetPausesGame,
                            &ApiQueueGameTask, &ApiSettingsPanels, &ApiOpenSettings, &ApiSettingsCategory, &ApiRegisterKeybindings};
            perf::FillHostApi(t);
            t.settingsSetIndex = &ApiSettingsSetIndex;
            t.settingsSearch = &ApiSettingsSearch;
            t.settingsJump = &ApiSettingsJump;
            t.settingsTakeJump = &ApiSettingsTakeJump;
            t.openOver = &ApiOpenOver;
            t.claimPointer = &ApiClaimPointer;
            return t;
        }();
        return &table;
    }

    void StartHost(bool early) {
        if (early && !(RE::UI::GetSingleton() && RE::MenuControls::GetSingleton() && RenderHooks::RendererReady())) return;
        Host::Get().Start();
    }

    namespace {
        REL::Relocation<void (*)(RE::IMenu*, float, std::uint64_t)> advanceMainMenu;

        // The main menu runs ~20 s before kGameDataReady, and at kInputLoaded there is no swap chain yet.
        void AdvanceMainMenu(RE::IMenu* menu, float delta, std::uint64_t time) {
            StartHost(true);
            RenderHooks::CheckPresenting();
            advanceMainMenu(menu, delta, time);
        }
    }

    void ArmEarlyStart() {
        REL::Relocation<std::uintptr_t> table{RE::VTABLE::MainMenu[0]};
        advanceMainMenu = table.write_vfunc(0x04, AdvanceMainMenu);
    }

    // MenuCursor is in window-client pixels; the render target can differ in size.
    void CursorToPixels(float rawX, float rawY, float width, float height, float& x, float& y) {
        float clientHeight = height;
        const float clientWidth = ClientWidth(width, clientHeight);
        x = rawX * width / clientWidth;
        y = rawY * height / clientHeight;
    }

    void PixelsToCursor(float x, float y, float width, float height, float& rawX, float& rawY) {
        float clientHeight = height;
        const float clientWidth = ClientWidth(width, clientHeight);
        rawX = width > 0 ? x * clientWidth / width : x;
        rawY = height > 0 ? y * clientHeight / height : y;
    }

    // Built by the first client to register, so every panel finds its section.
    Host::Host() { settings_.SetSections(core::ReadSettingsSections(AssetDir() / "Sections")); }

    Host& Host::Get() {
        static Host host;
        return host;
    }

    void Host::Start() {
        if (std::exchange(started_, true)) return;
        KeybindingsRuntime::Start();
        PerfRuntime::Start();
        GameState::RegisterMenu();
        PauseSettings::Install();
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->RegisterSink<RE::MenuOpenCloseEvent>(BlockingMenuWatch::Get());
            // The host can start from the title menu's own advance, after its open event.
            GameState::SetAtTitle(fusionui::fo4::menurefs::IsOpen<RE::MainMenu>());
            GameState::SetPauseMenu(fusionui::fo4::menurefs::IsOpen<RE::PauseMenu>());
        }
        InputCapture::Install();
        // Screens draw on the render thread; the sound plays on the game's.
        core::menusound::SetPlayer([](const char* id) { QueueGameTask([id] { RE::UIUtils::PlayMenuSound(id); }); });
        RenderHooks::Install();
        spdlog::info("FusionUI host started ({}.{}.{})", FUSIONFRAMEWORK_VERSION_MAJOR, FUSIONFRAMEWORK_VERSION_MINOR, FUSIONFRAMEWORK_VERSION_PATCH);
    }

    Host::Client* Host::Find(FUSIONUI_ClientId id) {
        return id >= 1 && id <= clients_.size() ? &clients_[id - 1] : nullptr;
    }

    FUSIONUI_ClientId Host::RegisterClient(const FUSIONUI_ClientDesc& desc) {
        if (desc.size < FUSIONUI_CLIENTDESC_MIN_SIZE || !desc.render) return 0;
        std::scoped_lock guard(mutex_);
        Client client;
        std::memcpy(&client.desc, &desc, std::min<std::size_t>(desc.size, sizeof(client.desc)));
        client.desc.size = sizeof(FUSIONUI_ClientDesc);
        client.name = desc.name ? desc.name : "";
        const auto id = focus_.Add(desc.kind == FUSIONUI_KIND_OVERLAY ? core::ClientKind::Overlay : core::ClientKind::Modal,
                                   core::SettingsRegistry::PausesGame(desc));
        clients_.push_back(std::move(client));
        clients_.back().desc.name = clients_.back().name.c_str();
        settings_.Add(id, desc);
        spdlog::info("FusionUI: registered client '{}' (id {})", clients_.back().name, id);
        return id;
    }

    bool Host::Open(FUSIONUI_ClientId id, bool over) {
        bool settings{}, modal{}, opensAtTitle{};
        {
            std::scoped_lock guard(mutex_);
            settings = settings_.Contains(id);
            if (const auto* client = Find(id)) {
                modal = client->desc.kind != FUSIONUI_KIND_OVERLAY;
                opensAtTitle = (client->desc.flags & FUSIONUI_FLAG_OPENS_AT_TITLE) != 0;
            }
        }
        if (settings) return OpenSettings(id);
        // Read before mutex_: the reasons take the UI's menu lock.
        const char* blocked = !modal                ? nullptr
                              : !Available()        ? "the game's frames do not reach FusionUI"
                              : opensAtTitle        ? GameState::SettingsBlockedReason()
                                                    : GameState::ModalBlockedReason();
        FUSIONUI_ClientDesc notify{}, covered{};
        bool overlay{};
        {
            std::scoped_lock guard(mutex_);
            const auto* client = Find(id);
            overlay = client && client->desc.kind == FUSIONUI_KIND_OVERLAY;
            if (client && !overlay && blocked) {
                spdlog::info("FusionUI: '{}' not opened: {}", client->name, blocked);
                return false;
            }
            const auto previous = focus_.Focused();
            // A modal the pause menu hides stays open under one opened now, such as a pause-menu row's window.
            if (previous && previous != id && !HoldsGameState()) over = true;
            if (!(over ? focus_.OpenOver(id) : focus_.Open(id))) return false;
            wantsGameState_ = HoldsGameState();
            anyOpen_ = !focus_.RenderOrder().empty();
            if (previous != id && focus_.Focused() == id) {
                if (const auto* c = Find(id)) notify = c->desc;
                if (const auto* c = Find(previous)) covered = c->desc;
            }
        }
        // Overlays open from any thread and never change focus, so the game state stays as it is.
        if (!overlay) ApplyGameState();
        if (covered.focusChanged) covered.focusChanged(covered.user, 0);
        if (notify.focusChanged) notify.focusChanged(notify.user, 1);
        return true;
    }

    std::uint32_t Host::SettingsPanels(FUSIONUI_SettingsPanel* panels, std::uint32_t capacity) {
        std::scoped_lock guard(mutex_);
        return settings_.Panels(panels, capacity);
    }
    const char* Host::SettingsCategory(FUSIONUI_ClientId id) {
        std::scoped_lock guard(mutex_);
        return settings_.Category(id);
    }
    std::filesystem::path Host::SettingsSectionLogo(std::string_view category) {
        std::scoped_lock guard(mutex_);
        return settings_.SectionLogo(category);
    }
    void Host::SetSettingsIndex(FUSIONUI_ClientId id, const FUSIONUI_SettingsEntry* entries, std::uint32_t count) {
        std::scoped_lock guard(mutex_);
        settings_.SetIndex(id, entries, count);
    }
    std::uint32_t Host::SearchSettings(const char* query, FUSIONUI_SettingsHit* out, std::uint32_t capacity) {
        std::scoped_lock guard(mutex_);
        return settings_.Search(query ? query : "", out, capacity);
    }
    bool Host::JumpToSetting(FUSIONUI_ClientId id, const char* page, const char* label) {
        {
            std::scoped_lock guard(mutex_);
            if (!settings_.Contains(id)) return false;
            settings_.QueueJump(id, page ? page : "", label ? label : "");
        }
        return OpenSettings(id);
    }
    bool Host::TakeSettingsJump(FUSIONUI_ClientId id, FUSIONUI_SettingsHit& out) {
        std::scoped_lock guard(mutex_);
        return settings_.TakeJump(id, out);
    }

    bool Host::OpenSettings(FUSIONUI_ClientId id) {
        // Nothing would draw the panel, yet it would take the cursor and controls and hide the pause menu.
        if (!Available() || GameState::SettingsBlockedReason()) return false;
        FUSIONUI_ClientDesc closed{}, opened{};
        {
            std::scoped_lock guard(mutex_);
            if (!std::exchange(lastPanelLoaded_, true))
                settings_.Prefer(modern::theme::SavedWindowText("FUSIONUI_Settings", "LastPanel"));
            const auto target = settings_.Resolve(id);
            if (!target) return false;
            const auto current = focus_.Focused();
            if (current == target) return true;
            const bool panel = settings_.Contains(current);
            if (current && !panel && HoldsGameState()) return false;
            if (const auto* client = Find(current)) closed = client->desc;
            if (panel) focus_.Close(current);
            focus_.OpenOver(target);
            settings_.Select(target);
            modern::theme::SaveWindowText("FUSIONUI_Settings", "LastPanel", settings_.Label(target));
            wantsGameState_ = HoldsGameState();
            anyOpen_ = !focus_.RenderOrder().empty();
            opened = Find(target)->desc;
        }
        // Change panels without dropping the shared cursor, player-control lock or pause menu.
        ApplyGameState();
        if (closed.focusChanged) closed.focusChanged(closed.user, 0);
        if (opened.focusChanged) opened.focusChanged(opened.user, 1);
        return true;
    }

    void Host::Close(FUSIONUI_ClientId id) {
        FUSIONUI_ClientDesc notify{}, uncovered{};
        bool overlay{};
        {
            std::scoped_lock guard(mutex_);
            const auto* client = Find(id);
            overlay = client && client->desc.kind == FUSIONUI_KIND_OVERLAY;
            const bool wasFocused = id != 0 && focus_.Focused() == id;
            focus_.Close(id);
            std::erase_if(claims_, [id](const core::PointerClaim& claim) { return claim.client == id; });
            wantsGameState_ = HoldsGameState();
            anyOpen_ = !focus_.RenderOrder().empty();
            if (wasFocused) {
                translator_.ReleaseAll(pending_);
                pending_.clear();
                if (const auto* c = Find(id)) notify = c->desc;
                if (const auto* c = Find(focus_.Focused())) uncovered = c->desc;
            }
        }
        if (!overlay) ApplyGameState();
        if (notify.focusChanged) notify.focusChanged(notify.user, 0);
        if (uncovered.focusChanged) uncovered.focusChanged(uncovered.user, 1);
    }

    void Host::SetPausesGame(FUSIONUI_ClientId id, bool pausesGame) {
        {
            std::scoped_lock guard(mutex_);
            if (!focus_.SetPausesGame(id, pausesGame || settings_.Contains(id))) return;
        }
        ApplyGameState();
    }

    bool Host::HoldsGameState() {
        const auto* client = Find(focus_.Focused());
        return client && core::hud::ShowsOverMenus(GameState::PauseMenu(), {.mainMenu = GameState::AtTitle()}, client->desc.flags);
    }

    // A window under the focused one is still open, so it has to allow it too.
    bool Host::AllowsSaving() {
        const auto allows = [this](FUSIONUI_ClientId id) {
            const auto* client = Find(id);
            return client && (client->desc.flags & FUSIONUI_FLAG_ALLOWS_SAVING) != 0;
        };
        return allows(focus_.Focused()) && std::ranges::all_of(focus_.Below(), allows);
    }

    // Main thread (menu open / close events). No focus callbacks: the hidden modal keeps its focus and state for when it
    // shows again, and some clients start over on focus.
    void Host::MenusChanged() {
        {
            std::scoped_lock guard(mutex_);
            const bool holds = HoldsGameState();
            // Keys held as the menu took over are released; the client reads those releases when it shows again.
            if (wantsGameState_ && !holds) translator_.ReleaseAll(pending_);
            wantsGameState_ = holds;
        }
        ApplyGameState();
    }

    bool Host::IsOpen(FUSIONUI_ClientId id) {
        std::scoped_lock guard(mutex_);
        return focus_.IsOpen(id);
    }

    std::uint32_t Host::ActiveDevice() {
        std::scoped_lock guard(mutex_);
        return translator_.ActiveDevice();
    }

    bool Host::WantsGameState() { return wantsGameState_; }

    bool Host::FocusedCapturesCharacters() {
        std::scoped_lock guard(mutex_);
        const auto* client = Find(focus_.Focused());
        return client && (client->desc.flags & FUSIONUI_FLAG_CAPTURES_CHARACTERS) != 0;
    }

    void Host::SetCursor(float x, float y) {
        float width{}, height{};
        {
            std::scoped_lock guard(mutex_);
            width = lastWidth_;
            height = lastHeight_;
        }
        auto* cursor = RE::MenuCursor::GetSingleton();
        if (!cursor || width <= 0 || height <= 0) return;
        float rawX{}, rawY{};
        PixelsToCursor(x, y, width, height, rawX, rawY);
        cursor->cursorPosX = static_cast<std::int32_t>(rawX);
        cursor->cursorPosY = static_cast<std::int32_t>(rawY);
    }

    void Host::ClaimPointer(FUSIONUI_ClientId id, float x0, float y0, float x1, float y1) {
        std::scoped_lock guard(mutex_);
        claims_.push_back({id, x0, y0, x1, y1});
    }

    bool Host::ClaimClick() {
        const auto* cursor = RE::MenuCursor::GetSingleton();
        std::scoped_lock guard(mutex_);
        clickHeld_ = false;
        // Only CursorMenu (and the holotape) register the cursor; without one the press is a shot or a swing, wherever
        // the stale cursor position sits over a HUD hint.
        if (!cursor || cursor->registeredCursors == 0 || lastWidth_ <= 0 || lastHeight_ <= 0) return false;
        float x{}, y{};
        CursorToPixels(static_cast<float>(cursor->cursorPosX), static_cast<float>(cursor->cursorPosY), lastWidth_, lastHeight_, x, y);
        const auto target = core::ClaimAt(claims_, x, y);
        if (!target) return false;
        if (target != clickTarget_) clickEvents_.clear();
        clickTarget_ = target;
        clickHeld_ = true;
        clickEvents_.push_back({FUSIONUI_EV_MOUSE_BUTTON, 0, 1, 0.0F, 0.0F});
        return true;
    }

    void Host::ReleaseClick() {
        std::scoped_lock guard(mutex_);
        if (std::exchange(clickHeld_, false)) clickEvents_.push_back({FUSIONUI_EV_MOUSE_BUTTON, 0, 0, 0.0F, 0.0F});
    }

    // Main thread only (Open/Close are marshaled there). Never called under mutex_: the engine calls
    // below take input locks, and the input threads hold those locks while they call into the host.
    void Host::ApplyGameState() {
        bool wanted{}, pause{}, saving{};
        {
            std::scoped_lock guard(mutex_);
            wanted = HoldsGameState();
            saving = AllowsSaving();
            // No world to pause at the title menu, where only MOD SETTINGS and FUSIONUI_FLAG_OPENS_AT_TITLE modals open.
            pause = focus_.WantsPause() && !GameState::AtTitle();
        }
        if (wanted && !GameState::Active()) {
            InputCapture::EnsureFront();
            GameState::Enter(pause, saving);
        } else if (!wanted && GameState::Active()) {
            GameState::Leave();
        } else if (wanted) {
            GameState::Change(pause, saving);
        }
    }

    void Host::OnRawInput(const core::RawInput& input, bool events) {
        std::scoped_lock guard(mutex_);
        const auto before = translator_.ActiveDevice();
        if (events) translator_.Feed(input, pending_);
        else translator_.Observe(input);
        // Wheel encoding is unverified on some runtimes: log the first few raw wheel events.
        if (static int wheelLogs = 0; input.device == core::RawDevice::Mouse && (input.idCode == 0x800 || input.idCode == 0x900) && wheelLogs < 12) {
            ++wheelLogs;
            spdlog::info("FusionUI: wheel id 0x{:X} value {:.2f} held {:.3f}", input.idCode, input.value, input.heldSeconds);
        }
        if (translator_.ActiveDevice() != before)
            spdlog::info("FusionUI: active device -> {} (kind {} device {} id 0x{:X} value {:.2f} x {:.2f} y {:.2f})",
                         translator_.ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD ? "gamepad" : "keyboard/mouse",
                         static_cast<int>(input.kind), static_cast<int>(input.device), input.idCode, input.value,
                         input.x, input.y);
    }

    void Host::OnWindowFocus(bool focused) {
        bool reenter = false;
        bool pause = false;
        bool saving = false;
        {
            std::scoped_lock guard(mutex_);
            if (!focused) translator_.ReleaseAll(pending_);
            pending_.push_back({FUSIONUI_EV_FOCUS, 0, focused ? 1u : 0u, 0.0F, 0.0F});
            reenter = focused && HoldsGameState();
            pause = focus_.WantsPause();
            saving = AllowsSaving();
        }
        if (reenter)
            QueueGameTask([pause, saving] {
                if (!GameState::Active()) return;
                GameState::Leave();
                GameState::Enter(pause, saving);
            });
    }

    void Host::CloseFocusedModal(const char* reason) {
        for (;;) {
            FUSIONUI_ClientId focused{};
            {
                std::scoped_lock guard(mutex_);
                focused = focus_.Focused();
                if (const auto* c = Find(focused)) spdlog::info("FusionUI: {} opened; closing '{}'", reason, c->name);
            }
            if (!focused) return;
            Close(focused);
        }
    }

    void Host::RenderClients(bool modalPass, ID3D11Device* device, ID3D11DeviceContext* context, float width, float height,
                             float deltaSeconds, std::uint32_t frameFlags) {
        std::vector<FUSIONUI_Event> events;
        std::vector<FUSIONUI_ClientDesc> covered, targets;
        std::vector<FUSIONUI_Event> clicks;
        std::size_t clickTarget = SIZE_MAX;
        std::uint32_t activeDevice{};
        // The modal pass is not gated by loads: a load closes the focused modal, and a modal open across a fade still
        // holds the cursor and input, so it must stay visible. Both passes hide whatever does not opt in under the
        // pause and title menus (HoldsGameState). Read before mutex_: IsOpen takes the UI's menu lock.
        const bool pauseMenu = GameState::PauseMenu();
        const bool console = !modalPass && GameState::ConsoleOpen();
        const auto load = modalPass ? core::hud::LoadState{.mainMenu = GameState::AtTitle()} : GameState::Load();
        {
            std::scoped_lock guard(mutex_);
            lastWidth_ = width;
            lastHeight_ = height;
            const auto focused = focus_.Focused();
            // HUD pieces would cover the console's text. They still run, because Fusion HUD gives the game's own HUD back once
            // its pieces stop drawing. A focused modal over the console (FusionTools' own) covers the HUD itself.
            if (console && !focused) frameFlags |= FUSIONUI_FRAME_HIDE_HUD;
            const auto& below = focus_.Below();
            for (const auto id : focus_.RenderOrder()) {
                if ((id == focused || std::ranges::contains(below, id)) != modalPass) continue;
                if (const auto* c = Find(id); c && core::hud::OverlayDraws(load, c->desc.flags) &&
                                              core::hud::ShowsOverMenus(pauseMenu, load, c->desc.flags)) {
                    if (!modalPass && id == clickTarget_) clickTarget = targets.size();
                    (id == focused || !modalPass ? targets : covered).push_back(c->desc);
                }
            }
            // Overlays claim again as they draw; a click waiting for one that did not draw is dropped.
            if (!modalPass) {
                claims_.clear();
                clicks.swap(clickEvents_);
            }
            if (targets.empty() && covered.empty()) return;
            // Input is the focused modal's; while the pause menu hides it, it waits for the modal to show again.
            if (modalPass && !targets.empty()) events.swap(pending_);
            activeDevice = translator_.ActiveDevice();
        }
        const auto hud = RE::HUDMenuUtils::GetGameplayHUDColor();
        const auto channel = [](float value) { return static_cast<std::uint32_t>(std::clamp(value, 0.0F, 1.0F) * 255.0F + 0.5F); };
        const std::uint32_t hudColor = 0xFF000000u | channel(hud.r) << 16 | channel(hud.g) << 8 | channel(hud.b);
        float cx{}, cy{};
        if (auto* cursor = RE::MenuCursor::GetSingleton())
            CursorToPixels(static_cast<float>(cursor->cursorPosX), static_cast<float>(cursor->cursorPosY), width, height, cx, cy);
        const FUSIONUI_Frame frame{sizeof(FUSIONUI_Frame), frameFlags, width, height, deltaSeconds, cx, cy, activeDevice,
                                modalPass ? 1u : 0u, device, context, events.data(),
                                static_cast<std::uint32_t>(events.size()), hudColor};
        const FUSIONUI_Frame coveredFrame{sizeof(FUSIONUI_Frame), frameFlags & ~FUSIONUI_FRAME_DRAW_CURSOR, width, height,
                                          deltaSeconds, -FLT_MAX, -FLT_MAX, activeDevice, 0u, device, context, nullptr, 0u, hudColor};
        if (!coveredHidden_)
            for (const auto& desc : covered) desc.render(desc.user, &coveredFrame);
        auto clickFrame = frame;
        clickFrame.events = clicks.data();
        clickFrame.eventCount = static_cast<std::uint32_t>(clicks.size());
        for (std::size_t i = 0; i < targets.size(); ++i) targets[i].render(targets[i].user, i == clickTarget ? &clickFrame : &frame);
    }

    void Host::DeviceLost() {
        perf::Host::Get().DeviceLost();
        std::vector<FUSIONUI_ClientDesc> all;
        {
            std::scoped_lock guard(mutex_);
            for (const auto& c : clients_) all.push_back(c.desc);
        }
        for (const auto& desc : all)
            if (desc.deviceLost) desc.deviceLost(desc.user);
    }
}
