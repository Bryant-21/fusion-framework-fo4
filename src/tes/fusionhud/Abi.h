/* Fusion HUD provider ABI: how other plugins feed the HUD. Plain C, so any compiler or language can use it.
   docs/PROVIDER_API.md explains the rules; fusionhud/Provider.h is the C++ helper.

   Find the host with GetModuleHandleW(L"FusionHUD.dll") + GetProcAddress(FUSIONHUD_GET_API) after F4SE's
   kPostLoad, then register one FUSIONHUD_Provider. Every callback is optional (NULL = not provided).

   Versioning: each struct starts with `size`, set by whoever allocates it. A struct only grows: new fields go at
   the end. A reader or writer touches a field only when `size` covers it (FUSIONHUD_HAS); the host zero-fills
   the rest. Callbacks that return data claim each field by setting its bit in `set`; the host merges providers
   in priority order (higher first, then name) and the first provider that claims a field wins. List sinks
   concatenate in the same order.

   Strings and arrays a provider returns stay its own; they must stay valid until that provider's next call of
   the same callback. The host copies what it keeps. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FUSIONHUD_ABI_VERSION 1u
#define FUSIONHUD_GET_API "FUSIONHUD_GetApi"
#define FUSIONHUD_HAS(type, s, field) ((s)->size >= offsetof(type, field) + sizeof(((type*)0)->field))

/* ---- Sample thread (F4SE task, about every 100 ms) ---- */

/* An actor the HUD shows (enemy meter, nameplates). `actor` is RE::Actor*. */
enum { FUSIONHUD_ACTOR_STARS = 1u, FUSIONHUD_ACTOR_BOSS = 2u, FUSIONHUD_ACTOR_TEAMMATE = 4u };
typedef struct FUSIONHUD_Actor {
    uint32_t size, set;
    int32_t stars;     /* legendary rank 0..5 */
    int32_t boss;      /* a boss: the hardest encounter icon */
    int32_t teammate;  /* counts as the player's team (ally standing, team colour) */
} FUSIONHUD_Actor;

/* Player status the stock HUD has no meter for. Fills are 0..1; < 0 hides that meter. */
enum {
    FUSIONHUD_STATUS_HUNGER = 1u, FUSIONHUD_STATUS_THIRST = 2u, FUSIONHUD_STATUS_FERAL = 4u, FUSIONHUD_STATUS_GLOW = 8u,
    FUSIONHUD_STATUS_NO_NEEDS = 16u, FUSIONHUD_STATUS_INSIDE_AREA = 32u
};
typedef struct FUSIONHUD_Status {
    uint32_t size, set;
    float hunger, thirst;
    float feral;          /* ghoul feral meter */
    float glow;           /* radiation glow on the health bar */
    int32_t noNeeds;      /* hide hunger and thirst, even the host's survival fallback */
    int32_t insideArea;   /* the player stands in a quest area: the compass rolls its area art on */
} FUSIONHUD_Status;

/* A boss health bar under the compass (up to three; the first shows). */
typedef struct FUSIONHUD_Encounter {
    uint32_t size;
    uint32_t id;
    const char* name;
    float health;
} FUSIONHUD_Encounter;
typedef struct FUSIONHUD_EncounterSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_Encounter* encounter);
} FUSIONHUD_EncounterSink;

/* A tracked quest (`quest` is RE::TESQuest*). Category: 0 main, 1 side, 2 misc, 3 event. Timers in seconds, < 0 none. */
enum { FUSIONHUD_QUEST_CATEGORY = 1u, FUSIONHUD_QUEST_TIMER = 2u };
typedef struct FUSIONHUD_Quest {
    uint32_t size, set;
    int32_t category;
    float timer;
} FUSIONHUD_Quest;
enum { FUSIONHUD_OBJECTIVE_TIMER = 1u };
typedef struct FUSIONHUD_Objective {
    uint32_t size, set;
    float timer;
} FUSIONHUD_Objective;

/* An active effect's card (`effect` is RE::ActiveEffect*). `icon` is the FO76 frame name ("MutationIcon");
   `replaces` names the stock consumable category this effect stands for ("ChemsIcon"). */
enum { FUSIONHUD_EFFECT_ICON = 1u, FUSIONHUD_EFFECT_NEGATIVE = 2u, FUSIONHUD_EFFECT_HIDE = 4u, FUSIONHUD_EFFECT_REPLACES = 8u };
typedef struct FUSIONHUD_Effect {
    uint32_t size, set;
    const char* icon;
    int32_t negative;
    int32_t hide;
    const char* replaces;
} FUSIONHUD_Effect;
/* A card with no active effect behind it. `stacks` > 0 makes a stack card ahead of the others; `remaining`
   is 0..1 of the duration left, < 0 untimed. */
typedef struct FUSIONHUD_EffectCard {
    uint32_t size;
    const char* icon;
    int32_t negative;
    float remaining;
    int32_t stacks;
} FUSIONHUD_EffectCard;
typedef struct FUSIONHUD_EffectSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_EffectCard* card);
} FUSIONHUD_EffectSink;

/* The equipped weapon. Condition 0..2 (above 1 is over-repaired), < 0 hides it; iconKey resolves through icon(). */
enum { FUSIONHUD_WEAPON_CONDITION = 1u, FUSIONHUD_WEAPON_ICON = 2u };
typedef struct FUSIONHUD_Weapon {
    uint32_t size, set;
    float condition;
    const char* iconKey;
} FUSIONHUD_Weapon;

/* The magicka bar, for mods with a magic system (fields merge like the rest: the first claim wins).

   Who shows it: [HUD] sMagickaBar is "auto" by default, and then the bar shows exactly while a provider claims
   FUSIONHUD_MAGICKA_ENABLED with enabled != 0. The player's own choice always wins over a provider: "on" shows the
   bar even while a provider sets enabled = 0, "off" hides it whatever providers ask. Either way it needs values:
   with no VALUES or ACTOR_VALUE claim (or a maximum <= 0) nothing draws.

   Values: `current` / `maximum` in any unit, or `actorValue` (RE::ActorValueInfo*), which the host reads off the
   player each sample: its current value over its permanent value plus temporary modifiers. VALUES wins when a
   provider claims both. `state`: 0 normal, 1 regeneration delayed (the fill dims), 2 warning (the bar pulses and
   does not fade). `flash` is a counter: each change flashes the bar for "not enough magicka" (the first value seen
   does not). `label` replaces the style's own ("MP", "MAGICKA"; Skyrim has none); `color` 0xRRGGBB replaces its fill
   colour. The bar fades out while full, as FO4 and Skyrim fade theirs, and the player moves it in Edit HUD Layout. */
enum {
    FUSIONHUD_MAGICKA_ENABLED = 1u, FUSIONHUD_MAGICKA_VALUES = 2u, FUSIONHUD_MAGICKA_ACTOR_VALUE = 4u,
    FUSIONHUD_MAGICKA_STATE = 8u, FUSIONHUD_MAGICKA_FLASH = 16u, FUSIONHUD_MAGICKA_LABEL = 32u, FUSIONHUD_MAGICKA_COLOR = 64u
};
enum { FUSIONHUD_MAGICKA_NORMAL = 0, FUSIONHUD_MAGICKA_REGEN_DELAY = 1, FUSIONHUD_MAGICKA_WARNING = 2 };
typedef struct FUSIONHUD_Magicka {
    uint32_t size, set;
    int32_t enabled;
    float current, maximum;
    const void* actorValue;
    int32_t state;
    uint32_t flash;
    const char* label;
    uint32_t color;
} FUSIONHUD_Magicka;

/* ---- Any thread ---- */

/* A rendered item icon: alpha runs on a grid x grid raster. `pending` asks the host to try again later. */
typedef struct FUSIONHUD_IconRun {
    int32_t x, y, length, alpha;
} FUSIONHUD_IconRun;
enum { FUSIONHUD_ICON_RUNS = 1u, FUSIONHUD_ICON_PENDING = 2u };
typedef struct FUSIONHUD_Icon {
    uint32_t size, set;
    uint32_t grid;
    uint32_t count;
    const FUSIONHUD_IconRun* runs;
    int32_t pending;
} FUSIONHUD_Icon;

/* An item's display name as the game shows it: the provider strips its own markup and reports stars and the
   unique gem. */
enum { FUSIONHUD_LABEL_STARS = 1u, FUSIONHUD_LABEL_TEXT = 2u, FUSIONHUD_LABEL_UNIQUE = 4u };
typedef struct FUSIONHUD_ItemLabel {
    uint32_t size, set;
    int32_t stars;
    const char* text;
    int32_t unique;
} FUSIONHUD_ItemLabel;

/* A compass or floating marker's quest area (`iconType` is RE::MarkerIconTypes, `handle` the target's
   ObjectRefHandle bits). The host points the marker at the area's centre and hides it inside the area. */
enum { FUSIONHUD_AREA_FOUND = 1u };
typedef struct FUSIONHUD_MarkerArea {
    uint32_t size, set;
    int32_t found, inside;
    double x, y, z, radius;
} FUSIONHUD_MarkerArea;

/* ---- UI thread (HUDMenu's advance, once per frame) ---- */

typedef struct FUSIONHUD_Tick {
    uint32_t size;
    float delta;
    int32_t gameplay;       /* the HUD shows and the game runs: toasts age */
    int32_t hudShown;       /* the full HUD shows (not a scope or another mode) */
    uint32_t xpDone;        /* the last experience sequence the host finished showing */
    const char* family;     /* the HUD's style: fo76, fo4, fnv, fo3, skyrim, starfield, modern */
} FUSIONHUD_Tick;

typedef struct FUSIONHUD_Reward {
    uint32_t size;
    /* Providers report facts; Fusion HUD picks the presentation ([HUD] sRewardPresentation). 6 item: one item the player
       received (legendary when stars > 0), shown as the legendary banner with its model or as a plain pickup message.
       1 rewards: a quest's grants, one per line. 0 legendary is the banner the HUD draws; providers send 6. */
    int32_t kind;  /* 0 legendary, 1 rewards, 2 quest started, 3 event completed, 4 quest completed, 5 discovered, 6 item */
    const char* header;
    const char* title;
    uint32_t lineCount;
    const char* const* lines;
    int32_t stars;
    const char* description;
    const char* prompt;
    float age;
    /* Item facts (kind 6). `id` changes for each new reward; `form` (RE::TESBoundObject*) and `extra`
       (RE::ExtraDataList*, the instance; may be null) stay valid until the provider's next advance. */
    uint32_t id;
    const void* form;
    const void* extra;
    int32_t count;
} FUSIONHUD_Reward;

typedef struct FUSIONHUD_Currency {
    uint32_t size;
    const char* icon;  /* currency.* icon key */
    int32_t before, change;
    float age;
} FUSIONHUD_Currency;

typedef struct FUSIONHUD_ChallengeProgress {
    uint32_t size;
    const char* text;
    int32_t current, total;
    float age;
} FUSIONHUD_ChallengeProgress;

typedef struct FUSIONHUD_ChallengeDone {
    uint32_t size;
    const char* header;
    const char* text;
    const char* rewardLabel;
    const char* rewardValue;
    float age;
} FUSIONHUD_ChallengeDone;

typedef struct FUSIONHUD_Revive {
    uint32_t size;
    const char* title;
    int32_t seconds;
    const char* hint;
    float hold;
} FUSIONHUD_Revive;

typedef struct FUSIONHUD_Reputation {
    uint32_t size;
    const char* faction;  /* art code: reputation.<faction> */
    const char* title;
    const char* standing;
    int32_t leftTier, rightTier;
    float from, to;
    int32_t loss, levelUp;
    const char* banner;
    float age;
} FUSIONHUD_Reputation;

typedef struct FUSIONHUD_Radio {
    uint32_t size;
    const char* speaker;
    const char* portrait;
    const char* subtitle;
    int32_t speaking;
    float age, offAge;
} FUSIONHUD_Radio;

typedef struct FUSIONHUD_Casino {
    uint32_t size;
    int32_t game;   /* 0 roulette, 1 dice */
    int32_t color;  /* 0 none, 1 red, 2 black, 3 green */
    const char* verdict;
    const char* colorName;
    int32_t number;
    const char* bet;
    float age;
} FUSIONHUD_Casino;

typedef struct FUSIONHUD_Fanfare {
    uint32_t size;
    int32_t kind;  /* 0 slots 3, 1 slots 5, 2 slots lose, 3 derby win, 4 derby lose */
    float age;
} FUSIONHUD_Fanfare;

typedef struct FUSIONHUD_VatsPart {
    uint32_t size;
    const char* name;
    int32_t chance;
    float health;
    float x, y, z;  /* world point of the limb */
} FUSIONHUD_VatsPart;
typedef struct FUSIONHUD_Vats {
    uint32_t size;
    uint32_t partCount;
    const FUSIONHUD_VatsPart* parts;
    int32_t selected;
    int32_t critical;
    float age;
} FUSIONHUD_Vats;

/* One experience gain; the host plays each sequence once and reports it back in FUSIONHUD_Tick.xpDone. */
typedef struct FUSIONHUD_Experience {
    uint32_t size;
    uint32_t sequence;
    uint32_t startLevel, endLevel;
    float addedXP;
    float percentStart, percentEnd;
} FUSIONHUD_Experience;

/* The toasts and overlays beside the frame. Each points at provider-owned data. `rewardNotice` hides FO4's own
   quest notice while the reward shows; `holdProgress` (0..1, < 0 none) turns the activate prompt into a hold bar. */
enum {
    FUSIONHUD_OVERLAY_REWARD = 1u, FUSIONHUD_OVERLAY_CURRENCY = 2u, FUSIONHUD_OVERLAY_CHALLENGE = 4u,
    FUSIONHUD_OVERLAY_CHALLENGE_DONE = 8u, FUSIONHUD_OVERLAY_REVIVE = 16u, FUSIONHUD_OVERLAY_REPUTATION = 32u,
    FUSIONHUD_OVERLAY_RADIO = 64u, FUSIONHUD_OVERLAY_CASINO = 128u, FUSIONHUD_OVERLAY_FANFARE = 256u,
    FUSIONHUD_OVERLAY_VATS = 512u, FUSIONHUD_OVERLAY_XP = 1024u, FUSIONHUD_OVERLAY_HOLD = 2048u
};
typedef struct FUSIONHUD_Overlays {
    uint32_t size, set;
    const FUSIONHUD_Reward* reward;
    int32_t rewardNotice;
    const FUSIONHUD_Currency* currency;
    const FUSIONHUD_ChallengeProgress* challenge;
    const FUSIONHUD_ChallengeDone* challengeDone;
    const FUSIONHUD_Revive* revive;
    const FUSIONHUD_Reputation* reputation;
    const FUSIONHUD_Radio* radio;
    const FUSIONHUD_Casino* casino;
    const FUSIONHUD_Fanfare* fanfare;
    const FUSIONHUD_Vats* vats;
    const FUSIONHUD_Experience* xp;
    float holdProgress;
} FUSIONHUD_Overlays;

/* Extra quest tracker rows. `first` rows lead the tracked quests, the others follow them. */
typedef struct FUSIONHUD_TrackerRow {
    uint32_t size;
    const char* title;
    uint32_t objectiveCount;
    const char* const* objectives;
    int32_t main, event;
    int32_t first;
} FUSIONHUD_TrackerRow;
typedef struct FUSIONHUD_TrackerSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_TrackerRow* row);
} FUSIONHUD_TrackerSink;

/* ---- Render thread ---- */

/* A team row stacked over the health bar. `rgba` is side x side RGBA8 (NULL: no portrait); the host uploads it
   when `revision` changes. */
typedef struct FUSIONHUD_TeamRow {
    uint32_t size;
    uint32_t id;
    const char* name;
    const char* subtitle;
    float health, rads;
    int32_t downed, leader;
    int32_t level, levelUp;
    const uint8_t* rgba;
    uint32_t side;
    uint64_t revision;
} FUSIONHUD_TeamRow;
/* Portrait look. shape: 0 square, 1 rounded, 2 circle. background: 0 none, 1 grey, 2 HUD colour, 3 solid grey,
   4 solid HUD colour. `portrait` is the side in stage units. */
typedef struct FUSIONHUD_TeamLook {
    uint32_t size;
    float portrait;
    int32_t shape, background;
    int32_t border, shadow, compact;
} FUSIONHUD_TeamLook;
typedef struct FUSIONHUD_TeamSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_TeamRow* row);
    void (*look)(void* host, const FUSIONHUD_TeamLook* look);
} FUSIONHUD_TeamSink;

/* ---- Pip-Boy (UI thread unless noted) ---- */

/* A quest's Pip-Boy DATA tab (`quest` is RE::TESQuest*): 0 main, 1 side, 2 misc, 3 leads, 4 events. An unclaimed
   quest goes by its own quest type. */
enum { FUSIONHUD_PIPBOY_QUEST_CATEGORY = 1u };
typedef struct FUSIONHUD_PipboyQuest {
    uint32_t size, set;
    int32_t category;
} FUSIONHUD_PipboyQuest;

/* The inventory icon of a spell the Pip-Boy would otherwise drop (`spell` is RE::TESForm*, a SPEL): the engine's
   item icon id (0x32 disease, 0x36 chems, ...). Called from the Pip-Boy's item icon lookup. */
enum { FUSIONHUD_SPELL_ICON = 1u };
typedef struct FUSIONHUD_SpellIcon {
    uint32_t size, set;
    uint32_t icon;
} FUSIONHUD_SpellIcon;

/* A Pip-Boy inventory item (`object` is RE::TESBoundObject*): what sorts it into the ARMOR and FOOD/DRINK tabs
   beyond its keywords. Called for every inventory row the Pip-Boy builds. */
enum { FUSIONHUD_PIPBOY_ITEM_POWER_ARMOR = 1u };
typedef struct FUSIONHUD_PipboyItem {
    uint32_t size, set;
    int32_t powerArmor;
} FUSIONHUD_PipboyItem;

/* A timer row on the Pip-Boy EFFECTS tab: an effect named `name` shows `remaining` ("2d 4h"). */
typedef struct FUSIONHUD_EffectTimer {
    uint32_t size;
    const char* name;
    const char* remaining;
} FUSIONHUD_EffectTimer;
typedef struct FUSIONHUD_EffectTimerSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_EffectTimer* timer);
} FUSIONHUD_EffectTimerSink;

/* A hint on the Pip-Boy's hotkey bar. The host draws it, listens for `keyboard` / `gamepad` (BS_BUTTON_CODE, 0 none:
   the provider reads its own key) and calls pipboyHotkey(id) on a press or a click. STAT hints show and listen only
   while the STAT page has focus and no gamepad is in use; AFTER_CLOSE closes the Pip-Boy first and calls back once
   nothing blocks gameplay. `gamepadHold` > 0 presses on a release after holding that long. */
enum { FUSIONHUD_HOTKEY_STAT = 1u, FUSIONHUD_HOTKEY_AFTER_CLOSE = 2u };
typedef struct FUSIONHUD_PipboyHotkey {
    uint32_t size;
    const char* id;
    const char* key;    /* keycap text */
    const char* label;
    int32_t enabled;
    uint32_t flags;
    uint32_t keyboard, gamepad;
    float gamepadHold;
} FUSIONHUD_PipboyHotkey;
typedef struct FUSIONHUD_PipboyHotkeySink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_PipboyHotkey* hotkey);
} FUSIONHUD_PipboyHotkeySink;

/* ---- Inspect card (UI thread: ExamineMenu's frame) ---- */

/* The item on Fusion HUD's inspect / workbench card. `menu` is RE::ExamineMenu*, `object` its current
   RE::TESBoundObject*, `extra` the inventory stack's RE::ExtraDataList* (NULL for none). `workbench` != 0: the
   workbench stats card, which previews the menu's current mod set. The transfer window's card (`transfer` != 0) has
   no menu: `owner` is the RE::TESObjectREFR* holding the stack and `stackIndex` its index in the owner's item. */
typedef struct FUSIONHUD_InspectSubject {
    uint32_t size;
    const void* menu;
    const void* object;
    const void* extra;
    int32_t workbench;
    const void* owner;
    uint32_t stackIndex;
    int32_t transfer;
} FUSIONHUD_InspectSubject;

/* An effect line over the card (legendary effects). Lines sort by stars, keeping provider order within a tier. A
   CURRENT MODS entry named exactly `name` (and only one) gets the line's stars. */
typedef struct FUSIONHUD_InspectEffect {
    uint32_t size;
    const char* name;
    const char* text;
    int32_t stars;
} FUSIONHUD_InspectEffect;
typedef struct FUSIONHUD_InspectEffectSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_InspectEffect* effect);
} FUSIONHUD_InspectEffectSink;

/* What the card shows beyond vanilla data. `stars` 0..5 legendary rank; `condition` 0..2 the CND meter (above 1 is
   overcharged), < 0 none; `setItem` / `setActive` a set piece and its set bonus; `chargeScale` multiplies a charging
   weapon's minPowerPerShot into its Charge Bonus row (unclaimed: 1). */
enum { FUSIONHUD_INSPECT_STARS = 1u, FUSIONHUD_INSPECT_CONDITION = 2u, FUSIONHUD_INSPECT_SET = 4u, FUSIONHUD_INSPECT_CHARGE_SCALE = 8u };
typedef struct FUSIONHUD_InspectItem {
    uint32_t size, set;
    int32_t stars;
    float condition;
    int32_t setItem, setActive;
    float chargeScale;
} FUSIONHUD_InspectItem;

/* A hint on the Inspect card, drawn before the stock Exit hint. `key` is the keycap text, `gamepad` a BSButtonHintData
   name ("Xenon_Y", "Xenon_L3"), `label` text or a $ translation key. The provider reads its own key; the host calls
   inspectHint(id) on a click. */
typedef struct FUSIONHUD_InspectHint {
    uint32_t size;
    const char* id;
    const char* key;
    const char* gamepad;
    const char* label;
    int32_t enabled;
} FUSIONHUD_InspectHint;
typedef struct FUSIONHUD_InspectHintSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_InspectHint* hint);
} FUSIONHUD_InspectHintSink;

/* `hide` takes the card off screen for now (the provider's own dialog shows over Inspect). */
enum { FUSIONHUD_INSPECT_HIDE = 1u };
typedef struct FUSIONHUD_InspectFrame {
    uint32_t size, set;
    int32_t hide;
} FUSIONHUD_InspectFrame;

/* ---- Transfer window (main thread: ContainerMenu / BarterMenu's frame) ---- */

/* One stack of the container or vendor window: `object` RE::TESBoundObject*, `extra` RE::ExtraDataList* (NULL for
   none), `owner` the RE::TESObjectREFR* holding it, `stackIndex` its index in the owner's item, `inContainer` != 0 for
   the container or vendor's side. */
typedef struct FUSIONHUD_TransferSubject {
    uint32_t size;
    const void* object;
    const void* extra;
    const void* owner;
    const void* container;  /* the menu's container or vendor (RE::TESObjectREFR*) */
    uint32_t stackIndex;
    int32_t inContainer;
} FUSIONHUD_TransferSubject;

/* What a provider adds to a row. `locked`: the player can't hand it over (the LOCK hint shows for providers that
   implement transferLock). `levelLocked` greys the row. `freshness` 0..1 a meter on the row (spoilage), < 0 none.
   `icon` a fixed fusionui icon key ("currency.caps"); `art` a key for icon() (a rendered item icon). `weight` the
   weight of one item as the provider shows it. `previewSize` caps the 3D preview's size (fraction of the screen). */
enum {
    FUSIONHUD_TRANSFER_LOCKED = 1u, FUSIONHUD_TRANSFER_LEVEL_LOCKED = 2u, FUSIONHUD_TRANSFER_FRESHNESS = 4u,
    FUSIONHUD_TRANSFER_ICON = 8u, FUSIONHUD_TRANSFER_ART = 16u, FUSIONHUD_TRANSFER_WEIGHT = 32u,
    FUSIONHUD_TRANSFER_PREVIEW_SIZE = 64u
};
typedef struct FUSIONHUD_TransferRow {
    uint32_t size, set;
    int32_t locked;
    int32_t levelLocked;
    float freshness;
    const char* icon;
    const char* art;
    float weight;
    float previewSize;
} FUSIONHUD_TransferRow;

/* ---- Workshop menu (UI thread: WorkshopMenu's AdvanceMovie) ---- */

/* What the workshop menu shows now. `workshop` is the RE::TESObjectREFR* being built at. In Build, `recipe` /
   `object` / `node` are the selected engine recipe (RE::BGSConstructibleObject*, the RE::TESForm* it places,
   RE::Workshop::WorkshopMenuNode*), NULL on a provider tile without a recipe. `category` / `tile` are the open
   provider category and its selected tile (provider ids), NULL in the engine tree. In Modify, `target` is the
   RE::TESObjectREFR* in view (NULL none), `holding` it is grabbed, `wire` a wire is being strung. `buildable` is the
   host's own verdict on the selected recipe (materials, perks, budget). `unbuildable` is the object whose ghost shows
   failing while a provider claims FUSIONHUD_WORKSHOP_UNBUILDABLE_GHOST (NULL none). `gamepad` the last input came
   from a gamepad. */
typedef struct FUSIONHUD_WorkshopState {
    uint32_t size;
    const void* workshop;
    int32_t modify;
    const char* category;
    const char* tile;
    const void* recipe;
    const void* object;
    const void* node;
    const void* target;
    int32_t holding, wire;
    int32_t buildable;
    const void* unbuildable;
    int32_t gamepad;
} FUSIONHUD_WorkshopState;

/* An engine-tree category (`node` RE::Workshop::WorkshopMenuNode*, `keyword` its RE::BGSKeyword* filter, NULL for
   none): its name, a fusionui icon key ("camp.category.power"), or `hide` to leave it out with everything under it. */
enum { FUSIONHUD_WORKSHOP_CATEGORY_LABEL = 1u, FUSIONHUD_WORKSHOP_CATEGORY_ICON = 2u, FUSIONHUD_WORKSHOP_CATEGORY_HIDE = 4u };
typedef struct FUSIONHUD_WorkshopCategory {
    uint32_t size, set;
    const char* label;
    const char* icon;
    int32_t hide;
} FUSIONHUD_WorkshopCategory;

/* An engine recipe's tile. `thumbnail` is a texture path the engine streams ("textures\\interface\\x.dds", archives
   included); `thumbnailFile` a DDS file on disk, read when `thumbnail` gives nothing. `learned` 0 shows the tile
   locked and drives the Known / Unlockable filters (unclaimed: learned). Recipes with the same `variantGroup` (any
   stable pointer, e.g. the group's form) in the same folder share one tile with a variant grid, titled
   `variantGroupName` (NULL: the first recipe's label); unclaimed, a form-list recipe groups by its list. `hide` leaves
   the recipe out. */
enum {
    FUSIONHUD_WORKSHOP_RECIPE_LABEL = 1u, FUSIONHUD_WORKSHOP_RECIPE_THUMBNAIL = 2u, FUSIONHUD_WORKSHOP_RECIPE_THUMBNAIL_FILE = 4u,
    FUSIONHUD_WORKSHOP_RECIPE_LEARNED = 8u, FUSIONHUD_WORKSHOP_RECIPE_VARIANT_GROUP = 16u, FUSIONHUD_WORKSHOP_RECIPE_HIDE = 32u
};
typedef struct FUSIONHUD_WorkshopRecipe {
    uint32_t size, set;
    const char* label;
    const char* thumbnail;
    const char* thumbnailFile;
    int32_t learned;
    const void* variantGroup;
    int32_t hide;
    const char* variantGroupName;
} FUSIONHUD_WorkshopRecipe;

/* A category the provider adds (Blueprints, Recent, Modify's Lock / Wallpapers / Replace). `id` is the provider's,
   unique among its categories. `modify` lists it in Modify instead of Build; `first` puts it ahead of the engine's
   categories (Build) or right after Edit (Modify). `enabled` 0 greys it. */
typedef struct FUSIONHUD_WorkshopProviderCategory {
    uint32_t size;
    const char* id;
    const char* label;
    const char* icon;
    int32_t modify;
    int32_t first;
    int32_t enabled;
} FUSIONHUD_WorkshopProviderCategory;
typedef struct FUSIONHUD_WorkshopCategorySink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_WorkshopProviderCategory* category);
} FUSIONHUD_WorkshopCategorySink;

/* A tile of a provider category. `state`: FUSIONHUD_WORKSHOP_TILE_*. A tile with a `recipe` (RE::BGSConstructibleObject*
   in the workshop's tree) is an engine recipe: the host selects, describes and builds it as its own. Otherwise the
   provider acts on it: `action` names the accept hint ("Lock", "Apply"; NULL "Select"), `preview` is an
   RE::TESBoundObject* for the 3D preview (NULL none). `selected` != 0 moves the cursor onto it when the list changes. */
enum {
    FUSIONHUD_WORKSHOP_TILE_BUILDABLE = 0, FUSIONHUD_WORKSHOP_TILE_MISSING_MATERIALS = 1, FUSIONHUD_WORKSHOP_TILE_UNAVAILABLE = 2,
    FUSIONHUD_WORKSHOP_TILE_LOCKED = 3
};
typedef struct FUSIONHUD_WorkshopTile {
    uint32_t size;
    const char* id;
    const char* label;
    const char* thumbnail;
    const char* thumbnailFile;
    int32_t state;
    const void* recipe;
    const void* preview;
    const char* action;
    int32_t selected;
} FUSIONHUD_WorkshopTile;
typedef struct FUSIONHUD_WorkshopTileSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_WorkshopTile* tile);
} FUSIONHUD_WorkshopTileSink;

/* The item card. NAME / BANNER ("--RESERVED--") / DESCRIPTION / BUILT (text, "3") / STORED override the host's.
   Rows from the sink go to `section` 0 Build Requirements, 1 Input Requirements, 2 Produces, after the host's;
   `requirements` != 0 makes the provider's section-0 rows replace the host's (a blueprint's summed costs). */
enum {
    FUSIONHUD_WORKSHOP_CARD_NAME = 1u, FUSIONHUD_WORKSHOP_CARD_BANNER = 2u, FUSIONHUD_WORKSHOP_CARD_DESCRIPTION = 4u,
    FUSIONHUD_WORKSHOP_CARD_BUILT = 8u, FUSIONHUD_WORKSHOP_CARD_STORED = 16u, FUSIONHUD_WORKSHOP_CARD_REQUIREMENTS = 32u
};
typedef struct FUSIONHUD_WorkshopCard {
    uint32_t size, set;
    const char* name;
    const char* banner;
    const char* description;
    const char* built;
    int32_t stored;
    int32_t requirements;
} FUSIONHUD_WorkshopCard;
typedef struct FUSIONHUD_WorkshopRow {
    uint32_t size;
    int32_t section;
    const char* icon;  /* fusionui icon key before the label, NULL none */
    const char* label;
    const char* value;  /* "12/4", "3"; NULL none */
    int32_t missing;    /* red */
} FUSIONHUD_WorkshopRow;
typedef struct FUSIONHUD_WorkshopRowSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_WorkshopRow* row);
} FUSIONHUD_WorkshopRowSink;

/* A hint on the workshop menu's bar. The host draws it and calls workshopAction(HINT, id) when a key comes up whose
   workshop user event is `event` ("Accept", "Cancel", "XButton", "YButton" (SPACE / pad Y), "RShoulder", ...) or whose
   keyboard scan code is `keyboard` (0 none). A matching enabled hint takes the key before the host's own use of it.
   `key` is the keycap text (NULL: the host names the key mapped to `event`); `gamepad` a pad button name ("A", "B",
   "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS", "Back"). */
typedef struct FUSIONHUD_WorkshopHint {
    uint32_t size;
    const char* id;
    const char* event;
    uint32_t keyboard;
    const char* key;
    const char* gamepad;
    const char* label;
    int32_t enabled;
} FUSIONHUD_WorkshopHint;
typedef struct FUSIONHUD_WorkshopHintSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_WorkshopHint* hint);
} FUSIONHUD_WorkshopHintSink;

/* The menu's frame. BUDGET: the bar's `budget` and `budgetStored` (0..1). BLUEPRINT_BUDGET: `blueprintBudget` (0..1)
   replaces the bar while a blueprint is placed, < 0 none. MESSAGE: a line under the budget. BLOCKER: the selected
   recipe can't be built now; the text shows as the message and Build greys. HIDE takes the menu off screen (the
   provider's own UI is up). PASS_INPUT: the menu reads no keys (a free camera owns them); `helpTop` / `helpBottom`
   show under the hints and `cameraDot` marks the camera. HOST_HINTS: `hostHints` 0 drops the host's hints but the
   Build / Modify switch. LIST: a pick list over the menu (`listTitle`, `listRows`); the host moves its cursor and
   reports LIST_ACCEPT (the row) or LIST_CANCEL to the provider that claimed it. UNBUILDABLE_GHOST: a recipe the player
   can't build still gets its placement ghost (materials waived while it is made); the provider fails its placement
   itself (FUSIONHUD_WorkshopState.unbuildable). */
enum {
    FUSIONHUD_WORKSHOP_BUDGET = 1u, FUSIONHUD_WORKSHOP_BLUEPRINT_BUDGET = 2u, FUSIONHUD_WORKSHOP_MESSAGE = 4u,
    FUSIONHUD_WORKSHOP_BLOCKER = 8u, FUSIONHUD_WORKSHOP_HIDE = 16u, FUSIONHUD_WORKSHOP_PASS_INPUT = 32u,
    FUSIONHUD_WORKSHOP_HOST_HINTS = 64u, FUSIONHUD_WORKSHOP_LIST = 128u, FUSIONHUD_WORKSHOP_UNBUILDABLE_GHOST = 256u
};
typedef struct FUSIONHUD_WorkshopFrame {
    uint32_t size, set;
    float budget, budgetStored;
    float blueprintBudget;
    const char* message;
    const char* blocker;
    int32_t hide;
    int32_t passInput;
    const char* helpTop;
    const char* helpBottom;
    int32_t cameraDot;
    int32_t hostHints;
    const char* listTitle;
    uint32_t listCount;
    const char* const* listRows;
    int32_t unbuildableGhost;
} FUSIONHUD_WorkshopFrame;

/* workshopAction's `action`. OPEN / CLOSE: a menu session starts or ends (every provider). CATEGORY: one of the
   provider's categories opened (`id`). SELECT / ACTIVATE: the cursor moved onto / accept on one of its tiles (`id`).
   HINT: one of its hints (`id`). LIST_ACCEPT (`value` the row) / LIST_CANCEL: its pick list. PLACED: the host built the
   selected recipe (every provider). */
enum {
    FUSIONHUD_WORKSHOP_OPEN = 1, FUSIONHUD_WORKSHOP_CLOSE = 2, FUSIONHUD_WORKSHOP_CATEGORY = 3, FUSIONHUD_WORKSHOP_SELECT = 4,
    FUSIONHUD_WORKSHOP_ACTIVATE = 5, FUSIONHUD_WORKSHOP_HINT = 6, FUSIONHUD_WORKSHOP_LIST_ACCEPT = 7,
    FUSIONHUD_WORKSHOP_LIST_CANCEL = 8, FUSIONHUD_WORKSHOP_PLACED = 9
};

/* ---- Death screen (game thread, F4SE task about every 100 ms) ---- */

/* A provider's own death flow (FO76 respawn). `sequence` != 0 claims the screen for that death; 0 leaves it to the
   host, which shows vanilla Fallout 4's "YOU DIED" while the player is dead and lets the engine reload as usual.
   `seconds` > 0 shows `title` (NULL "RESPAWN") over the countdown; 0 shows the `hint` (NULL "Respawn") and the
   respawn keys (Space, E, Enter, pad A) call deathAction with the sequence. */
typedef struct FUSIONHUD_DeathFrame {
    uint32_t size;
    uint32_t sequence;
    const char* title;
    int32_t seconds;
    const char* hint;
} FUSIONHUD_DeathFrame;

/* ---- Main and pause menus (main thread, when MainMenu loads its movie) ---- */

/* A picture beside a large title-menu row while it is selected (FO76's Vault Boys). `label` names the row's picture:
   "play", "character", "store", "friends" or "challenges". `path` is a PNG under Data; x / y / width / height its box in
   stage units from the row's label left edge and banner top. An animated sheet holds `frames` cells, `columns` across,
   row by row, played at `fps` from the row's selection; `loop` 0 holds the last frame. */
typedef struct FUSIONHUD_MenuArt {
    uint32_t size;
    const char* label;
    const char* path;
    float x, y, width, height;
    int32_t frames, columns;
    float fps;
    int32_t loop;
} FUSIONHUD_MenuArt;
typedef struct FUSIONHUD_MenuArtSink {
    void* host;
    void (*add)(void* host, const FUSIONHUD_MenuArt* art);
} FUSIONHUD_MenuArtSink;

/* The title menu's background. MUSIC: `music` (a .xwm under Data) replaces the stock theme, `musicVolume` 0..1 (0
   mutes it), `musicFadeMs` its fade (< 0 keeps the game's). VIDEO: `video` (a .bk2 under Data) replaces
   MainMenuLoop.bk2; the host opens it through bink2w64's BinkOpen, so a provider that hooks BinkOpen can play it on its
   own Bink runtime. A file that does not open leaves the stock one. */
enum { FUSIONHUD_MENU_MUSIC = 1u, FUSIONHUD_MENU_VIDEO = 2u };
typedef struct FUSIONHUD_MenuMedia {
    uint32_t size, set;
    const char* music;
    float musicVolume;
    int32_t musicFadeMs;
    const char* video;
} FUSIONHUD_MenuMedia;

/* ---- Load screen (the thread that opens LoadingMenu, as it loads its movie) ---- */

/* A full-screen backdrop under the native load screen (a photo): `rgba` is `width` x `height` 8-bit RGBA rows, copied
   before the call returns. `hideModel` non-zero skips the engine's 3D load-screen model behind it. */
typedef struct FUSIONHUD_LoadScreen {
    uint32_t size;
    const uint8_t* rgba;
    uint32_t width, height;
    int32_t hideModel;
} FUSIONHUD_LoadScreen;

/* ---- Favorites (main thread: an F4SE task while the favorites wheel or cross is open) ---- */

/* A favorited stack of the player's: `object` RE::TESBoundObject*, `extra` RE::ExtraDataList* (NULL for none),
   `stackIndex` its index in the player's item, `slot` its quickkey 0..11. */
typedef struct FUSIONHUD_FavoritesSubject {
    uint32_t size;
    const void* object;
    const void* extra;
    uint32_t stackIndex;
    int32_t slot;
} FUSIONHUD_FavoritesSubject;

/* What a provider adds to a slot. `condition` 0..2 the CND meter (above 1 is over-repaired), < 0 none; `art` a key for
   icon() (the item's rendered silhouette), drawn instead of its type icon. */
enum { FUSIONHUD_FAVORITES_CONDITION = 1u, FUSIONHUD_FAVORITES_ART = 2u };
typedef struct FUSIONHUD_FavoritesSlot {
    uint32_t size, set;
    float condition;
    const char* art;
} FUSIONHUD_FavoritesSlot;

/* ---- The provider ---- */

typedef struct FUSIONHUD_Provider {
    uint32_t size;
    const char* name;   /* unique; registering it again replaces the old entry */
    int32_t priority;   /* higher wins a field two providers claim */
    void* user;

    /* Sample thread. */
    const char* (*style)(void* user);  /* the style "auto" follows: fo76, fo4, fnv, fo3, skyrim, starfield */
    void (*actor)(void* user, const void* actor, FUSIONHUD_Actor* out);
    void (*status)(void* user, FUSIONHUD_Status* out);
    void (*encounters)(void* user, FUSIONHUD_EncounterSink* sink);
    void (*quest)(void* user, const void* quest, FUSIONHUD_Quest* out);
    void (*objective)(void* user, const void* quest, uint32_t index, FUSIONHUD_Objective* out);
    void (*effect)(void* user, const void* effect, FUSIONHUD_Effect* out);
    void (*effectCards)(void* user, FUSIONHUD_EffectSink* sink);
    void (*weapon)(void* user, FUSIONHUD_Weapon* out);

    /* Any thread. */
    void (*icon)(void* user, const char* key, FUSIONHUD_Icon* out);
    void (*itemLabel)(void* user, const char* text, FUSIONHUD_ItemLabel* out);
    void (*markerArea)(void* user, uint32_t handle, int32_t iconType, FUSIONHUD_MarkerArea* out);

    /* UI thread. advance runs every HUD frame, shown or not, so queues keep their clocks. */
    void (*advance)(void* user, const FUSIONHUD_Tick* tick, FUSIONHUD_Overlays* out);
    void (*tracker)(void* user, FUSIONHUD_TrackerSink* sink);
    /* What the overlay drew recently: the frame (meters, compass) and the extras (toasts, world pieces). */
    void (*drawing)(void* user, int32_t frame, int32_t extras);
    /* HUDMenu's PreDisplay while the extras draw and no menu is open: offscreen rendering (portraits). */
    void (*preDisplay)(void* user);

    /* Render thread. */
    void (*team)(void* user, FUSIONHUD_TeamSink* sink);

    /* Pip-Boy, UI thread. */
    void (*pipboyQuest)(void* user, const void* quest, FUSIONHUD_PipboyQuest* out);
    void (*spellIcon)(void* user, const void* spell, FUSIONHUD_SpellIcon* out);
    void (*pipboyItem)(void* user, const void* object, FUSIONHUD_PipboyItem* out);
    void (*effectTimers)(void* user, FUSIONHUD_EffectTimerSink* sink);
    /* Every Pip-Boy frame: the hints this provider shows now. */
    void (*pipboyHotkeys)(void* user, FUSIONHUD_PipboyHotkeySink* sink);
    void (*pipboyHotkey)(void* user, const char* id);
    /* Any thread: a mesh (path under Meshes/) Quick-Boy draws instead of its own; it needs a "Screen:0" geometry the
       menu renders onto. NULL or "" keeps Fusion HUD's own screen. */
    const char* (*quickBoyScreen)(void* user);

    /* Inspect card, UI thread. inspectItem runs while the card settles after the item, its mods or the frame's hide
       change; inspectFrame runs every ExamineMenu frame (hints only in Inspect, not at a workbench). */
    void (*inspectItem)(void* user, const FUSIONHUD_InspectSubject* subject, FUSIONHUD_InspectItem* out,
                        FUSIONHUD_InspectEffectSink* effects);
    void (*inspectFrame)(void* user, const FUSIONHUD_InspectSubject* subject, FUSIONHUD_InspectFrame* out,
                         FUSIONHUD_InspectHintSink* hints);
    void (*inspectHint)(void* user, const char* id);

    /* Transfer window, main thread. transferRow runs for each row the window shows, a few times a second;
       transferLock toggles the player's stack's lock and returns non-zero when the provider handled it. */
    void (*transferRow)(void* user, const FUSIONHUD_TransferSubject* subject, FUSIONHUD_TransferRow* out);
    int32_t (*transferLock)(void* user, const FUSIONHUD_TransferSubject* subject);

    /* Workshop menu, UI thread, while Fusion HUD's menu stands in for WorkshopMenu. workshopCategory runs for each
       engine category and workshopRecipe for each recipe of the open folder, every refresh (a few times a second):
       keep them cheap. workshopTiles runs for the open category when it is the provider's. workshopCard and
       workshopFrame run every refresh. workshopAction returns non-zero when the provider handled it. */
    void (*workshopCategory)(void* user, const void* node, const void* keyword, FUSIONHUD_WorkshopCategory* out);
    void (*workshopRecipe)(void* user, const void* node, const void* recipe, const void* object, FUSIONHUD_WorkshopRecipe* out);
    void (*workshopCategories)(void* user, const FUSIONHUD_WorkshopState* state, FUSIONHUD_WorkshopCategorySink* sink);
    void (*workshopTiles)(void* user, const FUSIONHUD_WorkshopState* state, const char* category, FUSIONHUD_WorkshopTileSink* sink);
    void (*workshopCard)(void* user, const FUSIONHUD_WorkshopState* state, FUSIONHUD_WorkshopCard* out, FUSIONHUD_WorkshopRowSink* rows);
    void (*workshopFrame)(void* user, const FUSIONHUD_WorkshopState* state, FUSIONHUD_WorkshopFrame* out,
                          FUSIONHUD_WorkshopHintSink* hints);
    int32_t (*workshopAction)(void* user, const FUSIONHUD_WorkshopState* state, int32_t action, const char* id, uint32_t value);

    /* Death screen, game thread. deathFrame runs about every 100 ms; the first provider (priority order) that sets a
       sequence owns the screen. deathAction runs when the player presses the respawn key on that provider's frame. */
    void (*deathFrame)(void* user, FUSIONHUD_DeathFrame* out);
    void (*deathAction)(void* user, uint32_t sequence);

    /* Favorites, main thread, while Fusion HUD's favorites wheel or cross is open. favoritesSlot runs for each favorited
       stack when the wheel opens and after its slots change. favoritesTent(0) returns non-zero while the provider has a
       survival tent to place (the Tent hint shows); favoritesTent(1) places it once the wheel has closed. */
    void (*favoritesSlot)(void* user, const FUSIONHUD_FavoritesSubject* subject, FUSIONHUD_FavoritesSlot* out);
    int32_t (*favoritesTent)(void* user, int32_t place);

    /* Main and pause menus, main thread. menuMedia runs each time MainMenu loads its movie; the first title screen comes
       before kGameDataReady, so a provider that supplies it registers at kPostLoad. Rows of its own go into the pause
       menu through fusionui::pause::AddEntry (the stock list), which the host draws with the rest. */
    void (*menuMedia)(void* user, FUSIONHUD_MenuMedia* out, FUSIONHUD_MenuArtSink* art);

    /* Load screen, the thread that opens LoadingMenu: runs each time it loads its movie while the native load screen
       draws ([Menus] bLoadScreen). The first provider (priority order) that sets pixels gives the backdrop. */
    void (*loadScreen)(void* user, FUSIONHUD_LoadScreen* out);

    /* Sample thread: the magicka bar (FUSIONHUD_Magicka has the enable rule). */
    void (*magicka)(void* user, FUSIONHUD_Magicka* out);
} FUSIONHUD_Provider;

/* ---- The host ---- */

typedef struct FUSIONHUD_Api {
    uint32_t size;
    uint32_t abiVersion;
    /* Copies the descriptor; `user` and the callbacks must outlive the registration. Returns 0 if it is malformed. */
    int32_t (*registerProvider)(const FUSIONHUD_Provider* provider);
    void (*unregisterProvider)(const char* name);
    /* The native HUD drew its frame recently (stock meters are hidden). */
    int32_t (*frameDrawing)(void);
    /* The objective text the HUD shows beside the floating quest marker on a reference (handle bits). Writes
       at most capacity bytes including the terminator; returns the full length. */
    uint32_t (*objectiveText)(uint32_t handle, char* out, uint32_t capacity);
    /* Seconds a toast stays up in the HUD's current style, for queues that wait for it to finish. */
    float (*rewardLife)(const FUSIONHUD_Reward* reward);
    float (*challengeLife)(void);
    /* The Pip-Boy NEW tab: up to `capacity` base form IDs the player picked up, most recent first. Returns how many
       it wrote; 0 while the NEW tab is off. */
    uint32_t (*newItems)(uint32_t* out, uint32_t capacity);
    /* Fusion HUD's card replaces Inspect's own ([PipBoy] bInspectCard): a provider leaves the stock card alone. */
    int32_t (*inspectCard)(void);
    /* Fusion HUD's workshop menu stands in for WorkshopMenu now ([Menus] bWorkshop): a provider keeps its own build
       menu closed. */
    int32_t (*workshopMenu)(void);
    /* Fusion HUD draws the death screen ([Menus] bDeathScreen): a provider shows its death flow through deathFrame. */
    int32_t (*deathScreen)(void);
    /* Fusion HUD draws the load screen ([Menus] bLoadScreen): a provider gives its backdrop through loadScreen instead of
       drawing its own. */
    int32_t (*loadScreen)(void);
    /* Fusion HUD shows providers' rewards (advance's reward): its toasts draw, or did when a menu opened over them.
       While 0 a provider gives its rewards to the game's own popups instead. */
    int32_t (*rewardsShown)(void);
} FUSIONHUD_Api;

typedef const FUSIONHUD_Api* (*FUSIONHUD_GetApiFn)(void);

#ifdef __cplusplus
}
#endif
