#ifndef MAYN_MATH_H
#define MAYN_MATH_H

#include "mayn.h"

/* Window 5 (0x60000) is used as the transient compute-accelerator window */
#define MATH_WIN      5
#define MATH_BASE     0x60000

static int hw_sdiv(int a, int b) {
    mux_map(MATH_WIN, TILE_DIV, 0);
    poke(MATH_BASE + 0, a);
    poke(MATH_BASE + 1, b);
    return peek(MATH_BASE + 6);
}

static int hw_smod(int a, int b) {
    mux_map(MATH_WIN, TILE_DIV, 0);
    poke(MATH_BASE + 0, a);
    poke(MATH_BASE + 1, b);
    return peek(MATH_BASE + 7);
}

static int hw_udiv(int a, int b) {
    mux_map(MATH_WIN, TILE_DIV, 0);
    poke(MATH_BASE + 0, a);
    poke(MATH_BASE + 1, b);
    return peek(MATH_BASE + 4);
}

static int fpu_itof(int x) {
    mux_map(MATH_WIN, TILE_FPU, 0);
    poke(MATH_BASE + 0, x);
    return peek(MATH_BASE + 8);
}

static int fpu_ftoi(int f) {
    mux_map(MATH_WIN, TILE_FPU, 0);
    poke(MATH_BASE + 0, f);
    return peek(MATH_BASE + 9);
}

static int fpu_add(int a, int b) {
    mux_map(MATH_WIN, TILE_FPU, 0);
    poke(MATH_BASE + 0, a);
    poke(MATH_BASE + 1, b);
    return peek(MATH_BASE + 4);
}

static int fpu_sub(int a, int b) {
    mux_map(MATH_WIN, TILE_FPU, 0);
    poke(MATH_BASE + 0, a);
    poke(MATH_BASE + 1, b);
    return peek(MATH_BASE + 5);
}

static int fpu_mul(int a, int b) {
    mux_map(MATH_WIN, TILE_FPU, 0);
    poke(MATH_BASE + 0, a);
    poke(MATH_BASE + 1, b);
    return peek(MATH_BASE + 6);
}

static int fpu_div(int a, int b) {
    mux_map(MATH_WIN, TILE_FPU, 0);
    poke(MATH_BASE + 0, a);
    poke(MATH_BASE + 1, b);
    return peek(MATH_BASE + 7);
}

static int abs_i(int x)          { return x < 0 ? -x : x; }
static int min_i(int a, int b)   { return a < b ? a : b; }
static int max_i(int a, int b)   { return a > b ? a : b; }

#endif
