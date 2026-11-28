#pragma once
// Fallout 76's favorites wheel (radialmenu.swf, RadialMenuRingInner), engine-free: sector geometry, the
// mouse pointer, the entry and icon timelines, and the wheel / quick-inventory state machine Tales'
// converted movie ran. The owner feeds commands and acts on the returned intent.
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
    // The slot's direction in radians (screen y down).
    float SlotAngle(int slot);
    // FO4's quickkey captions beside the slots: 1..9, 0, -, =.
    const char* HotkeyLabel(int slot);

    // FO76 shows no cursor: mouse deltas steer a bounded direction (radius 240, dead zone 12, the converted
    // wheel's values). A move outside the dead zone selects its sector.
    struct Pointer {
        float x = 0.0F, y = 0.0F;
        float reach = 240.0F;  // kRingReach with more than one wheel: the pointer can leave the slots for the tab ring
        // The slot the pointer now points at, or -1 inside the dead zone or out on the tab ring.
        int Move(float dx, float dy);
        bool OnRing() const;
    };

    // Several wheels: their named tabs sit on a thin ring outside the slots, tab 0 centred at the top, clockwise.
    inline constexpr float kRingStart = 270.0F, kRingReach = 300.0F;
    // The tab at direction (x, y) of `count` tabs.
    int RingTab(float x, float y, int count);
    // The tab's centre direction in radians (screen y down).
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
    // The wheel `delta` tabs on, wrapping.
    int StepWheel(int current, int delta, int count);

    // RadialMenuEntryInner selectorFadeOn (frames 10-15) / selectorFadeOff (16-21), 30 fps: the selection
    // highlight's alpha `age` seconds after the slot was selected / deselected.
    float HighlightAlpha(bool selected, float age);
    // radialCategoryIconContainer "selected" (8-13) / "unselected" (1-6): gold glow strength and colour
    // multiplier of a slot icon.
    struct IconPose {
        float glow = 0.0F;
        float brightness = 1.0F;
    };
    IconPose IconPoseAt(bool selected, float age);

    // The quick inventory's category tabs, in tab order.
    enum class Category { All, Weapons, Aid, FoodDrink, Chems, Explosives, Apparel };
    inline constexpr int kCategories = 7;
    const char* CategoryLabel(Category category);
    // An item.type.* icon key's category; anything else (misc, books, ammo) shows only under All.
    Category CategoryOf(std::string_view iconKey);
    enum class Sort { Name, Count, Weight, Value };
    inline constexpr int kSorts = 4;
    const char* SortLabel(Sort sort);

    // One quick-inventory row (FO76 onShowInventory list).
    struct Row {
        std::uint32_t id = 0;  // the owner's row id, handed back by Assign
        std::string text;
        int count = 1;
        int slot = -1;  // quickkey slot it is assigned to, -1 none
        bool equipped = false;
        Category category = Category::All;
        float weight = 0.0F;
        int value = 0;
    };
    // Rows as the list shows them: by lower-case text, then id.
    void SortRows(std::vector<Row>& rows);
    // The rows the quick inventory shows: in `category` (All: every row), containing `search` (case-insensitive),
    // in `sort` order (count, weight and value highest first; ties by name).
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
        Category category = Category::All;  // the quick inventory's filter
        Sort sort = Sort::Name;
        std::string search;
    };

    // What the owner knows this frame.
    struct Facts {
        std::array<bool, kSlots> occupied{};
        bool change = true;   // the quick inventory can be requested and assigned
        bool inspect = true;  // inspect / repair is available
        bool tent = false;    // the survival tent can be placed
        std::array<bool, kSlots> toLeftHand{};  // the Left Hand button acts on the slot
        std::span<const Row> rows;  // sorted (SortRows)
    };

    enum class Command { Accept, Cancel, Close, Next, Previous, Change, Inspect, Tent, LeftHand };
    enum class IntentKind { None, Use, Close, OpenList, CloseList, Assign, Inspect, Tent, LeftHand };
    struct Intent {
        IntentKind kind = IntentKind::None;
        int slot = -1;
        std::uint32_t row = 0;  // Assign: Row::id
    };

    // Selects `slot` (-1 none) unless the list is open; restarts both slots' fades. Returns whether it changed.
    bool Select(State& state, int slot);
    // The converted wheel's Navigate(): what `command` does in the current state.
    Intent Step(State& state, Command command, const Facts& facts);
    // New rows arrived (SetInventory): keep the chosen row, or pick the selected slot's row if untouched.
    void RowsChanged(State& state, const Facts& facts);
    // Advances the slot fades.
    void Advance(State& state, float seconds);
    // Puts the rows the state's category, search and sort show into `shown`, keeping the chosen row when it is still
    // shown, else the first.
    void Refilter(State& state, std::span<const Row> rows, std::vector<Row>& shown);

    // FO76 RadialMenu.updateButtonBar for the favorites wheel, in populateButtonBar order.
    enum class Hint { Tent, Scroll, Select, Use, Change, Inspect, InspectRepair, Back, Wheel, Rename, Category, Sort, LeftHand };
    // `wheels`: how many wheels there are; Wheel and Rename show only with more than one.
    std::vector<Hint> Hints(const State& state, const Facts& facts, bool gamepad, bool repairable, int wheels = 1);
}
