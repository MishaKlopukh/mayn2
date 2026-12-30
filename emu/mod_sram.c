#include "mod_sram.h"
#include <stdlib.h>

int mod_sram_init(mod_sram_t *s, mayn_word_t cells) {
    s->data = calloc(cells, sizeof(mayn_word_t));
    if (!s->data) return -1;
    s->cells = cells;
    s->lock = 0;
    return 0;
}

void mod_sram_free(mod_sram_t *s) {
    free(s->data);
    s->data = NULL;
    s->cells = 0;
}

bus_status_t mod_sram_read(mod_sram_t *s, mayn_word_t offset, mayn_word_t *val) {
    if (offset == s->cells || offset == 0xFFFF) {
        /* Test-and-set: returns previous lock state and sets lock = 1 */
        *val = __atomic_exchange_n(&s->lock, (mayn_word_t)1, __ATOMIC_ACQ_REL);
        return BUS_OK;
    }
    if (offset >= s->cells) return BUS_ERR;
    *val = __atomic_load_n(&s->data[offset], __ATOMIC_RELAXED);
    return BUS_OK;
}

bus_status_t mod_sram_write(mod_sram_t *s, mayn_word_t offset, mayn_word_t val) {
    if (offset == s->cells || offset == 0xFFFF) {
        __atomic_store_n(&s->lock, (mayn_word_t)(val ? 1 : 0), __ATOMIC_RELEASE);
        return BUS_OK;
    }
    if (offset >= s->cells) return BUS_ERR;
    __atomic_store_n(&s->data[offset], val, __ATOMIC_RELAXED);
    return BUS_OK;
}
