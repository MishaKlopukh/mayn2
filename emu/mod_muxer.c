#include "mod_muxer.h"

void mod_muxer_init(mod_muxer_t *m) {
    m->idx = 0;
    m->portal_idx = 0;
    for (int i = 0; i < MUXER_WINDOWS; i++) {
        m->win[i].tile = 0;
        m->win[i].base = 0;
        m->win[i].ctrl = 0;
    }
    for (int i = 0; i < COMPACT_PORTALS; i++) {
        m->portal[i].tile = 0;
        m->portal[i].base = 0;
        m->portal[i].ctrl = 0;
    }
}

bus_status_t mod_muxer_read(mod_muxer_t *m, mayn_word_t offset, mayn_word_t *val) {
    mayn_word_t i = m->idx;
    if (offset >= 1 && offset <= 3 && i >= MUXER_WINDOWS) { *val = 0; return BUS_OK; }
    switch (offset) {
        case 0x00: *val = m->idx; return BUS_OK;
        case 0x01: *val = m->win[i].tile; return BUS_OK;
        case 0x02: *val = m->win[i].base; return BUS_OK;
        case 0x03: *val = m->win[i].ctrl; return BUS_OK;
        case 0x06: *val = m->portal_idx; return BUS_OK;
        case 0x07: {
            mayn_word_t p = m->portal_idx % COMPACT_PORTALS;
            *val = ((m->portal[p].ctrl & 1) << 31) |
                   ((m->portal[p].tile & 0xFFF) << 16) |
                   (m->portal[p].base & 0xFFFF);
            return BUS_OK;
        }
        default:   *val = 0; return BUS_OK;
    }
}

bus_status_t mod_muxer_write(mod_muxer_t *m, mayn_word_t offset, mayn_word_t val) {
    mayn_word_t i = m->idx;
    if (offset >= 1 && offset <= 3 && i >= MUXER_WINDOWS) return BUS_OK;
    switch (offset) {
        case 0x00: m->idx = val & (MUXER_WINDOWS == 255 ? 255 : 15); return BUS_OK;
        case 0x01: m->win[i].tile = val; return BUS_OK;
        case 0x02: m->win[i].base = val; return BUS_OK;
        case 0x03: m->win[i].ctrl = val; return BUS_OK;
        case 0x06: m->portal_idx = val % COMPACT_PORTALS; return BUS_OK;
        case 0x07: {
            mayn_word_t p = m->portal_idx % COMPACT_PORTALS;
            m->portal[p].ctrl = (val >> 31) & 1;
            m->portal[p].tile = (val >> 16) & 0xFFF;
            m->portal[p].base = val & 0xFFFF;
            return BUS_OK;
        }
        default:   return BUS_OK;
    }
}
