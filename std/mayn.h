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
#define MMIO_PORTAL_IDX   0x000E
#define MMIO_PORTAL_CFG   0x000F
#define PORTAL_BASE       0x0E00
#define PORTAL_WORDS      32
#define PORTAL_COUNT      8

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
#define TILE_SYSCTRL      0x380
#define TILE_CORE_CTRL0   TILE_SYSCTRL /* compatibility name */
#define TILE_BLK          0x400
#define TILE_SPI_SD       0x400
#define TILE_DMA          0x500
#define TILE_DIV          0x600
#define TILE_FPU          0x700
#define TILE_FB           0x800
#define TILE_INPUT        0x900
#define TILE_XALU0        0xA00
#define TILE_ETH          0xC00
#define TILE_BITOP        0xD00

/* BITOP/Crypto tile register offsets (32-word aperture, fits one Compact Portal) */
#define BITOP_A           0x00
#define BITOP_B           0x01
#define BITOP_C           0x02
#define BITOP_CAPS        0x03
#define BITOP_ROTL32      0x04
#define BITOP_ROTR32      0x05
#define BITOP_ROTL        0x06
#define BITOP_ROTR        0x07
#define BITOP_BSWAP32     0x08
#define BITOP_BSWAP       0x09
#define BITOP_BITREV      0x0A
#define BITOP_CLZ         0x0B
#define BITOP_CTZ         0x0C
#define BITOP_POPCNT      0x0D
#define BITOP_MULHU       0x0E
#define BITOP_MULH        0x0F
#define BITOP_CLMUL       0x10
#define BITOP_CLMULH      0x11
#define BITOP_SHA256_SIG0 0x12
#define BITOP_SHA256_SIG1 0x13
#define BITOP_SHA256_SUM0 0x14
#define BITOP_SHA256_SUM1 0x15
#define BITOP_SHA256_CH   0x16
#define BITOP_SHA256_MAJ  0x17
#define BITOP_ANDN        0x18
#define BITOP_CT_SEL      0x19
#define BITOP_ADC_SUM     0x1A
#define BITOP_ADC_CARRY   0x1B
#define BITOP_AES_SBOX    0x1C
#define BITOP_AES_MIXCOL  0x1D

/* Architecture-scaled Muxer windows. */
#ifdef __MAYN32__
#define WIN_SIZE          0x100000
#else
#define WIN_SIZE          0x1000000000000
#endif
#define SHRAM_BASE        WIN_SIZE
#define SHRAM_LOCK        (SHRAM_BASE + 0xFFFF)

static int win_addr(int w) { return (w + 1) * WIN_SIZE; }
static int portal_addr(int p, int x) { return PORTAL_BASE + p * PORTAL_WORDS + x; }
static void portal_map(int p, int tile, int base) {
    poke(MMIO_PORTAL_IDX, p);
    poke(MMIO_PORTAL_CFG, (int)0x80000000 | ((tile & 0xFFF) << 16) | (base & 0xFFFF));
}
static void portal_unmap(int p) {
    poke(MMIO_PORTAL_IDX, p);
    poke(MMIO_PORTAL_CFG, 0);
}

/* Shared System Control tile (0x380) */
#define SYS_MAGIC          0x0000
#define SYS_VERSION        0x0001
#define SYS_CORE_COUNT     0x0002
#define SYS_RESOURCE_COUNT 0x0003
#define SYS_WINDOW_COUNT   0x0004
#define SYS_WINDOW_SIZE    0x0005
#define SYS_SHRAM_WORDS    0x0006
#define SYS_PORTAL_COUNT   0x0007
#define SYS_PORTAL_WORDS   0x0008
#define SYS_CORE_BASE      0x0100
#define SYS_CORE_STRIDE    0x0020
#define SYS_RESOURCE_BASE  0x1000
#define SYS_RESOURCE_STRIDE 8

/* Per-core registers within SYS_CORE_BASE + core*SYS_CORE_STRIDE */
#define CCTRL_RST         0
#define CCTRL_HALTED      1
#define CCTRL_IPI         2
#define CCTRL_INT_PEND    3
#define CCTRL_INT_VEC     4
#define CCTRL_INT_EN      5
#define CCTRL_LOAD_ADDR   6
#define CCTRL_LOAD_DATA   7
#define CCTRL_CORE_ID     8
#define CCTRL_IMPL_ID     9
#define CCTRL_CAPS        10
#define CCTRL_LRAM_WORDS  11

/* Extensible 16-bit resource class IDs */
#define MAYN_RES_CORE     0x0001
#define MAYN_RES_MEMORY   0x0002
#define MAYN_RES_MBOX     0x0003
#define MAYN_RES_UART     0x0004
#define MAYN_RES_STORAGE  0x0005
#define MAYN_RES_DMA      0x0006
#define MAYN_RES_DIV      0x0007
#define MAYN_RES_FPU      0x0008
#define MAYN_RES_DISPLAY  0x0009
#define MAYN_RES_INPUT    0x000A
#define MAYN_RES_XALU     0x000B
#define MAYN_RES_NET      0x000C
#define MAYN_RES_BITOP    0x000D
#define MAYN_RES_VENDOR_BASE 0x8000

#define MAYN_RES_EXCLUSIVE 1
#define MAYN_RES_SHARED    2
#define MAYN_RES_SYSTEM    4
#define MAYN_CAP_STATEFUL  1
#define MAYN_CAP_ASYNC     2
#define MAYN_CAP_QUEUED    4
#define MAYN_CAP_CORE_FAST 0x100
#define MAYN_CAP_CORE_SMALL 0x200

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
