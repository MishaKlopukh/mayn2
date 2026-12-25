#include "mod_timer.h"

void mod_timer_init(mod_timer_t *t) {
    t->cycles = 0;
    t->wake_at = 0;
}

void mod_timer_tick(mod_timer_t *t) {
    t->cycles++;
}

bus_status_t mod_timer_read(mod_timer_t *t, mayn_word_t offset, mayn_word_t *val) {
    switch (offset) {
        case 0x00: *val = t->cycles; return BUS_OK;
        case 0x02:
            if (t->cycles < t->wake_at) return BUS_STALL;
            *val = t->cycles;
            return BUS_OK;
        default:
            *val = 0;
            return BUS_OK;
    }
}

bus_status_t mod_timer_write(mod_timer_t *t, mayn_word_t offset, mayn_word_t val) {
    if (offset == 0x01) {
        t->wake_at = val;
    }
    return BUS_OK;
}
