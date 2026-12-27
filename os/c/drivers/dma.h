#ifndef MAYNCOS_DMA_H
#define MAYNCOS_DMA_H

#include "mayn.h"

/* Hardware DMA Driver (Tile 0x500 via Window 4)
 *   +0: SRC (source offset for COPY, or fill value for FILL)
 *   +1: DST (destination offset in Shared SRAM)
 *   +2: LEN (word count)
 *   +3: CTRL (1=COPY, 2=FILL)
 *   +4: STATUS (0=idle, 1=busy)
 *   +5: WAIT (blocking read until idle)
 */
#define DMA_WIN    4
#define DMA_BASE   (5 * WIN_SIZE)

static void dma_wait(void) {
    while (peek(DMA_BASE + 4) != 0) {}
}

static void dma_fill(int dst_off, int len, int val) {
    mux_map(DMA_WIN, TILE_DMA, 0);
    poke(DMA_BASE + 0, val);
    poke(DMA_BASE + 1, dst_off);
    poke(DMA_BASE + 2, len);
    poke(DMA_BASE + 3, 2); /* FILL */
    while (peek(DMA_BASE + 4) != 0) {}
}

static void dma_copy(int src_off, int dst_off, int len) {
    mux_map(DMA_WIN, TILE_DMA, 0);
    poke(DMA_BASE + 0, src_off);
    poke(DMA_BASE + 1, dst_off);
    poke(DMA_BASE + 2, len);
    poke(DMA_BASE + 3, 1); /* COPY */
    while (peek(DMA_BASE + 4) != 0) {}
}

#endif
