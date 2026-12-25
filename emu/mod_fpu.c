#include "mod_fpu.h"
#include <string.h>

static inline float u32_to_f32(uint32_t u) {
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static inline uint32_t f32_to_u32(float f) {
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    return u;
}

void mod_fpu_init(mod_fpu_t *f) {
    f->op_a = 0;
    f->op_b = 0;
}

bus_status_t mod_fpu_read(mod_fpu_t *f, mayn_word_t offset, mayn_word_t *val) {
    float fa = u32_to_f32(f->op_a);
    float fb = u32_to_f32(f->op_b);
    switch (offset) {
        case 0x00: *val = f->op_a; return BUS_OK;
        case 0x01: *val = f->op_b; return BUS_OK;
        case 0x04: *val = f32_to_u32(fa + fb); return BUS_OK;
        case 0x05: *val = f32_to_u32(fa - fb); return BUS_OK;
        case 0x06: *val = f32_to_u32(fa * fb); return BUS_OK;
        case 0x07: *val = (fb == 0.0f) ? 0 : f32_to_u32(fa / fb); return BUS_OK;
        case 0x08: *val = f32_to_u32((float)(int32_t)f->op_a); return BUS_OK;
        case 0x09: *val = (mayn_word_t)(mayn_sword_t)(int32_t)fa; return BUS_OK;
        case 0x0A: *val = (fa == fb) ? 1 : 0; return BUS_OK;
        case 0x0B: *val = (fa < fb) ? 1 : 0; return BUS_OK;
        default:   *val = 0; return BUS_OK;
    }
}

bus_status_t mod_fpu_write(mod_fpu_t *f, mayn_word_t offset, mayn_word_t val) {
    if (offset == 0x00) f->op_a = (uint32_t)val;
    else if (offset == 0x01) f->op_b = (uint32_t)val;
    return BUS_OK;
}
