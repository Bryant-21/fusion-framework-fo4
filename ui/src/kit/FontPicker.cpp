#include "core/FontOverride.h"
#include "fusionui/Common.h"
#include "fusionui/GameStyle.h"
#include "fusionui/Paths.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Localization.h"
#include "kit/Settings.h"
#include "kit/TextFonts.h"

#include <array>
#include <cmath>
#include <optional>
#include <string>

namespace fusionui::common {
    namespace {
        namespace fo = core::fontoverride;
        namespace w = modern::w;
        using localization::Text;

        // One area's list and size; true when what is saved differs from what this launch loaded.
        bool AreaPicker(fo::Area area, const std::string& label, const std::string& help) {
            using localization::Format;
            const auto& keys = fo::KeysOf(area);
            const std::string section{gamestyle::kSection};
            auto& store = settings::Shared();
            const auto shared = store.LoadShared();
            const auto saved = shared->GetString(section, keys.file, "");
            const auto savedScale = fo::ClampScale(shared->GetFloat(section, keys.scale, 1.0));
            const auto save = [&](const std::string& value) { store.Update([&](auto& d) { d.Set(section, keys.file, value); }); };
            ImGui::PushID(static_cast<int>(area));
            ImGui::TextUnformatted(label.c_str());
            const auto none = area == fo::Area::Headings ? Text("Same as text") : Text("Style's own fonts");
            ImGui::SetNextItemWidth(-1);
            const bool open = ImGui::BeginCombo("##font", saved.empty() ? none.c_str() : fo::Label(saved).c_str());
            w::Tooltip(help.c_str());
            if (open) {
                if (ImGui::Selectable(none.c_str(), saved.empty()) && !saved.empty()) save({});
                for (const auto& font : fo::Available(AssetDir() / "fonts", fo::FontDir(AssetDir()), keys.mono))
                    if (ImGui::Selectable(font.label.c_str(), font.value == saved) && font.value != saved) save(font.value);
                ImGui::EndCombo();
            }
            if (!saved.empty()) {
                ImGui::TextUnformatted(Text("Font size").c_str());
                // Saved when the drag ends, not on every frame of it.
                static std::array<std::optional<float>, fo::kAreas.size()> dragging;
                auto& drag = dragging[static_cast<std::size_t>(area)];
                float percent = drag.value_or(savedScale * 100.0F);
                ImGui::SetNextItemWidth(-1);
                if (w::SliderFloat("##fontScale", percent, fo::kMinScale * 100.0F, fo::kMaxScale * 100.0F, "%.0f%%")) drag = percent;
                if (ImGui::IsItemDeactivatedAfterEdit() && drag) {
                    store.Update([&](auto& d) { d.Set(section, keys.scale, static_cast<double>(std::round(*drag) / 100.0F)); });
                    drag.reset();
                }
                w::Tooltip(Text("Makes your font bigger or smaller. Letters from the style's own fonts keep their size.").c_str());
            }
            ImGui::PopID();
            const auto& atLaunch = LaunchFont(area);
            // Headings left empty load Text's font: compare what was saved for this key.
            const auto launchedName = area == fo::Area::Headings && saved.empty() ? std::string() : atLaunch.name;
            if (saved != launchedName || (!saved.empty() && std::abs(savedScale - atLaunch.scale) > 0.001F)) return true;
            if (saved.empty()) return false;
            const auto name = fo::Label(atLaunch.name);
            switch (atLaunch.status) {
            case fo::Status::Missing: w::Callout(Format("{} is not in Data/Interface/Fusion/Fonts. Fusion windows use the style's own fonts.", name)); break;
            case fo::Status::Unreadable: w::Callout(Format("{} could not be read as a font. Fusion windows use the style's own fonts.", name)); break;
            case fo::Status::NoLatin: w::Callout(Format("{} has no Latin letters or digits. Fusion windows use the style's own fonts.", name)); break;
            default: break;
            }
            return false;
        }
    }

    // Read once per launch (LaunchFont): windows keep the fonts they were built with.
    void FontPicker() {
        w::Heading(Text("Fonts"));
        w::Muted(Text("Put .ttf or .otf font files in Data/Interface/Fusion/Fonts to pick them here. Letters a font lacks come from the style's own fonts."));
        bool pending = AreaPicker(fo::Area::Text, Text("Text"), Text("Pick the font of every Fusion window: the HUD, the map, the menus and these settings."));
        pending |= AreaPicker(fo::Area::Headings, Text("Headings and bold text"), Text("Titles, labels and buttons in every Fusion window. Same as text uses the Text font."));
        pending |= AreaPicker(fo::Area::Terminal, Text("Terminals"),
                              Text("Terminals, holotapes and hacking screens, and all text of the Fallout 3 / New Vegas style. Monospace fonts keep the columns lined up."));
        if (pending) {
            w::Badge(Text("Restart pending"), w::Tone::Warn);
            w::Tooltip(Text("Restart the game for this to work.").c_str());
        }
        w::Muted(Text("The font takes effect on the next game launch."));
    }
}
