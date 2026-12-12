#include <F4SE/F4SE.h>
#include <RE/Fallout.h>

#include "client/ChordEditor.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/Paths.h"
#include "fusionframework/Translations.h"
#include "fusionui/Common.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Settings.h"
#include "fusionui/Tasks.h"
#include "fusionui/Texture.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "game/Host.h"
#include "game/KeybindingsRuntime.h"
#include "game/McmRuntime.h"
#include "game/MenuFramework.h"

#include <Windows.h>
#include <d3d11.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <intrin.h>

namespace fusionui::game::MenuFramework {
    namespace {
        enum class Event : int { Open = 1, Close = 2, BeforeRender = 3, AfterRender = 4 };
        using Render = void (*)();
        using Listener = void (*)(Event);
        using Input = bool (*)(RE::InputEvent*);
        struct Window {
            std::atomic<bool> open{false}, blocksInput{true};
        };
        static_assert(sizeof(Window) == 2);

        constexpr const char* kProvider = "MenuFramework";

        bool real{};
        // Recursive: a mod's callback may register more.
        std::recursive_mutex mutex;
        std::int64_t nextHandle = 1;
        std::multimap<float, std::pair<std::int64_t, Listener>> listeners;
        std::map<std::int64_t, Render> hud;
        std::map<std::int64_t, Input> inputs;
        std::atomic<bool> hasInputs{};
        std::map<std::string, std::pair<std::int64_t, Render>> hotkeys;
        std::set<std::string> interned;
        std::map<std::string, Texture> textures;

        const char* Intern(std::string text) {
            std::scoped_lock lock(mutex);
            return interned.insert(std::move(text)).first->c_str();
        }
        void Send(Event event) {
            std::vector<Listener> called;
            {
                std::scoped_lock lock(mutex);
                for (const auto& [priority, entry] : listeners) called.push_back(entry.second);
            }
            for (const auto listener : called) listener(event);
        }
        void UseTheme() {
            modern::theme::SetAppearanceClient("FUSIONUI_Settings");
            modern::theme::Apply(common::UiScale());
        }
        std::filesystem::path ModuleOf(void* address) {
            HMODULE module{};
            wchar_t file[MAX_PATH]{};
            if (::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(address), &module))
                ::GetModuleFileNameW(module, file, MAX_PATH);
            return file;
        }

        // One settings panel per section, one page per item.
        class Section final : public Client {
        public:
            explicit Section(std::string name) : name_(std::move(name)), registration_("MenuFramework:" + name_) {}
            const std::string& Name() const { return name_; }
            void Add(std::string label, Render render) {
                std::scoped_lock lock(mutex);
                const auto found = std::ranges::find(items_, label, &Item::label);
                if (found != items_.end()) found->render = render;
                else items_.push_back({std::move(label), render});
            }
            void Register() {
                fusionui::Register(*this, {.name = registration_.c_str(), .pausesGame = true, .settings = true, .settingsLabel = name_.c_str(),
                    .settingsIcon = modern::icon::Gear, .settingsCategory = "Script Extender", .settingsVersion = ""});
            }
            void OnFocusChanged(bool focused) override { Send(focused ? Event::Open : Event::Close); }
            void DrawSettingsNavigation(const FrameContext&) override {
                std::scoped_lock lock(mutex);
                if (items_.size() < 2) return;
                for (std::size_t i = 0; i < items_.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i));
                    if (modern::w::NavigationItem("##page", items_[i].label.c_str(), modern::icon::Note, page_ == i)) page_ = i;
                    ImGui::PopID();
                }
            }
            void Draw(const FrameContext&) override {
                Item item;
                {
                    std::scoped_lock lock(mutex);
                    if (page_ < items_.size()) item = items_[page_];
                }
                if (!item.render) return;
                namespace theme = modern::theme;
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(28), theme::Px(24)});
                ImGui::BeginChild(item.label.c_str(), {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
                ImGui::PopStyleVar();
                modern::w::Title(item.label.c_str());
                ImGui::Spacing();
                item.render();
                ImGui::EndChild();
            }
        private:
            struct Item {
                std::string label;
                Render render{};
            };
            std::string name_, registration_;
            std::vector<Item> items_;
            std::size_t page_{};
        };

        // A mod opens and closes its window by writing Window::open.
        std::vector<std::pair<std::unique_ptr<Window>, Render>> windows;
        std::vector<Render> OpenWindows(bool blocking) {
            std::scoped_lock lock(mutex);
            std::vector<Render> open;
            for (const auto& [window, render] : windows)
                if (window->open && window->blocksInput == blocking) open.push_back(render);
            return open;
        }
        void CloseBlockingWindows() {
            std::scoped_lock lock(mutex);
            for (const auto& [window, render] : windows)
                if (window->blocksInput) window->open = false;
        }

        class BlockingWindows final : public Client {
        public:
            // Render thread, every frame.
            void Poll() {
                if (OpenWindows(true).empty() || asked_.exchange(true)) return;
                QueueGameTask([this] {
                    if (!registered_)
                        registered_ = fusionui::Register(*this, {.name = "MenuFrameworkWindows", .modal = true, .pausesGame = true, .opensAtTitle = true});
                    if (!registered_ || !fusionui::Open(*this)) { CloseBlockingWindows(); asked_ = false; }
                });
            }
            void OnFocusChanged(bool focused) override {
                if (!focused) { CloseBlockingWindows(); asked_ = false; }
            }
            void Draw(const FrameContext&) override {
                UseTheme();
                const bool busy = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || ImGui::IsAnyItemActive();
                for (const auto render : OpenWindows(true)) render();
                if (!busy && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)))
                    CloseBlockingWindows();
                if (OpenWindows(true).empty())
                    QueueGameTask([this] { if (OpenWindows(true).empty()) fusionui::Close(*this); });
            }
        private:
            bool registered_{};
            std::atomic<bool> asked_{};
        } blockingWindows;
        std::vector<std::unique_ptr<Section>> sections;

        // The listeners' two render events come once per frame, whether or not anything is shown.
        class HudClient final : public Client {
        public:
            void Draw(const FrameContext&) override {
                UseTheme();
                Send(Event::BeforeRender);
                std::vector<Render> drawn;
                {
                    std::scoped_lock lock(mutex);
                    for (const auto& [handle, render] : hud) drawn.push_back(render);
                }
                for (const auto render : drawn) render();
                for (const auto render : OpenWindows(false)) render();
                Send(Event::AfterRender);
                blockingWindows.Poll();
            }
        } hudClient;
        bool started{}, hudOpened{};

        void StartHud() {
            std::scoped_lock lock(mutex);
            if (!started || hudOpened || (hud.empty() && windows.empty() && listeners.empty())) return;
            hudOpened = true;
            QueueGameTask([] {
                fusionui::Register(hudClient, {.name = "MenuFrameworkHud", .modal = false, .drawsDuringLoad = true, .opensAtTitle = true, .showsOverPauseMenu = true});
                fusionui::Open(hudClient);
            });
        }
        // A mod with an MCM menu too shows only that: both would edit the same settings file.
        bool HasMcmMenu(const std::filesystem::path& module) {
            std::error_code error;
            return McmRuntime::Enabled() && std::filesystem::exists(std::filesystem::path("Data/MCM/Config") / module.stem() / "config.json", error);
        }
        struct Pending { std::string path; Render render; std::filesystem::path module; };
        std::vector<Pending> pending;

        void AddPage(const Pending& page) {
            if (HasMcmMenu(page.module)) {
                spdlog::info("F4SE Menu Framework page '{}' left out: its mod has an MCM menu", page.path);
                return;
            }
            const auto slash = page.path.find('/');
            const auto name = page.path.substr(0, slash);
            const auto label = slash == std::string::npos ? name : page.path.substr(slash + 1);
            Section* added{};
            {
                std::scoped_lock lock(mutex);
                auto found = std::ranges::find_if(sections, [&](const auto& section) { return section->Name() == name; });
                if (found == sections.end()) {
                    sections.push_back(std::make_unique<Section>(name));
                    found = std::prev(sections.end());
                    added = found->get();
                }
                (*found)->Add(label, page.render);
            }
            if (added) added->Register();
        }

        // Their keys are keyboard scan codes or gamepad button masks; their modifiers Ctrl 1, Shift 2, Alt 4.
        int SwapModifiers(int modifiers) { return (modifiers & 4) | (modifiers & 1) << 1 | (modifiers & 2) >> 1; }
        keys::Chord FromScan(std::uint32_t scan, std::uint8_t modifiers) {
            if (scan >= 256) return {static_cast<int>(scan), SwapModifiers(modifiers)};
            const auto key = scan ? ::MapVirtualKeyW(scan & 0x80 ? 0xE000 | (scan & 0x7F) : scan, MAPVK_VSC_TO_VK_EX) : 0;
            return {static_cast<int>(key), key ? SwapModifiers(modifiers) : 0};
        }
        keys::Chord FromPad(std::uint32_t button, std::uint8_t modifiers) {
            return {keys::FromGamepadMask(button), SwapModifiers(modifiers)};
        }
        std::int64_t AddHotkey(const char* id, keys::Chord chord, Render pressed, void* caller) {
            if (!id || !*id || !pressed) return 0;
            std::int64_t handle{};
            {
                std::scoped_lock lock(mutex);
                auto& entry = hotkeys[id];
                entry.second = pressed;
                if (entry.first) return entry.first;
                handle = entry.first = nextHandle++;
            }
            const auto source = fusionframework::paths::AnsiName(ModuleOf(caller).stem());
            KeybindingsRuntime::RegisterHotkey(kProvider, source.c_str(), {id, id, chord.key, chord.modifiers}, [id = std::string(id)] {
                Render run{};
                {
                    std::scoped_lock lock(mutex);
                    if (const auto found = hotkeys.find(id); found != hotkeys.end()) run = found->second.second;
                }
                if (run) run();
            });
            return handle;
        }
        bool Conflicts(keys::Chord chord, const char* exclude) {
            const auto snapshot = KeybindingsRuntime::Edit().snapshot;
            keys::Binding candidate{"", "", "", keys::FromKeyCode(chord.key), chord.modifiers, true};
            const auto rivals = keys::Rivals(*snapshot, candidate);
            return std::ranges::any_of(rivals, [&](auto i) { return !exclude || snapshot->bindings[i].id != exclude; });
        }

        // PlayerControls reads the frame's events first; the player camera, MenuControls and the menus all leave out a stopped one.
        void (*performInput)(RE::PlayerControls*, RE::InputEvent*){};
        void PerformInput(RE::PlayerControls* controls, RE::InputEvent* head) {
            if (hasInputs && !Host::Get().WantsGameState()) {
                std::vector<Input> called;
                {
                    std::scoped_lock lock(mutex);
                    for (const auto& [handle, input] : inputs) called.push_back(input);
                }
                for (auto* event = head; event; event = event->next) {
                    bool blocked{};
                    for (const auto input : called) blocked |= input(event);
                    if (blocked) event->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                }
            }
            performInput(controls, head);
        }
        // Game thread, once.
        void HookInput() {
            auto* controls = RE::PlayerControls::GetSingleton();
            if (!controls) { spdlog::warn("F4SE Menu Framework mods: no player controls; input callbacks do nothing"); return; }
            auto** slot = *reinterpret_cast<void***>(controls);
            performInput = reinterpret_cast<decltype(performInput)>(*slot);
            REL::WriteSafeData(reinterpret_cast<std::uintptr_t>(slot), &PerformInput);
        }

        bool IsTheirs(std::wstring_view path) {
            constexpr std::wstring_view name = L"F4SEMenuFramework";
            if (path.size() > 4 && ::_wcsnicmp(path.data() + path.size() - 4, L".dll", 4) == 0) path.remove_suffix(4);
            if (path.size() < name.size() || ::_wcsnicmp(path.data() + path.size() - name.size(), name.data(), name.size()) != 0) return false;
            if (path.size() == name.size()) return true;
            const auto before = path[path.size() - name.size() - 1];
            return before == L'/' || before == L'\\';
        }
        bool IsTheirs(const char* path) {
            if (!path) return false;
            const std::string_view text(path);
            constexpr std::size_t tail = 25;
            const auto last = text.substr(text.size() - std::min(text.size(), tail));
            return IsTheirs(std::wstring(last.begin(), last.end()));
        }
        bool IsTheirs(const wchar_t* path) { return path && IsTheirs(std::wstring_view(path)); }
        HMODULE self{};
        decltype(&::GetModuleHandleW) getModuleHandleW{};
        decltype(&::GetModuleHandleA) getModuleHandleA{};
        decltype(&::GetModuleHandleExW) getModuleHandleExW{};
        decltype(&::LoadLibraryExW) loadLibraryExW{};
        decltype(&::GetFileAttributesW) getFileAttributesW{};
        decltype(&::GetFileAttributesExW) getFileAttributesExW{};

        HMODULE WINAPI HookGetModuleHandleW(LPCWSTR name) { return IsTheirs(name) ? self : getModuleHandleW(name); }
        HMODULE WINAPI HookGetModuleHandleA(LPCSTR name) { return IsTheirs(name) ? self : getModuleHandleA(name); }
        BOOL WINAPI HookGetModuleHandleExW(DWORD flags, LPCWSTR name, HMODULE* module) {
            if (module && !(flags & GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS) && IsTheirs(name)) { *module = self; return TRUE; }
            return getModuleHandleExW(flags, name, module);
        }
        HMODULE WINAPI HookLoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags) { return IsTheirs(name) ? self : loadLibraryExW(name, file, flags); }
        // Some mods ask whether the file is there first.
        DWORD WINAPI HookGetFileAttributesW(LPCWSTR name) { return IsTheirs(name) ? FILE_ATTRIBUTE_NORMAL : getFileAttributesW(name); }
        BOOL WINAPI HookGetFileAttributesExW(LPCWSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID out) {
            if (!out || level != GetFileExInfoStandard || !IsTheirs(name)) return getFileAttributesExW(name, level, out);
            *static_cast<WIN32_FILE_ATTRIBUTE_DATA*>(out) = {.dwFileAttributes = FILE_ATTRIBUTE_NORMAL, .nFileSizeLow = 1};
            return TRUE;
        }
    }

    bool RealInstalled() { return real; }
    void Install() {
        std::error_code error;
        real = ::GetModuleHandleW(L"F4SEMenuFramework.dll") || std::filesystem::exists("Data/F4SE/Plugins/F4SEMenuFramework.dll", error);
        if (real) return;
        const auto kernel = ::GetModuleHandleW(L"kernelbase.dll");
        // Pinned: the faked loads hand this module out without a reference, which a mod's FreeLibrary would then drop.
        ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&Install), &self);
        const auto hook = [&](const char* name, auto* detour, auto& original) {
            return fusionframework::hooks::Hook(reinterpret_cast<std::uintptr_t>(::GetProcAddress(kernel, name)),
                reinterpret_cast<void*>(detour), reinterpret_cast<void**>(&original));
        };
        const fusionframework::hooks::Hook hooks[]{hook("GetModuleHandleW", &HookGetModuleHandleW, getModuleHandleW),
            hook("GetModuleHandleA", &HookGetModuleHandleA, getModuleHandleA), hook("GetModuleHandleExW", &HookGetModuleHandleExW, getModuleHandleExW),
            hook("LoadLibraryExW", &HookLoadLibraryExW, loadLibraryExW), hook("GetFileAttributesW", &HookGetFileAttributesW, getFileAttributesW),
            hook("GetFileAttributesExW", &HookGetFileAttributesExW, getFileAttributesExW)};
        if (fusionframework::hooks::Install(hooks, "F4SE Menu Framework mods")) spdlog::info("F4SE Menu Framework is not installed; its mods use Fusion Settings");
    }
    void Start() {
        std::vector<Pending> pages;
        {
            std::scoped_lock lock(mutex);
            started = true;
            pages.swap(pending);
        }
        if (!real) HookInput();
        for (const auto& page : pages) AddPage(page);
        StartHud();
    }
}

using namespace fusionui;
using namespace fusionui::game;
namespace mf = fusionui::game::MenuFramework;

#define API(type) extern "C" __declspec(dllexport) type

API(void) AddSectionItem(const char* path, mf::Render render) {
    if (!path || !*path || !render) return;
    mf::Pending page{path, render, mf::ModuleOf(_ReturnAddress())};
    {
        std::scoped_lock lock(mf::mutex);
        if (!mf::started) { mf::pending.push_back(std::move(page)); return; }
    }
    QueueGameTask([page] { mf::AddPage(page); });
}
API(mf::Window*) AddWindow(mf::Render render) {
    if (!render) return nullptr;
    std::scoped_lock lock(mf::mutex);
    auto* window = mf::windows.emplace_back(std::make_unique<mf::Window>(), render).first.get();
    mf::StartHud();
    return window;
}
API(std::int64_t) RegisterHudElement(mf::Render render) {
    if (!render) return 0;
    std::scoped_lock lock(mf::mutex);
    mf::hud[mf::nextHandle] = render;
    mf::StartHud();
    return mf::nextHandle++;
}
API(void) UnregisterHudElement(std::int64_t handle) { std::scoped_lock lock(mf::mutex); mf::hud.erase(handle); }
API(std::int64_t) RegisterInpoutEvent(mf::Input input) {
    if (!input) return 0;
    std::scoped_lock lock(mf::mutex);
    mf::inputs[mf::nextHandle] = input;
    mf::hasInputs = true;
    return mf::nextHandle++;
}
API(void) UnregisterInputEvent(std::int64_t handle) { std::scoped_lock lock(mf::mutex); mf::inputs.erase(handle); mf::hasInputs = !mf::inputs.empty(); }
API(std::int64_t) RegisterEventPriority(mf::Listener listener, float priority) {
    if (!listener) return 0;
    std::scoped_lock lock(mf::mutex);
    mf::listeners.emplace(priority, std::pair{mf::nextHandle, listener});
    mf::StartHud();
    return mf::nextHandle++;
}
API(std::int64_t) RegisterEvent(mf::Listener listener, float priority) { return RegisterEventPriority(listener, priority); }
API(void) UnregisterEvent(std::int64_t handle) {
    std::scoped_lock lock(mf::mutex);
    std::erase_if(mf::listeners, [&](const auto& entry) { return entry.second.first == handle; });
}
API(bool) IsAnyBlockingWindowOpened() { return !mf::OpenWindows(true).empty(); }
API(void) CloseMenu() {
    QueueGameTask([] {
        for (const auto& section : mf::sections) if (IsOpen(*section)) Close(*section);
    });
}
API(float) GetMenuFrameworkVersion() { return 3.9F; }
API(const char*) GetToggleKeyName() {
    keys::Binding binding;
    const auto chord = KeybindingsRuntime::HotkeyChord("FusionFramework", "OpenSettings");
    binding.key = keys::FromKeyCode(chord.key);
    binding.modifiers = chord.modifiers;
    return mf::Intern(keys::ChordName(binding));
}
// The host's device, not a render context's: mods call this from their own threads.
API(bool) IsControllerConnected() { return Host::Get().ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD; }
API(const char*) GetGameLanguage() {
    const auto* setting = RE::GetINISetting("sLanguage:General");
    return mf::Intern(std::string(setting ? setting->GetString() : "en"));
}
API(const char*) GetPluginTranslation(const char*, const char* key) { return key ? mf::Intern(fusionframework::translations::Translate(key)) : ""; }
API(void) LoadPluginTranslations(const char*) {}
API(void) ReloadPluginTranslations(const char*) {}

// Fusion's fonts hold the icons too, so only the size differs.
API(void) PushDefault() { ImGui::PushFont(nullptr, 0.0F); }
API(void) PushRegular() { PushDefault(); }
API(void) PushSolid() { PushDefault(); }
API(void) PushBrands() { PushDefault(); }
API(void) PushBig() { ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.4F); }
API(void) PushSmall() { ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.8F); }
API(void) Pop() { ImGui::PopFont(); }

API(void*) LoadTexture(const char* path, ImVec2*) {
    if (!path || !*path) return nullptr;
    std::scoped_lock lock(mf::mutex);
    if (const auto found = mf::textures.find(path); found != mf::textures.end()) return found->second.srv;
    const auto* renderer = RE::BSGraphics::GetRendererData();
    auto* device = renderer ? reinterpret_cast<ID3D11Device*>(renderer->device) : nullptr;
    if (!device) return nullptr;
    std::filesystem::path file;
    try {
        file = path;
    } catch (const std::system_error&) {  // not a valid sequence in the system code page
    }
    const bool dds = ::_wcsicmp(file.extension().c_str(), L".dds") == 0;
    const auto loaded = file.empty() ? std::nullopt : dds ? LoadDds(device, file) : LoadImageFile(device, file);
    if (!loaded) spdlog::warn("F4SE Menu Framework mods: could not load {}", path);
    return (mf::textures[path] = loaded.value_or(Texture{})).srv;
}
API(void) DisposeTexture(const char* path) {
    if (!path) return;
    std::scoped_lock lock(mf::mutex);
    if (auto found = mf::textures.extract(path)) found.mapped().Release();
}

API(std::int64_t) RegisterHotkeyWithModifiers(const char* id, std::uint32_t scan, std::uint8_t modifiers, mf::Render pressed) {
    return mf::AddHotkey(id, mf::FromScan(scan, modifiers), pressed, _ReturnAddress());
}
API(std::int64_t) RegisterHotkey(const char* id, std::uint32_t scan, mf::Render pressed) { return mf::AddHotkey(id, mf::FromScan(scan, 0), pressed, _ReturnAddress()); }
API(std::int64_t) RegisterGamepadHotkeyWithModifiers(const char* id, std::uint32_t button, std::uint8_t modifiers, mf::Render pressed) {
    return mf::AddHotkey(id, mf::FromPad(button, modifiers), pressed, _ReturnAddress());
}
API(std::int64_t) RegisterGamepadHotkey(const char* id, std::uint32_t button, mf::Render pressed) { return mf::AddHotkey(id, mf::FromPad(button, 0), pressed, _ReturnAddress()); }
API(void) UnregisterHotkey(std::int64_t handle) {
    std::scoped_lock lock(mf::mutex);
    for (auto& [id, entry] : mf::hotkeys) if (entry.first == handle) entry.second = nullptr;
}
API(void) SetHotkeyBindingWithModifiers(const char* id, std::uint32_t scan, std::uint8_t modifiers) {
    if (id) KeybindingsRuntime::SetHotkey(mf::kProvider, id, mf::FromScan(scan, modifiers));
}
API(void) SetHotkeyBinding(const char* id, std::uint32_t scan) { SetHotkeyBindingWithModifiers(id, scan, 0); }
API(std::uint32_t) GetHotkeyBinding(const char* id) {
    return id ? static_cast<std::uint32_t>(keys::FromKeyCode(KeybindingsRuntime::HotkeyChord(mf::kProvider, id).key)) : 0;
}
API(std::uint8_t) GetHotkeyModifiers(const char* id) {
    return id ? static_cast<std::uint8_t>(mf::SwapModifiers(KeybindingsRuntime::HotkeyChord(mf::kProvider, id).modifiers)) : 0;
}
API(bool) HasHotkeyConflictWithModifiers(std::uint32_t scan, std::uint8_t modifiers, const char* exclude) { return mf::Conflicts(mf::FromScan(scan, modifiers), exclude); }
API(bool) HasHotkeyConflict(std::uint32_t scan, const char* exclude) { return mf::Conflicts(mf::FromScan(scan, 0), exclude); }
