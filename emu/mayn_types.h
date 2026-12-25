#ifndef MAYN_TYPES_H
#define MAYN_TYPES_H

#include <stdint.h>
#include <stddef.h>

#ifndef MAYN_BITS
#define MAYN_BITS 64
#endif

#if MAYN_BITS == 64
typedef uint64_t mayn_word_t;
typedef int64_t  mayn_sword_t;
#define MAYN_PRIx "016llx"
#define MAYN_PRId "lld"
#elif MAYN_BITS == 32
typedef uint32_t mayn_word_t;
typedef int32_t  mayn_sword_t;
#define MAYN_PRIx "08x"
#define MAYN_PRId "d"
#else
#error "MAYN_BITS must be 32 or 64"
#endif

typedef enum {
    BUS_OK = 0,
    BUS_STALL = 1,
    BUS_ERR = 2
} bus_status_t;

typedef bus_status_t (*mayn_bus_read_fn)(void *ctx, uint32_t core_id, mayn_word_t addr, mayn_word_t *val);
typedef bus_status_t (*mayn_bus_write_fn)(void *ctx, uint32_t core_id, mayn_word_t addr, mayn_word_t val);

typedef struct {
    mayn_bus_read_fn  read;
    mayn_bus_write_fn write;
    void             *ctx;
} mayn_bus_t;

static inline mayn_word_t mayn_bswap(mayn_word_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return v;
#elif MAYN_BITS == 64
    return __builtin_bswap64(v);
#else
    return __builtin_bswap32(v);
#endif
}

#endif
