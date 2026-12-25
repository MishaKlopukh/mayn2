#ifndef MOD_FPU_H
#define MOD_FPU_H

#include "mayn_types.h"

typedef struct {
    uint32_t op_a;
    uint32_t op_b;
} mod_fpu_t;

void mod_fpu_init(mod_fpu_t *f);
bus_status_t mod_fpu_read(mod_fpu_t *f, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_fpu_write(mod_fpu_t *f, mayn_word_t offset, mayn_word_t val);

#endif
