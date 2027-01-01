#include "mod_fieldmul.h"

static uint32_t field_bit(const mod_fieldmul_t *m, int second, int bit) {
    int i, start = 0;
    if (!m->wide) {
        int idx = bit / 13;
        int limb_bit = bit % 13;
        return (uint32_t)((m->input[(second ? 20 : 0) + idx] >> limb_bit) & 1u);
    }
    for (i = 0; i < 10; i++) {
        int width = (i & 1) ? 25 : 26;
        if (bit >= start && bit < start + width)
            return (uint32_t)((m->input[(second ? 10 : 0) + i] >> (bit - start)) & 1u);
        start += width;
    }
    return 0;
}

static uint32_t field_limb13(const mod_fieldmul_t *m, int second, int limb) {
    uint32_t v = 0;
    int j;
    for (j = 0; j < 13; j++) v |= field_bit(m, second, limb * 13 + j) << j;
    return v;
}

static void field_compute(mod_fieldmul_t *m) {
    uint64_t t[40], carry;
    uint32_t a[20], b[20], out[20];
    int i, j, pass;
    for (i = 0; i < 20; i++) {
        a[i] = field_limb13(m, 0, i);
        b[i] = m->square ? a[i] : field_limb13(m, 1, i);
    }
    a[19] &= 255u;
    b[19] &= 255u;
    for (i = 0; i < 40; i++) t[i] = 0;
    for (i = 0; i < 20; i++)
        for (j = 0; j < 20; j++) t[i + j] += (uint64_t)a[i] * b[j];
    carry = 0;
    for (i = 0; i < 40; i++) {
        carry += t[i];
        t[i] = carry & 8191u;
        carry >>= 13;
    }
    for (i = 0; i < 20; i++) out[i] = (uint32_t)t[i] + 608u * (uint32_t)t[i + 20];
    for (pass = 0; pass < 3; pass++) {
        carry = 0;
        for (i = 0; i < 20; i++) {
            carry += out[i];
            out[i] = (uint32_t)carry & ((i == 19) ? 255u : 8191u);
            carry >>= (i == 19) ? 8 : 13;
        }
        out[0] += (uint32_t)(carry * 19u);
    }
    if (!m->wide) {
        for (i = 0; i < 20; i++) m->output[i] = out[i];
    } else {
        for (i = 0; i < 10; i++) {
            int width = (i & 1) ? 25 : 26;
            uint32_t bitpos = (uint32_t)i * 25u + (uint32_t)(i + 1) / 2u;
            uint64_t v = 0;
            for (j = 0; j < width; j++)
                v |= (uint64_t)((out[(bitpos + (uint32_t)j) / 13u] >> ((bitpos + (uint32_t)j) % 13u)) & 1u) << j;
            m->output[i] = (mayn_word_t)v;
        }
    }
}

void mod_fieldmul_init(mod_fieldmul_t *m) {
    int i;
    for (i = 0; i < 40; i++) m->input[i] = 0;
    for (i = 0; i < 20; i++) m->output[i] = 0;
    m->input_words = m->output_words = m->busy_cycles = m->mode = m->ready = 0;
    m->wide = m->square = m->limbs = 0;
}

bus_status_t mod_fieldmul_read(mod_fieldmul_t *m, mayn_word_t offset, mayn_word_t *val) {
    if ((offset & 7u) == 3) { *val = m->ready && !m->busy_cycles; return BUS_OK; }
    if ((offset & 7u) != 2) { *val = 0; return BUS_OK; }
    if (m->busy_cycles) { m->busy_cycles--; return BUS_STALL; }
    if (!m->ready) { *val = 0; return BUS_OK; }
    *val = m->output[m->output_words++];
    if (m->output_words >= m->limbs) m->output_words = 0;
    return BUS_OK;
}

bus_status_t mod_fieldmul_write(mod_fieldmul_t *m, mayn_word_t offset, mayn_word_t val) {
    if ((offset & 7u) == 1) {
        if (m->input_words < 40) m->input[m->input_words++] = val;
    } else if ((offset & 7u) == 0 && (val & ~(mayn_word_t)3) == 0) {
        m->mode = (uint32_t)val;
        m->wide = (uint32_t)((val >> 1) & 1u);
        m->square = (uint32_t)(val & 1u);
        m->limbs = m->wide ? 10u : 20u;
        field_compute(m);
        m->input_words = m->output_words = 0;
        m->busy_cycles = 39;
        m->ready = 1;
    }
    return BUS_OK;
}
