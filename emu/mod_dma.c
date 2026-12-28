#include "mod_dma.h"
#include <string.h>

void mod_dma_init(mod_dma_t *d) {
    memset(d, 0, sizeof(*d));
    d->src_tile = 0x100;
    d->dst_tile = 0x100;
}

void mod_dma_tick(mod_dma_t *d, void *ctx, dma_tile_read_fn tile_rd, dma_tile_write_fn tile_wr) {
    if (d->cmd == 0) return;
    if (d->idx >= d->len) {
        d->cmd = 0;
        return;
    }
    if (d->cmd == 1) { /* COPY */
        mayn_word_t v = 0;
        if (tile_rd(ctx, d->src_tile, d->src + d->idx, &v) == BUS_OK) {
            tile_wr(ctx, d->dst_tile, d->dst + d->idx, v);
        }
    } else if (d->cmd == 2) { /* FILL */
        tile_wr(ctx, d->dst_tile, d->dst + d->idx, d->src);
    }
    d->idx++;
    if (d->idx >= d->len) {
        d->cmd = 0;
    }
}

bus_status_t mod_dma_read(mod_dma_t *d, mayn_word_t offset, mayn_word_t *val) {
    switch (offset) {
        case 0x00: *val = d->src; return BUS_OK;
        case 0x01: *val = d->dst; return BUS_OK;
        case 0x02: *val = d->len; return BUS_OK;
        case 0x04: *val = (d->cmd != 0) ? 1 : 0; return BUS_OK;
        case 0x05:
            if (d->cmd != 0) return BUS_STALL;
            *val = 0;
            return BUS_OK;
        case 0x06: *val = d->src_tile; return BUS_OK;
        case 0x07: *val = d->dst_tile; return BUS_OK;
        default:
            *val = 0;
            return BUS_OK;
    }
}

bus_status_t mod_dma_write(mod_dma_t *d, mayn_word_t offset, mayn_word_t val) {
    switch (offset) {
        case 0x00: d->src = val; return BUS_OK;
        case 0x01: d->dst = val; return BUS_OK;
        case 0x02: d->len = val; return BUS_OK;
        case 0x03:
            if ((val == 1 || val == 2) && d->len > 0) {
                d->cmd = val;
                d->idx = 0;
            }
            return BUS_OK;
        case 0x06: d->src_tile = val; return BUS_OK;
        case 0x07: d->dst_tile = val; return BUS_OK;
        default:
            return BUS_OK;
    }
}
