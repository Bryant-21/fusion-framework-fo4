#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::core::wheel {
    inline constexpr int kSlots = 12;

    // Twelve 30-degree sectors, slot 2 pointing right and slots running clockwise (screen y down), so slot 0
    // sits at -60 degrees. x / y is any direction from the centre; returns 0..11.
    int Sector(float x, float y);
    // Radians, screen y down.
    float SlotAngle(int slot);
    const char* HotkeyLabel(int slot);

    // The wheel shows no cursor: mouse deltas steer a bounded direction (radius 240, dead zone 12). A move outside
    // the dead zone selects its sector.
    struct Pointer {
        float x = 0.0F, y = 0.0F;
        float reach = 240.0F;  // kRingReach with more than one wheel: the pointer can leave the slots for the tab ring
        // The slot the pointer now points at, or -1 inside the dead zone or out on the tab ring.
        int Move(float dx, float dy);
        bool OnRing() const;
    };

    // Several wheels: their named tabs sit on a thin ring outside the slots, tab 0 centred at the top, clockwise.
    inline constexpr float kRingStart = 270.0F, kRingReach = 300.0F;
    int RingTab(float x, float y, int count);
    // Radians, screen y down.
    float RingTabAngle(int tab, int count);
    // The pointer has to rest on a tab this long before the wheel switches, so a flick toward an outer slot that
    // overshoots onto the ring does not change wheels.
    struct RingDwell {
        static constexpr float kDwell = 0.4F;
        int tab = -1;
        float held = 0.0F;
        // The tab to switch to once `hovered` (-1 none) has been held for kDwell, else -1.
        int Advance(int hovered, float seconds);
    };
    int StepWheel(int current, int delta, int count);

    // The selection highlight's alpha `age` seconds after the slot was selected / deselected.
    float HighlightAlpha(bool selected, float age);
    // Gold glow strength and colour multiplier of a slot icon.
    struct IconPose {
        float glow = 0.0F;
        float brightness = 1.0F;
    };
    IconPose IconPoseAt(bool selected, float age);

    enum class Category { All, Weapons, Aid, FoodDrink, Chems, Explosives, Apparel };
    inline constexpr int kCategories = 7;
    const char* CategoryLabel(Category category);
    // An item.type.* icon key's category; anything else (misc, books, ammo) shows only under All.
    Category CategoryOf(std::string_view iconKey);
    enum class Sort { Name, Count, Weight, Value };
    inline constexpr int kSorts = 4;
    const char* SortLabel(Sort sort);

    struct Row {
        std::uint32_t id = 0;  // handed back by Assign
        std::string text;
        int count = 1;
        int slot = -1;  // quickkey slot it is assigned to, -1 none
        bool equipped = false;
        Category category = Category::All;
        float weight = 0.0F;
        int value = 0;
    };
    void SortRows(std::vector<Row>& rows);
    std::vector<Row> Shown(std::span<const Row> rows, Category category, std::string_view search, Sort sort);

    struct State {
        int selected = -1;
        bool listOpen = false;
        int listIndex = -1;
        bool listMoved = false;  // the player moved the list since it opened (a refresh keeps the row)
        std::uint32_t listId = 0;
        // Seconds since each slot was last selected / deselected; settled (past every fade) at the start.
        std::array<float, kSlots> ages = {10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10};
        float openAge = 0.0F;  // seconds since the wheel opened (ring and centre roll-on)
        Category category = Category::All;
        Sort sort = Sort::Name;
        std::string search;
    };

    struct Facts {
        std::array<bool, kSlots> occupied{};
        bool change = true;
        bool inspect = true;
        bool tent = false;
        std::array<bool, kSlots> toLeftHand{};
        std::span<const Row> rows;  // sorted (SortRows)
    };

    enum class Command { Accept, Cancel, Close, Next, Previous, Change, Inspect, Tent, LeftHand };
    enum class IntentKind { None, Use, Close, OpenList, CloseList, Assign, Inspect, Tent, LeftHand };
    struct Intent {
        IntentKind kind = IntentKind::None;
        int slot = -1;
        std::uint32_t row = 0;  // Assign: Row::id
    };

    bool Select(State& state, int slot);
    Intent Step(State& state, Command command, const Facts& facts);
    void RowsChanged(State& state, const Facts& facts);
    void Advance(State& state, float seconds);
    void Refilter(State& state, std::span<const Row> rows, std::vector<Row>& shown);

    // The favorites wheel's button hints, in display order.
    enum class Hint { Tent, Scroll, Select, Use, Change, Inspect, InspectRepair, Back, Wheel, Rename, Category, Sort, LeftHand };
    std::vector<Hint> Hints(const State& state, const Facts& facts, bool gamepad, bool repairable, int wheels = 1);
}
