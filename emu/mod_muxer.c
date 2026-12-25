#include "mod_muxer.h"

void mod_muxer_init(mod_muxer_t *m) {
    m->idx = 0;
    for (int i = 0; i < MUXER_WINDOWS; i++) {
        m->win[i].tile = 0;
        m->win[i].base = 0;
        m->win[i].ctrl = 0;
    }
}

bus_status_t mod_muxer_read(mod_muxer_t *m, mayn_word_t offset, mayn_word_t *val) {
    mayn_word_t i = m->idx % MUXER_WINDOWS;
    switch (offset) {
        case 0x00: *val = m->idx; return BUS_OK;
        case 0x01: *val = m->win[i].tile; return BUS_OK;
        case 0x02: *val = m->win[i].base; return BUS_OK;
        case 0x03: *val = m->win[i].ctrl; return BUS_OK;
        default:   *val = 0; return BUS_OK;
    }
}

bus_status_t mod_muxer_write(mod_muxer_t *m, mayn_word_t offset, mayn_word_t val) {
    mayn_word_t i = m->idx % MUXER_WINDOWS;
    switch (offset) {
        case 0x00: m->idx = val % MUXER_WINDOWS; return BUS_OK;
        case 0x01: m->win[i].tile = val; return BUS_OK;
        case 0x02: m->win[i].base = val; return BUS_OK;
        case 0x03: m->win[i].ctrl = val; return BUS_OK;
        default:   return BUS_OK;
    }
}
