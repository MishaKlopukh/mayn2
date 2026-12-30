#ifndef MAYN_MOD_FB_H
#define MAYN_MOD_FB_H

#include "mayn_types.h"
#include "mod_input.h"

#define FB_DEFAULT_WIDTH   640
#define FB_DEFAULT_HEIGHT  480
#define FB_MIN_WIDTH       160
#define FB_MIN_HEIGHT      120
#define FB_MAX_WIDTH       1280
#define FB_MAX_HEIGHT      720
#define FB_VRAM_BASE       0x0100

/*
 * Configurable Framebuffer Display & 2D Blitter Tile (Tile 0x800)
 * Register map:
 *   0x00: FB_WIDTH  (R)   - Current display width  (default 640, range 160..1280)
 *   0x01: FB_HEIGHT (R)   - Current display height (default 480, range 120..720)
 *   0x02: FB_CTRL   (W)   - 1=PRESENT, 2=CLEAR, 3=FILL_RECT, 4=DRAW_CHAR, 5=SET_MODE(FB_W x FB_H)
 *   0x03: FB_FRAME  (R)   - Presented frame count
 *   0x04: FB_X      (R/W) - Blitter X
 *   0x05: FB_Y      (R/W) - Blitter Y
 *   0x06: FB_W      (R/W) - Blitter Width / SET_MODE target width
 *   0x07: FB_H      (R/W) - Blitter Height / SET_MODE target height
 *   0x08: FB_COLOR  (R/W) - 0x00RRGGBB foreground color
 *   0x09: FB_BG     (R/W) - 0x00RRGGBB background color (bit 24 set = transparent)
 *   0x0A: FB_CHAR   (R/W) - ASCII char for DRAW_CHAR (auto-advances FB_X += 8)
 *   0x0B: FB_MAX_W  (R)   - Maximum supported width (1280)
 *   0x0C: FB_MAX_H  (R)   - Maximum supported height (720)
 *   0x0100..: Direct pixel VRAM (0x00RRGGBB per word, up to window size)
 *
 * Mouse event packing (Tile 0x900):
 *   bits 31..24: event type (3=MOUSE_DOWN, 4=MOUSE_UP, 5=MOUSE_MOVE, 7=MOUSE_RDOWN)
 *   bits 23..12: 12-bit Y (0..4095)
 *   bits 11..0 : 12-bit X (0..4095)
 */
typedef struct {
    uint32_t    *pixels;
    int32_t      width;
    int32_t      height;
    int32_t      sdl_scale;
    uint32_t     frame_count;
    int32_t      reg_x, reg_y, reg_w, reg_h;
    uint32_t     reg_color, reg_bg, reg_char;
    int          gui_enabled;
    int          quit_requested;
    int          dirty;
    int          defer_sdl;
    int          pending_resize;
    int          pending_present;
    const char  *ppm_out_path;
    mod_input_t *input;
    void        *sdl_win;
    void        *sdl_ren;
    void        *sdl_tex;
} mod_fb_t;

void         mod_fb_init(mod_fb_t *fb, int gui_enabled, const char *ppm_out_path, mod_input_t *input);
void         mod_fb_set_mode(mod_fb_t *fb, int32_t w, int32_t h);
void         mod_fb_poll(mod_fb_t *fb);
void         mod_fb_save_ppm(const mod_fb_t *fb, const char *path);
void         mod_fb_close(mod_fb_t *fb);
bus_status_t mod_fb_read(mod_fb_t *fb, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_fb_write(mod_fb_t *fb, mayn_word_t offset, mayn_word_t val);

#endif /* MAYN_MOD_FB_H */
