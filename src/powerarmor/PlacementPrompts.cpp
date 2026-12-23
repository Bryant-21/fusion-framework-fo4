#include "fusionframework/Game.h"
#include "fusionframework/PapyrusCompat.h"
#include "PlacementPrompts.h"
#include "Text.h"

#include <array>
#include <chrono>
#include <format>
#include <initializer_list>
#include <mutex>
#include <string_view>
#include <utility>

namespace fusionframework::powerarmor::placementhud {
namespace {
constexpr auto kStatusDuration{ std::chrono::seconds{ 4 } };

std::mutex                            g_lock;
std::string                           g_title;
std::string                           g_subtitle;
std::vector<Prompt>                   g_prompts;
std::string                           g_status;
std::chrono::steady_clock::time_point g_statusExpiry;
bool                                  g_active{ false };
bool                                  g_hosted{ false };

// What the last claim handed to Fusion HUD; it stays valid until the next advance.
struct Claimed
{
    std::string                    title, subtitle, status;
    std::vector<Prompt>            prompts;
    std::vector<FUSIONHUD_Prompt>  c;
    FUSIONHUD_PromptPanel          panel{};
} g_claimed;
} // namespace

namespace {
// Display name of the first bound key among a_events in the workshop input context, for the active device
// class, or a_fallback.
std::string Binding(std::initializer_list<std::string_view> a_events, const char* a_fallback)
{
    auto* controls = RE::ControlMap::GetSingleton();
    auto* devices = RE::BSInputDeviceManager::GetSingleton();
    if (!controls || !devices) {
        return a_fallback;
    }

    const std::array keyboardMouse{ RE::INPUT_DEVICE::kKeyboard, RE::INPUT_DEVICE::kMouse };
    const std::array gamepad{ RE::INPUT_DEVICE::kGamepad, RE::INPUT_DEVICE::kGamepad };
    for (const auto event : a_events) {
        for (const auto deviceID : controls->ignoreKeyboardMouse ? gamepad : keyboardMouse) {
            const auto key = controls->GetMappedKey(
                event, deviceID, RE::UserEvents::INPUT_CONTEXT_ID::kWorkshop);
            auto* device = devices->devices[std::to_underlying(deviceID)];
            if (!device || key == RE::ControlMap::kInvalid || key == UINT32_MAX) {
                continue;
            }
            if (deviceID == RE::INPUT_DEVICE::kGamepad) {
                const auto code = static_cast<RE::BS_BUTTON_CODE>(key | std::to_underlying(RE::BS_BUTTON_CODE::kGamepad));
                switch (code) {
                case RE::BS_BUTTON_CODE::kAButton: return "Xenon_A";
                case RE::BS_BUTTON_CODE::kBButton: return "Xenon_B";
                case RE::BS_BUTTON_CODE::kXButton: return "Xenon_X";
                case RE::BS_BUTTON_CODE::kYButton: return "Xenon_Y";
                case RE::BS_BUTTON_CODE::kLTrigger: return "Xenon_L2";
                case RE::BS_BUTTON_CODE::kRTrigger: return "Xenon_R2";
                case RE::BS_BUTTON_CODE::kLShoulder: return "Xenon_L1";
                case RE::BS_BUTTON_CODE::kRShoulder: return "Xenon_R1";
                case RE::BS_BUTTON_CODE::kLStick: return "Xenon_L3";
                case RE::BS_BUTTON_CODE::kRStick: return "Xenon_R3";
                case RE::BS_BUTTON_CODE::kDPAD_Up: return "_DPad_Up";
                case RE::BS_BUTTON_CODE::kDPAD_Down: return "_DPad_Down";
                case RE::BS_BUTTON_CODE::kDPAD_Left: return "_DPad_Left";
                case RE::BS_BUTTON_CODE::kDPAD_Right: return "_DPad_Right";
                default: break;
                }
            }
            const auto button = device->deviceButtons.find(key);
            if (button != device->deviceButtons.end() && button->second &&
                !button->second->name.empty()) {
                return std::string{ button->second->name.c_str() };
            }
        }
    }
    return a_fallback;
}

// Fusion HUD draws "Xenon_A" as a button; plain text shows "A".
std::string KeyText(std::string a_key)
{
    for (const std::string_view glyph : { "Xenon_", "_DPad_" })
        for (auto at = a_key.find(glyph); at != std::string::npos; at = a_key.find(glyph)) a_key.erase(at, glyph.size());
    return a_key;
}

} // namespace

std::vector<Prompt> BasePrompts()
{
    return { { Binding({ "Accept", "Activate" }, i18n::Text("Activate/Accept").c_str()), i18n::Text("PLACE") },
             { std::format("{} / {}", Binding({ "LTrigger" }, i18n::Text("Aim").c_str()),
                           Binding({ "RTrigger" }, i18n::Text("Attack").c_str())),
               i18n::Text("ROTATE") },
             { std::format("{} / {}", Binding({ "ZoomIn" }, i18n::Text("Zoom in").c_str()),
                           Binding({ "ZoomOut" }, i18n::Text("Zoom out").c_str())),
               i18n::Text("DISTANCE") },
             { Binding({ "Cancel", "UIMenuCancel", "CloseMenu" }, i18n::Text("Cancel").c_str()), i18n::Text("CANCEL") } };
}

void Show(std::string a_title, std::string a_subtitle, std::vector<Prompt> a_prompts)
{
    std::string unhosted;
    {
        const std::lock_guard lock{ g_lock };
        if (!g_hosted) {
            unhosted = a_subtitle;
            for (const auto& prompt : a_prompts) unhosted += std::format(". {}: {}", KeyText(prompt.key), prompt.label);
        }
        g_title = std::move(a_title);
        g_subtitle = std::move(a_subtitle);
        g_prompts = std::move(a_prompts);
        g_active = true;
    }
    if (!unhosted.empty()) RE::SendHUDMessage::ShowHUDMessage(unhosted.c_str(), nullptr, false, true);
}

void Status(std::string a_text)
{
    {
        const std::lock_guard lock{ g_lock };
        if (g_active && g_hosted) {
            g_status = std::move(a_text);
            g_statusExpiry = std::chrono::steady_clock::now() + kStatusDuration;
            return;
        }
    }
    RE::SendHUDMessage::ShowHUDMessage(a_text.c_str(), nullptr, true, true);
}

void SetHosted()
{
    const std::lock_guard lock{ g_lock };
    g_hosted = true;
}

void Hide()
{
    const std::lock_guard lock{ g_lock };
    g_active = false;
    g_status.clear();
}

void Claim(FUSIONHUD_Overlays* a_out)
{
    if (!FUSIONHUD_HAS(FUSIONHUD_Overlays, a_out, prompts)) return;
    {
        const std::lock_guard lock{ g_lock };
        if (!g_active) return;
        if (!g_status.empty() && std::chrono::steady_clock::now() >= g_statusExpiry) g_status.clear();
        g_claimed.title = g_title;
        g_claimed.subtitle = g_subtitle;
        g_claimed.status = g_status;
        g_claimed.prompts = g_prompts;
    }
    g_claimed.c.clear();
    for (const auto& prompt : g_claimed.prompts)
        g_claimed.c.push_back({ sizeof(FUSIONHUD_Prompt), prompt.key.c_str(), prompt.label.c_str() });
    g_claimed.panel = { sizeof(FUSIONHUD_PromptPanel), g_claimed.title.c_str(), g_claimed.subtitle.c_str(), g_claimed.status.c_str(),
                        static_cast<std::uint32_t>(g_claimed.c.size()), g_claimed.c.data() };
    a_out->prompts = &g_claimed.panel;
    a_out->set |= FUSIONHUD_OVERLAY_PROMPTS;
}

} // namespace fusionframework::powerarmor::placementhud
