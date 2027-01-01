#include "mod_fb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef MAYN_SDL2
#include <SDL.h>
#endif

/* Compact 8x8 bitmap font for printable ASCII 0x20..0x7F (MSB = leftmost pixel) */
static const uint8_t FONT8X8[96][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* ' ' */
    {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, /* '!' */
    {0x6C,0x6C,0x24,0x00,0x00,0x00,0x00,0x00}, /* '"' */
    {0x6C,0x6C,0xFE,0x6C,0xFE,0x6C,0x6C,0x00}, /* '#' */
    {0x18,0x7E,0xC0,0x7C,0x06,0xFC,0x18,0x00}, /* '$' */
    {0x00,0xC6,0xCC,0x18,0x30,0x66,0xC6,0x00}, /* '%' */
    {0x38,0x6C,0x38,0x76,0xDC,0xCC,0x76,0x00}, /* '&' */
    {0x18,0x18,0x30,0x00,0x00,0x00,0x00,0x00}, /* ''' */
    {0x0C,0x18,0x30,0x30,0x30,0x18,0x0C,0x00}, /* '(' */
    {0x30,0x18,0x0C,0x0C,0x0C,0x18,0x30,0x00}, /* ')' */
    {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, /* '*' */
    {0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00}, /* '+' */
    {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30}, /* ',' */
    {0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00}, /* '-' */
    {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00}, /* '.' */
    {0x06,0x0C,0x18,0x30,0x60,0xC0,0x80,0x00}, /* '/' */
    {0x7C,0xC6,0xCE,0xDE,0xF6,0xE6,0x7C,0x00}, /* '0' */
    {0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0x00}, /* '1' */
    {0x7C,0xC6,0x06,0x1C,0x70,0xC0,0xFE,0x00}, /* '2' */
    {0x7C,0xC6,0x06,0x3C,0x06,0xC6,0x7C,0x00}, /* '3' */
    {0x1C,0x3C,0x6C,0xCC,0xFE,0x0C,0x0C,0x00}, /* '4' */
    {0xFE,0xC0,0xFC,0x06,0x06,0xC6,0x7C,0x00}, /* '5' */
    {0x38,0x60,0xC0,0xFC,0xC6,0xC6,0x7C,0x00}, /* '6' */
    {0xFE,0xC6,0x0C,0x18,0x30,0x30,0x30,0x00}, /* '7' */
    {0x7C,0xC6,0xC6,0x7C,0xC6,0xC6,0x7C,0x00}, /* '8' */
    {0x7C,0xC6,0xC6,0x7E,0x06,0x0C,0x78,0x00}, /* '9' */
    {0x00,0x18,0x18,0x00,0x00,0x18,0x18,0x00}, /* ':' */
    {0x00,0x18,0x18,0x00,0x00,0x18,0x18,0x30}, /* ';' */
    {0x0C,0x18,0x30,0x60,0x30,0x18,0x0C,0x00}, /* '<' */
    {0x00,0x00,0x7E,0x00,0x7E,0x00,0x00,0x00}, /* '=' */
    {0x60,0x30,0x18,0x0C,0x18,0x30,0x60,0x00}, /* '>' */
    {0x7C,0xC6,0x0C,0x18,0x18,0x00,0x18,0x00}, /* '?' */
    {0x7C,0xC6,0xDE,0xDE,0xDC,0xC0,0x7C,0x00}, /* '@' */
    {0x38,0x6C,0xC6,0xC6,0xFE,0xC6,0xC6,0x00}, /* 'A' */
    {0xFC,0xC6,0xC6,0xFC,0xC6,0xC6,0xFC,0x00}, /* 'B' */
    {0x7C,0xC6,0xC0,0xC0,0xC0,0xC6,0x7C,0x00}, /* 'C' */
    {0xF8,0xCC,0xC6,0xC6,0xC6,0xCC,0xF8,0x00}, /* 'D' */
    {0xFE,0xC0,0xC0,0xF8,0xC0,0xC0,0xFE,0x00}, /* 'E' */
    {0xFE,0xC0,0xC0,0xF8,0xC0,0xC0,0xC0,0x00}, /* 'F' */
    {0x7C,0xC6,0xC0,0xCE,0xC6,0xC6,0x7E,0x00}, /* 'G' */
    {0xC6,0xC6,0xC6,0xFE,0xC6,0xC6,0xC6,0x00}, /* 'H' */
    {0x7E,0x18,0x18,0x18,0x18,0x18,0x7E,0x00}, /* 'I' */
    {0x1E,0x06,0x06,0x06,0xC6,0xC6,0x7C,0x00}, /* 'J' */
    {0xC6,0xCC,0xD8,0xF0,0xD8,0xCC,0xC6,0x00}, /* 'K' */
    {0xC0,0xC0,0xC0,0xC0,0xC0,0xC0,0xFE,0x00}, /* 'L' */
    {0xC6,0xEE,0xFE,0xD6,0xC6,0xC6,0xC6,0x00}, /* 'M' */
    {0xC6,0xE6,0xF6,0xDE,0xCE,0xC6,0xC6,0x00}, /* 'N' */
    {0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00}, /* 'O' */
    {0xFC,0xC6,0xC6,0xFC,0xC0,0xC0,0xC0,0x00}, /* 'P' */
    {0x7C,0xC6,0xC6,0xC6,0xD6,0xDE,0x7C,0x06}, /* 'Q' */
    {0xFC,0xC6,0xC6,0xFC,0xD8,0xCC,0xC6,0x00}, /* 'R' */
    {0x7C,0xC6,0xC0,0x7C,0x06,0xC6,0x7C,0x00}, /* 'S' */
    {0xFE,0x18,0x18,0x18,0x18,0x18,0x18,0x00}, /* 'T' */
    {0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00}, /* 'U' */
    {0xC6,0xC6,0xC6,0xC6,0x6C,0x38,0x10,0x00}, /* 'V' */
    {0xC6,0xC6,0xC6,0xD6,0xFE,0xEE,0xC6,0x00}, /* 'W' */
    {0xC6,0x6C,0x38,0x18,0x38,0x6C,0xC6,0x00}, /* 'X' */
    {0xC6,0xC6,0x6C,0x38,0x18,0x18,0x18,0x00}, /* 'Y' */
    {0xFE,0x0C,0x18,0x30,0x60,0xC0,0xFE,0x00}, /* 'Z' */
    {0x3C,0x30,0x30,0x30,0x30,0x30,0x3C,0x00}, /* '[' */
    {0xC0,0x60,0x30,0x18,0x0C,0x06,0x02,0x00}, /* '\' */
    {0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00}, /* ']' */
    {0x10,0x38,0x6C,0xC6,0x00,0x00,0x00,0x00}, /* '^' */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF}, /* '_' */
    {0x30,0x18,0x0C,0x00,0x00,0x00,0x00,0x00}, /* '`' */
    {0x00,0x00,0x78,0x0C,0x7C,0xCC,0x76,0x00}, /* 'a' */
    {0xC0,0xC0,0xFC,0xC6,0xC6,0xC6,0xFC,0x00}, /* 'b' */
    {0x00,0x00,0x7C,0xC6,0xC0,0xC6,0x7C,0x00}, /* 'c' */
    {0x06,0x06,0x7E,0xC6,0xC6,0xC6,0x7E,0x00}, /* 'd' */
    {0x00,0x00,0x7C,0xC6,0xFE,0xC0,0x7C,0x00}, /* 'e' */
    {0x1C,0x30,0x7C,0x30,0x30,0x30,0x30,0x00}, /* 'f' */
    {0x00,0x00,0x7E,0xC6,0xC6,0x7E,0x06,0x7C}, /* 'g' */
    {0xC0,0xC0,0xFC,0xC6,0xC6,0xC6,0xC6,0x00}, /* 'h' */
    {0x18,0x00,0x38,0x18,0x18,0x18,0x3C,0x00}, /* 'i' */
    {0x0C,0x00,0x1C,0x0C,0x0C,0x0C,0xCC,0x78}, /* 'j' */
    {0xC0,0xC0,0xCC,0xD8,0xF0,0xD8,0xCC,0x00}, /* 'k' */
    {0x38,0x18,0x18,0x18,0x18,0x18,0x3C,0x00}, /* 'l' */
    {0x00,0x00,0xEC,0xFE,0xD6,0xC6,0xC6,0x00}, /* 'm' */
    {0x00,0x00,0xDC,0xC6,0xC6,0xC6,0xC6,0x00}, /* 'n' */
    {0x00,0x00,0x7C,0xC6,0xC6,0xC6,0x7C,0x00}, /* 'o' */
    {0x00,0x00,0xFC,0xC6,0xC6,0xFC,0xC0,0xC0}, /* 'p' */
    {0x00,0x00,0x7E,0xC6,0xC6,0x7E,0x06,0x06}, /* 'q' */
    {0x00,0x00,0xDC,0xE6,0xC0,0xC0,0xC0,0x00}, /* 'r' */
    {0x00,0x00,0x7E,0xC0,0x7C,0x06,0xFC,0x00}, /* 's' */
    {0x30,0x30,0x7C,0x30,0x30,0x30,0x1C,0x00}, /* 't' */
    {0x00,0x00,0xC6,0xC6,0xC6,0xC6,0x7E,0x00}, /* 'u' */
    {0x00,0x00,0xC6,0xC6,0x6C,0x38,0x10,0x00}, /* 'v' */
    {0x00,0x00,0xC6,0xC6,0xD6,0xFE,0x6C,0x00}, /* 'w' */
    {0x00,0x00,0xC6,0x6C,0x38,0x6C,0xC6,0x00}, /* 'x' */
    {0x00,0x00,0xC6,0xC6,0xC6,0x7E,0x06,0x7C}, /* 'y' */
    {0x00,0x00,0xFE,0x0C,0x38,0x60,0xFE,0x00}, /* 'z' */
    {0x0E,0x18,0x18,0x70,0x18,0x18,0x0E,0x00}, /* '{' */
    {0x18,0x18,0x18,0x00,0x18,0x18,0x18,0x00}, /* '|' */
    {0x70,0x18,0x18,0x0E,0x18,0x18,0x70,0x00}, /* '}' */
    {0x76,0xDC,0x00,0x00,0x00,0x00,0x00,0x00}, /* '~' */
    {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}  /* DEL */
};

static int32_t fb_pick_scale(int32_t w, int32_t h) {
    if (w <= 320 && h <= 240) return 3;
    if (w <= 640 && h <= 480) return 2;
    return 1;
}

#ifdef MAYN_SDL2
static void fb_sdl_apply_resize(mod_fb_t *fb) {
    if (!fb->sdl_win || !fb->sdl_ren) return;
    char title[64];
    snprintf(title, sizeof(title), "MAYN SoC Display (%dx%d)", fb->width, fb->height);
    SDL_SetWindowTitle((SDL_Window *)fb->sdl_win, title);
    SDL_SetWindowSize((SDL_Window *)fb->sdl_win, fb->width * fb->sdl_scale, fb->height * fb->sdl_scale);
    if (fb->sdl_tex) SDL_DestroyTexture((SDL_Texture *)fb->sdl_tex);
    fb->sdl_tex = SDL_CreateTexture((SDL_Renderer *)fb->sdl_ren,
                                    SDL_PIXELFORMAT_ARGB8888,
                                    SDL_TEXTUREACCESS_STREAMING, fb->width, fb->height);
}

static void fb_sdl_present(mod_fb_t *fb) {
    if (fb->dirty && fb->sdl_ren && fb->sdl_tex && fb->pixels) {
        SDL_UpdateTexture((SDL_Texture *)fb->sdl_tex, NULL, fb->pixels, fb->width * (int)sizeof(uint32_t));
        SDL_RenderClear((SDL_Renderer *)fb->sdl_ren);
        SDL_RenderCopy((SDL_Renderer *)fb->sdl_ren, (SDL_Texture *)fb->sdl_tex, NULL, NULL);
        SDL_RenderPresent((SDL_Renderer *)fb->sdl_ren);
        fb->dirty = 0;
    }
}
#endif

void mod_fb_set_mode(mod_fb_t *fb, int32_t w, int32_t h) {
    if (w < FB_MIN_WIDTH)  w = FB_MIN_WIDTH;
    if (w > FB_MAX_WIDTH)  w = FB_MAX_WIDTH;
    if (h < FB_MIN_HEIGHT) h = FB_MIN_HEIGHT;
    if (h > FB_MAX_HEIGHT) h = FB_MAX_HEIGHT;
    if (fb->pixels && fb->width == w && fb->height == h) return;

    uint32_t *np = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    if (!np) return;
    free(fb->pixels);
    fb->pixels = np;
    fb->width  = w;
    fb->height = h;
    fb->sdl_scale = fb_pick_scale(w, h);
    fb->dirty = 1;

#ifdef MAYN_SDL2
    if (fb->defer_sdl) {
        fb->pending_resize = 1;
    } else {
        fb_sdl_apply_resize(fb);
    }
#endif
}

void mod_fb_init(mod_fb_t *fb, int gui_enabled, const char *ppm_out_path, mod_input_t *input) {
    memset(fb, 0, sizeof(*fb));
    fb->gui_enabled = gui_enabled;
    fb->ppm_out_path = ppm_out_path;
    fb->input = input;
    fb->reg_color = 0x00FFFFFF;
    fb->reg_bg = 0x01000000; /* transparent by default */
    mod_fb_set_mode(fb, FB_DEFAULT_WIDTH, FB_DEFAULT_HEIGHT);

#ifdef MAYN_SDL2
    if (gui_enabled) {
        if (SDL_Init(SDL_INIT_VIDEO) == 0) {
            char title[64];
            snprintf(title, sizeof(title), "MAYN SoC Display (%dx%d)", fb->width, fb->height);
            SDL_Window *w = SDL_CreateWindow(
                title,
                SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                fb->width * fb->sdl_scale, fb->height * fb->sdl_scale,
                SDL_WINDOW_SHOWN
            );
            if (w) {
                SDL_Renderer *r = SDL_CreateRenderer(w, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
                if (!r) r = SDL_CreateRenderer(w, -1, SDL_RENDERER_SOFTWARE);
                SDL_Texture *t = r ? SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888,
                                                       SDL_TEXTUREACCESS_STREAMING,
                                                       fb->width, fb->height) : NULL;
                fb->sdl_win = w;
                fb->sdl_ren = r;
                fb->sdl_tex = t;
                SDL_StartTextInput();
            }
        }
    }
#endif
}

void mod_fb_poll(mod_fb_t *fb) {
#ifdef MAYN_SDL2
    if (fb->pending_resize) {
        fb->pending_resize = 0;
        fb_sdl_apply_resize(fb);
        fb->dirty = 1;
    }
    if (fb->pending_present) {
        fb->pending_present = 0;
        fb_sdl_present(fb);
    }
    if (!fb->sdl_win) return;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) {
            fb->quit_requested = 1;
            if (fb->input) mod_input_push(fb->input, ((uint32_t)EV_QUIT << 24));
        } else if (!fb->input) {
            continue;
        } else if (e.type == SDL_TEXTINPUT) {
            for (const char *p = e.text.text; *p; p++) {
                unsigned char ch = (unsigned char)*p;
                if (ch >= 32 && ch < 127) {
                    mod_input_push(fb->input, ((uint32_t)EV_KEY_DOWN << 24) | (uint32_t)ch);
                }
            }
        } else if (e.type == SDL_KEYDOWN) {
            SDL_Keycode sym = e.key.keysym.sym;
            uint32_t code = 0;
            if (sym == SDLK_UP) code = 0x100;
            else if (sym == SDLK_DOWN) code = 0x101;
            else if (sym == SDLK_LEFT) code = 0x102;
            else if (sym == SDLK_RIGHT) code = 0x103;
            else if (sym == SDLK_HOME) code = 0x104;
            else if (sym == SDLK_END) code = 0x105;
            else if (sym == SDLK_DELETE) code = 0x106;
            else if (sym == SDLK_PAGEUP) code = 0x107;
            else if (sym == SDLK_PAGEDOWN) code = 0x108;
            else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) code = 10;
            else if (sym == SDLK_BACKSPACE) code = 8;
            else if (sym == SDLK_TAB) code = 9;
            else if (sym == SDLK_ESCAPE) code = 27;
            else if ((e.key.keysym.mod & KMOD_CTRL) && sym >= 'a' && sym <= 'z') code = (uint32_t)(sym - 'a' + 1);
            else if ((e.key.keysym.mod & KMOD_CTRL) && sym == SDLK_LEFTBRACKET) code = 27;
            else if ((e.key.keysym.mod & KMOD_CTRL) && sym == SDLK_BACKSLASH) code = 28;
            else if ((e.key.keysym.mod & KMOD_CTRL) && sym == SDLK_RIGHTBRACKET) code = 29;
            else if ((e.key.keysym.mod & KMOD_CTRL) && sym == SDLK_6) code = 30;
            else if ((e.key.keysym.mod & KMOD_CTRL) && sym == SDLK_MINUS) code = 31;
            if (code != 0) mod_input_push(fb->input, ((uint32_t)EV_KEY_DOWN << 24) | code);
        } else if (e.type == SDL_MOUSEMOTION) {
            int sc = fb->sdl_scale > 0 ? fb->sdl_scale : 1;
            int mx = e.motion.x / sc;
            int my = e.motion.y / sc;
            if (mx < 0) mx = 0;
            if (mx >= fb->width) mx = fb->width - 1;
            if (my < 0) my = 0;
            if (my >= fb->height) my = fb->height - 1;
            mod_input_push(fb->input, ((uint32_t)EV_MOUSE_MOVE << 24) |
                                      (((uint32_t)my & 0xFFFu) << 12) | ((uint32_t)mx & 0xFFFu));
        } else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
            uint32_t et = (e.type == SDL_MOUSEBUTTONDOWN)
                          ? ((e.button.button == SDL_BUTTON_RIGHT) ? 7u : (uint32_t)EV_MOUSE_DOWN)
                          : (uint32_t)EV_MOUSE_UP;
            int sc = fb->sdl_scale > 0 ? fb->sdl_scale : 1;
            int mx = e.button.x / sc;
            int my = e.button.y / sc;
            if (mx < 0) mx = 0;
            if (mx >= fb->width) mx = fb->width - 1;
            if (my < 0) my = 0;
            if (my >= fb->height) my = fb->height - 1;
            mod_input_push(fb->input, (et << 24) |
                                      (((uint32_t)my & 0xFFFu) << 12) | ((uint32_t)mx & 0xFFFu));
        }
    }
#else
    (void)fb;
#endif
}

static void fb_present(mod_fb_t *fb) {
    fb->frame_count++;
#ifdef MAYN_SDL2
    if (fb->defer_sdl) {
        fb->pending_present = 1;
        return;
    }
    fb_sdl_present(fb);
#endif
    mod_fb_poll(fb);
}

static void fb_fill_rect(mod_fb_t *fb, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t col) {
    if (!fb->pixels || w <= 0 || h <= 0) return;
    int32_t x0 = x < 0 ? 0 : x;
    int32_t y0 = y < 0 ? 0 : y;
    int32_t x1 = x + w;
    int32_t y1 = y + h;
    if (x1 > fb->width)  x1 = fb->width;
    if (y1 > fb->height) y1 = fb->height;
    if (x0 >= x1 || y0 >= y1) return;
    uint32_t px = 0xFF000000u | (col & 0x00FFFFFFu);
    for (int32_t yy = y0; yy < y1; yy++) {
        uint32_t *row = &fb->pixels[yy * fb->width];
        for (int32_t xx = x0; xx < x1; xx++) row[xx] = px;
    }
    fb->dirty = 1;
}

static void fb_draw_char(mod_fb_t *fb, int32_t x, int32_t y, uint32_t ch) {
    if (!fb->pixels) return;
    if (ch < 32 || ch > 127) ch = '?';
    const uint8_t *glyph = FONT8X8[ch - 32];
    uint32_t fg = 0xFF000000u | (fb->reg_color & 0x00FFFFFFu);
    int bg_opaque = (fb->reg_bg & 0x01000000u) == 0;
    uint32_t bg = 0xFF000000u | (fb->reg_bg & 0x00FFFFFFu);
    for (int row = 0; row < 8; row++) {
        int32_t yy = y + row;
        if (yy < 0 || yy >= fb->height) continue;
        uint8_t bits = glyph[row];
        for (int col = 0; col < 8; col++) {
            int32_t xx = x + col;
            if (xx < 0 || xx >= fb->width) continue;
            if (bits & (0x80u >> col)) {
                fb->pixels[yy * fb->width + xx] = fg;
            } else if (bg_opaque) {
                fb->pixels[yy * fb->width + xx] = bg;
            }
        }
    }
    fb->dirty = 1;
}

void mod_fb_save_ppm(const mod_fb_t *fb, const char *path) {
    if (!path || !fb->pixels) return;
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", fb->width, fb->height);
    int total = fb->width * fb->height;
    for (int i = 0; i < total; i++) {
        uint32_t px = fb->pixels[i];
        uint8_t rgb[3] = {
            (uint8_t)((px >> 16) & 0xFF),
            (uint8_t)((px >> 8)  & 0xFF),
            (uint8_t)(px & 0xFF)
        };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

void mod_fb_close(mod_fb_t *fb) {
    if (fb->ppm_out_path && fb->frame_count > 0) {
        mod_fb_save_ppm(fb, fb->ppm_out_path);
    }
#ifdef MAYN_SDL2
    if (fb->sdl_tex) SDL_DestroyTexture((SDL_Texture *)fb->sdl_tex);
    if (fb->sdl_ren) SDL_DestroyRenderer((SDL_Renderer *)fb->sdl_ren);
    if (fb->sdl_win) SDL_DestroyWindow((SDL_Window *)fb->sdl_win);
    if (fb->gui_enabled) SDL_Quit();
#endif
    free(fb->pixels);
    fb->pixels = NULL;
}

bus_status_t mod_fb_read(mod_fb_t *fb, mayn_word_t offset, mayn_word_t *val) {
    uint64_t npix = (uint64_t)fb->width * (uint64_t)fb->height;
    if (fb->pixels && offset >= FB_VRAM_BASE && (uint64_t)(offset - FB_VRAM_BASE) < npix) {
        *val = fb->pixels[offset - FB_VRAM_BASE] & 0x00FFFFFFu;
        return BUS_OK;
    }
    switch (offset) {
        case 0x00: *val = (mayn_word_t)fb->width; return BUS_OK;
        case 0x01: *val = (mayn_word_t)fb->height; return BUS_OK;
        case 0x03: *val = fb->frame_count; return BUS_OK;
        case 0x04: *val = (mayn_word_t)(mayn_sword_t)fb->reg_x; return BUS_OK;
        case 0x05: *val = (mayn_word_t)(mayn_sword_t)fb->reg_y; return BUS_OK;
        case 0x06: *val = (mayn_word_t)(mayn_sword_t)fb->reg_w; return BUS_OK;
        case 0x07: *val = (mayn_word_t)(mayn_sword_t)fb->reg_h; return BUS_OK;
        case 0x08: *val = fb->reg_color; return BUS_OK;
        case 0x09: *val = fb->reg_bg; return BUS_OK;
        case 0x0A: *val = fb->reg_char; return BUS_OK;
        case 0x0B: *val = FB_MAX_WIDTH; return BUS_OK;
        case 0x0C: *val = FB_MAX_HEIGHT; return BUS_OK;
        default:   *val = 0; return BUS_OK;
    }
}

bus_status_t mod_fb_write(mod_fb_t *fb, mayn_word_t offset, mayn_word_t val) {
    uint64_t npix = (uint64_t)fb->width * (uint64_t)fb->height;
    if (fb->pixels && offset >= FB_VRAM_BASE && (uint64_t)(offset - FB_VRAM_BASE) < npix) {
        fb->pixels[offset - FB_VRAM_BASE] = 0xFF000000u | ((uint32_t)val & 0x00FFFFFFu);
        fb->dirty = 1;
        return BUS_OK;
    }
    switch (offset) {
        case 0x02:
            if (val == 1) {
                fb_present(fb);
            } else if (val == 2) {
                fb_fill_rect(fb, 0, 0, fb->width, fb->height, fb->reg_color);
            } else if (val == 3) {
                fb_fill_rect(fb, fb->reg_x, fb->reg_y, fb->reg_w, fb->reg_h, fb->reg_color);
            } else if (val == 4) {
                fb_draw_char(fb, fb->reg_x, fb->reg_y, fb->reg_char);
                fb->reg_x += 8;
            } else if (val == 5) {
                mod_fb_set_mode(fb, fb->reg_w, fb->reg_h);
            }
            return BUS_OK;
        case 0x04: fb->reg_x = (int32_t)val; return BUS_OK;
        case 0x05: fb->reg_y = (int32_t)val; return BUS_OK;
        case 0x06: fb->reg_w = (int32_t)val; return BUS_OK;
        case 0x07: fb->reg_h = (int32_t)val; return BUS_OK;
        case 0x08: fb->reg_color = (uint32_t)val; return BUS_OK;
        case 0x09: fb->reg_bg = (uint32_t)val; return BUS_OK;
        case 0x0A: fb->reg_char = (uint32_t)val; return BUS_OK;
        default: return BUS_OK;
    }
}
