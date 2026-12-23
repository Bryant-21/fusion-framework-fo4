#include <fusionframework/Paths.h>
#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include "game/KeybindingsRuntime.h"
#include "kit/Localization.h"
#include "game/McmRuntime.h"
#include "game/MenuFramework.h"
#include "fusionui/Common.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Tasks.h"
#include "fusionui/modern/Widgets.h"
#include "client/KeybindingsView.h"
#include "core/Mcm.h"
#include "fusionui/Settings.h"
#include "game/Host.h"
#include "kit/Settings.h"
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <format>
#include <memory>
#include <mutex>

namespace fusionui::game::KeybindingsRuntime {
    namespace {
        keys::Providers providers;
        const char* contexts[]{"Gameplay", "Menu navigation", "Menu thumbstick", "Virtual controller", "Menu cursor",
            "Menu left cursor", "Console", "Debug text", "Books", "Debug overlay", "Free camera", "Debug map",
            "Lockpicking", "V.A.T.S.", "V.A.T.S. playback", "Multiple activation", "Workshop", "Scope", "Sit / Wait",
            "Looks menu", "Workshop addendum", "Pause menu", "Level up", "Level up previous / next", "Main menu",
            "Quick container", "Special activation", "Two-button rollover", "Quick container perk", "Vertibird",
            "Videos", "Robot workbench", "Creations"};
        int Macro(int device, int raw) {
            if (raw < 0 || raw == 255) return 0;
            if (device == 0) return keys::FromKeyCode(raw);  // virtual keys
            if (device == 1) return raw < 8 ? 256 + raw : raw == 0x800 ? 264 : raw == 0x900 ? 265 : 0;
            return keys::FromGamepadMask(static_cast<unsigned int>(raw));
        }
        std::vector<keys::Binding> GameBindings() {
            std::vector<keys::Binding> result;
            const auto* control=RE::ControlMap::GetSingleton();
            if (!control) return result;
            struct HoldSetting { const char* event; const char* name; std::string value; };
            HoldSetting holds[]{
                {"ReadyWeapon","fReloadReadyDelay:Controls"}, {"Melee","fThrowDelay:Controls"},
                {"Pipboy","fPipboyLightDelay:Controls"}, {"TogglePOV","fTogglePOVDelay:Controls"},
                {"TogglePOV","fEnterWorkshopDelay:Controls"}, {"Activate","fZKeyDelay:Controls"},
                {"Activate","fPowerArmorExitDelay:Controls"}, {"Jump","fAlternateFurnitureExitDelay:Controls"}
            };
            for (auto& hold : holds) if (const auto* setting=RE::GetINISetting(hold.name);
                setting && setting->GetType()==RE::Setting::SETTING_TYPE::kFloat && std::isfinite(setting->GetFloat()) && setting->GetFloat()>=0)
                hold.value=std::format(" {} = {:.3g}s.",hold.name,setting->GetFloat());
            static_assert(std::size(contexts)==std::to_underlying(RE::UserEvents::INPUT_CONTEXT_ID::kTotal));
            for (std::size_t context=0; context<std::size(contexts); ++context) {
                const auto* table=control->controlMaps[context]; if (!table) continue;
                for (int device=0; device<3; ++device) for (const auto& mapping : table->deviceMappings[device]) {
                    const auto raw=mapping.inputKey;
                    if (raw<0 || raw==255) continue;
                    const int key=Macro(device,raw);
                    if (!key) continue;
                    keys::Binding binding{mapping.eventID.c_str(),mapping.eventID.c_str(),"Fallout 4",key};
                    binding.contexts={contexts[context]};
                    keys::DescribeGameActivation(binding,contexts[context]);
                    binding.conditions = localization::Text(binding.conditions);
                    if (context==0) for (const auto& hold : holds) if (binding.id==hold.event) binding.conditions+=hold.value;
                    if (context>=1 && context<=5) {
                        binding.contexts.push_back("Pip-Boy");
                        binding.conditions += " " + localization::Text("Shared menu controls; active menu priority determines which action receives input.");
                    }
                    result.push_back(std::move(binding));
                }
            }
            return result;
        }
        std::string Lower(std::string text) {
            std::ranges::transform(text,text.begin(),[](unsigned char c) { return static_cast<char>(std::tolower(c)); }); return text;
        }
        struct OwnHotkey {
            std::string provider, source;
            keys::Hotkey hotkey;
            keys::Chord chord;
            std::function<void()> pressed;
            std::function<void(keys::Binding&)> describe;
            std::string Key() const { return provider + "." + hotkey.id; }
        };
        keys::Editable EditableOf(const OwnHotkey& own) {
            return {"",own.provider,own.hotkey.id,own.chord,{own.hotkey.key,own.hotkey.modifiers},static_cast<bool>(own.describe)};
        }
        keys::Binding BindingOf(const OwnHotkey& own) {
            return {own.hotkey.id,own.hotkey.label,own.source,keys::FromKeyCode(own.chord.key),own.chord.modifiers,true,{"Gameplay"},"press"};
        }
        std::mutex hotkeyMutex;
        std::vector<OwnHotkey> hotkeys;

        void Set(const keys::Editable& target, keys::Chord chord) {
            if (target.owner=="MCM") { McmRuntime::SetKey(target.provider,target.id,chord); return; }
            std::scoped_lock lock(hotkeyMutex);
            for (auto& own : hotkeys) if (own.provider==target.provider && own.hotkey.id==target.id)
                if (settings::Shared().Update([&](auto& document) { document.Set("Hotkeys",own.Key(),std::format("{},{}",chord.key,chord.modifiers)); }))
                    own.chord=chord;
        }
        // A player who moves here from F4SE Menu Framework keeps the key that opened its window ("f1" when its ini names none).
        void ImportMenuFrameworkKey() {
            std::error_code error;
            const auto ini=std::filesystem::absolute("Data/F4SE/Plugins/F4SEMenuFramework.ini",error);
            if (MenuFramework::RealInstalled() || !std::filesystem::exists(ini,error) ||
                settings::Shared().LoadShared()->Has("Hotkeys","FusionFramework.OpenSettings")) return;
            wchar_t text[16]{};
            ::GetPrivateProfileStringW(L"General",L"ToggleKey",L"f1",text,static_cast<DWORD>(std::size(text)),ini.c_str());
            int key{}, number{};
            if ((text[0]=='f' || text[0]=='F') && ::swscanf_s(text+1,L"%d",&number)==1 && number>=1 && number<=24) key=VK_F1+number-1;
            else if (text[0] && !text[1] && text[0]<128 && std::isalnum(text[0])) key=std::toupper(text[0]);
            else for (const auto& [name,code] : {std::pair{L"insert",VK_INSERT},{L"delete",VK_DELETE},{L"home",VK_HOME},{L"end",VK_END}})
                if (::_wcsicmp(text,name)==0) key=code;
            if (key) Set({"","FusionFramework","OpenSettings"},{key,0});
        }
        class CatalogClient final : public Client {
        public:
            void Refresh() {
                auto next=providers.Read();
                auto game=GameBindings();
                next.sources.insert(next.sources.begin(),{"Fallout4","Fallout 4", "Live control tables: all 33 input contexts",game.size()});
                next.bindings.insert(next.bindings.begin(),game.begin(),game.end());
                const auto mcm=McmRuntime::AddCatalog(next);
                next.sources.push_back({"MCM","MCM","Keybind definitions and current saved assignments; activation scope unknown",mcm});
                {
                    std::scoped_lock lock(hotkeyMutex);
                    for (const auto& own : hotkeys) {
                        next.editable[next.bindings.size()]=EditableOf(own);
                        next.bindings.push_back(BindingOf(own));
                        if (own.describe) own.describe(next.bindings.back());
                        auto source=std::ranges::find(next.sources,own.provider,&keys::Source::id);
                        if (source==next.sources.end()) next.sources.push_back({own.provider,own.source,"Published",1});
                        else ++source->count;
                    }
                }
                std::error_code error;
                for (const auto& file : std::filesystem::directory_iterator("Data/F4SE/Plugins",error)) {
                    if (Lower(fusionframework::paths::AnsiName(file.path().extension()))!=".dll") continue;
                    const auto name=Lower(fusionframework::paths::AnsiName(file.path().stem()));
                    if (std::ranges::any_of(next.sources,[&](const auto& source) { return Lower(source.id)==name; })) continue;
                    const bool loaded=::GetModuleHandleW(file.path().filename().c_str())!=nullptr;
                    next.undisclosed.push_back(fusionframework::paths::AnsiName(file.path().filename()) + (loaded ? "" : " " + localization::Text("(not loaded)")));
                }
                std::ranges::sort(next.undisclosed);
                next.conflicts=keys::Conflicts(next.bindings);
                auto shared=std::make_shared<const keys::Snapshot>(std::move(next));
                std::scoped_lock lock(mutex_); snapshot_=std::move(shared);
            }
            void OnFocusChanged(bool focused) override { if (focused) Refresh(); }
            void DrawSettingsNavigation(const FrameContext&) override { view_.Navigation(); }
            void Draw(const FrameContext&) override {
                if (view_.Draw(Edit())) QueueGameTask([this] { Refresh(); });
            }
            keys::Editing Edit() {
                std::scoped_lock lock(mutex_);
                return {snapshot_,[](const keys::Editable& target, keys::Chord chord) {
                    QueueGameTask([target,chord] { Set(target,chord); KeybindingsRuntime::Refresh(); });
                }};
            }
        private:
            std::mutex mutex_;
            std::shared_ptr<const keys::Snapshot> snapshot_=std::make_shared<keys::Snapshot>();
            keys::View view_;
        } client;

        bool AddHotkey(OwnHotkey own) {
            if (own.provider.empty() || own.hotkey.id.empty() || own.hotkey.label.empty()) return false;
            own.chord={own.hotkey.key,own.hotkey.modifiers};
            if (const auto saved=settings::Shared().LoadShared()->TryGetString("Hotkeys",own.Key())) {
                keys::Chord chord;
                if (::sscanf_s(saved->c_str(),"%d,%d",&chord.key,&chord.modifiers)==2) own.chord=chord;
            }
            std::scoped_lock lock(hotkeyMutex);
            if (std::ranges::any_of(hotkeys,[&](const auto& other) { return other.Key()==own.Key(); })) return false;
            hotkeys.push_back(std::move(own));
            return true;
        }
    }
    bool Register(const FUSIONUI_KeybindingProvider& provider) { return providers.Add(provider); }
    bool RegisterHotkey(const char* provider, const char* label, keys::Hotkey hotkey, std::function<void()> pressed) {
        return provider && pressed && AddHotkey({provider,label ? label : provider,std::move(hotkey),{},std::move(pressed),{}});
    }
    bool RegisterHandledHotkey(const char* provider, const char* label, keys::Hotkey hotkey, std::function<void(keys::Binding&)> describe) {
        return provider && describe && AddHotkey({provider,label ? label : provider,std::move(hotkey),{},{},std::move(describe)});
    }
    keys::Chord HotkeyChord(std::string_view provider, std::string_view id) {
        std::scoped_lock lock(hotkeyMutex);
        for (const auto& own : hotkeys) if (own.provider==provider && own.hotkey.id==id) return own.chord;
        return {};
    }
    bool DrawHotkey(std::string_view provider, const char* id, const std::function<bool(const char*)>& button) {
        keys::Editable target;
        keys::Binding self;
        {
            std::scoped_lock lock(hotkeyMutex);
            const auto own=std::ranges::find_if(hotkeys,[&](const auto& other) { return other.provider==provider && other.hotkey.id==id; });
            if (own==hotkeys.end()) return false;
            target=EditableOf(*own);
            self=BindingOf(*own);
        }
        struct Page { keys::ChordEditor chords; int drawn=-2; };
        auto& page=common::ContextSlot<Page>();
        const int frame=ImGui::GetFrameCount();
        // The page was away: drop a capture it left open and read the other keys again.
        if (frame!=page.drawn && frame!=page.drawn+1) { page.chords.Cancel(); QueueGameTask([] { Refresh(); }); }
        page.drawn=frame;
        const bool capturing=page.chords.Capturing();
        const auto editing=Edit();
        ImGui::PushID(id);
        if (const auto chord=page.chords.Draw(target.chord,self,&editing,target.fallback,target.handled,button)) editing.set(target,*chord);
        ImGui::PopID();
        return capturing;
    }
    void SetHotkey(const char* provider, const char* id, keys::Chord chord) { Set({"",provider,id},chord); }
    void Refresh() { client.Refresh(); }
    keys::Editing Edit() { return client.Edit(); }
    void OnButton(const RE::ButtonEvent& event) {
        const bool down=event.value>0;
        if (event.device==RE::INPUT_DEVICE::kGamepad) keys::NotePadButton(keys::FromGamepadMask(static_cast<unsigned>(event.idCode)),down);
        // A release still passes, so a press made before a FusionUI modal opened gets its release.
        if (down && Host::Get().WantsGameState()) return;
        if (!(down && event.heldDownSecs==0) && !(event.value==0 && event.heldDownSecs>0)) return;
        int code=static_cast<int>(event.idCode);
        if (event.device==RE::INPUT_DEVICE::kMouse) {
            if (code<0 || code>7) return;
            code+=256;
        } else if (event.device==RE::INPUT_DEVICE::kGamepad) {
            code=keys::FromGamepadMask(static_cast<unsigned>(code));
            if (code<266 || code>281) return;
        } else if (event.device!=RE::INPUT_DEVICE::kKeyboard) return;
        else if ((code>=VK_SHIFT && code<=VK_MENU) || (code>=VK_LSHIFT && code<=VK_RMENU)) return;
        const auto held=[](int key) { return (::GetAsyncKeyState(key)&0x8000)!=0; };
        const int modifiers=(held(VK_SHIFT) ? 1 : 0)|(held(VK_CONTROL) ? 2 : 0)|(held(VK_MENU) ? 4 : 0);
        McmRuntime::OnKey(code,modifiers,down,event.heldDownSecs);
        if (!down) return;
        // A controller chord: the gamepad button held before this one.
        const keys::Chord pressed{code,code>=266 ? keys::HeldModifiersBut(code) : modifiers};
        std::scoped_lock lock(hotkeyMutex);
        for (const auto& own : hotkeys) if (own.pressed && own.chord.key && own.chord==pressed)
            QueueGameTask([pressed=own.pressed] { if (McmRuntime::HotkeysAllowed()) pressed(); });
    }
    void Start() {
        RegisterHotkey("FusionFramework","Fusion Framework",{"OpenSettings","Open Fusion Settings"},[] { OpenSettings(); });
        ImportMenuFrameworkKey();
        fusionui::Register(client,{.name="FUSIONUI_Keybindings",.settings=true,.settingsLabel="Keybindings",.settingsIcon=modern::icon::Keyboard,.settingsCategory="Fusion Setup",.settingsVersion=""});
    }
}
