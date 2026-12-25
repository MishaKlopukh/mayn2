#ifndef MAYN_MOD_FB_H
#define MAYN_MOD_FB_H

#include "mayn_types.h"
#include "mod_input.h"

#define FB_WIDTH      256
#define FB_HEIGHT     192
#define FB_PIXELS     (FB_WIDTH * FB_HEIGHT)
#define FB_VRAM_BASE  0x0100

/*
 * Framebuffer Display & 2D Blitter Tile (Tile 0x800)
 * Register map:
 *   0x00: FB_WIDTH  (R)   - 256
 *   0x01: FB_HEIGHT (R)   - 192
 *   0x02: FB_CTRL   (W)   - 1=PRESENT, 2=CLEAR, 3=FILL_RECT, 4=DRAW_CHAR
 *   0x03: FB_FRAME  (R)   - Presented frame count
 *   0x04: FB_X      (R/W) - Blitter X
 *   0x05: FB_Y      (R/W) - Blitter Y
 *   0x06: FB_W      (R/W) - Blitter Width
 *   0x07: FB_H      (R/W) - Blitter Height
 *   0x08: FB_COLOR  (R/W) - 0x00RRGGBB foreground color
 *   0x09: FB_BG     (R/W) - 0x00RRGGBB background color (bit 24 set = transparent)
 *   0x0A: FB_CHAR   (R/W) - ASCII char for DRAW_CHAR (auto-advances FB_X += 8)
 *   0x0100..0xC0FF: Direct 256x192 pixel VRAM (0x00RRGGBB per word)
 */
typedef struct {
    uint32_t     pixels[FB_PIXELS];
    uint32_t     frame_count;
    int32_t      reg_x, reg_y, reg_w, reg_h;
    uint32_t     reg_color, reg_bg, reg_char;
    int          gui_enabled;
    int          quit_requested;
    const char  *ppm_out_path;
    mod_input_t *input;
    void        *sdl_win;
    void        *sdl_ren;
    void        *sdl_tex;
} mod_fb_t;

void         mod_fb_init(mod_fb_t *fb, int gui_enabled, const char *ppm_out_path, mod_input_t *input);
void         mod_fb_poll(mod_fb_t *fb);
void         mod_fb_save_ppm(const mod_fb_t *fb, const char *path);
void         mod_fb_close(mod_fb_t *fb);
bus_status_t mod_fb_read(mod_fb_t *fb, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_fb_write(mod_fb_t *fb, mayn_word_t offset, mayn_word_t val);

#endif /* MAYN_MOD_FB_H */
