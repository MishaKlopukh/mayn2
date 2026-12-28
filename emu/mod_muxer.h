#ifndef MOD_MUXER_H
#define MOD_MUXER_H

#include "mayn_types.h"

#define MUXER_WINDOWS 8
#define COMPACT_PORTALS 8
#define PORTAL_BASE_ADDR 0xE00
#define PORTAL_WORDS 32

typedef struct {
    mayn_word_t tile;
    mayn_word_t base;
    mayn_word_t ctrl; /* bit 0: valid */
} muxer_win_t;

typedef struct {
    mayn_word_t idx;
    muxer_win_t win[MUXER_WINDOWS];
    mayn_word_t portal_idx;
    muxer_win_t portal[COMPACT_PORTALS];
} mod_muxer_t;

void mod_muxer_init(mod_muxer_t *m);
bus_status_t mod_muxer_read(mod_muxer_t *m, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_muxer_write(mod_muxer_t *m, mayn_word_t offset, mayn_word_t val);

#endif
