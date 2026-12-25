#ifndef MOD_TIMER_H
#define MOD_TIMER_H

#include "mayn_types.h"

typedef struct {
    mayn_word_t cycles;
    mayn_word_t wake_at;
} mod_timer_t;

void mod_timer_init(mod_timer_t *t);
void mod_timer_tick(mod_timer_t *t);
bus_status_t mod_timer_read(mod_timer_t *t, mayn_word_t offset, mayn_word_t *val);
bus_status_t mod_timer_write(mod_timer_t *t, mayn_word_t offset, mayn_word_t val);

#endif
