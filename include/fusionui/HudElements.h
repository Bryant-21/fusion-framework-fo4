#pragma once
/* Your own HUD elements in the player's HUD layout. You draw them in your own overlay client; FusionFramework.dll
   says where, and Fusion HUD's layout editor lets the player move, resize and hide them with its own pieces.
   Plain C and nothing of ours: it can be copied into any plugin on its own. Guide: docs/authors/hud-elements.md. */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t FUSIONUI_HudElementId; /* 0 = none */

/* The look the HUD draws in. Later versions may add styles at the end: treat one you do not know like any other. */
enum {
    FUSIONUI_HUD_STYLE_FO76 = 0,
    FUSIONUI_HUD_STYLE_FO4 = 1, /* Fallout: London too */
    FUSIONUI_HUD_STYLE_FO3_FNV = 2,
    FUSIONUI_HUD_STYLE_SKYRIM = 3,
    FUSIONUI_HUD_STYLE_STARFIELD = 4,
    FUSIONUI_HUD_STYLE_FO76_MINIMAL = 5,
    FUSIONUI_HUD_STYLE_COUNT = 6
};

enum {
    FUSIONUI_HUD_ANCHOR_TOP_LEFT = 0,
    FUSIONUI_HUD_ANCHOR_TOP = 1,
    FUSIONUI_HUD_ANCHOR_TOP_RIGHT = 2,
    FUSIONUI_HUD_ANCHOR_LEFT = 3,
    FUSIONUI_HUD_ANCHOR_CENTRE = 4,
    FUSIONUI_HUD_ANCHOR_RIGHT = 5,
    FUSIONUI_HUD_ANCHOR_BOTTOM_LEFT = 6,
    FUSIONUI_HUD_ANCHOR_BOTTOM = 7,
    FUSIONUI_HUD_ANCHOR_BOTTOM_RIGHT = 8
};

enum {
    /* It follows a point in the world: the player can show or hide it, never move or resize it. */
    FUSIONUI_HUD_ELEMENT_SHOW_HIDE_ONLY = 1u << 0,
    /* place() keeps answering while the game hides its HUD (Pip-Boy, dialogue, V.A.T.S., containers...). */
    FUSIONUI_HUD_ELEMENT_ALWAYS = 1u << 1
};

/* Where an element starts out, in stage units: the screen is 1080 high and, at 16:9, 1920 wide. x and y go right and
   down from the anchor point of the screen to the same point of the box: BOTTOM_RIGHT, -60, -220 puts the box's
   bottom-right corner 60 left of the screen's right edge and 220 above its bottom. That point stays put when the
   player scales the element or its size changes. Wider screens keep it at its edge; on 16:10 and 4:3 it keeps its
   distance to the HUD pieces beside it. */
typedef struct FUSIONUI_HudBox {
    uint32_t anchor; /* FUSIONUI_HUD_ANCHOR_* */
    float x, y, width, height;
} FUSIONUI_HudBox;

/* Set `size` to sizeof(FUSIONUI_HudPlacement) before place(). */
typedef struct FUSIONUI_HudPlacement {
    uint32_t size;
    float x, y, width, height; /* the box in display pixels, x and y its top-left; 0 for SHOW_HIDE_ONLY */
    float scale;               /* pixels per stage unit, the player's own scale included */
    float alpha;               /* multiply into every colour you draw */
    uint32_t color;            /* what the HUD draws in, as an ImGui ImU32, `alpha` included */
    uint32_t style;            /* FUSIONUI_HUD_STYLE_* */
} FUSIONUI_HudPlacement;

/* Start from zeros and set `size` to sizeof(FUSIONUI_HudElementDesc). */
typedef struct FUSIONUI_HudElementDesc {
    uint32_t size;
    /* "<YourMod>.<element>", each part 1-48 of A-Z a-z 0-9 _ -. The player's layout is saved under it: never change it. */
    const char* id;
    /* UTF-8, for the layout editor's list. "$Key" is looked up in the game's translations, in the player's language. */
    const char* label;
    uint32_t flags; /* FUSIONUI_HUD_ELEMENT_* */
    FUSIONUI_HudBox box;
    /* Optional: another box per FUSIONUI_HUD_STYLE_*, by index. One with no width uses `box`. */
    const FUSIONUI_HudBox* styleBoxes;
    uint32_t styleBoxCount;
    void* user;
    /* Optional. The layout editor's sample, on the render thread in the editor's own ImGui context: call place(id, ...)
       and draw what you would in game, with made-up values. Use the current font, and do not read the game. Without it,
       or after it threw, the editor shows a box with the label. */
    void (*preview)(void* user, FUSIONUI_HudElementId id);
} FUSIONUI_HudElementDesc;

typedef struct FUSIONUI_HudElementsApi {
    uint32_t size;
    /* Any thread, any time. Copies the desc, its strings and boxes. 0 when it is refused (an id already added, a bad
       id, a box without a size): FusionFramework.log says why. */
    FUSIONUI_HudElementId (*add)(const FUSIONUI_HudElementDesc* desc);
    /* Any thread. The player's saved place stays for the next time it is added. A preview that is already running may
       still return after this: keep `user` alive. */
    void (*remove)(FUSIONUI_HudElementId id);
    /* Every frame, from your client's Draw or from `preview`. `width` and `height` are the element's size right now in
       stage units; 0 takes the box's. Fills `out`. Returns 0 when there is nothing to draw: the player hid it, the
       game's HUD is down, or the layout editor is open. */
    uint32_t (*place)(FUSIONUI_HudElementId id, float width, float height, FUSIONUI_HudPlacement* out);
    /* Any thread. For players without Fusion HUD's layout editor: a "move" button on your settings page calls it. The
       screen then shows the element's preview, which the player drags (or moves with the arrow keys, D-pad or left
       stick) and resizes (mouse wheel, + and -, LB and RB), then saves or cancels; the settings page hides meanwhile.
       The place and size are saved for the HUD style in use,
       as the editor saves it. 0 when it is refused: an unknown id, one with FUSIONUI_HUD_ELEMENT_SHOW_HIDE_ONLY, or
       another window that holds the screen. Check FUSIONUI_HUD_ELEMENTS_HAS(api, move) first. */
    uint32_t (*move)(FUSIONUI_HudElementId id);
} FUSIONUI_HudElementsApi;

/* Exported by FusionFramework.dll since 2.0. A plugin that links FusionFramework.lib calls it after
   fusionframework::require::Check passed. Any other looks FUSIONUI_HUD_ELEMENTS_EXPORT up with GetProcAddress in the
   loaded FusionFramework.dll once F4SE sent kPostLoad, and goes without when the DLL or the export is not there. */
const FUSIONUI_HudElementsApi* FUSIONUI_HudElements(void);
#define FUSIONUI_HUD_ELEMENTS_EXPORT "FUSIONUI_HudElements"
typedef const FUSIONUI_HudElementsApi* (*FUSIONUI_HudElementsFn)(void);

/* Whether the installed FusionFramework.dll has a function a later version added to the table. */
#define FUSIONUI_HUD_ELEMENTS_HAS(api, field) \
    ((api) && (api)->size >= offsetof(FUSIONUI_HudElementsApi, field) + sizeof((api)->field) && (api)->field)

#ifdef __cplusplus
}
#endif
