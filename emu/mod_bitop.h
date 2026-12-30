#ifndef MOD_BITOP_H
#define MOD_BITOP_H

#include "mayn_types.h"

typedef struct {
    mayn_word_t op_a;
    mayn_word_t op_b;
    mayn_word_t op_c;
} mod_bitop_t;

void mod_bitop_init(mod_bitop_t *b);
bus_status_t mod_bitop_read(mod_bitop_t *b, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_bitop_write(mod_bitop_t *b, mayn_word_t offset, mayn_word_t val);

#endif
