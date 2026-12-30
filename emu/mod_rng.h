#ifndef MOD_RNG_H
#define MOD_RNG_H
#include "mayn_types.h"
#include <stdio.h>
/* Cryptographic RNG tile ABI v1. STATUS refills the FIFO; DATA consumes one word.
 * A hardware backend must only assert READY after conditioning and health
 * tests have succeeded. FAULT is sticky until platform reset. */
#define RNG_MAGIC  0x524E4731u
#define RNG_READY  1u
#define RNG_FAULT  2u
#define RNG_CAP_OS 1u
#define RNG_CAP_TRNG 2u

typedef struct {
    FILE *source;
    unsigned char bytes[256];
    unsigned int pos;
    int fault;
} mod_rng_t;
void mod_rng_init(mod_rng_t *e);
void mod_rng_close(mod_rng_t *e);
bus_status_t mod_rng_read(mod_rng_t *e, mayn_word_t off, mayn_word_t *out);
#endif
