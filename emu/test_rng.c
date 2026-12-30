#include "mod_rng.h"
#include <assert.h>
int main(void) {
    mod_rng_t e;
    mayn_word_t out;
    mod_rng_init(&e);
    assert(mod_rng_read(&e, 0, &out) == BUS_OK && out == RNG_MAGIC);
    assert(mod_rng_read(&e, 3, &out) == BUS_OK && out == RNG_CAP_OS);
    /* Empty FIFO cannot be consumed before STATUS reports readiness. */
    assert(mod_rng_read(&e, 2, &out) == BUS_ERR);
    for (int i = 0; i < 192; i++) {
        assert(mod_rng_read(&e, 1, &out) == BUS_OK && out == RNG_READY);
        assert(mod_rng_read(&e, 2, &out) == BUS_OK);
    }
    e.fault = 1;
    assert(mod_rng_read(&e, 1, &out) == BUS_OK && out == RNG_FAULT);
    assert(mod_rng_read(&e, 2, &out) == BUS_ERR && out == 0);
    mod_rng_close(&e);
    assert(mod_rng_read(&e, 1, &out) == BUS_OK && out == RNG_FAULT);
    return 0;
}
