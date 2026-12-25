#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline uint32_t bswap32_be(uint32_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return v;
#else
    return __builtin_bswap32(v);
#endif
}

static int g_bits = 64;

static inline uint64_t bswap64_be(uint64_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return v;
#else
    return __builtin_bswap64(v);
#endif
}

typedef struct {
    const char *p;
    int line;
} Parser;

typedef struct {
    uint8_t rel;
    int64_t val;
} Value;

static void skip_spaces(Parser *ps) {
    while (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\r') {
        ps->p++;
    }
}

static void fail(Parser *ps, const char *msg) {
    fprintf(stderr, "mayn_asm: line %d: %s\n", ps->line, msg);
    exit(1);
}

static int parse_number(Parser *ps, int64_t *out) {
    skip_spaces(ps);
    const char *s = ps->p;
    uint64_t val = 0;

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        if (!isxdigit((unsigned char)*s)) {
            fail(ps, "expected hex digits after 0x");
        }
        while (isxdigit((unsigned char)*s)) {
            char c = *s++;
            uint64_t d = (c >= '0' && c <= '9') ? (uint64_t)(c - '0')
                       : (c >= 'a' && c <= 'f') ? (uint64_t)(c - 'a' + 10)
                                                : (uint64_t)(c - 'A' + 10);
            val = (val << 4) | d;
        }
        ps->p = s;
        *out = (int64_t)val;
        return 1;
    }

    if ((s[0] == 'b' || s[0] == 'B') && s[1] == '\'') {
        s += 2;
        if (*s != '0' && *s != '1') {
            fail(ps, "expected binary digits after b'");
        }
        while (*s == '0' || *s == '1') {
            val = (val << 1) | (uint64_t)(*s++ - '0');
        }
        ps->p = s;
        *out = (int64_t)val;
        return 1;
    }

    if (isdigit((unsigned char)*s)) {
        while (isdigit((unsigned char)*s)) {
            val = val * 10 + (uint64_t)(*s++ - '0');
        }
        ps->p = s;
        *out = (int64_t)val;
        return 1;
    }

    return 0;
}

static int parse_register(Parser *ps, int *reg_out) {
    skip_spaces(ps);
    const char *s = ps->p;
    if (!isalpha((unsigned char)s[0]) || !isalpha((unsigned char)s[1])) {
        return 0;
    }
    if (isalnum((unsigned char)s[2]) || s[2] == '_') {
        return 0;
    }

    char a = (char)toupper((unsigned char)s[0]);
    char b = (char)toupper((unsigned char)s[1]);
    int reg = -1;

    if (a == 'I' && b == 'P') reg = 0;
    else if (a == 'R' && b == 'P') reg = 1;
    else if (a == 'S' && b == 'P') reg = 2;
    else if (a == 'F' && b == 'P') reg = 3;
    else if (a == 'R' && b == 'A') reg = 4;
    else if (a == 'R' && b == 'B') reg = 5;
    else if (a == 'R' && b == 'C') reg = 6;
    else if (a == 'S' && b == 'W') reg = 7;

    if (reg < 0) return 0;
    ps->p += 2;
    *reg_out = reg;
    return 1;
}

static Value parse_value(Parser *ps) {
    Value v = {0, 0};
    int reg = -1;

    if (parse_register(ps, &reg)) {
        skip_spaces(ps);
        if (*ps->p == '+' || (*ps->p == '-' && ps->p[1] != '>')) {
            if (reg == 7) {
                fail(ps, "invalid selector: SW cannot be used as base register");
            }
            char sign = *ps->p++;
            int64_t n = 0;
            if (!parse_number(ps, &n)) {
                fail(ps, "expected number after register sign");
            }
            v.rel = (uint8_t)((~reg) & 7);
            v.val = (sign == '-') ? -n : n;
        } else {
            v.rel = 0;
            v.val = reg;
        }
        return v;
    }

    skip_spaces(ps);
    int neg = 0;
    if (*ps->p == '+' || *ps->p == '-') {
        neg = (*ps->p++ == '-');
    }
    int64_t n = 0;
    if (!parse_number(ps, &n)) {
        fail(ps, "expected register or number");
    }
    v.rel = 0;
    v.val = neg ? -n : n;
    return v;
}

static int parse_litmode(Parser *ps, uint8_t *lit_out) {
    skip_spaces(ps);
    if (*ps->p == '#') {
        ps->p++;
        *lit_out = 1;
        return 1;
    }
    if (*ps->p == '@') {
        ps->p++;
        *lit_out = 0;
        return 1;
    }
    *lit_out = 0;
    return 0;
}

static void emit_cell(FILE *out, uint64_t cell) {
    if (g_bits == 32) {
        uint32_t be = bswap32_be((uint32_t)cell);
        if (fwrite(&be, sizeof(uint32_t), 1, out) != 1) {
            perror("fwrite");
            exit(1);
        }
    } else {
        uint64_t be = bswap64_be(cell);
        if (fwrite(&be, sizeof(uint64_t), 1, out) != 1) {
            perror("fwrite");
            exit(1);
        }
    }
}

static void emit_instr(FILE *out, uint8_t swi, uint8_t drs, uint8_t srs, uint8_t lit,
                       int64_t dst, int64_t src) {
    if (g_bits == 32) {
        uint32_t hdr = ((uint32_t)(swi & 1) << 31) |
                       ((uint32_t)(drs & 7) << 28) |
                       ((uint32_t)(srs & 7) << 25) |
                       ((uint32_t)(lit & 1) << 24);
        if (swi) {
            uint32_t word = hdr |
                            (((uint32_t)dst & 0xFFFU) << 12) |
                            ((uint32_t)src & 0xFFFU);
            emit_cell(out, word);
        } else {
            uint32_t word0 = hdr | ((uint32_t)dst & 0xFFFFFFU);
            emit_cell(out, word0);
            emit_cell(out, (uint32_t)src);
        }
        return;
    }

    uint64_t hdr = ((uint64_t)(swi & 1) << 63) |
                   ((uint64_t)(drs & 7) << 60) |
                   ((uint64_t)(srs & 7) << 57) |
                   ((uint64_t)(lit & 1) << 56);
    if (swi) {
        uint64_t word = hdr |
                        (((uint64_t)dst & 0xFFFFFFULL) << 32) |
                        ((uint64_t)src & 0xFFFFFFFFULL);
        emit_cell(out, word);
    } else {
        uint64_t word0 = hdr | ((uint64_t)dst & 0x00FFFFFFFFFFFFFFULL);
        emit_cell(out, word0);
        emit_cell(out, (uint64_t)src);
    }
}

static int is_terminator(char c) {
    return c == ',' || c == ';' || c == '\n' || c == '\0';
}

int main(int argc, char **argv) {
    const char *in_path = NULL;
    const char *out_path = "a.out";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (strcmp(argv[i], "-32") == 0) {
            g_bits = 32;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "Usage: %s [-32] [-o out.bin] <input.asm>\n", argv[0]);
            return 1;
        } else {
            in_path = argv[i];
        }
    }

    if (!in_path) {
        fprintf(stderr, "Usage: %s [-o out.bin] <input.asm>\n", argv[0]);
        return 1;
    }

    FILE *fin = fopen(in_path, "rb");
    if (!fin) {
        perror("fopen");
        return 1;
    }
    fseek(fin, 0, SEEK_END);
    long sz = ftell(fin);
    fseek(fin, 0, SEEK_SET);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) {
        perror("malloc");
        fclose(fin);
        return 1;
    }
    if (sz > 0 && fread(buf, 1, (size_t)sz, fin) != (size_t)sz) {
        perror("fread");
        free(buf);
        fclose(fin);
        return 1;
    }
    buf[sz] = '\0';
    fclose(fin);

    FILE *fout = fopen(out_path, "wb");
    if (!fout) {
        perror("fopen");
        free(buf);
        return 1;
    }

    Parser ps = {buf, 1};

    while (*ps.p != '\0') {
        skip_spaces(&ps);
        if (*ps.p == ',' || *ps.p == ';') {
            ps.p++;
            continue;
        }
        if (*ps.p == '\n') {
            ps.p++;
            ps.line++;
            continue;
        }
        if (*ps.p == '\0') {
            break;
        }

        uint8_t lit_left = 0;
        int has_lit_left = parse_litmode(&ps, &lit_left);
        Value left = parse_value(&ps);

        skip_spaces(&ps);
        if (!has_lit_left && left.rel == 0 && is_terminator(*ps.p)) {
            /* Raw data cell: <SIGN>? <NUMBER> <TERMINATOR> */
            emit_cell(fout, (uint64_t)left.val);
        } else if ((ps.p[0] == '-' || ps.p[0] == '=') && ps.p[1] == '>') {
            uint8_t swi = (ps.p[0] == '-') ? 1 : 0;
            ps.p += 2;
            Value right = parse_value(&ps);
            emit_instr(fout, swi, right.rel, left.rel, lit_left, right.val, left.val);
        } else if (ps.p[0] == '<' && (ps.p[1] == '-' || ps.p[1] == '=')) {
            if (has_lit_left) {
                fail(&ps, "unexpected literal mode on destination");
            }
            uint8_t swi = (ps.p[1] == '-') ? 1 : 0;
            ps.p += 2;
            uint8_t lit_right = 0;
            parse_litmode(&ps, &lit_right);
            Value right = parse_value(&ps);
            emit_instr(fout, swi, left.rel, right.rel, lit_right, left.val, right.val);
        } else {
            fail(&ps, "expected '->', '=>', '<-', '<=', or statement terminator");
        }

        skip_spaces(&ps);
        if (*ps.p == ',' || *ps.p == ';') {
            ps.p++;
        } else if (*ps.p == '\n') {
            ps.p++;
            ps.line++;
        } else if (*ps.p != '\0') {
            fail(&ps, "expected statement terminator (',', ';', or newline)");
        }
    }

    fclose(fout);
    free(buf);
    return 0;
}
