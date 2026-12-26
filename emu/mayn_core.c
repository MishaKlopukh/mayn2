#include "mayn_core.h"
#include <stdio.h>
#include <stdlib.h>

void mayn_core_init(mayn_core_t *core, uint32_t id, mayn_bus_t bus, int trace) {
    core->id = id;
    for (int i = 0; i < 7; i++) core->regs[i] = 0;
    core->bus = bus;
    core->halted = 0;
    core->trace = trace;
}

static inline mayn_word_t read_reg(const mayn_core_t *c, mayn_word_t idx) {
    if (idx == 7) return c->regs[6] ? c->regs[4] : c->regs[5];
    return c->regs[idx];
}

static bus_status_t core_read(mayn_core_t *c, mayn_word_t addr, mayn_word_t *val) {
    if (addr < 8) {
        *val = read_reg(c, addr);
        return BUS_OK;
    }
    return c->bus.read(c->bus.ctx, c->id, addr, val);
}

static bus_status_t core_write(mayn_core_t *c, mayn_word_t addr, mayn_word_t val) {
    if (addr < 7) {
        c->regs[addr] = val;
        return BUS_OK;
    }
    if (addr == 7) return BUS_OK;
    return c->bus.write(c->bus.ctx, c->id, addr, val);
}

int mayn_core_step(mayn_core_t *c) {
    if (c->halted || c->regs[0] == 0) {
        c->halted = 1;
        return 0;
    }

    mayn_word_t ip = c->regs[0];
    mayn_word_t word0 = 0;
    bus_status_t st = core_read(c, ip, &word0);
    if (st == BUS_STALL) return 1;
    if (st == BUS_ERR) { c->halted = 1; return 0; }

#if MAYN_BITS == 64
    mayn_word_t swi = (word0 >> 63) & 1;
    mayn_word_t drs = (word0 >> 60) & 7;
    mayn_word_t srs = (word0 >> 57) & 7;
    mayn_word_t lit = (word0 >> 56) & 1;
    mayn_word_t dst, src;

    if (swi) {
        mayn_word_t dst_field = (word0 >> 32) & 0xFFFFFFULL;
        mayn_word_t src_field = word0 & 0xFFFFFFFFULL;
        dst = drs ? (mayn_word_t)((mayn_sword_t)(dst_field << 40) >> 40) : dst_field;
        src = (!srs && lit)
            ? src_field
            : (mayn_word_t)(mayn_sword_t)(int32_t)src_field;
        ip += 1;
    } else {
        dst = (mayn_word_t)((mayn_sword_t)(word0 << 8) >> 8);
        st = core_read(c, ip + 1, &src);
        if (st == BUS_STALL) return 1;
        if (st == BUS_ERR) { c->halted = 1; return 0; }
        ip += 2;
    }
#else /* MAYN_BITS == 32 */
    mayn_word_t swi = (word0 >> 31) & 1;
    mayn_word_t drs = (word0 >> 28) & 7;
    mayn_word_t srs = (word0 >> 25) & 7;
    mayn_word_t lit = (word0 >> 24) & 1;
    mayn_word_t dst, src;

    if (swi) {
        mayn_word_t dst_field = (word0 >> 12) & 0xFFFU;
        mayn_word_t src_field = word0 & 0xFFFU;
        dst = drs ? (mayn_word_t)((mayn_sword_t)(dst_field << 20) >> 20) : dst_field;
        src = (!srs && lit)
            ? src_field
            : (mayn_word_t)((mayn_sword_t)(src_field << 20) >> 20);
        ip += 1;
    } else {
        dst = (mayn_word_t)((mayn_sword_t)(word0 << 8) >> 8);
        st = core_read(c, ip + 1, &src);
        if (st == BUS_STALL) return 1;
        if (st == BUS_ERR) { c->halted = 1; return 0; }
        ip += 2;
    }
#endif

    if (srs) src += c->regs[(~srs) & 7];

    mayn_word_t val = src;
    if (lit) {
        st = core_read(c, src, &val);
        if (st == BUS_STALL) return 1;
        if (st == BUS_ERR) { c->halted = 1; return 0; }
    }

    if (drs) dst += c->regs[(~drs) & 7];

    if (c->trace) {
        fprintf(stderr, "[core %u] IP=0x%" MAYN_PRIx " swi=%" MAYN_PRId " dst=0x%" MAYN_PRIx " val=0x%" MAYN_PRIx "\n",
                c->id, c->regs[0], swi, dst, val);
    }

    c->regs[0] = ip;
    if (dst == 0) c->regs[1] = ip;

    st = core_write(c, dst, val);
    if (st == BUS_ERR) { c->halted = 1; return 0; }
    return 1;
}

void mayn_core_dump(const mayn_core_t *c) {
    static const char *names[8] = {"IP", "RP", "SP", "FP", "RA", "RB", "RC", "SW"};
    for (int i = 0; i < 8; i++) {
        mayn_word_t v = read_reg(c, (mayn_word_t)i);
        fprintf(stderr, "%s: 0x%" MAYN_PRIx " (%" MAYN_PRId ")\n", names[i], v, (mayn_sword_t)v);
    }
}
