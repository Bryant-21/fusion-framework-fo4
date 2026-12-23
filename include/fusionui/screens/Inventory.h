#pragma once
#include "fusionui/Colorblind.h"
#include "fusionui/screens/IconRun.h"
#include "fusionui/screens/InventoryModals.h"

#include <optional>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fusionui::screens {
    using fo4::Hint;
    using fo4::ListModel;
    using fo4::Nav;

    // The Pip-Boy page's stage.
    inline constexpr fo4::StageSize kPipBoyPage{876.0F, 700.0F};

    // A signed change, e.g. "+59" or "-20%"; empty text shows nothing.
    struct Delta {
        std::string text;
        bool good = true;
        // #27C3B7 better, #F63122 worse; a colorblind palette's friendly / hostile colours instead.
        [[nodiscard]] ImU32 Ink() const {
            return good ? colorblind::Recolor(colorblind::Role::Friendly, IM_COL32(0x27, 0xC3, 0xB7, 255))
                        : colorblind::Recolor(colorblind::Role::Hostile, IM_COL32(0xF6, 0x31, 0x22, 255));
        }
    };

    struct StatRow {
        std::string label;
        std::string value;
        std::string labelIcon;  // icon key before the label, e.g. "stat.ammo"
        std::string valueIcon;  // icon key before the value, e.g. "damage.ballistic", "currency.caps"
        int compare = 0;        // -3..3: comparison marks beside the row
        Delta delta;            // the workbench preview's change, right of the value
    };

    // One entry of the mod effects bar: the value, then the stat it changes. An entry
    // without a value is a plain line of text.
    struct ModEffect {
        Delta value;
        std::string label;
    };

    // A legendary effect or a mod, with its star count.
    struct Effect {
        std::string text;
        int stars = 0;
        std::string icon;       // drawn after the text and stars, e.g. "item.unique", "item.setbonus.active"
        bool inactive = false;  // the unavailable colour: a set bonus short of its pieces
    };

    struct Item {
        std::string name;
        int count = 1;
        bool equipped = false;
        bool favorite = false;
        bool tagged = false;
        bool quest = false;
        bool setItem = false;
        bool setActive = false;
        bool locked = false;
        bool unique = false;    // the unique gem after the name and stars
        bool disabled = false;  // can't equip / can't trade: drawn in the unavailable colour
        int legendaryStars = 0;
        float condition = -1.0F;  // 0..2 (CND row); below 0 hides the row, 0 is broken
        float rowMeter = -1.0F;   // 0..2: the trade row's condition bar (e.g. fridge / freezer freshness); below 0 hides it
        float weight = -1.0F;     // below 0 hides the Weight row
        Delta weightDelta;
        int value = -1;          // below 0 hides the Value row; the barter rows' price column
        Delta valueDelta;
        std::string currency = "currency.caps";
        std::string description;        // wrapped text above the card's rows
        std::vector<StatRow> stats;     // rows between CND and Weight
        std::vector<Effect> effects;    // legendary effect lines over the card
        std::vector<Effect> mods;       // inspect: CURRENT MODS
        std::string typeLine;
        std::string iconKey;
        std::vector<hud::IconRun> iconRuns;  // the item's rendered icon; the list rows draw it, else iconKey
        ImU32 iconTint = 0;                  // the icon's colour on an unselected row; 0 = the row's ink
        std::vector<std::string> cells;      // trade rows: the Panel::headings columns, right-aligned at the row's end
        std::string favoriteKey;  // the key of the item's favourites slot, beside its heart; empty draws the heart alone
        ImU32 radBadge = 0;       // a radiation mark on the icon's lower right corner, after the name without an icon; 0 none
    };

    struct ListResult {
        bool selectionChanged = false;
        int activated = -1;  // accept on the selected row, or a click on a row
        int heading = -1;    // a clicked Panel::headings column
        bool pager = false;  // the Panel::pager label was clicked
    };

    // A trade panel: header title, rows, footer carry weight (empty hides it) and currency amount.
    struct Panel {
        std::string title;
        std::string weight;
        std::string currencyAmount;
        std::string currency = "currency.caps";
        // Optional list header strip over the rows (it takes the first row slot): a search field, a column pager and
        // sortable column headings over Item::cells (three at full width; more get narrower cells in the fo76 style). All empty / null leaves the plain list.
        std::vector<std::string> headings;
        int sortedHeading = -1;  // draws the sort arrow
        bool descending = false;
        std::string pager;       // e.g. "Columns 1/3 >"; empty hides it
        std::string* search = nullptr;  // the search text; null hides the field. Esc clears it.
        std::string searchHint;         // shown while the field is empty
        bool focusSearch = false;       // put the keyboard into the field this frame
        std::string footnote;           // centred in the footer, e.g. "SHOWN WT 12.5"
        float iconScale = 1.0F;         // the rows' item icons; rows grow to fit a larger one
        bool columnDividers = false;    // faint lines between the cells' columns, through the headings
    };
    enum class Side { Player, Other };

    // One trade panel at the stage position for `side`. Both panels show their selection; only
    // the focused one takes the keyboard / pad; hover selects and a click activates on both. `prices` adds
    // the barter price column (Item::value).
    ListResult InventoryPanel(Side side, const Panel& panel, std::span<const Item> items, ListModel& model, bool focused,
                              const Nav& nav, bool prices = false);

    // Category tab bar with its bumper keys and a selector that slides between tabs.
    // `enabled` (empty: all) greys out tabs with nothing in them; bumpers skip those. Returns the newly
    // selected tab or -1 (bumpers Z / C or LB / RB, or a click).
    int TabBar(std::span<const std::string> tabs, int selected, std::span<const bool> enabled = {});

    // Which card: trade / container (#333 box), inspect (#181C1D box).
    enum class CardLook { Trade, Inspect };
    // The item stats card ("ITEM STATS": Legendary, CND, stats, Weight, Value), centred on stage x
    // `centerX` and growing upward from `bottom`. Returns the card's top.
    float ItemCard(const Item& item, float centerX, float bottom, CardLook look = CardLook::Trade);
    // Legendary effect lines (22 bold), centred on `centerX` with their stars, ending above `bottom`.
    void EffectLines(std::span<const Effect> effects, float centerX, float bottom);

    enum class TradeKind { Barter, Container };
    // Everything the trade / container window shows. Spans and models are the caller's.
    // The keys that step a trade window's tabs, shown beside the tab bar; ImGuiKey_None / common::kNoPad: that
    // direction has no key there.
    struct TabKeys {
        ImGuiKey previousKey = ImGuiKey_Z, nextKey = ImGuiKey_C;
        std::uint32_t previousPad = FUSIONUI_PAD_LB, nextPad = FUSIONUI_PAD_RB;
    };
    // A pending barter offer's caps, between the panels: the arrow points at who is paid.
    struct TradeBalance {
        std::string label;   // empty hides it
        std::string amount;
        std::string currency = "currency.caps";
        int arrow = 0;       // -1 the player, 1 the vendor, 0 neither
        bool dim = false;    // the payer can't cover it
    };
    struct TradeView {
        TradeKind kind = TradeKind::Barter;
        std::span<const std::string> tabs;
        std::span<const bool> tabEnabled;  // empty: every tab enabled
        int tab = 0;
        TabKeys tabKeys;
        Panel player, other;
        std::span<const Item> playerItems, otherItems;
        ListModel* playerList = nullptr;  // required
        ListModel* otherList = nullptr;   // required
        int column = 0;  // 0 player, 1 other: the focused panel
        std::string corner;  // corner plate label; empty hides it
        std::span<const Hint> hints;
        std::string_view status;
        TradeBalance balance;
        bool interactive = true;
        std::uint64_t session = 0;
    };
    struct PreviewSlot {
        float x = 0.5F, y = 0.4F;
        float size = 0.2F;  // fraction of display height for the host's separate 3D renderer
    };
    struct TradeResult {
        int tab = -1;   // new tab
        int column = 0; // focused panel after this frame
        ListResult player, other;
        int hint = -1;  // clicked hint
        bool inputConsumed = false;  // category navigation must not also transfer or close
        std::optional<PreviewSlot> preview;
    };
    // The trade (barter) and container window: tabs, two panels, effects + card of the focused selection,
    // the corner plate and the hint bar. Buying and selling are per item (the caller's quantity / confirm
    // modals, fo76/Theme.h).
    TradeResult TradeMenu(const TradeView& view, const Nav& nav);

    // Inspect: title + stars, effect lines, ITEM STATS on the left, CURRENT MODS on the right, the INSPECT
    // corner plate and the hint bar. Returns the clicked hint or -1.
    // An item without mods has no CURRENT MODS: its description (a magazine's perk, a bobblehead's bonus) takes that
    // panel, under typeLine as its header, and the card leaves both out; with no description there is no panel.
    // An iconKey of kInspectVaultBoy frames kInspectVaultBoyBox (720-line stage units, top left) in the style's own
    // frame, for the host to move FO4's featured-item Vault Boy movie into.
    inline constexpr const char* kInspectVaultBoy = "inspect.vaultboy";
    inline constexpr float kInspectVaultBoyBox[4]{40.0F, 70.0F, 190.0F, 190.0F};  // x, y, width, height
    int InspectCard(const Item& item, std::span<const Hint> hints);

    // A workbench inventory row, drawn into the box of the stock row it stands in for.
    struct WorkbenchRow {
        Item item;             // Item::cells sit under WorkbenchList::headings
        std::string subtitle;  // small dim second line under the name, cut to fit; the fo76 style draws it in rows tall enough
        float top = 0, height = 0;
        bool selected = false;
    };
    // The bench screen, which only the Fallout 76 style draws: the item's name and lines over
    // the preview, a centre panel round WorkbenchList::rows with its header and an unlock count above it, a right panel
    // with its own rows, and the mode's corner plate. The host moves the stock lists into these boxes (stage units).
    struct StageRect {
        float x0, y0, x1, y1;
    };
    inline constexpr StageRect kWorkbenchCentreRows{655.0F, 561.0F, 1268.0F, 921.0F};
    inline constexpr StageRect kWorkbenchRightRows{1331.1F, 561.0F, 1608.1F, 921.0F};
    // The lines between rows run level through the item stats, the centre list and the right panel.
    inline constexpr float kWorkbenchRowPitch = 36.0F;
    struct WorkbenchLayout {
        std::string title;           // the item's name over the preview
        int stars = 0;
        std::vector<Effect> lines;   // under the name: legendary effects, the mod's description
        std::string header;          // the centre panel's header
        std::string unlocked;        // over the centre panel, e.g. "Mods Unlocked [3/7]"; empty hides it
        std::string rightHeader;
        float rightX = 0, rightWidth = 0;
        std::vector<WorkbenchRow> rightRows;
        std::string corner;          // "Modify" / "Craft"
    };
    // A required perk past the two cards the stock bench movie shows. The host puts its Vault Boy and backdrop in the
    // movie at `box`; the style writes its rank, name and lock where the stock card has them.
    struct PerkCard {
        std::string name, requirement;  // requirement: "Req: 2"; empty without a rank
        bool locked = false;
        StageRect box{}, nameBox{}, requirementBox{}, lockBox{};
    };
    // The workbench's item list, in the current stage's units, drawn over a stock list that keeps every input:
    // nothing here reacts to the mouse or keys.
    struct WorkbenchList {
        float x = 0, width = 0;
        float headingTop = 0;               // the headings' line, just above the first row
        std::string title;                  // over the names (the fo76 style: after the header); empty with no headings hides the line
        std::vector<std::string> headings;  // over Item::cells, right-aligned
        std::span<const WorkbenchRow> rows;
        const WorkbenchLayout* layout = nullptr;  // the bench screen round the rows; null draws the rows alone
        bool moreAbove = false, moreBelow = false;  // the list holds entries scrolled out of view
        // The highlighted mod's effects: the fo76 style's bar over the hint bar, or a line under the rows in the other styles.
        std::span<const ModEffect> modEffects;
        float iconScale = 1.0F;       // the stock rows keep their height: a larger icon stops at it
        bool columnDividers = false;  // as Panel::columnDividers
        // A search field on the headings' line, drawn only: the host types into it. Null hides it; `searchActive` shows
        // the caret.
        const std::string* search = nullptr;
        std::string searchHint;  // shown while the field is empty
        bool searchActive = false;
        std::string notice;  // one line where the first row would be, e.g. why the list is empty
        std::span<const PerkCard> perkCards;
    };
    void WorkbenchItems(const WorkbenchList& list);

    // The Pip-Boy page's paper doll, shown for apparel: the base body (30 % of the Pip-Boy colour)
    // with the slots the selected piece covers drawn over it, and the per-part resistance of one damage type.
    struct PaperDoll {
        enum class Base { Underwear, Clothes, VaultSuit } base = Base::Underwear;
        bool torso = false, leftArm = false, rightArm = false, leftLeg = false, rightLeg = false;
        bool helmet = false, goggles = false, gasMask = false;
        std::string resistIcon = "resist.ballistic";
        int head = 0, chest = 0, leftArmResist = 0, rightArmResist = 0, leftLegResist = 0, rightLegResist = 0;
    };

    // Pip-Boy inventory page (876 x 700 stage): page header (STAT / INV / DATA / RADIO), the sub-tab
    // carousel, the item list, the selected item's card and the bottom bar (weight, caps, DMG / DR).
    struct PipBoyView {
        std::span<const std::string> tabs;  // sub tabs (Weapons, Apparel, ...)
        int tab = 0;
        int page = 1;  // 0 STAT, 1 INV, 2 DATA, 3 RADIO
        std::span<const Item> items;
        ListModel* list = nullptr;  // required
        std::string weight;          // "323 / 425"
        std::string currencyAmount;  // caps
        std::string damage;          // DMG / DR widget value, e.g. "47"; empty hides it
        std::string damageIcon = "stat.damage";
        ImU32 tint = 0;  // Pip-Boy colour; 0 = the HUD colour
        std::span<const Hint> hints;
        const PaperDoll* doll = nullptr;  // apparel: the paper doll over a shorter card
        // Component view (Junk): `list` drives the components ("Steel (12)") instead of the items, and the
        // right side lists the items holding the selected component instead of the card.
        bool componentView = false;
        std::span<const Item> components;
        std::span<const std::string> owners;
        bool interactive = true;
    };
    struct PipBoyResult {
        int tab = -1;
        ListResult list;
        int hint = -1;
        bool inputConsumed = false;
    };
    PipBoyResult InventoryList(const PipBoyView& view, const Nav& nav);

    // The Pip-Boy page's quantity modal ("DROP", or "DESTROY" when over-encumbered) over a dimmed
    // page: the header breaking the box's top edge, the count in 60 bold, the slider with its arrows and marker.
    // Arrows / wheel step by one, bumpers by a twentieth, triggers by a quarter; accept / cancel close it.
    ModalResult PipBoyQuantity(std::string_view header, core::inventory::Quantity& quantity, const Nav& nav, ImU32 tint = 0);
}
