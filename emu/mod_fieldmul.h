#ifndef MOD_FIELDMUL_H
#define MOD_FIELDMUL_H
#include "mayn_types.h"

typedef struct {
    mayn_word_t input[40];
    mayn_word_t output[20];
    uint32_t input_words, output_words, busy_cycles;
    uint32_t mode, ready, wide, square, limbs;
} mod_fieldmul_t;

void mod_fieldmul_init(mod_fieldmul_t *m);
bus_status_t mod_fieldmul_read(mod_fieldmul_t *m, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_fieldmul_write(mod_fieldmul_t *m, mayn_word_t offset, mayn_word_t val);
#endif
