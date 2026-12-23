#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionframework::config {
    class Document;
}

namespace fusionui::core::hudlayout {
    enum class Id : std::uint8_t {
        None, Health, Ap, Needs, FusionCore, Experience, Team, Crosshair, Enemy, Stealth, Crit, Encounter,
        Compass, Quests, Notifications, Hold, Loot, Revive, Messages, Location, Subtitles, VaultBoy,
        Fatigue, Flashlight, PowerArmorWarning, Tutorial, Magicka, Dialogue, HintBar,
        // In-world markers by FO4 marker type: shown or hidden only, never moved (they ride their world point).
        WorldQuest, WorldPlayerSet, WorldLocation, WorldCompanion, WorldPowerArmor, WorldEnemy, WorldRecon,
        Weapon, Effects, Currency, Challenges, Radiation, Objectives, Grenades, DialogueHistory, Readouts, Count
    };
    inline constexpr std::size_t kCount = static_cast<std::size_t>(Id::Count);

    enum class Group : std::uint8_t { Status, Combat, Quests, Notifications, Interaction, World };
    inline constexpr std::array<std::string_view, 6> kGroupLabels{"Status", "Combat", "Quests", "Notifications", "Interaction", "World markers"};

    struct Info {
        Id id;
        std::string_view key, label;
        Group group;
        bool minimal;
        Id from = Id::None;  // split out of this piece: a layout saved before the split gives it the group's transform (or that piece's own source)
    };
    // Editor order; keys are the TOML table names and never change.
    inline constexpr std::array<Info, kCount - 1> kComponents{{
        {Id::Health, "health", "Health", Group::Status, true},
        {Id::Radiation, "radiation", "Radiation", Group::Status, false, Id::Health},
        {Id::Ap, "ap", "Action points", Group::Status, true},
        {Id::Magicka, "magicka", "Magicka", Group::Status, false},
        {Id::Weapon, "weapon", "Weapon & ammo", Group::Status, false, Id::Needs},
        {Id::Grenades, "grenades", "Grenades", Group::Status, false, Id::Weapon},
        {Id::Needs, "needs", "Survival needs", Group::Status, false},
        {Id::Readouts, "readouts", "Temperature & wind", Group::Status, false, Id::Needs},
        {Id::Effects, "effects", "Active effects", Group::Status, false, Id::Needs},
        {Id::FusionCore, "fusion_core", "Fusion core", Group::Status, false},
        {Id::Experience, "experience", "Experience", Group::Status, false},
        {Id::Location, "location", "Location name", Group::Status, false},
        {Id::Team, "team", "Team", Group::Status, false},
        {Id::Fatigue, "fatigue", "Fatigue warning", Group::Status, false},
        {Id::Flashlight, "flashlight", "Pip-Boy light", Group::Status, false},
        {Id::Crosshair, "crosshair", "Crosshair", Group::Combat, true},
        {Id::Enemy, "enemy", "Enemy health", Group::Combat, false},
        {Id::Stealth, "stealth", "Stealth meter", Group::Combat, false},
        {Id::Crit, "crit", "Critical meter", Group::Combat, false},
        {Id::Encounter, "encounter", "Boss health", Group::Combat, false},
        {Id::Compass, "compass", "Compass", Group::Quests, true},
        {Id::Quests, "quests", "Quest tracker", Group::Quests, false},
        {Id::Notifications, "notifications", "Quest banners & notices", Group::Notifications, false},
        {Id::Currency, "currency", "Caps & currency", Group::Notifications, false, Id::Notifications},
        {Id::Challenges, "challenges", "Challenges", Group::Notifications, false, Id::Notifications},
        {Id::Messages, "messages", "Messages", Group::Notifications, false},
        {Id::Objectives, "objectives", "Quest objectives", Group::Notifications, false, Id::Messages},
        {Id::Subtitles, "subtitles", "Subtitles", Group::Notifications, false},
        {Id::VaultBoy, "vault_boy", "Vault Boy animations", Group::Notifications, false},
        {Id::PowerArmorWarning, "power_armor_warning", "Power armor warning", Group::Notifications, false},
        {Id::Tutorial, "tutorial", "Tutorial tips", Group::Notifications, false},
        {Id::Hold, "hold", "Hold prompt", Group::Interaction, false},
        {Id::Loot, "loot", "Quick loot & item info", Group::Interaction, false},
        {Id::Revive, "revive", "Revive prompt", Group::Interaction, false},
        {Id::Dialogue, "dialogue", "Dialogue choices", Group::Interaction, true},
        {Id::DialogueHistory, "dialogue_history", "Dialogue history", Group::Interaction, true},
        {Id::HintBar, "hint_bar", "Button hints", Group::Interaction, true},
        {Id::WorldQuest, "world_quest", "Quest targets", Group::World, false},
        {Id::WorldPlayerSet, "world_custom", "Custom marker", Group::World, false},
        {Id::WorldLocation, "world_location", "Locations", Group::World, false},
        {Id::WorldCompanion, "world_companion", "Companions", Group::World, false},
        {Id::WorldPowerArmor, "world_power_armor", "Power armor", Group::World, false},
        {Id::WorldEnemy, "world_enemy", "Enemies", Group::World, false},
        {Id::WorldRecon, "world_recon", "Recon targets", Group::World, false},
    }};
    const Info& InfoOf(Id id);
    std::optional<Id> FromKey(std::string_view key);

    enum class Family : std::uint8_t { Fo76, Fo4, Pipboy3000, Skyrim, Starfield, Fo76Minimal };
    inline constexpr std::size_t kFamilyCount = 6;
    std::string_view FamilyKey(Family family);
    inline bool Editable(Family, Id id) { return id != Id::None; }
    // Dialogue options stay pickable by key and mouse whatever the layout says, so a hidden box would take invisible
    // clicks and leave the player choosing blind: it moves and scales only. The history's keys work the same way.
    inline bool Hideable(Id id) { return id != Id::Dialogue && id != Id::DialogueHistory; }

    inline constexpr float kMinScale = 0.1F, kMaxScale = 2.0F;
    struct Transform {
        float x = 0, y = 0;  // offset from the default place, stage units
        float scale = 1;
        bool visible = true;
        bool operator==(const Transform&) const = default;
    };
    struct Layout {
        std::array<Transform, kCount> parts{};
        Transform& operator[](Id id) { return parts[static_cast<std::size_t>(id)]; }
        const Transform& operator[](Id id) const { return parts[static_cast<std::size_t>(id)]; }
        bool operator==(const Layout&) const = default;
    };
    Layout Minimal();

    // A style's own resize of a part, under the player's layout: stage point p is drawn at pivot + scale * (p - pivot)
    // + (x, y), the pivot's x being the part's anchored edge (0, the stage centre or its width).
    struct Fit {
        float scale = 1, pivotY = 0, x = 0, y = 0;
        float X(float px, float edgeX) const { return edgeX + (px - edgeX) * scale + x; }
        float Y(float py) const { return pivotY + (py - pivotY) * scale + y; }
        bool operator==(const Fit&) const = default;
    };
    // Fallout 76 Minimal draws its pieces smaller. Pieces that sit together share one fit, so each cluster shrinks
    // as a whole toward its screen edge and its pieces cannot overlap. The clusters are the bottom-left vitals and
    // bottom-right weapon block, the bottom-centre meters and compass, the top-centre enemy block, and what sits round
    // the crosshair (notices, prompts, quick loot). The crosshair and world-projected pieces keep their size.
    inline Fit StyleFit(Family family, Id id) {
        if (family != Family::Fo76Minimal) return {};
        constexpr Fit kStatus{0.7F, 1040}, kBottom{0.75F, 1060}, kTop{0.75F, 0}, kTopSide{0.8F, 0}, kCentre{0.8F, 540};
        switch (id) {
        case Id::Health: case Id::Radiation: case Id::Ap: case Id::Magicka: case Id::Needs: case Id::Weapon: case Id::Grenades: case Id::Effects:
        case Id::FusionCore:
        case Id::Location: case Id::Team: case Id::Flashlight:
            return kStatus;
        case Id::Fatigue: return {kStatus.scale, kStatus.pivotY, -20, 0};  // clear of the weapon icon on its row
        case Id::Compass: case Id::Crit: case Id::Encounter: case Id::Experience: case Id::Subtitles: case Id::PowerArmorWarning:
            return kBottom;
        case Id::Enemy: case Id::Stealth: return kTop;
        case Id::Quests: case Id::Messages: case Id::Objectives: case Id::Tutorial: return kTopSide;
        case Id::Notifications: case Id::Currency: case Id::Challenges: case Id::VaultBoy: case Id::Hold: case Id::Revive: return kCentre;
        case Id::Loot: return {0.9F, 540};  // list rows and the hover card's components stay readable at 1080p
        default: return {};
        }
    }

    struct Rect {
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        bool Empty() const { return x1 <= x0 || y1 <= y0; }
        bool Contains(float x, float y) const { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
        float Area() const { return (x1 - x0) * (y1 - y0); }
    };
    Rect Union(Rect a, Rect b);

    // The HUD stage scales with the display height, like FO4's HUD. On a display narrower than the stage's aspect
    // (16:10, 4:3) that stage would run past both sides, so the width decides there and height is left over.
    inline float StageScale(float displayWidth, float displayHeight, float stageWidth, float stageHeight) {
        return displayWidth * stageHeight < displayHeight * stageWidth ? displayWidth / stageWidth : displayHeight / stageHeight;
    }
    // Screen x of stage x = 0 for a group anchored to the left (-1), centre (0) or right (1) screen edge; `stageWidth` in pixels.
    inline float EdgeX(int edge, float displayWidth, float stageWidth) {
        return edge < 0 ? 0.0F : edge > 0 ? displayWidth - stageWidth : (displayWidth - stageWidth) / 2;
    }
    // Screen y of stage y = 0 when `spare` pixels of height are left over: the stage point `pivotY` keeps the share of
    // the screen height it has on a height-scaled stage, so a part hugging the top or bottom keeps hugging it and the
    // stage centre stays on the screen centre.
    inline float EdgeY(float spare, float pivotY, float stageHeight) { return spare * std::clamp(pivotY / stageHeight, 0.0F, 1.0F); }

    struct Placement {
        float x, y, scale;
    };
    // Stage point p lands at origin + scale * p; `edgeX` is the anchored edge's origin, `base` the stage scale, the
    // pivot in stage units.
    Placement Place(float edgeX, float edgeY, float base, const Transform& t, float pivotX, float pivotY);
    // Scale pivot of a component's unscaled box: its anchored side (edge -1 left, 0 centre, 1 right) and the side
    // nearer the screen edge it hugs vertically, so content growing away from that edge keeps the pivot still.
    std::array<float, 2> Pivot(Rect box, int edge, float stageHeight);
    // The crosshair (with the hit markers in its part) is drawn about the stage centre, so it scales about that fixed
    // point: a box-edge pivot slid it up or down as it grew, and its spreading box moved the pivot every frame.
    inline bool ScalesAboutStageCentre(Id id) { return id == Id::Crosshair; }
    // The pivot a part scales about, in stage units: the stage centre for ScalesAboutStageCentre parts (no box
    // needed), else Pivot of last frame's box.
    std::array<float, 2> PartPivot(Id id, Rect box, int edge, float stageWidth, float stageHeight);

    // Snaps to a target line or grid line within `threshold`; `guide` receives the line it snapped to.
    float SnapAxis(float lo, float hi, std::span<const float> targets, float grid, float threshold, float* guide = nullptr);
    // Shift-drag keeps only the larger axis of the total drag.
    std::array<float, 2> LockAxis(float dx, float dy);

    class History {
    public:
        void Reset(const Layout& layout) { states_ = {layout}; at_ = 0; }
        void Push(const Layout& layout);
        const Layout* Undo() { return at_ > 0 ? &states_[--at_] : nullptr; }
        const Layout* Redo() { return at_ + 1 < states_.size() ? &states_[++at_] : nullptr; }
        bool CanUndo() const { return at_ > 0; }
        bool CanRedo() const { return at_ + 1 < states_.size(); }

    private:
        std::vector<Layout> states_{Layout{}};
        std::size_t at_ = 0;
    };

    // Default places a style moved after players had saved layouts, in stage units: a layout older than kLayoutVersion
    // keeps a part the player had moved where it was on screen; an unmoved part takes the new default.
    struct Moved {
        Family family;
        Id id;
        float dx, dy;
    };
    // The Fallout 3 / New Vegas right column, lifted level with the left one.
    inline constexpr std::array<Moved, 9> kMoved{{
        {Family::Pipboy3000, Id::Ap, 0, -30},
        {Family::Pipboy3000, Id::Grenades, 0, -30},
        {Family::Pipboy3000, Id::Magicka, 0, -30},
        {Family::Pipboy3000, Id::Needs, 0, -30},
        {Family::Pipboy3000, Id::Fatigue, 0, -30},
        {Family::Pipboy3000, Id::Flashlight, 0, -30},
        {Family::Pipboy3000, Id::FusionCore, 0, -30},
        {Family::Pipboy3000, Id::Experience, 0, -30},
        {Family::Pipboy3000, Id::Weapon, 0, -13.5F},
    }};
    inline constexpr int kLayoutVersion = 2;
    Transform Migrated(Family family, Id id, Transform t, std::int64_t version);

    // hud_layout.toml: [<family>.<component>] tables, user presets in [presets.<name>.<family>.<component>]; each family
    // table's `version` dates its offsets (absent: 1).
    namespace cfg = fusionframework::config;
    Layout Read(const cfg::Document& document, Family family, std::string_view preset = {});
    void Write(cfg::Document& document, Family family, const Layout& layout, std::string_view preset = {});
    void RemovePreset(cfg::Document& document, std::string_view preset);
    std::vector<std::string> PresetNames(const cfg::Document& document);
    // Other mods' elements (fusionui/HudElements.h) by id, "<Mod>.<element>", in [<family>.ext.<Mod>.<element>]: the id's
    // dot is a level of the table. Write leaves these tables alone, and WriteExt those of elements `layout` does not name,
    // so a mod that is not installed keeps its place.
    using ExtLayout = std::map<std::string, Transform, std::less<>>;
    bool ValidExtKey(std::string_view key);
    ExtLayout ReadExt(const cfg::Document& document, Family family, std::string_view preset = {});
    void WriteExt(cfg::Document& document, Family family, const ExtLayout& layout, std::string_view preset = {});
    void ClearExt(cfg::Document& document, Family family);
    // Dots split TOML table paths, so preset names keep letters, digits, spaces, '-' and '_'.
    std::string PresetName(std::string_view typed);

    // Missing or unreadable reads as empty; Update refuses to overwrite a file that fails to parse.
    cfg::Document Load(const std::filesystem::path& file);
    bool Update(const std::filesystem::path& file, const std::function<void(cfg::Document&)>& edit);
}
