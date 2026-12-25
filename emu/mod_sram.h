#ifndef MOD_SRAM_H
#define MOD_SRAM_H

#include "mayn_types.h"

typedef struct {
    mayn_word_t *data;
    mayn_word_t  cells;
    mayn_word_t  lock; /* atomic test-and-set mutex at offset == cells */
} mod_sram_t;

int  mod_sram_init(mod_sram_t *s, mayn_word_t cells);
void mod_sram_free(mod_sram_t *s);
bus_status_t mod_sram_read(mod_sram_t *s, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_sram_write(mod_sram_t *s, mayn_word_t offset, mayn_word_t val);

#endif
