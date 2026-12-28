#ifndef MOD_DMA_H
#define MOD_DMA_H

#include "mayn_types.h"
#include "mod_sram.h"

typedef struct {
    mayn_word_t src;
    mayn_word_t dst;
    mayn_word_t len;
    mayn_word_t cmd;    /* 0=idle, 1=copy, 2=fill */
    mayn_word_t idx;
    mayn_word_t src_tile;
    mayn_word_t dst_tile;
} mod_dma_t;

typedef bus_status_t (*dma_tile_read_fn)(void *ctx, mayn_word_t tile, mayn_word_t offset, mayn_word_t *val);
typedef bus_status_t (*dma_tile_write_fn)(void *ctx, mayn_word_t tile, mayn_word_t offset, mayn_word_t val);

void mod_dma_init(mod_dma_t *d);
void mod_dma_tick(mod_dma_t *d, void *ctx, dma_tile_read_fn tile_rd, dma_tile_write_fn tile_wr);
bus_status_t mod_dma_read(mod_dma_t *d, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_dma_write(mod_dma_t *d, mayn_word_t offset, mayn_word_t val);

#endif
