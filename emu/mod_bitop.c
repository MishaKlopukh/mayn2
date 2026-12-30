#include "mod_bitop.h"

static const uint8_t AES_SBOX[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

static inline uint32_t rotl32(uint32_t x, uint32_t n) {
    n &= 31u;
    return n == 0 ? x : ((x << n) | (x >> (32u - n)));
}

static inline uint32_t rotr32(uint32_t x, uint32_t n) {
    n &= 31u;
    return n == 0 ? x : ((x >> n) | (x << (32u - n)));
}

static inline mayn_word_t rotl_x(mayn_word_t x, mayn_word_t n) {
    uint32_t sh = (uint32_t)(n & (MAYN_BITS - 1));
    return sh == 0 ? x : (mayn_word_t)((x << sh) | (x >> (MAYN_BITS - sh)));
}

static inline mayn_word_t rotr_x(mayn_word_t x, mayn_word_t n) {
    uint32_t sh = (uint32_t)(n & (MAYN_BITS - 1));
    return sh == 0 ? x : (mayn_word_t)((x >> sh) | (x << (MAYN_BITS - sh)));
}

static inline uint32_t bswap32(uint32_t x) {
    return ((x & 0x000000FFu) << 24) |
           ((x & 0x0000FF00u) << 8)  |
           ((x & 0x00FF0000u) >> 8)  |
           ((x & 0xFF000000u) >> 24);
}

static inline mayn_word_t bswap_x(mayn_word_t x) {
    mayn_word_t r = 0;
    for (int i = 0; i < MAYN_BITS / 8; i++) {
        r |= ((x >> (i * 8)) & 0xFFu) << ((MAYN_BITS / 8 - 1 - i) * 8);
    }
    return r;
}

static inline mayn_word_t bitrev_x(mayn_word_t x) {
    mayn_word_t r = 0;
    for (int i = 0; i < MAYN_BITS; i++) {
        if ((x >> i) & 1u) {
            r |= (mayn_word_t)1 << (MAYN_BITS - 1 - i);
        }
    }
    return r;
}

static inline mayn_word_t clz_x(mayn_word_t x) {
    if (x == 0) return MAYN_BITS;
    mayn_word_t c = 0;
    for (int i = MAYN_BITS - 1; i >= 0; i--) {
        if ((x >> i) & 1u) break;
        c++;
    }
    return c;
}

static inline mayn_word_t ctz_x(mayn_word_t x) {
    if (x == 0) return MAYN_BITS;
    mayn_word_t c = 0;
    for (int i = 0; i < MAYN_BITS; i++) {
        if ((x >> i) & 1u) break;
        c++;
    }
    return c;
}

static inline mayn_word_t popcnt_x(mayn_word_t x) {
    mayn_word_t c = 0;
    while (x) {
        x &= x - 1;
        c++;
    }
    return c;
}

static inline mayn_word_t mulhu_x(mayn_word_t a, mayn_word_t b) {
#if MAYN_BITS == 64
    return (mayn_word_t)(((__uint128_t)a * (__uint128_t)b) >> 64);
#else
    return (mayn_word_t)(((uint64_t)a * (uint64_t)b) >> 32);
#endif
}

static inline mayn_word_t mulh_x(mayn_word_t a, mayn_word_t b) {
#if MAYN_BITS == 64
    return (mayn_word_t)(((__int128_t)(int64_t)a * (__int128_t)(int64_t)b) >> 64);
#else
    return (mayn_word_t)(((int64_t)(int32_t)a * (int64_t)(int32_t)b) >> 32);
#endif
}

static inline mayn_word_t clmul_x(mayn_word_t a, mayn_word_t b) {
    mayn_word_t lo = 0;
    for (int i = 0; i < MAYN_BITS; i++) {
        if ((b >> i) & 1u) lo ^= (a << i);
    }
    return lo;
}

static inline mayn_word_t clmulh_x(mayn_word_t a, mayn_word_t b) {
    mayn_word_t hi = 0;
    for (int i = 1; i < MAYN_BITS; i++) {
        if ((b >> i) & 1u) hi ^= (a >> (MAYN_BITS - i));
    }
    return hi;
}

static inline uint8_t aes_xtime(uint8_t x) {
    return (uint8_t)((x << 1) ^ ((x & 0x80u) ? 0x1bu : 0x00u));
}

void mod_bitop_init(mod_bitop_t *b) {
    b->op_a = 0;
    b->op_b = 0;
    b->op_c = 0;
}

bus_status_t mod_bitop_read(mod_bitop_t *b, mayn_word_t offset, mayn_word_t *val) {
    mayn_word_t a = b->op_a;
    mayn_word_t bv = b->op_b;
    mayn_word_t c = b->op_c;
    uint32_t a32 = (uint32_t)a;
    uint32_t b5 = (uint32_t)(bv & 31u);
    switch (offset & 0x1Fu) {
        case 0x00: *val = a; return BUS_OK;
        case 0x01: *val = bv; return BUS_OK;
        case 0x02: *val = c; return BUS_OK;
        case 0x03: *val = (MAYN_BITS == 64) ? 0x1Fu : 0x0Fu; return BUS_OK;
        case 0x04: *val = rotl32(a32, b5); return BUS_OK;
        case 0x05: *val = rotr32(a32, b5); return BUS_OK;
        case 0x06: *val = rotl_x(a, bv); return BUS_OK;
        case 0x07: *val = rotr_x(a, bv); return BUS_OK;
        case 0x08: *val = bswap32(a32); return BUS_OK;
        case 0x09: *val = bswap_x(a); return BUS_OK;
        case 0x0A: *val = bitrev_x(a); return BUS_OK;
        case 0x0B: *val = clz_x(a); return BUS_OK;
        case 0x0C: *val = ctz_x(a); return BUS_OK;
        case 0x0D: *val = popcnt_x(a); return BUS_OK;
        case 0x0E: *val = mulhu_x(a, bv); return BUS_OK;
        case 0x0F: *val = mulh_x(a, bv); return BUS_OK;
        case 0x10: *val = clmul_x(a, bv); return BUS_OK;
        case 0x11: *val = clmulh_x(a, bv); return BUS_OK;
        case 0x12: *val = rotr32(a32, 2) ^ rotr32(a32, 13) ^ rotr32(a32, 22); return BUS_OK;
        case 0x13: *val = rotr32(a32, 6) ^ rotr32(a32, 11) ^ rotr32(a32, 25); return BUS_OK;
        case 0x14: *val = rotr32(a32, 7) ^ rotr32(a32, 18) ^ (a32 >> 3); return BUS_OK;
        case 0x15: *val = rotr32(a32, 17) ^ rotr32(a32, 19) ^ (a32 >> 10); return BUS_OK;
        case 0x16: *val = (a & bv) ^ ((~a) & c); return BUS_OK;
        case 0x17: *val = (a & bv) ^ (a & c) ^ (bv & c); return BUS_OK;
        case 0x18: *val = a & (~bv); return BUS_OK;
        case 0x19: *val = (c != 0) ? a : bv; return BUS_OK;
        case 0x1A: *val = a + bv + (c & 1u); return BUS_OK;
        case 0x1B: {
            mayn_word_t s1 = a + bv;
            mayn_word_t cy1 = (s1 < a) ? 1u : 0u;
            mayn_word_t s2 = s1 + (c & 1u);
            mayn_word_t cy2 = (s2 < s1) ? 1u : 0u;
            *val = cy1 | cy2;
            return BUS_OK;
        }
        case 0x1C: {
            uint32_t out = ((uint32_t)AES_SBOX[(a32 >> 24) & 0xFFu] << 24) |
                           ((uint32_t)AES_SBOX[(a32 >> 16) & 0xFFu] << 16) |
                           ((uint32_t)AES_SBOX[(a32 >> 8)  & 0xFFu] << 8)  |
                           ((uint32_t)AES_SBOX[a32 & 0xFFu]);
            *val = out;
            return BUS_OK;
        }
        case 0x1D: {
            uint8_t s0 = (uint8_t)((a32 >> 24) & 0xFFu);
            uint8_t s1 = (uint8_t)((a32 >> 16) & 0xFFu);
            uint8_t s2 = (uint8_t)((a32 >> 8)  & 0xFFu);
            uint8_t s3 = (uint8_t)(a32 & 0xFFu);
            uint8_t r0 = aes_xtime(s0) ^ aes_xtime(s1) ^ s1 ^ s2 ^ s3;
            uint8_t r1 = s0 ^ aes_xtime(s1) ^ aes_xtime(s2) ^ s2 ^ s3;
            uint8_t r2 = s0 ^ s1 ^ aes_xtime(s2) ^ aes_xtime(s3) ^ s3;
            uint8_t r3 = aes_xtime(s0) ^ s0 ^ s1 ^ s2 ^ aes_xtime(s3);
            *val = ((uint32_t)r0 << 24) | ((uint32_t)r1 << 16) |
                   ((uint32_t)r2 << 8)  | (uint32_t)r3;
            return BUS_OK;
        }
        default: *val = 0; return BUS_OK;
    }
}

bus_status_t mod_bitop_write(mod_bitop_t *b, mayn_word_t offset, mayn_word_t val) {
    switch (offset & 0x1Fu) {
        case 0x00: b->op_a = val; break;
        case 0x01: b->op_b = val; break;
        case 0x02: b->op_c = val; break;
        default: break;
    }
    return BUS_OK;
}
