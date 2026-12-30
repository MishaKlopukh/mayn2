#include "mod_rng.h"
#include <string.h>
void mod_rng_init(mod_rng_t *e) {
    memset(e, 0, sizeof(*e));
    e->pos = sizeof(e->bytes);
    e->source = fopen("/dev/urandom", "rb");
    if (!e->source) e->fault = 1;
}
void mod_rng_close(mod_rng_t *e) {
    if (e->source) fclose(e->source);
    memset(e, 0, sizeof(*e));
    e->fault = 1;
}
bus_status_t mod_rng_read(mod_rng_t *e, mayn_word_t off, mayn_word_t *out) {
    *out = 0;
    if (off == 0) *out = RNG_MAGIC;
    else if (off == 1) {
        if (!e->fault && e->pos == sizeof(e->bytes)) {
            if (fread(e->bytes, 1, sizeof(e->bytes), e->source) != sizeof(e->bytes)) e->fault = 1;
            else e->pos = 0;
        }
        *out = e->fault ? RNG_FAULT : RNG_READY;
    } else if (off == 2) {
        if (e->fault || e->pos == sizeof(e->bytes)) return BUS_ERR;
        for (int i = 0; i < 4; i++) {
            *out |= (mayn_word_t)e->bytes[e->pos] << (8 * i);
            e->bytes[e->pos++] = 0;
        }
    } else if (off == 3) *out = RNG_CAP_OS;
    else return BUS_ERR;
    return BUS_OK;
}
