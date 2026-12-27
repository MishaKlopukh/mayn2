#ifndef MAYNCOS_APPS_H
#define MAYNCOS_APPS_H

#include "mayn.h"
#include "string.h"
#include "math.h"
#include "gfx.h"
#include "../kernel/kmem.h"
#include "../kernel/fs.h"
#include "../kernel/proc.h"
#include "../drivers/dma.h"

/* ============================================================================
 * Built-in User Programs for MAYN-C-OS v0.3
 * ============================================================================ */

/* Runtime 64-bit vs 32-bit detection (prevents host-side constant folding) */
static int app_is_64bit(void) {
    int one = 1;
    return (one << 31) > 0;
}

/* Emit a single-word or double-word instruction (matches mayn_core.sv) */
static int emit_dwi(int *buf, int pos, int is64, int drs, int srs, int lit, int dst, int src) {
    int w0;
    if (is64) {
        w0 = ((drs & 7) << 60) | ((srs & 7) << 57) | ((lit & 1) << 56) | (dst & 0x00FFFFFF);
    } else {
        w0 = ((drs & 7) << 28) | ((srs & 7) << 25) | ((lit & 1) << 24) | (dst & 0x00FFFFFF);
    }
    buf[pos]     = w0;
    buf[pos + 1] = src;
    return pos + 2;
}

static int emit_swi(int *buf, int pos, int is64, int drs, int srs, int lit, int dst, int src) {
    int w;
    if (is64) {
        w = (1 << 63) | ((drs & 7) << 60) | ((srs & 7) << 57) | ((lit & 1) << 56) |
            ((dst & 0xFFFFFF) << 32) | (src & 0xFFFFFFFF);
    } else {
        w = (1 << 31) | ((drs & 7) << 28) | ((srs & 7) << 25) | ((lit & 1) << 24) |
            ((dst & 0xFFF) << 12) | (src & 0xFFF);
    }
    buf[pos] = w;
    return pos + 1;
}

/* 1. System Monitor GUI App (Tile 0x800) */
static void app_sysmon(void) {
    gfx_init();
    fb_clear(rgb(15, 23, 42));
    fb_rect(0, 0, FB_W, 20, rgb(30, 41, 59));
    fb_text(8, 6, "MAYN-C-OS v0.3 SYSMON", rgb(250, 204, 21));

    fb_rect(8, 28, 240, 48, rgb(30, 41, 59));
    fb_text(16, 36, "ARCH: MAYN MULTI-CORE", rgb(56, 189, 248));
    fb_text(16, 52, "TILES: DMA DIV FPU FB IPI", rgb(74, 222, 128));

    /* Per-core status bars */
    int nc = core_count();
    int c;
    for (c = 0; c < nc && c < 4; c++) {
        int bx = 8 + c * 60;
        int col = (c == 0 || !core_is_halted(c)) ? rgb(34, 197, 94) : rgb(100, 116, 139);
        fb_rect(bx, 86, 54, 28, col);
        fb_text(bx + 6, 96, "CORE", rgb(15, 23, 42));
    }

    fb_rect(8, 124, 240, 56, rgb(30, 41, 59));
    fb_text(16, 134, "KERNEL: KMEM RAMFS PROC", rgb(226, 232, 240));
    fb_text(16, 150, "JIT: ON-CHIP C COMPILER", rgb(244, 114, 182));

    int fr = fb_present();
    prints("GUI dashboard rendered (frame "); print_int(fr); prints(")\n");
}

/* 2. Hardware Accelerator Benchmark (DMA + DIV + FPU) */
static void app_bench(void) {
    int t0, t1;

    t0 = peek(MMIO_TIMER_CYCLES);
    dma_fill(0x200, 32, 0xCAFE);
    dma_copy(0x200, 0x240, 32);
    t1 = peek(MMIO_TIMER_CYCLES);
    int dma_ok = (peek(SHRAM_BASE + 0x240) == 0xCAFE && peek(SHRAM_BASE + 0x25F) == 0xCAFE);
    prints("Bench DMA (32w fill+copy): "); prints(dma_ok ? "OK" : "FAIL");
    prints(" ("); print_int(t1 - t0); prints(" cyc)\n");

    t0 = peek(MMIO_TIMER_CYCLES);
    int q = hw_sdiv(1000, 23);
    int r = hw_smod(1000, 23);
    t1 = peek(MMIO_TIMER_CYCLES);
    prints("Bench DIV (1000/23): q="); print_int(q); prints(" r="); print_int(r);
    prints(" ("); print_int(t1 - t0); prints(" cyc)\n");

    t0 = peek(MMIO_TIMER_CYCLES);
    int fa = fpu_itof(10), fb = fpu_itof(4), fc = fpu_itof(6), fd = fpu_itof(2);
    int fres = fpu_ftoi(fpu_div(fpu_mul(fpu_add(fa, fb), fc), fd));
    t1 = peek(MMIO_TIMER_CYCLES);
    prints("Bench FPU ((10+4)*6/2): "); print_int(fres);
    prints(" ("); print_int(t1 - t0); prints(" cyc)\n");
}

/* 3. Dynamic Core Boot + Hardware IPI App (shared System Control)
 * Core 0 synthesizes a native program + ISR, uploads it to Core k's private
 * LRAM via the core block in shared System Control, boots Core k, fires an IPI, and verifies
 * that Core k executed the ISR and halted! */
static void app_coreboot(int target_core) {
    if (target_core <= 0 || target_core >= core_count()) {
        prints("coreboot: invalid target core\n");
        return;
    }

    int is64 = app_is_64bit();
    int prog[16];
    int n = 0;

    /* SHRAM[0x300] = result, SHRAM[0x301] = booted flag */
    poke(SHRAM_BASE + 0x300, 0);
    poke(SHRAM_BASE + 0x301, 0);

    /* Core k program loaded at LRAM[0x40]:
     *   0x40..0x41: 1 ~> SHRAM + 0x301   (signal booted!)
     *   0x42:       IP+0 ~> IP           (position-independent spin waiting for IPI)
     *   ISR at 0x43:
     *   0x43:       2 ~> INT_PEND (0x3A) (acknowledge IPI bit 1)
     *   0x44..0x45: 99 ~> SHRAM + 0x300  (write result = 99)
     *   0x46:       0 ~> IP              (halt)
     */
    n = emit_dwi(prog, n, is64, 0, 0, 0, SHRAM_BASE + 0x301, 1);
    n = emit_swi(prog, n, is64, 0, 7, 0, 0, 0); /* IP+0 ~> IP (srs=7 -> ~7=0=IP) */
    int isr_off = 0x40 + n;
    n = emit_swi(prog, n, is64, 0, 0, 0, MMIO_INT_PEND, 2);
    n = emit_dwi(prog, n, is64, 0, 0, 0, SHRAM_BASE + 0x300, 99);
    n = emit_swi(prog, n, is64, 0, 0, 0, 0, 0); /* 0 ~> IP (halt) */

    /* Upload, configure IRQ (bit 1 = IPI), and boot Core k! */
    core_boot_program(target_core, prog, n, 0x40, isr_off, 2);

    /* Wait for Core k to signal booted */
    while (peek(SHRAM_BASE + 0x301) == 0) {}

    /* Fire hardware IPI (bit 1) into Core k */
    core_send_ipi(target_core, 2);

    /* Wait for Core k's ISR to finish and halt */
    while (!core_is_halted(target_core)) {}

    int res = peek(SHRAM_BASE + 0x300);
    prints("CoreBoot [Core "); print_int(target_core);
    prints("]: booted + IPI handled -> result="); print_int(res); putc('\n');
}

/* 4. Live Core Status Inspector (shared System Control) */
static void app_cores(void) {
    int nc = core_count();
    int c;
    prints("CORE  STATUS\n");
    for (c = 0; c < nc; c++) {
        prints("   "); print_int(c); prints("  ");
        if (c == core_id()) prints("RUNNING (self)\n");
        else if (core_is_halted(c)) prints("HALTED\n");
        else prints("ACTIVE\n");
    }
}

/* 5. Real Hardware-Timer Preemptive Multitasking Demo (2 concurrent C threads) */
int g_pre_a;
int g_pre_b;
int g_pre_last;
int g_pre_interleaves;

static void task_alpha(void) {
    int i;
    for (i = 0; i < 30; i++) {
        int d;
        for (d = 0; d < 25; d++) {}
        g_pre_a++;
        if (g_pre_last == 2) g_pre_interleaves++;
        g_pre_last = 1;
    }
}

static void task_beta(void) {
    int i;
    for (i = 0; i < 30; i++) {
        int d;
        for (d = 0; d < 25; d++) {}
        g_pre_b++;
        if (g_pre_last == 1) g_pre_interleaves++;
        g_pre_last = 2;
    }
}

static void app_preempt(void) {
    g_pre_a = 0; g_pre_b = 0; g_pre_last = 0; g_pre_interleaves = 0;
    proc_init();
    proc_spawn("alpha", fn_addr(task_alpha));
    proc_spawn("beta",  fn_addr(task_beta));
    proc_run_preempt(400);
    prints("Preempt C: A="); print_int(g_pre_a);
    prints(" B="); print_int(g_pre_b);
    prints(" interleaves="); print_int(g_pre_interleaves);
    prints(" switches="); print_int(g_sched_switches);
    prints(" irqs="); print_int(g_sched_irqs);
    putc('\n');
}

/* 6. Compact Fixed-Point Mandelbrot (renders to ASCII + FB Tile 0x800) */
static void app_mandel(void) {
    gfx_init();
    int py, px;
    for (py = 0; py < 16; py++) {
        int ci = -1024 + py * 136;
        for (px = 0; px < 32; px++) {
            int cr = -2048 + px * 96;
            int zr = 0, zi = 0, it = 0;
            while (it < 16) {
                int zr2 = (zr * zr) >> 10;
                int zi2 = (zi * zi) >> 10;
                if (zr2 + zi2 > 4096) break;
                zi = ((zr * zi) >> 9) + ci;
                zr = zr2 - zi2 + cr;
                it++;
            }
            int ch = (it == 16) ? '#' : (it > 8 ? '+' : (it > 3 ? '.' : ' '));
            putc(ch);
            fb_rect(px * 8, py * 12, 8, 12, rgb(it * 15, (it * 7) & 255, 255 - it * 12));
        }
        putc('\n');
    }
    fb_present();
}

#endif
