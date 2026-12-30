#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::core::inventory {
    struct RowFlags {
        bool equipped = false;
        bool favorite = false;
        bool tagged = false;
        bool quest = false;
        bool setItem = false;
        bool setActive = false;  // set bonus active (shown only while equipped)
        bool locked = false;
    };

    inline std::string_view LeadIcon(const RowFlags& f) {
        if (f.locked) return "item.locked";
        return f.equipped ? "item.equipped" : std::string_view{};
    }

    // Icons right of the name in this order: favourite, search tag, quest item, set bonus. Quest and set bonus get a
    // slot each so both stay readable.
    inline std::vector<std::string_view> TrailingIcons(const RowFlags& f) {
        std::vector<std::string_view> keys;
        if (f.favorite) keys.emplace_back("item.favorite");
        if (f.tagged) keys.emplace_back("item.tagged");
        if (f.quest) keys.emplace_back("item.quest");
        if (f.setItem) keys.emplace_back(f.setActive && f.equipped ? "item.setbonus.active" : "item.setbonus");
        return keys;
    }

    struct RowLabel {
        std::string name;
        int stars = 0;
        std::string suffix;
    };

    inline std::size_t Utf8Length(std::string_view s) {
        return static_cast<std::size_t>(std::ranges::count_if(s, [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
    }

    inline std::size_t Utf8Prefix(std::string_view s, std::size_t chars) {
        std::size_t i = 0;
        for (std::size_t seen = 0; i < s.size(); ++i) {
            if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && seen++ == chars) break;
        }
        return i;
    }

    // ASCII-only: multi-byte UTF-8 sequences pass through untouched.
    inline std::string Upper(std::string_view s) {
        std::string out(s);
        for (auto& c : out)
            if (static_cast<unsigned char>(c) < 0x80) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return out;
    }

    inline constexpr std::size_t kMaxRowLength = 42;

    // Name + " " + one glyph per star counts against the limit; an overlong legendary name is cut and ends in "…".
    // Non-legendary names are left whole (the list's text shrinks to fit).
    inline RowLabel MakeRowLabel(std::string_view name, int count, int stars, std::size_t maxLength = kMaxRowLength) {
        RowLabel label{std::string(name), std::max(0, stars), {}};
        if (label.stars > 0) {
            const std::size_t starChars = static_cast<std::size_t>(label.stars) + 1;
            const std::size_t length = Utf8Length(name) + starChars;
            if (length > maxLength) {
                const std::size_t keep = maxLength > starChars + 1 ? maxLength - starChars - 1 : 0;
                label.name = std::string(name.substr(0, Utf8Prefix(name, keep))) + "\xE2\x80\xA6";
            }
        }
        if (count != 1) label.suffix = std::format(" ({})", count);
        return label;
    }

    // Integers plain, fractions to at most `decimals` places without trailing zeros.
    inline std::string FormatNumber(double value, int decimals = 1) {
        auto text = std::format("{:.{}f}", value, std::max(0, decimals));
        if (text.find('.') != std::string::npos) {
            while (text.back() == '0') text.pop_back();
            if (text.back() == '.') text.pop_back();
        }
        return text == "-0" ? "0" : text;
    }

    // V/W as Tales' inventory columns print it: value per unit weight, rounded; "--" when either is missing or a
    // positive value weighs nothing, 0 when both are zero.
    inline std::string ValuePerWeight(int value, double weight) {
        if (value < 0 || weight < 0 || (weight == 0 && value > 0)) return "--";
        return weight == 0 ? "0" : FormatNumber(std::round(value / weight), 0);
    }

    // Condition 0..2 fills a dim bar (0..1) from the right, then a bright bar over it (1..2).
    struct ConditionFill {
        float dim = 0.0F;
        float bright = 0.0F;
    };
    inline ConditionFill ConditionBar(float condition) {
        const float c = std::clamp(condition, 0.0F, 2.0F);
        return {std::min(c, 1.0F), std::max(c - 1.0F, 0.0F)};
    }

    // Quantity modal (like FO4's QuantityMenu): opens on the whole stack; arrows step by one, bumpers by a twentieth.
    struct Quantity {
        int maximum = 1;
        int value = 1;
        static Quantity Open(int maximum) {
            const int m = std::max(maximum, 1);
            return {m, m};
        }
        [[nodiscard]] int Step() const { return std::max(maximum / 20, 1); }
        bool Adjust(int delta) {
            const int next = static_cast<int>(std::clamp(static_cast<long long>(value) + delta, 1LL, static_cast<long long>(maximum)));
            if (next == value) return false;
            value = next;
            return true;
        }
        [[nodiscard]] float Fraction() const { return maximum > 1 ? static_cast<float>(value - 1) / static_cast<float>(maximum - 1) : 1.0F; }
    };

    inline constexpr std::uint32_t kUncounted = 0xFFFFFFFFu;

    // "Steel (2/3)" when counted, "Steel (3)" for more than one, else "Steel".
    inline std::string ComponentText(std::string_view name, std::uint32_t need, std::uint32_t have) {
        if (have != kUncounted) return std::format("{} ({}/{})", name, std::min(have, need), need);
        return need > 1 ? std::format("{} ({})", name, need) : std::string(name);
    }
    inline bool ComponentShort(std::uint32_t need, std::uint32_t have) { return have != kUncounted && have < need; }
    // "Desk Fan (2)" for more than one.
    inline std::string SourceText(std::string_view name, std::uint32_t count) {
        return count > 1 ? std::format("{} ({})", name, count) : std::string(name);
    }
    // The repair confirm's highlight: `shown` rows can be highlighted, which a priced way is even while the player is short,
    // so its costs can be read. It opens on an enabled one when there is any.
    template <class Enabled, class Shown>
    int MoveRepairWay(int selected, int direction, int count, Enabled enabled, Shown shown) {
        selected = std::clamp(selected, 0, std::max(0, count - 1));
        for (int step = 1; direction != 0 && step <= count; ++step) {
            const int next = (selected + (direction > 0 ? step : count - step)) % count;
            if (shown(next)) return next;
        }
        if (count == 0 || shown(selected)) return selected;
        for (int i = 0; i < count; ++i) if (enabled(i)) return i;
        for (int i = 0; i < count; ++i) if (shown(i)) return i;
        return selected;
    }
    inline int ScrollTop(int top, int lines, int visible) { return std::clamp(top, 0, std::max(0, lines - visible)); }

    // Returns the slot (-2..2) tab `index` takes, or 3 when it is off the carousel.
    inline int CarouselSlot(int index, int selected, int count) {
        if (count <= 0) return 3;
        int d = ((index - selected) % count + count) % count;
        if (d > count / 2) d -= count;
        return std::abs(d) <= 2 && (count > 2 || d >= 0) ? d : 3;
    }

    inline std::string CompareMarks(int delta) {
        const int n = std::min(std::abs(delta), 3);
        return std::string(static_cast<std::size_t>(n), delta > 0 ? '+' : '-');
    }
}
