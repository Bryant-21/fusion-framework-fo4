#pragma once
// A "Support the author" page: link cards that open in the browser, each with a copy button. The
/// links live in ui/src/modern/fusionui_support_links.inc, compiled into FusionFramework.dll.

#include <cstdint>
#include <span>
#include <string_view>

namespace fusionui::modern {
    struct SupportLink {
        const char* glyph;  // Font Awesome Brands
        const char* name;   // or a "$Key" of your translations
        const char* url;
        std::uint32_t color;  // logo colour, IM_COL32
    };
    std::span<const SupportLink> SupportLinks();

    // Opens `url` in the default browser on a worker thread, so a slow shell never stalls a frame.
    void OpenUrl(const char* url);

    // Fills the current window's content region.
    void SupportPage();
    // The same page with your own links.
    void SupportPage(std::span<const SupportLink> links);
}
