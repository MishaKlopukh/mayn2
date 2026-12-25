#include "mod_alu.h"

void mod_alu_init(mod_alu_t *alu) {
    alu->op_a = 0;
    alu->op_b = 0;
    alu->status = 0;
}

bus_status_t mod_alu_read(mod_alu_t *alu, mayn_word_t offset, mayn_word_t *val) {
    mayn_word_t a = alu->op_a;
    mayn_word_t b = alu->op_b;
    mayn_word_t res = 0;

    switch (offset) {
        case 0x00: *val = a; return BUS_OK;
        case 0x01: *val = b; return BUS_OK;
        case 0x02: *val = alu->status; return BUS_OK;
        case 0x04: res = a + b; break;
        case 0x05: res = a - b; break;
        case 0x06: res = a * b; break;
        case 0x07: res = a & b; break;
        case 0x08: res = a | b; break;
        case 0x09: res = a ^ b; break;
        case 0x0A: res = a << (b & (MAYN_BITS - 1)); break;
        case 0x0B: res = a >> (b & (MAYN_BITS - 1)); break;
        case 0x0C: res = (mayn_word_t)((mayn_sword_t)a >> (b & (MAYN_BITS - 1))); break;
        case 0x0D: res = (a == b) ? 1 : 0; break;
        case 0x0E: res = ((mayn_sword_t)a < (mayn_sword_t)b) ? 1 : 0; break;
        case 0x0F: res = (a < b) ? 1 : 0; break;
        default: return BUS_ERR;
    }

    alu->status = (res == 0) ? 2 : 0;
    *val = res;
    return BUS_OK;
}

bus_status_t mod_alu_write(mod_alu_t *alu, mayn_word_t offset, mayn_word_t val) {
    switch (offset) {
        case 0x00: alu->op_a = val; return BUS_OK;
        case 0x01: alu->op_b = val; return BUS_OK;
        default: return BUS_ERR;
    }
}
