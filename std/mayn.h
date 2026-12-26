#ifndef MAYN_H
#define MAYN_H

/* ============================================================================
 * MAYN Hardware Register & Tile Map (64-bit & 32-bit)
 * ============================================================================ */

/* Per-core local MMIO addresses (0x0008..0x003F) */
#define MMIO_MUX_IDX      0x0008
#define MMIO_MUX_TILE     0x0009
#define MMIO_MUX_OFFSET   0x000A
#define MMIO_MUX_CTRL     0x000B
#define MMIO_CORE_ID      0x000C
#define MMIO_CORE_COUNT   0x000D

#define MMIO_TIMER_CYCLES 0x0020
#define MMIO_TIMER_WAKE   0x0021
#define MMIO_TIMER_WAIT   0x0022

#define MMIO_INT_VEC      0x0038
#define MMIO_INT_ENABLE   0x0039
#define MMIO_INT_PEND     0x003A
#define MMIO_INT_PERIOD   0x003B
#define MMIO_INT_SW_TRIG  0x003C
#define MMIO_INT_SAVED_IP 0x003D
#define MMIO_INT_RETI     0x003E

/* Standard Remote Tile Base IDs */
#define TILE_SHRAM        0x100
#define TILE_MBOX0        0x200
#define TILE_UART         0x300
#define TILE_CORE_CTRL0   0x380
#define TILE_BLK          0x400
#define TILE_SPI_SD       0x400
#define TILE_DMA          0x500
#define TILE_DIV          0x600
#define TILE_FPU          0x700
#define TILE_FB           0x800
#define TILE_INPUT        0x900
#define TILE_XALU0        0xA00

/* Window base addresses (win 0..7 -> 0x10000..0x80000) */
#define SHRAM_BASE        0x10000
#define SHRAM_LOCK        0x1FFFF

static int win_addr(int w) { return (w + 1) * 0x10000; }

/* Core Control & IPI Tile (0x380 + k) register offsets */
#define CCTRL_RST         0
#define CCTRL_HALTED      1
#define CCTRL_IPI         2
#define CCTRL_INT_PEND    3
#define CCTRL_INT_VEC     4
#define CCTRL_INT_EN      5
#define CCTRL_LOAD_ADDR   6
#define CCTRL_LOAD_DATA   7
#define CCTRL_TOPO_MAGIC  8
#define CCTRL_TOPO_COUNTS 9
#define CCTRL_TOPO_ACCEL  10
#define CCTRL_SHRAM_WORDS 11
#define CCTRL_LRAM_WORDS  12
#define CCTRL_FB_DIMS     13
#define CCTRL_WIN_SIZE    14
#define CCTRL_SMALL_MASK  15

/* Framebuffer constants */
#define FB_W              256
#define FB_H              192
#define FB_VRAM_OFF       0x100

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

static int core_id(void)    { return peek(MMIO_CORE_ID); }
static int core_count(void) { return peek(MMIO_CORE_COUNT); }

static void shram_lock(void) {
    while (peek(SHRAM_LOCK) != 0) {}
}
static void shram_unlock(void) {
    poke(SHRAM_LOCK, 0);
}

static void prints(const char *s) {
    while (*s) putc(*s++);
}

static void print_int(int n) {
    int buf[24];
    int i = 0;
    if (n == 0) { putc('0'); return; }
    if (n < 0)  { putc('-'); n = -n; }
    while (n > 0) {
        buf[i++] = (n % 10) + '0';
        n /= 10;
    }
    while (i > 0) putc(buf[--i]);
}

static void print_hex(int n) {
    int buf[16];
    int i = 0;
    prints("0x");
    if (n == 0) { putc('0'); return; }
    while (n != 0 && i < 16) {
        int d = n & 15;
        buf[i++] = (d < 10) ? ('0' + d) : ('A' + d - 10);
        n = (n >> 4) & 0x0FFFFFFF;
    }
    while (i > 0) putc(buf[--i]);
}

#endif
