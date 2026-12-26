#include "mayn_core.h"
#include <stdio.h>

#if MAYN_BITS == 32
#define HIGH_DATA ((mayn_word_t)0xFFFU)
static mayn_word_t swi(unsigned drs, unsigned srs, unsigned lit,
                       mayn_word_t dst, mayn_word_t src) {
    return ((mayn_word_t)1 << 31) | ((mayn_word_t)(drs & 7) << 28) |
           ((mayn_word_t)(srs & 7) << 25) | ((mayn_word_t)(lit & 1) << 24) |
           ((dst & 0xFFFU) << 12) | (src & 0xFFFU);
}
#else
#define HIGH_DATA ((mayn_word_t)0xFFFFFFULL)
static mayn_word_t swi(unsigned drs, unsigned srs, unsigned lit,
                       mayn_word_t dst, mayn_word_t src) {
    return ((mayn_word_t)1 << 63) | ((mayn_word_t)(drs & 7) << 60) |
           ((mayn_word_t)(srs & 7) << 57) | ((mayn_word_t)(lit & 1) << 56) |
           ((dst & 0xFFFFFFULL) << 32) | (src & 0xFFFFFFFFULL);
}
#endif

typedef struct {
    mayn_word_t high_data;
    int wrote_high;
} test_bus_t;

static bus_status_t test_read(void *ctx, uint32_t core_id, mayn_word_t addr,
                              mayn_word_t *val) {
    test_bus_t *bus = ctx;
    (void)core_id;
    if (addr == 0x40) *val = swi(0, 0, 0, HIGH_DATA, 123);
    else if (addr == 0x41) *val = swi(0, 0, 1, 4, HIGH_DATA);
    else if (addr == 0x42) *val = swi(0, 0, 0, 0, 0);
    else if (addr == HIGH_DATA) *val = bus->high_data;
    else return BUS_ERR;
    return BUS_OK;
}

static bus_status_t test_write(void *ctx, uint32_t core_id, mayn_word_t addr,
                               mayn_word_t val) {
    test_bus_t *bus = ctx;
    (void)core_id;
    if (addr != HIGH_DATA) return BUS_ERR;
    bus->high_data = val;
    bus->wrote_high = 1;
    return BUS_OK;
}

int main(void) {
    test_bus_t state = {0};
    mayn_bus_t bus = {.read = test_read, .write = test_write, .ctx = &state};
    mayn_core_t core;
    mayn_core_init(&core, 0, bus, 0);
    core.regs[0] = 0x40;

    for (int i = 0; i < 8 && core.regs[0] != 0; i++) mayn_core_step(&core);

    if (!state.wrote_high || state.high_data != 123 || core.regs[4] != 123 ||
        core.regs[0] != 0) {
        fprintf(stderr, "compact absolute addressing test failed\n");
        return 1;
    }
    printf("MAYN%d compact absolute addressing: ok\n", MAYN_BITS);
    return 0;
}
