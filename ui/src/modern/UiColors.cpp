#include "fusionui/UiColors.h"
#include "fusionui/Common.h"
#include "fusionui/GameStyle.h"
#include "kit/Settings.h"
#include "modern/UiColorStore.h"

#include <atomic>
#include <mutex>
#include <utility>

namespace fusionui::uicolors {
    namespace {
        std::array<std::atomic<ImU32>, kRoles> shown{};
        std::atomic<std::uint32_t> revision{};
        std::mutex mutex;
        Scheme saved{};
        std::optional<Scheme> preview;
        bool custom = false;
        thread_local bool allAutomatic = false;

        void Publish() {
            const auto& scheme = preview ? *preview : saved;
            bool changed = false;
            for (std::size_t i = 0; i < kRoles; ++i) {
                const ImU32 color = custom ? scheme[i] : 0;
                changed |= shown[i].exchange(color, std::memory_order_relaxed) != color;
            }
            if (changed) ++revision;
        }
    }

    void Read(const fusionframework::config::Document& doc) {
        std::lock_guard lock(mutex);
        for (std::size_t i = 0; i < kRoles; ++i)
            saved[i] = ParseColor(static_cast<Role>(i), doc.GetString(std::string(kSection), std::string(kKeys[i]), "auto")).value_or(0);
        Publish();
    }

    void SetCustom(bool on) {
        std::lock_guard lock(mutex);
        custom = on;
        Publish();
    }

    AllAutomatic::AllAutomatic(bool on) : before_(std::exchange(allAutomatic, allAutomatic || on)) {}
    AllAutomatic::~AllAutomatic() { allAutomatic = before_; }

    ImU32 Picked(Role role) { return allAutomatic ? 0 : shown[static_cast<std::size_t>(role)].load(std::memory_order_relaxed); }

    ImU32 HighlightInk(ImU32 ink) {
        constexpr ImU32 rgb = ~IM_COL32_A_MASK;
        return (ink & rgb) == (common::HudColor() & rgb) ? Color(Role::Highlight, ink) : ink;
    }

    ImU32 OnHighlight(ImU32 automatic) {
        const ImU32 highlight = Picked(Role::Highlight);
        constexpr float kReadable = 3.0F;
        return highlight && Contrast(automatic, highlight) < kReadable ? IM_COL32_WHITE : automatic;
    }

    std::uint32_t Revision() { return allAutomatic ? 0 : 1 + revision.load(std::memory_order_relaxed); }

    Scheme Saved() {
        Refresh();
        std::lock_guard lock(mutex);
        return saved;
    }

    void Preview(const Scheme& scheme) {
        std::lock_guard lock(mutex);
        preview = scheme;
        Publish();
    }

    void Save(const Scheme& scheme) {
        settings::Shared().Update([&](auto& doc) {
            for (std::size_t i = 0; i < kRoles; ++i)
                doc.Set(std::string(kSection), std::string(kKeys[i]), FormatColor(static_cast<Role>(i), scheme[i]));
        });
        std::lock_guard lock(mutex);
        saved = scheme;
        preview.reset();
        Publish();
    }

    void Refresh() { (void)gamestyle::Stored(); }
}
