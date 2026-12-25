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
} mod_dma_t;

void mod_dma_init(mod_dma_t *d);
void mod_dma_tick(mod_dma_t *d, mod_sram_t *sram);
bus_status_t mod_dma_read(mod_dma_t *d, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_dma_write(mod_dma_t *d, mayn_word_t offset, mayn_word_t val);

#endif
