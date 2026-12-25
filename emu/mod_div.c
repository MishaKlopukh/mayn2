#include "mod_div.h"

void mod_div_init(mod_div_t *d) {
    d->op_a = 0;
    d->op_b = 0;
}

bus_status_t mod_div_read(mod_div_t *d, mayn_word_t offset, mayn_word_t *val) {
    mayn_word_t a = d->op_a;
    mayn_word_t b = d->op_b;
    switch (offset) {
        case 0x00: *val = a; return BUS_OK;
        case 0x01: *val = b; return BUS_OK;
        case 0x02: *val = (b == 0) ? 1 : 0; return BUS_OK;
        case 0x04: *val = (b == 0) ? 0 : (a / b); return BUS_OK;
        case 0x05: *val = (b == 0) ? 0 : (a % b); return BUS_OK;
        case 0x06: *val = (b == 0) ? 0 : (mayn_word_t)((mayn_sword_t)a / (mayn_sword_t)b); return BUS_OK;
        case 0x07: *val = (b == 0) ? 0 : (mayn_word_t)((mayn_sword_t)a % (mayn_sword_t)b); return BUS_OK;
        default:   *val = 0; return BUS_OK;
    }
}

bus_status_t mod_div_write(mod_div_t *d, mayn_word_t offset, mayn_word_t val) {
    if (offset == 0x00) d->op_a = val;
    else if (offset == 0x01) d->op_b = val;
    return BUS_OK;
}
