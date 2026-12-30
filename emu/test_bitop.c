#include "mod_bitop.h"
#include <assert.h>
#include <stdio.h>

static mayn_word_t rd(mod_bitop_t *b, mayn_word_t off) {
    mayn_word_t v = 0;
    bus_status_t st = mod_bitop_read(b, off, &v);
    assert(st == BUS_OK);
    return v;
}

static void wr(mod_bitop_t *b, mayn_word_t off, mayn_word_t v) {
    bus_status_t st = mod_bitop_write(b, off, v);
    assert(st == BUS_OK);
}

int main(void) {
    mod_bitop_t b;
    mod_bitop_init(&b);

    /* Capabilities */
    assert(rd(&b, 0x03) == ((MAYN_BITS == 64) ? 0x1Fu : 0x0Fu));

    /* ROTL32 / ROTR32 */
    wr(&b, 0x00, 0x12345678u);
    wr(&b, 0x01, 4);
    assert(rd(&b, 0x04) == 0x23456781u);
    assert(rd(&b, 0x05) == 0x81234567u);
    wr(&b, 0x01, 0);
    assert(rd(&b, 0x04) == 0x12345678u);
    assert(rd(&b, 0x05) == 0x12345678u);

    /* BSWAP32 / BSWAP / BITREV */
    wr(&b, 0x00, 0x01020304u);
    assert(rd(&b, 0x08) == 0x04030201u);
#if MAYN_BITS == 64
    wr(&b, 0x00, UINT64_C(0x0102030405060708));
    assert(rd(&b, 0x09) == UINT64_C(0x0807060504030201));
    wr(&b, 0x00, UINT64_C(0x8000000000000000));
    assert(rd(&b, 0x0A) == 1u);
    wr(&b, 0x01, 1);
    assert(rd(&b, 0x06) == 1u);
    assert(rd(&b, 0x07) == UINT64_C(0x4000000000000000));
#else
    assert(rd(&b, 0x09) == 0x04030201u);
    wr(&b, 0x00, 0x80000000u);
    assert(rd(&b, 0x0A) == 1u);
    wr(&b, 0x01, 1);
    assert(rd(&b, 0x06) == 1u);
    assert(rd(&b, 0x07) == 0x40000000u);
#endif

    /* CLZ / CTZ / POPCNT */
    wr(&b, 0x00, 0);
    assert(rd(&b, 0x0B) == MAYN_BITS);
    assert(rd(&b, 0x0C) == MAYN_BITS);
    assert(rd(&b, 0x0D) == 0);
    wr(&b, 0x00, 0x00F0u);
    assert(rd(&b, 0x0B) == (MAYN_BITS - 8));
    assert(rd(&b, 0x0C) == 4);
    assert(rd(&b, 0x0D) == 4);

    /* MULHU / MULH */
#if MAYN_BITS == 64
    wr(&b, 0x00, UINT64_C(0xFFFFFFFFFFFFFFFF));
    wr(&b, 0x01, 2);
    assert(rd(&b, 0x0E) == 1);
    wr(&b, 0x00, (mayn_word_t)(int64_t)-2);
    wr(&b, 0x01, 3);
    assert(rd(&b, 0x0F) == (mayn_word_t)(int64_t)-1);
#else
    wr(&b, 0x00, 0xFFFFFFFFu);
    wr(&b, 0x01, 2);
    assert(rd(&b, 0x0E) == 1);
    wr(&b, 0x00, (mayn_word_t)(int32_t)-2);
    wr(&b, 0x01, 3);
    assert(rd(&b, 0x0F) == (mayn_word_t)(int32_t)-1);
#endif

    /* CLMUL / CLMULH */
    wr(&b, 0x00, 0x05u); /* x^2 + 1 */
    wr(&b, 0x01, 0x03u); /* x + 1 */
    assert(rd(&b, 0x10) == 0x0Fu); /* x^3 + x^2 + x + 1 */
    assert(rd(&b, 0x11) == 0u);
    wr(&b, 0x00, (mayn_word_t)1 << (MAYN_BITS - 1));
    wr(&b, 0x01, 2);
    assert(rd(&b, 0x10) == 0u);
    assert(rd(&b, 0x11) == 1u);

    /* SHA-256 primitives on initial h0 = 0x6a09e667 */
    wr(&b, 0x00, 0x6a09e667u);
    assert(rd(&b, 0x12) == 0xce20b47eu); /* SIG0(0x6a09e667) */
    wr(&b, 0x00, 0x510e527fu);
    wr(&b, 0x01, 0x9b05688cu);
    wr(&b, 0x02, 0x1f83d9abu);
    assert(rd(&b, 0x16) == 0x1f85c98cu); /* CH(e,f,g) */
    wr(&b, 0x00, 0x6a09e667u);
    wr(&b, 0x01, 0xbb67ae85u);
    wr(&b, 0x02, 0x3c6ef372u);
    assert(rd(&b, 0x17) == 0x3a6fe667u); /* MAJ(a,b,c) */

    /* ANDN / CT_SEL / ADC */
    wr(&b, 0x00, 0xF0u);
    wr(&b, 0x01, 0x3Cu);
    wr(&b, 0x02, 0);
    assert(rd(&b, 0x18) == 0xC0u);
    assert(rd(&b, 0x19) == 0x3Cu);
    wr(&b, 0x02, 1);
    assert(rd(&b, 0x19) == 0xF0u);
    wr(&b, 0x00, ~(mayn_word_t)0);
    wr(&b, 0x01, 0);
    wr(&b, 0x02, 1);
    assert(rd(&b, 0x1A) == 0u);
    assert(rd(&b, 0x1B) == 1u);

    /* AES S-Box & MixColumns (FIPS 197 known vector: db135345 -> 8e4da1bc) */
    wr(&b, 0x00, 0x00010203u);
    assert(rd(&b, 0x1C) == 0x637c777bu);
    wr(&b, 0x00, 0xdb135345u);
    assert(rd(&b, 0x1D) == 0x8e4da1bcu);

    printf("test_bitop%d: PASS\n", MAYN_BITS);
    return 0;
}
