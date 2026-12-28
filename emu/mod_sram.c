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
        *val = s->lock;
        s->lock = 1;
        return BUS_OK;
    }
    if (offset >= s->cells) return BUS_ERR;
    *val = s->data[offset];
    return BUS_OK;
}

bus_status_t mod_sram_write(mod_sram_t *s, mayn_word_t offset, mayn_word_t val) {
    if (offset == s->cells || offset == 0xFFFF) {
        s->lock = val ? 1 : 0;
        return BUS_OK;
    }
    if (offset >= s->cells) return BUS_ERR;
    s->data[offset] = val;
    return BUS_OK;
}
