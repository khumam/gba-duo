// Wide view: the margins beside the GBA's 240x160 frame, painted from a description of the
// game's world that game.lua's wide() returns (see script.h), and the check that keeps
// them honest. No Android, no mGBA: compiled into the app and into the desktop harness.

#ifndef GBADUO_WIDE_H
#define GBADUO_WIDE_H

#include <stdbool.h>
#include <stdint.h>

#define WIDE_MAX_W 480
#define WIDE_MAX_H 320
#define WIDE_FRAME_W 240
#define WIDE_FRAME_H 160
#define WIDE_MAX_LAYERS 3
#define WIDE_MAX_MARKERS 64

/** What a margin marker stands for (also the colour it is drawn in). */
enum {
    WIDE_MARKER_NPC = 1,
    WIDE_MARKER_TRAINER = 2,
    WIDE_MARKER_ITEM = 3,
    WIDE_MARKER_WARP = 4,
    WIDE_MARKER_KIND_COUNT = 5
};

/**
 * A small icon at a world pixel, drawn in the margins only (the game draws its own sprites inside the frame).
 * Without [tiles] it is a diamond of [kind]'s colour centred on (x, y). With [tiles] it is a sprite instead:
 * [w] x [h] pixels (multiples of 8, 8..64) of 4bpp tiles in the GBA's 1D order (a row of tiles after a row),
 * colours from [palette] (16 BGR555, index 0 clear), (x, y) its top-left, mirrored when [hflip].
 */
struct WideMarker {
    int32_t x, y;               /* world pixel of the icon's centre, or of a sprite's top-left */
    int kind;                   /* WIDE_MARKER_* */
    uint32_t tiles, palette;    /* bus addresses of a sprite's tile data and palette; tiles 0: a diamond */
    int w, h;                   /* a sprite's size in pixels */
    int hflip;                  /* 1: a sprite mirrored left to right */
    int vflip;                  /* 1: mirrored top to bottom */
    int bpp8;                   /* 1: 8bpp tiles (64 bytes each, in 1D order) and [palette] holds 256 colours; 0: 4bpp */
};

/**
 * One background layer of a layered world (e.g. The Minish Cap, Golden Sun): its own grid, 2x2-tile metatiles
 * (4 u16 entries: TL, TR, BL, BR, same bits as WideWorld) and tile data.
 */
struct WideLayer {
    uint32_t grid;              /* cells, row-major, [stride] cells a row, gridW x gridH of them in use */
    int stride, gridW, gridH;
    int cellBytes;              /* 2 (a u16 cell, the default) or 4 (a u32 cell; its id is masked and shifted the same way) */
    uint16_t idMask;            /* metatile id = (cell & idMask) >> idShift, after the special lookup */
    int idShift;                /* 0 (the default) to 4, for cells holding a scaled id (FE6: metatile * 4, shift 2) */
    uint32_t special;           /* u16 table for cells >= 0x4000 (id = table[cell - 0x4000]); 0: none; u16 cells only */
    uint32_t metatiles;         /* metatiles + id * 8 */
    uint32_t tiles;             /* 4bpp tile data, 32 bytes a tile */
    /* A chunked 8bpp tilemap layer instead (tileMode 1, e.g. Webfoot's DBZ games): the map is chunkW x chunkH chunks of
     * 32x32 u16 tile entries (256x256 px), reached through a table of u32 bus addresses, one per chunk (row-major, 0 =
     * no chunk). A tile entry is bits 0-9 tile, 10 h-flip, 11 v-flip; [tiles] is 8bpp data, 64 bytes a tile, and the
     * colour is palette[index] (no banks, index 0 clear). The layer's pixel is the world pixel plus (dx, dy). */
    int tileMode;               /* 0: metatiles; 1: chunks; 2: direct 4bpp tile entries in the u16 grid */
    uint32_t chunks;            /* bus address of the u32 chunk pointers */
    int chunkW, chunkH;         /* chunks across and down: 1..64 */
    int chunkCodec;             /* 0: a chunk is 2048 raw bytes at its pointer; 1: Webfoot's packed chunk (u32 kind, u32 size, data), decoded once and kept */
    int dx, dy;                 /* chunk/direct layer pixel = world pixel + (dx, dy) */
    int alphaA, alphaB;         /* direct layer: alpha coefficients, alphaA = -1 when opaque */
    int blendTarget;            /* direct layer: can be the second input to alpha blending */
    int trimBounds;             /* 1 (on the bottom layer): the map is the bounding box of this layer's non-empty tiles (tile 0 is empty), not its chunk grid. A room smaller than the picture then stays centred with black around it */
};

/**
 * A wrapping 256x256 background the game blends over its picture (The Minish Cap's drifting cloud shadows: BG3 at alpha
 * 4/16 over the ground), painted over the margins so they carry it too. Its pixel [x, y] of the screen is the map's
 * ((x + scrollX) & 255, (y + scrollY) & 255); colour 0 is clear.
 */
struct WideOverlay {
    int present;                /* 0: none */
    uint32_t map;               /* the screenblock: 32x32 u16 text entries (tile, flips, palette bank) */
    uint32_t tiles;             /* 4bpp tile data, 32 bytes a tile (the background's character base) */
    int scrollX, scrollY;       /* the background's scroll registers */
    int eva, evb;               /* 0..16: this much of the overlay plus this much of the ground (BLDALPHA) */
};

/**
 * A tile-and-metatile world (the Gen 3 Pokémon overworld). Every address is on the GBA bus.
 * A grid cell is one 16x16 px metatile; a metatile is 8 u16 tile entries: bottom layer
 * TL, TR, BL, BR, then top layer TL, TR, BL, BR (tile entry bits: 0-9 tile, 10 h-flip,
 * 11 v-flip, 12-15 palette bank).
 */
struct WideWorld {
    int32_t x, y;               /* world pixel of the GBA screen's top-left */
    uint32_t grid;              /* u16 cells, row-major, gridW x gridH */
    int gridW, gridH;
    uint16_t idMask;            /* metatile id = cell & idMask */
    uint32_t border;            /* u16 cells repeated outside the grid */
    int borderW, borderH;
    int borderShift;            /* the block index of cell c is (c - borderShift) mod size (the game's own origin) */
    int undefinedId;            /* a grid cell with this metatile id is outside the map: use the border (-1: none) */
    int finite;                 /* 1: the defined cells (not undefinedId) are the whole world, as a layered world's grids are: the view stops at their edge (see wide_clamp_frame) and the margins are black outside them, not the repeating border */
    int overscan;               /* with finite 0: > 0 limits the repeating border to this many px beyond the defined cells; the wide picture stops scrolling there (see wide_clamp_frame) and what is farther out is black. 0: unlimited */
    uint32_t metatiles;         /* ids below split: metatiles + id * 16 */
    uint32_t metatiles2;        /* the rest: metatiles2 + (id - split) * 16 */
    int split;
    int metatileLayers;         /* 2 (the default, also 0): a metatile is 8 u16 entries, bottom layer then top; 3: 12 entries (24 bytes), bottom, middle, top (pokeemerald-expansion's triple-layer metatiles). The top-most layer with a pixel wins */
    uint32_t tiles;             /* 4bpp tile data, 32 bytes a tile */
    uint32_t palette;           /* 16 banks x 16 BGR555 */
    int hasBounds;              /* 1: the map is this rectangle of world pixels (x0, y0 inclusive, x1, y1 exclusive) whatever the grids hold: the picture stops scrolling at its edge (see wide_clamp_frame) */
    int32_t bx0, by0, bx1, by1;
    int layerCount;             /* 0: the single grid above; 1..3: [layers] instead, bottom first (the rest above is ignored) */
    struct WideLayer layers[WIDE_MAX_LAYERS]; /* the top layer wins where its pixel is not colour 0; outside the grids it is black */
    struct WideOverlay seamMask; /* screen overlay excluded only from the seam check */
    struct WideOverlay overlay; /* painted over the margins' ground, under the markers */
    int markerCount;            /* 0..WIDE_MAX_MARKERS */
    struct WideMarker markers[WIDE_MAX_MARKERS]; /* painted by wide_paint over the margins, never over the frame */
};

/** Forgets the unpacked chunks kept for chunk layers (a new game was loaded: the same addresses may hold other data). */
void wide_forget(void);

/** True when the world's sizes are in range (1..1024 cells each way, split >= 0). */
bool wide_world_valid(const struct WideWorld* w);

/** BGR555 to the core's 32-bit colour, as mGBA's mColorFrom555 (alpha byte 0). */
uint32_t wide_color(uint16_t bgr555);

/** The colour at world pixel ([wx], [wy]): top layer, else bottom layer, else the backdrop. */
uint32_t wide_pixel(const struct WideWorld* w, int32_t wx, int32_t wy);

/**
 * Fills everything around the frame in a buffer whose GBA frame starts at ([left], [top]): the [left]
 * columns before it, the [right] after it, the [top] rows above and the [bottom] below. An invalid world
 * paints black.
 */
void wide_paint(const struct WideWorld* w, uint32_t* buf, int stride, int left, int right, int top, int bottom);

/**
 * A picture of the world: [width] x [height] ARGB8888 pixels (Android's order), each the world pixel at the
 * centre of a [scale] x [scale] block, the first block's top-left at the world's (x, y). Outside the grids
 * the pixel is 0 (transparent). An invalid world gives all 0.
 */
void wide_render(const struct WideWorld* w, uint32_t* out, int width, int height, int scale);

/**
 * The share (0..1) of the frame's edge pixels that the world predicts exactly: the 16 edge columns (GBA x
 * 0..7 and 232..239) and, with [rows], the 16 edge rows between them (y 0..7 and 152..159); the result is the
 * lower of the two shares, the rows' with 0.2 of slack because the HUD sits there. The frame starts at
 * ([left], [top]) in [buf]. An invalid world matches nothing.
 */
float wide_seam_match(const struct WideWorld* w, const uint32_t* buf, int stride, int left, int top, bool rows);

/**
 * The share (0..1) of the margin area of a [width] x [height] picture (everything but the 240x160 frame in its
 * middle at ([left], [top])) that lies inside the world's map; 1 for a world whose border repeats forever, 0
 * for an invalid one. Low means the margins would be mostly black (a small room).
 */
float wide_coverage(const struct WideWorld* w, int left, int top, int width, int height);

/**
 * Slides the frame inside a [width] x [height] picture so the picture never reaches past the map. [left] and [top] come
 * in as where the frame sits when centred and go out as where it sits instead: near a map edge the picture stops scrolling
 * and the frame moves toward that edge (the game's own camera stops there too), so the margins there show the map's
 * inside, not black. An axis the map is too small to fill keeps the picture still on the map, the black split evenly; a world whose border repeats forever (not `finite`) is left as it is.
 */
void wide_clamp_frame(const struct WideWorld* w, int width, int height, int* left, int* top);

/** Whether the margins show: hides after 4 bad frames in a row, shows after 4 good ones. */
struct WideGate {
    int bad, good;
    bool shown;
};

/** One frame's step; returns whether the margins show this frame. Starts hidden. */
bool wide_gate_step(struct WideGate* g, bool haveWorld, float match);

#endif
