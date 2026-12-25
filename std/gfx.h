#ifndef MAYN_GFX_H
#define MAYN_GFX_H

#include "mayn.h"

/* Window 6 (0x70000) -> Display FB (Tile 0x800), Window 7 (0x80000) -> Input (Tile 0x900) */
#define GFX_FB_WIN    6
#define GFX_FB_BASE   0x70000
#define GFX_IN_WIN    7
#define GFX_IN_BASE   0x80000

static int rgb(int r, int g, int b) {
    return ((r & 255) << 16) | ((g & 255) << 8) | (b & 255);
}

static void gfx_init(void) {
    mux_map(GFX_FB_WIN, TILE_FB, 0);
    mux_map(GFX_IN_WIN, TILE_INPUT, 0);
}

static void fb_clear(int color) {
    poke(GFX_FB_BASE + 8, color);
    poke(GFX_FB_BASE + 2, 2);
}

static void fb_rect(int x, int y, int w, int h, int color) {
    poke(GFX_FB_BASE + 4, x);
    poke(GFX_FB_BASE + 5, y);
    poke(GFX_FB_BASE + 6, w);
    poke(GFX_FB_BASE + 7, h);
    poke(GFX_FB_BASE + 8, color);
    poke(GFX_FB_BASE + 2, 3);
}

static void fb_pixel(int x, int y, int color) {
    if (x >= 0 && x < FB_W && y >= 0 && y < FB_H) {
        poke(GFX_FB_BASE + FB_VRAM_OFF + y * FB_W + x, color);
    }
}

static void fb_text(int x, int y, const char *s, int color) {
    poke(GFX_FB_BASE + 4, x);
    poke(GFX_FB_BASE + 5, y);
    poke(GFX_FB_BASE + 8, color);
    poke(GFX_FB_BASE + 9, 0x01000000); /* transparent background */
    while (*s) {
        poke(GFX_FB_BASE + 10, *s++);
        poke(GFX_FB_BASE + 2, 4);
    }
}

static int fb_present(void) {
    poke(GFX_FB_BASE + 2, 1);
    return peek(GFX_FB_BASE + 3);
}

static int in_count(void)        { return peek(GFX_IN_BASE + 0); }
static int in_pop(void)          { return peek(GFX_IN_BASE + 1); }
static void in_inject(int ev)    { poke(GFX_IN_BASE + 6, ev); }

#endif
