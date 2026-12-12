#include "fusionui/GameStyle.h"
#include "kit/Settings.h"
#include "modern/UiColorStore.h"

#include <atomic>
#include <chrono>
#include <mutex>

namespace fusionui::gamestyle {
    namespace {
        std::mutex mutex;
        Choice cached;
        std::string colorblindId;
        bool stored = false;
        std::chrono::steady_clock::time_point nextRead{};

        void Refresh() {
            const auto now = std::chrono::steady_clock::now();
            if (now < nextRead) return;
            nextRead = now + std::chrono::seconds(1);
            const auto shared = settings::Shared().LoadShared();
            const auto& doc = *shared;
            const std::string section{kSection};
            const Choice defaults;
            stored = doc.Has(section, "sStyle");
            cached = {doc.GetString(section, "sStyle", defaults.style), doc.GetBool(section, "bStyleFollowsPipboy", defaults.followsPipboy),
                      doc.GetString(section, "sColorScheme", defaults.colorScheme), doc.GetString(section, "sHighlightColor", defaults.highlight)};
            colorblindId = doc.GetString(section, "sColorblind", "");
            uicolors::Read(doc);
            uicolors::SetCustom(cached.colorScheme == uicolors::kSchemeName);
        }
    }

    Choice Saved() {
        std::lock_guard lock(mutex);
        Refresh();
        return cached;
    }

    bool Stored() {
        std::lock_guard lock(mutex);
        Refresh();
        return stored;
    }
}

namespace fusionui::colorblind {
    std::string Saved() {
        std::lock_guard lock(gamestyle::mutex);
        gamestyle::Refresh();
        return gamestyle::colorblindId;
    }

    void Save(std::string_view id) {
        settings::Shared().Update([&](auto& doc) { doc.Set(std::string(gamestyle::kSection), "sColorblind", std::string(id)); });
        std::lock_guard lock(gamestyle::mutex);
        gamestyle::colorblindId = id;
    }

    const Palette* Current() { return Find(Saved()); }
}

namespace fusionui::gamestyle {

    namespace {
        std::mutex pipboyMutex;
        std::string pipboyStyle;
    }

    void SetFittedPipboyStyle(std::string_view style) {
        std::lock_guard lock(pipboyMutex);
        pipboyStyle = style;
    }

    std::string FittedPipboyStyle() {
        std::lock_guard lock(pipboyMutex);
        return pipboyStyle;
    }

    namespace {
        std::atomic<std::string_view (*)()> worldStyleSource{};
    }

    void SetWorldStyleSource(std::string_view (*source)()) { worldStyleSource = source; }

    Resolved Current() {
        const auto source = worldStyleSource.load();
        auto resolved = Resolve(Saved(), FittedPipboyStyle(), {}, source ? source() : std::string_view{});
        resolved.highlight = uicolors::Color(uicolors::Role::Highlight, resolved.highlight) | (uicolors::Picked(uicolors::Role::Highlight) & IM_COL32_A_MASK);
        return resolved;
    }

    namespace {
        std::atomic<bool> londonType{};
    }

    void SetLondonType(bool london) { londonType = london; }

    bool LondonType() { return londonType.load() && modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout4; }

    void Save(const Choice& choice) {
        settings::Shared().Update([&](auto& doc) {
            const std::string section{kSection};
            doc.Set(section, "sStyle", choice.style);
            doc.Set(section, "bStyleFollowsPipboy", choice.followsPipboy);
            doc.Set(section, "sColorScheme", choice.colorScheme);
            doc.Set(section, "sHighlightColor", choice.highlight);
        });
        std::lock_guard lock(mutex);
        cached = choice;
        uicolors::SetCustom(choice.colorScheme == uicolors::kSchemeName);
        stored = true;
        nextRead = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    }
}
