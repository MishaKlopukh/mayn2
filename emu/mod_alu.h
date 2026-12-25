#ifndef MOD_ALU_H
#define MOD_ALU_H

#include "mayn_types.h"

typedef struct {
    mayn_word_t op_a;
    mayn_word_t op_b;
    mayn_word_t status;
} mod_alu_t;

void mod_alu_init(mod_alu_t *alu);
bus_status_t mod_alu_read(mod_alu_t *alu, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_alu_write(mod_alu_t *alu, mayn_word_t offset, mayn_word_t val);

#endif
