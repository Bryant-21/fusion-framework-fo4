#include <F4SE/F4SE.h>
#include <RE/Fallout.h>

#include "fusionui/FusionUI.h"
#include "fusionui/Tasks.h"
#include "fusionui/Settings.h"
#include "fusionui/Keybindings.h"
#include "core/ButtonPrompts.h"
#include "core/Keybindings.h"
#include "core/StartGate.h"
#include "../../../src/FrameworkToml.h"
#include "client/CallerOptions.h"
#include "client/SettingsClients.h"
#include "client/ClientRuntime.h"
#include "client/InputMap.h"
#include "client/PerfClient.h"
#include "game/GameState.h"
#include "game/Host.h"
#include "game/Tasks.h"
#include "game/KeybindingsRuntime.h"
#include "game/McmRuntime.h"
#include "game/MenuFramework.h"
#include "kit/Settings.h"

#include <spdlog/spdlog.h>

#include <Windows.h>

#include <memory>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace fusionui {
    namespace {
        struct Registered {
            Client* client{};
            std::string name;
            std::string settingsLabel;
            std::string settingsIcon;
            std::string settingsCategory;
            std::vector<SettingsEntry> settingsIndex;
            ClientOptions options;
            std::unique_ptr<client::ClientRuntime> runtime;
            FUSIONUI_ClientId id{};
            bool failed{};
        };

        std::mutex mutex;
        std::vector<std::unique_ptr<Registered>> clients;
        const FUSIONUI_HostApi* host{};

        // The game's main thread as the engine records it (Main::Main stores GetCurrentThreadId at +0x40, OG and AE).
        // kGameDataReady is no proof: F4SE sends it from a loader thread. Before Main exists only plugin load runs.
        bool OnGameThread() {
            const auto* main = RE::Main::GetSingleton();
            return !main || ::GetCurrentThreadId() == main->threadID;
        }
        // Called by id, as the engine does: CommonLib's own version asks the pad itself and misses what a swapper mod redirects.
        bool GameShowsPad() {
            static std::atomic_bool shown{};
            static std::atomic<ULONGLONG> next{};
            // WattzIO reads its settings file on every call.
            if (const auto now = ::GetTickCount64(); now >= next.load(std::memory_order_relaxed)) {
                next = now + 100;
                using UsingGamepadFn = bool(const RE::BSInputDeviceManager*);
                static REL::Relocation<UsingGamepadFn> usingGamepad{RE::ID::BSInputDeviceManager::QUsingGamepad};
                const auto* devices = RE::BSInputDeviceManager::GetSingleton();
                shown = devices && usingGamepad(devices);
            }
            return shown;
        }
        struct KeyProvider {
            std::string id, label, json;
            std::function<std::vector<keys::Binding>()> read;
            bool registered{};
        };
        std::vector<std::unique_ptr<KeyProvider>> keyProviders;

        void RegisterKeysWithHost(KeyProvider& p) {
            if (p.registered || !host || host->size < offsetof(FUSIONUI_HostApi, registerKeybindings) + sizeof(host->registerKeybindings) ||
                !host->registerKeybindings) return;
            const FUSIONUI_KeybindingProvider desc{sizeof(desc), p.id.c_str(), p.label.c_str(), &p, [](void* user) -> const char* {
                auto& provider = *static_cast<KeyProvider*>(user);
                try { provider.json = keys::Encode(provider.read()).dump(); }
                catch (...) { provider.json = "null"; }
                return provider.json.c_str();
            }};
            p.registered = host->registerKeybindings(&desc) != 0;
        }

        Registered* Find(const Client& c) {
            for (auto& r : clients) if (r->client == &c) return r.get();
            return nullptr;
        }

        // A failed client draws nothing, so an open modal would hold focus, cursor and pause over a frozen game.
        // Deferred like Close's modal path: this runs inside the host's render pass.
        void CloseFailed(const Registered& r) {
            if (const auto id = r.id) QueueGameTask([id] { if (host) host->close(id); });
        }

        void RenderThunk(void* user, const FUSIONUI_Frame* frame) noexcept {
            auto* r = static_cast<Registered*>(user);
            if (!frame) return;
            // Drawn again means opened again, as MOD SETTINGS does with the panel it last showed.
            if (r->failed) {
                try { CloseFailed(*r); } catch (...) {}
                return;
            }
            try {
                r->runtime->Render(*frame);
                if (const auto& claim = r->runtime->PointerClaim(); claim && !r->options.modal && FUSIONUI_HOST_HAS(host, claimPointer))
                    host->claimPointer(r->id, claim->first.x, claim->first.y, claim->second.x, claim->second.y);
            } catch (const std::exception& e) {
                r->failed = true;
                spdlog::error("FusionUI client '{}' disabled after exception: {}", r->name, e.what());
                try { CloseFailed(*r); } catch (...) {}
            } catch (...) {
                r->failed = true;
                spdlog::error("FusionUI client '{}' disabled after unknown exception", r->name);
                try { CloseFailed(*r); } catch (...) {}
            }
        }
        void DeviceLostThunk(void* user) noexcept {
            try { static_cast<Registered*>(user)->runtime->DeviceLost(); } catch (...) {}
        }
        void FocusThunk(void* user, std::uint32_t focused) noexcept {
            try { static_cast<Registered*>(user)->runtime->FocusChanged(focused != 0); } catch (...) {}
        }

        // Kept here as well, so an index set before kPostLoad reaches the host once the client registers.
        void SendSettingsIndex(const Registered& r) {
            if (!r.id || !FUSIONUI_HOST_HAS(host, settingsSetIndex)) return;
            std::vector<FUSIONUI_SettingsEntry> entries;
            entries.reserve(r.settingsIndex.size());
            for (const auto& e : r.settingsIndex)
                entries.push_back({e.label.c_str(), e.section.c_str(), e.help.c_str(), e.page.c_str()});
            host->settingsSetIndex(r.id, entries.data(), static_cast<std::uint32_t>(entries.size()));
        }

        void RegisterWithHost(Registered& r) {
            if (!host || r.id) return;
            const FUSIONUI_ClientDesc desc{sizeof(FUSIONUI_ClientDesc), r.name.c_str(),
                r.options.modal ? static_cast<std::uint32_t>(FUSIONUI_KIND_MODAL) : static_cast<std::uint32_t>(FUSIONUI_KIND_OVERLAY),
                (r.options.pausesGame ? static_cast<std::uint32_t>(FUSIONUI_FLAG_PAUSES_GAME) : 0u) |
                (r.options.settings ? static_cast<std::uint32_t>(FUSIONUI_FLAG_SETTINGS) : 0u) |
                (r.options.capturesCharacters ? static_cast<std::uint32_t>(FUSIONUI_FLAG_CAPTURES_CHARACTERS) : 0u) |
                (r.options.drawsDuringLoad ? static_cast<std::uint32_t>(FUSIONUI_FLAG_DRAWS_DURING_LOAD) : 0u) |
                (r.options.opensAtTitle ? static_cast<std::uint32_t>(FUSIONUI_FLAG_OPENS_AT_TITLE) : 0u) |
                (r.options.showsOverPauseMenu ? static_cast<std::uint32_t>(FUSIONUI_FLAG_OVER_PAUSE_MENU) : 0u) |
                (r.options.allowsSaving ? static_cast<std::uint32_t>(FUSIONUI_FLAG_ALLOWS_SAVING) : 0u),
                &r, &RenderThunk, &DeviceLostThunk, &FocusThunk, r.settingsLabel.c_str(), r.settingsIcon.c_str(),
                r.settingsCategory.c_str()};
            r.id = host->registerClient(&desc);
            if (!r.id) spdlog::warn("FusionUI: host refused client '{}'", r.name);
            SendSettingsIndex(r);
        }

        template <class Fn>
        void OnMainThread(Fn&& fn) {
            if (OnGameThread()) { fn(); return; }
            QueueGameTask(std::forward<Fn>(fn));
        }

        core::StartGate startGate;

        void RunStages(std::uint32_t stages) {
            if (stages & core::StartGate::kPostLoad) {
                fusionframework::fixespage::Register();
                game::McmRuntime::RegisterPapyrus();
                game::ArmEarlyStart();
            }
            if (stages & core::StartGate::kGameDataReady) {
                game::StartHost(false);
                // Not in the early start: MCM pages check their required plugins, and no plugin has loaded by then.
                OnMainThread([] { game::McmRuntime::Start(); game::MenuFramework::Start(); });
            }
        }
    }

    bool Register(Client& client, const ClientOptions& callerOptions, std::size_t optionsSize) {
        const auto options = client::CallerOptions(callerOptions, optionsSize);
        if (options.settings && !options.modal) return false;
        {
            std::scoped_lock guard(mutex);
            if (Find(client)) return true;
            auto r = std::make_unique<Registered>();
            r->client = &client;
            r->name = options.name ? options.name : "";
            r->settingsLabel = options.settingsLabel ? options.settingsLabel : "";
            r->settingsIcon = options.settingsIcon ? options.settingsIcon : "";
            r->settingsCategory = options.settingsCategory ? options.settingsCategory : "Script Extender";
            r->options = options;
            r->options.name = nullptr;
            r->runtime = std::make_unique<client::ClientRuntime>(client, r->name, options.padPointer,
                                                                      options.scaleWithResolution, options.settings,
                                                                      options.settingsVersion ? options.settingsVersion : "",
                                                                      r->settingsLabel, options.settingsReset);
            RegisterWithHost(*r);
            clients.push_back(std::move(r));
        }
        // Outside `mutex`: starting the host registers its own clients.
        if (const auto due = startGate.Want()) OnMainThread([due] { RunStages(due); });
        return true;
    }

    // The export for plugins built before Register took a size. Their ClientOptions (1.0.0 headers) ends before
    // settingsReset, so reading the full struct would take stack garbage as a reset callback. A 1.1.0 build from
    // before the size argument cannot be told apart here, so its page has no shared Reset all until it is rebuilt.
    bool Register(Client& client, const ClientOptions& options) {
        return Register(client, options, client::kClientOptionsV1Size);
    }

    namespace {
        // Host calls happen outside `mutex`: they reach engine code that takes the input locks the
        // game's input threads hold while calling our hotkey handlers (which call back in here).
        FUSIONUI_ClientId IdOf(const Client& client) {
            std::scoped_lock guard(mutex);
            const auto* r = Find(client);
            return r ? r->id : 0;
        }

        bool IsModal(const Client& client) {
            std::scoped_lock guard(mutex);
            const auto* r = Find(client);
            return r && r->options.modal;
        }

        bool HasFailed(const Client& client) {
            std::scoped_lock guard(mutex);
            const auto* r = Find(client);
            return r && r->failed;
        }

        bool ModalBlocked(const Client& client) {
            bool atTitle{};
            {
                std::scoped_lock guard(mutex);
                const auto* r = Find(client);
                atTitle = r && r->options.opensAtTitle;
            }
            return (atTitle ? game::GameState::SettingsBlockedReason() : game::GameState::ModalBlockedReason()) != nullptr;
        }
    }

    bool Open(Client& client) {
        const auto id = IdOf(client);
        // Stays shut until restart: a client that threw mid-draw keeps whatever half-updated state it threw from.
        if (!host || !id || HasFailed(client)) return false;
        // Checked at request time too: an open deferred from an input thread would otherwise run
        // after the load finishes, when the host no longer sees the loading screen.
        const bool modal = IsModal(client);
        if (modal && ModalBlocked(client)) return false;
        // An overlay touches no game state, so it opens at once from any thread: LoadingMenu advances on the loading
        // thread while the main thread is busy loading, and a deferred open would land only after the load ended.
        if (OnGameThread() || !modal) return host->open(id) != 0;
        OnMainThread([id] { if (host) host->open(id); });
        return true;
    }

    bool OpenOver(Client& client) {
        const auto id = IdOf(client);
        if (!host || !id || HasFailed(client) || !FUSIONUI_HOST_HAS(host, openOver)) return false;
        if (IsModal(client) && ModalBlocked(client)) return false;
        if (OnGameThread()) return host->openOver(id) != 0;
        OnMainThread([id] { if (host) host->openOver(id); });
        return true;
    }

    // A modal's close is always deferred: clients call Close from inside their own Draw, and a modal's close
    // changes game state there. An overlay closes at once (the render pass draws a copy of the client list), so
    // its closes and opens keep their order across threads.
    void Close(Client& client) {
        const auto id = IdOf(client);
        if (!host || !id) return;
        if (!IsModal(client)) {
            host->close(id);
            return;
        }
        QueueGameTask([id] { if (host) host->close(id); });
    }

    void SetPausesGame(Client& client, bool pausesGame) {
        FUSIONUI_ClientId id{};
        {
            std::scoped_lock guard(mutex);
            auto* registered = Find(client);
            if (!registered) return;
            registered->options.pausesGame = pausesGame;
            id = registered->id;
        }
        if (!host || !id || host->size < offsetof(FUSIONUI_HostApi, setPausesGame) + sizeof(host->setPausesGame) ||
            !host->setPausesGame) return;
        OnMainThread([id, pausesGame] { if (host) host->setPausesGame(id, pausesGame ? 1u : 0u); });
    }

    bool IsOpen(const Client& client) {
        const auto id = IdOf(client);
        return host && id && host->isOpen(id) != 0;
    }

    bool Available() { return host && host->available() != 0; }
    bool keys::Register(const char* provider, const char* label, std::function<std::vector<Binding>()> read) {
        if (!provider || !*provider || !read) return false;
        std::scoped_lock guard(mutex);
        if (std::ranges::any_of(keyProviders, [&](const auto& p) { return p->id == provider; })) return false;
        auto p = std::make_unique<KeyProvider>();
        p->id = provider; p->label = label ? label : provider; p->read = std::move(read);
        RegisterKeysWithHost(*p);
        keyProviders.push_back(std::move(p)); return true;
    }
    bool keys::RegisterHotkey(const char* provider, const char* label, Hotkey hotkey, std::function<void()> pressed) {
        return game::KeybindingsRuntime::RegisterHotkey(provider, label, std::move(hotkey), std::move(pressed));
    }
    bool keys::RegisterHandledHotkey(const char* provider, const char* label, Hotkey hotkey, std::function<void(Binding&)> describe) {
        return game::KeybindingsRuntime::RegisterHandledHotkey(provider, label, std::move(hotkey), std::move(describe));
    }
    std::pair<int, int> keys::CurrentHotkey(const char* provider, const char* id) {
        const auto chord = game::KeybindingsRuntime::HotkeyChord(provider, id);
        return {chord.key, chord.modifiers};
    }
    bool keys::HotkeyEditor(const char* provider, const char* id, const std::function<bool(const char*)>& button) {
        return provider && id && game::KeybindingsRuntime::DrawHotkey(provider, id, button);
    }
    bool keys::HotkeyPressed(const char* provider, const char* id, bool repeat) {
        const auto chord = provider && id ? game::KeybindingsRuntime::HotkeyChord(provider, id) : Chord{};
        return client::HotkeyHeld(chord.key, chord.modifiers, true, repeat);
    }
    bool keys::HotkeyDown(const char* provider, const char* id) {
        const auto chord = provider && id ? game::KeybindingsRuntime::HotkeyChord(provider, id) : Chord{};
        return client::HotkeyHeld(chord.key, chord.modifiers, false, false);
    }
    std::vector<FUSIONUI_SettingsPanel> SettingsPanels() {
        if (!host || host->size < offsetof(FUSIONUI_HostApi, settingsPanels) + sizeof(host->settingsPanels) ||
            !host->settingsPanels) return {};
        std::vector<FUSIONUI_SettingsPanel> panels(host->settingsPanels(nullptr, 0));
        const auto count = host->settingsPanels(panels.data(), static_cast<std::uint32_t>(panels.size()));
        panels.resize(std::min<std::size_t>(count, panels.size()));
        return panels;
    }
    bool OpenSettings(FUSIONUI_ClientId id) {
        if (!host || host->size < offsetof(FUSIONUI_HostApi, openSettings) + sizeof(host->openSettings) ||
            !host->openSettings || SettingsPanels().empty() || game::GameState::SettingsBlockedReason()) return false;
        if (OnGameThread()) return host->openSettings(id) != 0;
        OnMainThread([id] { if (host) host->openSettings(id); });
        return true;
    }
    void SetSettingsIndex(const Client& client, std::span<const SettingsEntry> entries) {
        Registered copy;
        {
            std::scoped_lock guard(mutex);
            auto* r = Find(client);
            if (!r) return;
            r->settingsIndex.assign(entries.begin(), entries.end());
            copy.id = r->id;
            copy.settingsIndex = r->settingsIndex;
        }
        SendSettingsIndex(copy);
    }
    namespace client {
        Client* SettingsClient(FUSIONUI_ClientId id) {
            std::scoped_lock guard(mutex);
            for (const auto& r : clients)
                if (id && r->id == id && !r->failed) return r->client;
            return nullptr;
        }
        bool HasSettingsIndex(FUSIONUI_ClientId id) {
            std::scoped_lock guard(mutex);
            return std::ranges::any_of(clients, [&](const auto& r) { return r->id == id && !r->settingsIndex.empty(); });
        }
        std::filesystem::path SettingsSectionLogo(std::string_view category) { return game::Host::Get().SettingsSectionLogo(category); }
    }
    std::vector<FUSIONUI_SettingsHit> SearchSettings(std::string_view query, std::uint32_t limit) {
        if (!FUSIONUI_HOST_HAS(host, settingsSearch)) return {};
        std::vector<FUSIONUI_SettingsHit> hits(limit);
        hits.resize(host->settingsSearch(std::string(query).c_str(), hits.data(), limit));
        return hits;
    }
    bool JumpToSetting(FUSIONUI_ClientId id, std::string_view page, std::string_view label) {
        if (!FUSIONUI_HOST_HAS(host, settingsJump) || game::GameState::SettingsBlockedReason()) return false;
        if (OnGameThread()) return host->settingsJump(id, std::string(page).c_str(), std::string(label).c_str()) != 0;
        OnMainThread([id, page = std::string(page), label = std::string(label)] {
            if (host) host->settingsJump(id, page.c_str(), label.c_str());
        });
        return true;
    }
    std::optional<SettingsJump> TakeSettingsJump(const Client& client) {
        const auto id = IdOf(client);
        FUSIONUI_SettingsHit hit{};
        if (!id || !FUSIONUI_HOST_HAS(host, settingsTakeJump) || !host->settingsTakeJump(id, &hit)) return std::nullopt;
        return SettingsJump{hit.page, hit.label};
    }
    const char* SettingsCategory(FUSIONUI_ClientId id) {
        return host && host->size >= offsetof(FUSIONUI_HostApi, settingsCategory) + sizeof(host->settingsCategory) &&
            host->settingsCategory ? host->settingsCategory(id) : "Script Extender";
    }
    Device ActiveDevice() { return host ? static_cast<Device>(host->activeDevice()) : Device::KeyboardMouse; }
    Device PromptDevice(Device inUse) {
        std::optional<bool> swapperShowsPad;
        if (game::GameState::InputSwapper()) swapperShowsPad = GameShowsPad();
        const auto choice = settings::Shared().LoadShared()->GetString("Gamepad", "sButtonPrompts", "auto");
        return static_cast<Device>(core::PromptDevice(choice, static_cast<std::uint32_t>(inUse), swapperShowsPad));
    }
    void SetCursor(float x, float y) { if (host) host->setCursor(x, y); }

    void game::OnF4SEMessage(const void* raw) {
        const auto* message = static_cast<const F4SE::MessagingInterface::Message*>(raw);
        if (!message) return;
        switch (message->type) {
        case F4SE::MessagingInterface::kPostLoad: {
            {
                std::scoped_lock guard(mutex);
                host = game::HostApiTable();
                game::SetGameTaskHost(host);
                client::SetPerfHostApi(host);
                for (auto& r : clients) RegisterWithHost(*r);
                for (auto& p : keyProviders) RegisterKeysWithHost(*p);
            }
            // The framework's own settings pages (Engine Fixes, New Game) are a client, so the host starts even when
            // no other Fusion mod registers one.
            startGate.Want();
            RunStages(startGate.Reach(core::StartGate::kPostLoad));
            break;
        }
        case F4SE::MessagingInterface::kGameDataReady:
            RunStages(startGate.Reach(core::StartGate::kGameDataReady));
            break;
        // The save starts loading before LoadingMenu opens.
        case F4SE::MessagingInterface::kPreLoadGame:
            game::GameState::SetSaveLoading(true);
            game::Host::Get().CloseFocusedModal("save load");
            break;
        case F4SE::MessagingInterface::kPostLoadGame:
            game::GameState::SetSaveLoading(false);
            break;
        default:
            break;
        }
    }
}
