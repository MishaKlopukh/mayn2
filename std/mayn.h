#ifndef MAYN_H
#define MAYN_H

/* Standard MAYN SoC Tile IDs */
#define TILE_SHRAM  0x100
#define TILE_MBOX0  0x200
#define TILE_UART   0x300
#define TILE_BLK    0x400
#define TILE_DMA    0x500
#define TILE_DIV    0x600
#define TILE_FPU    0x700
#define TILE_FB     0x800
#define TILE_INPUT  0x900

/* Framebuffer constants */
#define FB_W        256
#define FB_H        192
#define FB_VRAM_OFF 0x100

/* Input event types */
enum {
    EV_NONE       = 0,
    EV_KEY_DOWN   = 1,
    EV_KEY_UP     = 2,
    EV_MOUSE_DOWN = 3,
    EV_MOUSE_UP   = 4,
    EV_MOUSE_MOVE = 5,
    EV_QUIT       = 6
};

static void prints(const char *s) {
    while (*s) putc(*s++);
}

static void print_int(int n) {
    int buf[20];
    int i = 0;
    if (n == 0) { putc('0'); return; }
    if (n < 0)  { putc('-'); n = -n; }
    while (n > 0) {
        buf[i++] = (n % 10) + '0';
        n /= 10;
    }
    while (i > 0) putc(buf[--i]);
}

#endif
