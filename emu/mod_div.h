#ifndef MOD_DIV_H
#define MOD_DIV_H

#include "mayn_types.h"

typedef struct {
    mayn_word_t op_a;
    mayn_word_t op_b;
} mod_div_t;

void mod_div_init(mod_div_t *d);
bus_status_t mod_div_read(mod_div_t *d, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_div_write(mod_div_t *d, mayn_word_t offset, mayn_word_t val);

#endif
