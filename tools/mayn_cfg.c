/*
 * mayn_cfg.c - TOML-Driven Modular SoC Architecture Configurator for MAYN
 *
 * Loads board & tile definitions from soc/catalog.toml (no recompile needed to
 * add boards or future modules) and reads/writes SoC configurations in TOML.
 *
 * Generates:
 *   - rtl/mayn_soc_cfg.svh  (SystemVerilog config header for mayn_fpga_top)
 *   - build/mayn_soc.conf   (architecture manifest + tile map + emulator flags)
 *   - <file>.toml           (reusable SoC specification via --save)
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { FAM_ECP5 = 0, FAM_XC7 = 1 } FpgaFamily;
typedef enum { CAT_RTL = 0, CAT_IO = 1, CAT_ACCEL = 2, CAT_CUSTOM = 3 } ModCat;

#define MAX_BOARDS 32
#define MAX_MODS   64
#define MAX_CORE_GROUPS 16

typedef struct {
    char       id[32];
    char       name[64];
    FpgaFamily family;
    int        luts;
    int        ffs;
    int        dsps;
    int        bram_kb;
    int        bram_gran_kb;
    int        base_mhz_32;
    int        base_mhz_64;
    char       def_mods[128];
    char       notes[128];
} BoardSpec;

typedef struct {
    char   id[32];
    char   desc[64];
    ModCat cat;
    int    tile_base;
    int    ecp5_lut32, ecp5_lut64;
    int    xc7_lut32,  xc7_lut64;
    int    ff32, ff64;
    int    ecp5_dsp32, ecp5_dsp64;
    int    xc7_dsp32,  xc7_dsp64;
    int    ecp5_bram_kb;
    int    xc7_bram_kb;
    int    default_qty;
    int    count;
} ModSpec;

typedef struct {
    BoardSpec boards[MAX_BOARDS];
    int       n_boards;
    ModSpec   mods[MAX_MODS];
    int       n_mods;
} Catalog;

typedef struct {
    char type[32];
    int  count;
} CoreGroup;

typedef struct {
    int     board_idx;
    int     xlen;
    int     n_cores;
    int     local_words;
    int     shram_words;
    int     mul_mode;      /* 0=none, 1=comb, 2=pipe */
    int     fpu_half_clk;  /* 1=independent /2 CDC clock domain */
    int     boot_mode;     /* 0=uart, 1=standalone boot image, 2=complete image */
    int     fb_bpp;        /* 8=RGB332 (48KB), 16=RGB565 (96KB), 24=RGB888 (144KB) */
    int     emu_threads;   /* 1=sequential, 0=auto-detect host CPUs, N=threads */
    int     emu_quantum;   /* ticks per sync epoch in parallel emulator mode */
    ModSpec mods[MAX_MODS];
    int     n_mods;
    int     next_custom_tile;
    CoreGroup cores[MAX_CORE_GROUPS];
    int       n_core_groups;
    unsigned  small_core_mask;
} SocConfig;

typedef struct {
    int luts, ffs, dsps, bram_kb;
    int core_luts, rtl_luts, io_luts, accel_luts;
    int est_mhz;
    int fits_safe;
    int fits_hard;
} UsageReport;

/* ---------- Minimal Zero-Dependency TOML Helpers ---------- */

static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
    return s;
}

static void strip_comment(char *s) {
    int in_q = 0;
    for (; *s; s++) {
        if (*s == '"') in_q = !in_q;
        else if (*s == '#' && !in_q) { *s = '\0'; break; }
    }
}

static void unquote(char *dst, size_t cap, const char *val) {
    size_t len = strlen(val);
    if (len >= 2 && val[0] == '"' && val[len - 1] == '"') {
        val++;
        len -= 2;
    }
    if (len >= cap) len = cap - 1;
    memcpy(dst, val, len);
    dst[len] = '\0';
}

static int parse_int(const char *val) {
    return (int)strtol(val, NULL, 0);
}

static int parse_bool(const char *val) {
    return (!strcmp(val, "true") || !strcmp(val, "1") || !strcmp(val, "yes"));
}

static int parse_kv(char *line, char **out_k, char **out_v) {
    char *eq = strchr(line, '=');
    if (!eq) return 0;
    *eq = '\0';
    *out_k = trim(line);
    *out_v = trim(eq + 1);
    return (*out_k)[0] != '\0';
}

/* ---------- Catalog TOML Loader ---------- */

static int load_catalog(Catalog *cat, const char *path) {
    memset(cat, 0, sizeof(*cat));
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "Error: cannot open catalog '%s'\n", path);
        return -1;
    }

    int sec = 0; /* 0=none, 1=board, 2=module */
    BoardSpec *cur_b = NULL;
    ModSpec   *cur_m = NULL;
    char line[512];

    while (fgets(line, sizeof(line), f)) {
        strip_comment(line);
        char *s = trim(line);
        if (!s[0]) continue;

        if (!strcmp(s, "[[board]]")) {
            if (cat->n_boards >= MAX_BOARDS) { cur_b = NULL; sec = 0; continue; }
            cur_b = &cat->boards[cat->n_boards++];
            memset(cur_b, 0, sizeof(*cur_b));
            cur_b->bram_gran_kb = 2;
            cur_b->base_mhz_32  = 100;
            cur_b->base_mhz_64  = 85;
            sec = 1;
            continue;
        }
        if (!strcmp(s, "[[module]]")) {
            if (cat->n_mods >= MAX_MODS) { cur_m = NULL; sec = 0; continue; }
            cur_m = &cat->mods[cat->n_mods++];
            memset(cur_m, 0, sizeof(*cur_m));
            sec = 2;
            continue;
        }

        char *k, *v;
        if (!parse_kv(s, &k, &v)) continue;

        if (sec == 1 && cur_b) {
            char tmp[128];
            if (!strcmp(k, "id"))           unquote(cur_b->id, sizeof(cur_b->id), v);
            else if (!strcmp(k, "name"))    unquote(cur_b->name, sizeof(cur_b->name), v);
            else if (!strcmp(k, "family")) {
                unquote(tmp, sizeof(tmp), v);
                cur_b->family = (!strcmp(tmp, "xc7")) ? FAM_XC7 : FAM_ECP5;
            }
            else if (!strcmp(k, "luts"))         cur_b->luts = parse_int(v);
            else if (!strcmp(k, "ffs"))          cur_b->ffs = parse_int(v);
            else if (!strcmp(k, "dsps"))         cur_b->dsps = parse_int(v);
            else if (!strcmp(k, "bram_kb"))      cur_b->bram_kb = parse_int(v);
            else if (!strcmp(k, "bram_gran_kb")) cur_b->bram_gran_kb = parse_int(v);
            else if (!strcmp(k, "base_mhz_32"))  cur_b->base_mhz_32 = parse_int(v);
            else if (!strcmp(k, "base_mhz_64"))  cur_b->base_mhz_64 = parse_int(v);
            else if (!strcmp(k, "defaults"))     unquote(cur_b->def_mods, sizeof(cur_b->def_mods), v);
            else if (!strcmp(k, "notes"))        unquote(cur_b->notes, sizeof(cur_b->notes), v);
        } else if (sec == 2 && cur_m) {
            char tmp[64];
            if (!strcmp(k, "id"))        unquote(cur_m->id, sizeof(cur_m->id), v);
            else if (!strcmp(k, "desc")) unquote(cur_m->desc, sizeof(cur_m->desc), v);
            else if (!strcmp(k, "category")) {
                unquote(tmp, sizeof(tmp), v);
                if (!strcmp(tmp, "rtl")) cur_m->cat = CAT_RTL;
                else if (!strcmp(tmp, "io")) cur_m->cat = CAT_IO;
                else if (!strcmp(tmp, "accel")) cur_m->cat = CAT_ACCEL;
                else cur_m->cat = CAT_CUSTOM;
            }
            else if (!strcmp(k, "tile_base"))    cur_m->tile_base = parse_int(v);
            else if (!strcmp(k, "ecp5_lut32"))   cur_m->ecp5_lut32 = parse_int(v);
            else if (!strcmp(k, "ecp5_lut64"))   cur_m->ecp5_lut64 = parse_int(v);
            else if (!strcmp(k, "xc7_lut32"))    cur_m->xc7_lut32 = parse_int(v);
            else if (!strcmp(k, "xc7_lut64"))    cur_m->xc7_lut64 = parse_int(v);
            else if (!strcmp(k, "ff32"))         cur_m->ff32 = parse_int(v);
            else if (!strcmp(k, "ff64"))         cur_m->ff64 = parse_int(v);
            else if (!strcmp(k, "ecp5_dsp32"))   cur_m->ecp5_dsp32 = parse_int(v);
            else if (!strcmp(k, "ecp5_dsp64"))   cur_m->ecp5_dsp64 = parse_int(v);
            else if (!strcmp(k, "xc7_dsp32"))    cur_m->xc7_dsp32 = parse_int(v);
            else if (!strcmp(k, "xc7_dsp64"))    cur_m->xc7_dsp64 = parse_int(v);
            else if (!strcmp(k, "ecp5_bram_kb")) cur_m->ecp5_bram_kb = parse_int(v);
            else if (!strcmp(k, "xc7_bram_kb"))  cur_m->xc7_bram_kb = parse_int(v);
            else if (!strcmp(k, "default_qty"))  cur_m->default_qty = parse_int(v);
        }
    }
    fclose(f);
    if (cat->n_boards == 0) {
        fprintf(stderr, "Error: no [[board]] entries found in '%s'\n", path);
        return -1;
    }
    return 0;
}

/* ---------- Config Management ---------- */

static int round_bram(int kb, int gran) {
    if (kb <= 0) return 0;
    return ((kb + gran - 1) / gran) * gran;
}

static int find_board(const Catalog *cat, const char *id) {
    for (int i = 0; i < cat->n_boards; i++) {
        if (strcmp(cat->boards[i].id, id) == 0) return i;
    }
    return -1;
}

static int find_mod(const SocConfig *c, const char *id) {
    for (int i = 0; i < c->n_mods; i++) {
        if (strcmp(c->mods[i].id, id) == 0) return i;
    }
    return -1;
}

static int set_mod_count(SocConfig *c, const char *id, int count) {
    int idx = find_mod(c, id);
    if (idx < 0) return -1;
    if (count < 0) count = 0;
    if (count > 32) count = 32;
    c->mods[idx].count = count;
    return 0;
}

static int get_mod_count(const SocConfig *c, const char *id) {
    int idx = find_mod(c, id);
    return idx >= 0 ? c->mods[idx].count : 0;
}

static int is_small_core_type(const char *type) {
    return !strcmp(type, "mayn_core_small") || !strcmp(type, "small");
}

static void set_uniform_cores(SocConfig *c, int count) {
    if (count < 1) count = 1;
    if (count > 16) count = 16;
    c->n_core_groups = 1;
    strcpy(c->cores[0].type, "mayn_core");
    c->cores[0].count = count;
    c->n_cores = count;
    c->small_core_mask = 0;
}

static int finalize_core_groups(SocConfig *c) {
    int cid = 0;
    unsigned mask = 0;
    for (int g = 0; g < c->n_core_groups; g++) {
        CoreGroup *cg = &c->cores[g];
        if (strcmp(cg->type, "mayn_core") && !is_small_core_type(cg->type)) {
            fprintf(stderr, "Unknown core type '%s'\n", cg->type);
            return -1;
        }
        if (cg->count < 1) {
            fprintf(stderr, "Core group '%s' must have a positive count\n", cg->type);
            return -1;
        }
        if (cid + cg->count > 16) {
            fprintf(stderr, "At most 16 RTL cores may be configured\n");
            return -1;
        }
        if (is_small_core_type(cg->type)) strcpy(cg->type, "mayn_core_small");
        for (int j = 0; j < cg->count; j++, cid++) {
            if (is_small_core_type(cg->type)) mask |= 1u << cid;
        }
    }
    if (cid == 0) { set_uniform_cores(c, 1); return 0; }
    c->n_cores = cid;
    c->small_core_mask = mask;
    return 0;
}

static int set_core_mix(SocConfig *c, const char *spec) {
    char buf[256];
    strncpy(buf, spec, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    c->n_core_groups = 0;
    char *p = buf;
    while (p && *p && c->n_core_groups < MAX_CORE_GROUPS) {
        char *comma = strchr(p, ',');
        if (comma) *comma = '\0';
        char *eq = strchr(p, '=');
        if (!eq) { fprintf(stderr, "Core mix format: mayn_core=N,mayn_core_small=N\n"); return -1; }
        *eq = '\0';
        CoreGroup *cg = &c->cores[c->n_core_groups++];
        strncpy(cg->type, trim(p), sizeof(cg->type) - 1);
        cg->type[sizeof(cg->type) - 1] = '\0';
        cg->count = atoi(trim(eq + 1));
        p = comma ? comma + 1 : NULL;
    }
    return finalize_core_groups(c);
}

static void apply_kv_list(SocConfig *c, const char *list) {
    char buf[256];
    strncpy(buf, list, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    char *p = buf;
    while (p && *p) {
        char *comma = strchr(p, ',');
        if (comma) *comma = '\0';
        char *eq = strchr(p, '=');
        if (eq) {
            *eq = '\0';
            set_mod_count(c, p, atoi(eq + 1));
        }
        p = comma ? comma + 1 : NULL;
    }
}

static void init_config_for_board(const Catalog *cat, SocConfig *c, int board_idx, int xlen) {
    c->board_idx        = board_idx;
    c->xlen             = xlen;
    set_uniform_cores(c, 4);
    c->local_words      = 4096;
    c->shram_words      = 4096;
    c->mul_mode         = (xlen == 64) ? 2 : 1;
    c->fpu_half_clk     = 1;
    c->boot_mode        = 1;
    c->fb_bpp           = 8; /* default 8-bit RGB332 (48KB BRAM); use 16 or 24 for truecolor */
    c->emu_threads      = 1;
    c->emu_quantum      = 1024;
    c->n_mods           = cat->n_mods;
    c->next_custom_tile = 0xF00;
    for (int i = 0; i < cat->n_mods; i++) {
        c->mods[i] = cat->mods[i];
        c->mods[i].count = cat->mods[i].default_qty;
    }
    apply_kv_list(c, cat->boards[board_idx].def_mods);
}

static int add_custom_mod_fields(SocConfig *c, const char *id, const char *desc,
                                 int qty, int lut4, int dsp, int bram_kb, int tile) {
    if (c->n_mods >= MAX_MODS) return -1;
    if (tile < 0) {
        tile = c->next_custom_tile;
        c->next_custom_tile += 0x10;
    }
    int idx = find_mod(c, id);
    ModSpec *m = (idx >= 0) ? &c->mods[idx] : &c->mods[c->n_mods++];
    memset(m, 0, sizeof(*m));
    strncpy(m->id, id, sizeof(m->id) - 1);
    if (desc && desc[0]) strncpy(m->desc, desc, sizeof(m->desc) - 1);
    else snprintf(m->desc, sizeof(m->desc), "Custom module (%s)", m->id);
    m->cat          = CAT_CUSTOM;
    m->tile_base    = tile;
    m->ecp5_lut32   = lut4;
    m->ecp5_lut64   = lut4;
    m->xc7_lut32    = (int)(lut4 * 0.58 + 0.5);
    m->xc7_lut64    = (int)(lut4 * 0.58 + 0.5);
    m->ff32         = (int)(lut4 * 0.40 + 0.5);
    m->ff64         = (int)(lut4 * 0.40 + 0.5);
    m->ecp5_dsp32   = dsp;
    m->ecp5_dsp64   = dsp;
    m->xc7_dsp32    = dsp;
    m->xc7_dsp64    = dsp;
    m->ecp5_bram_kb = bram_kb;
    m->xc7_bram_kb  = bram_kb;
    m->count        = qty < 0 ? 0 : qty;
    return 0;
}

static int add_custom_mod_spec(SocConfig *c, const char *spec) {
    char buf[128];
    strncpy(buf, spec, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    char *tok[6] = {0};
    int nt = 0;
    char *p = buf;
    while (p && nt < 6) {
        tok[nt++] = p;
        char *col = strchr(p, ':');
        if (col) { *col = '\0'; p = col + 1; }
        else p = NULL;
    }
    if (nt < 5) {
        fprintf(stderr, "Custom mod format: name:qty:lut4:dsp:bram_kb[:tile_hex]\n");
        return -1;
    }
    int tile = (nt >= 6 && tok[5][0]) ? parse_int(tok[5]) : -1;
    return add_custom_mod_fields(c, tok[0], "", parse_int(tok[1]),
                                 parse_int(tok[2]), parse_int(tok[3]), parse_int(tok[4]), tile);
}

/* ---------- SoC TOML Loader & Saver ---------- */

static int load_soc_toml(const Catalog *cat, SocConfig *c, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); return -1; }

    /* Reset module counts to 0 when loading an explicit [modules] table */
    int sec = 0; /* 1=soc, 2=modules, 3=custom, 4=core, 5=emu */
    int cleared_mods = 0;
    int saw_core_table = 0;
    CoreGroup *cur_core = NULL;
    char c_id[32] = "", c_desc[64] = "";
    int  c_qty = 1, c_lut4 = 0, c_dsp = 0, c_bram = 0, c_tile = -1;
    int  has_pending_custom = 0;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        strip_comment(line);
        char *s = trim(line);
        if (!s[0]) continue;

        if (s[0] == '[') {
            if (has_pending_custom && c_id[0]) {
                add_custom_mod_fields(c, c_id, c_desc, c_qty, c_lut4, c_dsp, c_bram, c_tile);
                has_pending_custom = 0;
            }
            if (!strcmp(s, "[soc]")) sec = 1;
            else if (!strcmp(s, "[modules]")) {
                sec = 2;
                if (!cleared_mods) {
                    for (int i = 0; i < c->n_mods; i++) c->mods[i].count = 0;
                    cleared_mods = 1;
                }
            } else if (!strcmp(s, "[[custom]]")) {
                sec = 3;
                c_id[0] = c_desc[0] = '\0';
                c_qty = 1; c_lut4 = 0; c_dsp = 0; c_bram = 0; c_tile = -1;
                has_pending_custom = 1;
            } else if (!strcmp(s, "[[core]]")) {
                sec = 4;
                if (!saw_core_table) {
                    c->n_core_groups = 0;
                    saw_core_table = 1;
                }
                if (c->n_core_groups >= MAX_CORE_GROUPS) {
                    fprintf(stderr, "Too many [[core]] groups in %s\n", path);
                    fclose(f);
                    return -1;
                }
                cur_core = &c->cores[c->n_core_groups++];
                memset(cur_core, 0, sizeof(*cur_core));
                strcpy(cur_core->type, "mayn_core");
                cur_core->count = 1;
            } else if (!strcmp(s, "[emu]")) sec = 5;
            else sec = 0;
            continue;
        }

        char *k, *v;
        if (!parse_kv(s, &k, &v)) continue;

        if (sec == 1) {
            char tmp[64];
            if (!strcmp(k, "board")) {
                unquote(tmp, sizeof(tmp), v);
                int idx = find_board(cat, tmp);
                if (idx < 0) {
                    fprintf(stderr, "Unknown board '%s' in %s\n", tmp, path);
                    fclose(f);
                    return -1;
                }
                init_config_for_board(cat, c, idx, c->xlen);
            } else if (!strcmp(k, "xlen"))         c->xlen = parse_int(v);
            else if (!strcmp(k, "cores"))          set_uniform_cores(c, parse_int(v));
            else if (!strcmp(k, "lram_words"))     c->local_words = parse_int(v);
            else if (!strcmp(k, "shram_words"))    c->shram_words = parse_int(v);
            else if (!strcmp(k, "fpu_half_clk"))   c->fpu_half_clk = parse_bool(v);
            else if (!strcmp(k, "local_mul")) {
                unquote(tmp, sizeof(tmp), v);
                if (!strcmp(tmp, "none")) c->mul_mode = 0;
                else if (!strcmp(tmp, "pipe")) c->mul_mode = 2;
                else c->mul_mode = 1;
            } else if (!strcmp(k, "boot")) {
                unquote(tmp, sizeof(tmp), v);
                if (!strcmp(tmp, "uart")) c->boot_mode = 0;
                else if (!strcmp(tmp, "image")) c->boot_mode = 2;
                else c->boot_mode = 1;
            } else if (!strcmp(k, "fb_bpp")) {
                int bpp = parse_int(v);
                c->fb_bpp = (bpp == 24) ? 24 : (bpp == 16 ? 16 : 8);
            } else if (!strcmp(k, "emu_threads")) {
                int t = parse_int(v);
                c->emu_threads = (t < 0) ? 0 : t;
            } else if (!strcmp(k, "emu_quantum")) {
                int q = parse_int(v);
                c->emu_quantum = (q < 1) ? 1 : q;
            }
        } else if (sec == 2) {
            if (set_mod_count(c, k, parse_int(v)) < 0) {
                fprintf(stderr, "Warning: unknown module '%s' in %s (skipped)\n", k, path);
            }
        } else if (sec == 3) {
            if (!strcmp(k, "id"))           unquote(c_id, sizeof(c_id), v);
            else if (!strcmp(k, "desc"))    unquote(c_desc, sizeof(c_desc), v);
            else if (!strcmp(k, "qty"))     c_qty = parse_int(v);
            else if (!strcmp(k, "lut4"))    c_lut4 = parse_int(v);
            else if (!strcmp(k, "dsp"))     c_dsp = parse_int(v);
            else if (!strcmp(k, "bram_kb")) c_bram = parse_int(v);
            else if (!strcmp(k, "tile"))    c_tile = parse_int(v);
        } else if (sec == 4 && cur_core) {
            if (!strcmp(k, "type")) unquote(cur_core->type, sizeof(cur_core->type), v);
            else if (!strcmp(k, "count")) cur_core->count = parse_int(v);
        } else if (sec == 5) {
            if (!strcmp(k, "threads")) {
                int t = parse_int(v);
                c->emu_threads = (t < 0) ? 0 : t;
            } else if (!strcmp(k, "quantum")) {
                int q = parse_int(v);
                c->emu_quantum = (q < 1) ? 1 : q;
            }
        }
    }
    if (has_pending_custom && c_id[0]) {
        add_custom_mod_fields(c, c_id, c_desc, c_qty, c_lut4, c_dsp, c_bram, c_tile);
    }
    fclose(f);
    return saw_core_table ? finalize_core_groups(c) : 0;
}

static int save_soc_toml(const Catalog *cat, const SocConfig *c, const char *path) {
    const BoardSpec *b = &cat->boards[c->board_idx];
    const char *mul_str  = (c->mul_mode == 0) ? "none" : (c->mul_mode == 2 ? "pipe" : "comb");
    const char *boot_str = (c->boot_mode == 0) ? "uart" : (c->boot_mode == 2 ? "image" : "standalone");
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); return -1; }
    fprintf(f, "# MAYN SoC Configuration (generated by mayn_cfg)\n\n");
    fprintf(f, "[soc]\n");
    fprintf(f, "board        = \"%s\"\n", b->id);
    fprintf(f, "xlen         = %d\n", c->xlen);
    fprintf(f, "lram_words   = %d\n", c->local_words);
    fprintf(f, "shram_words  = %d\n", c->shram_words);
    fprintf(f, "local_mul    = \"%s\"\n", mul_str);
    fprintf(f, "fpu_half_clk = %s\n", c->fpu_half_clk ? "true" : "false");
    fprintf(f, "boot         = \"%s\"\n", boot_str);
    fprintf(f, "fb_bpp       = %d\n\n", c->fb_bpp);

    for (int i = 0; i < c->n_core_groups; i++) {
        fprintf(f, "[[core]]\n");
        fprintf(f, "type  = \"%s\"\n", c->cores[i].type);
        fprintf(f, "count = %d\n\n", c->cores[i].count);
    }

    fprintf(f, "[modules]\n");
    for (int i = 0; i < c->n_mods; i++) {
        const ModSpec *m = &c->mods[i];
        if (m->cat == CAT_CUSTOM || m->count <= 0) continue;
        fprintf(f, "%-11s = %d\n", m->id, m->count);
    }

    for (int i = 0; i < c->n_mods; i++) {
        const ModSpec *m = &c->mods[i];
        if (m->cat != CAT_CUSTOM || m->count <= 0) continue;
        fprintf(f, "\n[[custom]]\n");
        fprintf(f, "id      = \"%s\"\n", m->id);
        fprintf(f, "desc    = \"%s\"\n", m->desc);
        fprintf(f, "qty     = %d\n", m->count);
        fprintf(f, "lut4    = %d\n", m->ecp5_lut32);
        fprintf(f, "dsp     = %d\n", m->ecp5_dsp32);
        fprintf(f, "bram_kb = %d\n", m->ecp5_bram_kb);
        fprintf(f, "tile    = 0x%03X\n", m->tile_base);
    }
    if (c->emu_threads != 1 || c->emu_quantum != 1024) {
        fprintf(f, "\n[emu]\n");
        fprintf(f, "threads = %d\n", c->emu_threads);
        fprintf(f, "quantum = %d\n", c->emu_quantum);
    }
    fclose(f);
    printf("Saved %s\n", path);
    return 0;
}

/* ---------- Resource Estimation ---------- */

static UsageReport estimate_usage(const Catalog *cat, const SocConfig *c) {
    const BoardSpec *b = &cat->boards[c->board_idx];
    int ec = (b->family == FAM_ECP5);
    int is64 = (c->xlen == 64);
    int g = b->bram_gran_kb;
    int word_bytes = is64 ? 8 : 4;

    UsageReport r;
    memset(&r, 0, sizeof(r));

    int tile_lut = ec ? (is64 ? 5500 : 3400) : (is64 ? 3170 : 1800);
    int tile_ff  = ec ? (is64 ? 1006 :  804) : (is64 ? 1006 :  768);
    int tile_dsp = is64 ? 10 : 3;
    if (c->mul_mode == 0) {
        tile_dsp = 0;
        tile_lut -= ec ? (is64 ? 250 : 280) : (is64 ? 200 : 180);
    } else if (c->mul_mode == 2) {
        tile_ff += is64 ? 65 : 33;
    }

    int lram_kb  = round_bram((c->local_words * word_bytes + 1023) / 1024, g);
    int xbar_ext = (c->n_cores > 4) ? (c->n_cores - 4) * (ec ? (is64 ? 320 : 180) : (is64 ? 180 : 100)) : 0;

    int n_small = 0;
    for (int i = 0; i < c->n_cores; i++) if (c->small_core_mask & (1u << i)) n_small++;
    int small_saving = ec ? (is64 ? 990 : 564) : (is64 ? 275 : 118);
    r.core_luts = c->n_cores * tile_lut - n_small * small_saving + xbar_ext;
    r.luts     += r.core_luts;
    r.ffs      += c->n_cores * tile_ff + n_small; /* small FSM has one extra state bit */
    r.dsps     += c->n_cores * tile_dsp;
    r.bram_kb  += c->n_cores * lram_kb;

    int shram_lut = ec ? 90 : 67;
    r.rtl_luts += shram_lut;
    r.luts     += shram_lut;
    r.bram_kb  += round_bram((c->shram_words * word_bytes + 1023) / 1024, g);

    int active_tiles = 1;
    for (int i = 0; i < c->n_mods; i++) {
        const ModSpec *m = &c->mods[i];
        if (m->count <= 0) continue;
        int mlut  = ec ? (is64 ? m->ecp5_lut64 : m->ecp5_lut32) : (is64 ? m->xc7_lut64 : m->xc7_lut32);
        int mff   = is64 ? m->ff64 : m->ff32;
        int mdsp  = ec ? (is64 ? m->ecp5_dsp64 : m->ecp5_dsp32) : (is64 ? m->xc7_dsp64 : m->xc7_dsp32);
        int raw_bram = ec ? m->ecp5_bram_kb : m->xc7_bram_kb;
        if (!strcmp(m->id, "hdmi") || !strcmp(m->id, "vga")) {
            raw_bram = 48 * (c->fb_bpp / 8);
        }
        int mbram = round_bram(raw_bram, g);

        int tluts = m->count * mlut;
        r.luts    += tluts;
        r.ffs     += m->count * mff;
        r.dsps    += m->count * mdsp;
        r.bram_kb += m->count * mbram;

        if (m->cat == CAT_RTL) r.rtl_luts += tluts;
        else if (m->cat == CAT_IO) r.io_luts += tluts;
        else r.accel_luts += tluts;

        if (m->tile_base > 0) active_tiles += m->count;
    }

    if (c->fpu_half_clk && get_mod_count(c, "fpu") > 0) {
        int nf = get_mod_count(c, "fpu");
        r.rtl_luts += nf * (ec ? 10 : 8);
        r.luts     += nf * (ec ? 10 : 8);
        r.ffs      += nf * (is64 ? 176 : 112);
    }

    if (active_tiles > 8) {
        int extra_t = (active_tiles - 8) * (ec ? (is64 ? 95 : 55) : (is64 ? 55 : 32));
        r.rtl_luts += extra_t;
        r.luts     += extra_t;
    }

    int base = is64 ? b->base_mhz_64 : b->base_mhz_32;
    if (is64 && c->mul_mode != 1) base += ec ? 14 : 18;
    if (c->fpu_half_clk && get_mod_count(c, "fpu") > 0) base += ec ? 8 : 12;
    double lut_pct = (double)r.luts / (double)b->luts;
    if (lut_pct > 0.70) base = (int)(base * (1.0 - (lut_pct - 0.70) * 0.45));
    if (c->n_cores > 8) base -= (c->n_cores - 8);
    if (base < 40) base = 40;
    r.est_mhz = base;

    r.fits_safe = (r.luts * 100 <= b->luts * 80) &&
                  (r.ffs  * 100 <= b->ffs  * 90) &&
                  (r.dsps * 100 <= b->dsps * 90) &&
                  (r.bram_kb * 100 <= b->bram_kb * 90);
    r.fits_hard = (r.luts <= b->luts) &&
                  (r.ffs  <= b->ffs)  &&
                  (r.dsps <= b->dsps) &&
                  (r.bram_kb <= b->bram_kb);
    return r;
}

static void autofit_cores(const Catalog *cat, SocConfig *c) {
    int best = 0;
    for (int n = 1; n <= 16; n++) {
        set_uniform_cores(c, n);
        UsageReport r = estimate_usage(cat, c);
        if (r.fits_safe) best = n;
        else break;
    }
    set_uniform_cores(c, (best > 0) ? best : 1);
}

/* ---------- Reporting & Export ---------- */

static void print_bar(const char *label, int used, int total, const char *unit) {
    double pct = total > 0 ? (100.0 * used / total) : 0.0;
    int filled = (int)(pct / 100.0 * 28.0 + 0.5);
    if (filled < 0) filled = 0;
    if (filled > 28) filled = 28;
    const char *tag = pct > 100.0 ? "OVERFLOW!" : (pct > 80.0 ? "TIGHT" : "OK");
    printf("  %-8s [", label);
    for (int i = 0; i < 28; i++) putchar(i < filled ? '#' : '.');
    printf("] %6d / %-6d %-4s (%5.1f%%) %s\n", used, total, unit, pct, tag);
}

static void print_report(const Catalog *cat, const SocConfig *c) {
    const BoardSpec *b = &cat->boards[c->board_idx];
    UsageReport r = estimate_usage(cat, c);
    const char *lut_unit = (b->family == FAM_ECP5) ? "LUT4" : "LC";
    int ec = (b->family == FAM_ECP5);
    int is64 = (c->xlen == 64);
    int word_bytes = is64 ? 8 : 4;
    int n_small = 0;
    for (int i = 0; i < c->n_cores; i++) if (c->small_core_mask & (1u << i)) n_small++;
    int n_default = c->n_cores - n_small;
    double core_mips = r.est_mhz * 0.75;
    double small_mips = core_mips / 1.84;
    double tot_gips  = (core_mips * n_default + small_mips * n_small) / 1000.0;
    const char *mul_str  = (c->mul_mode == 0) ? "none" : (c->mul_mode == 2 ? "pipe" : "comb");
    const char *boot_str = (c->boot_mode == 0) ? "uart" : (c->boot_mode == 2 ? "image" : "standalone");

    printf("\n==============================================================================\n");
    printf("  MAYN-%d Modular SoC Configurator  |  %s\n", c->xlen, b->name);
    printf("==============================================================================\n");
    printf("  Board: %s\n\n", b->notes);
    printf("  [Cores & On-Chip RAM]\n");
    printf("    XLEN=%d-bit  Cores=%d  LRAM=%dw (%d KB/core)  SHRAM=%dw (%d KB)\n",
           c->xlen, c->n_cores, c->local_words, (c->local_words * word_bytes) / 1024,
           c->shram_words, (c->shram_words * word_bytes) / 1024);
    printf("    Core mix: mayn_core=%d  mayn_core_small=%d  small-mask=0x%X\n",
           n_default, n_small, c->small_core_mask);
    printf("    LocalMUL=%s  FPU-CDC=%s  Boot=%s  FB-Color=%d-bit\n\n",
           mul_str, c->fpu_half_clk ? "half-clk" : "sync", boot_str, c->fb_bpp);

    char tstr[32];
    if (c->emu_threads == 0) strcpy(tstr, "0 (auto)");
    else if (c->emu_threads == 1) strcpy(tstr, "1 (seq)");
    else snprintf(tstr, sizeof(tstr), "%d", c->emu_threads);
    printf("  [Emulator Settings]\n");
    printf("    Threads=%s  Quantum=%d  Bitop=%d  Eth=%s\n\n",
           tstr, c->emu_quantum, get_mod_count(c, "bitop"),
           get_mod_count(c, "eth-mac") > 0 ? "on" : "off");

    printf("  [Active Modules & Auto Tile Map]\n");
    printf("    %-11s  %-11s  %3s  %7s  %4s  %6s  %s\n",
           "Module", "Tiles", "Qty", lut_unit, "DSP", "BRAM", "Description");
    printf("    --------------------------------------------------------------------------\n");
    printf("    %-11s  0x100        %3d  %7d  %4d  %4dKB  Shared On-Chip SRAM\n",
           "shram", 1, ec ? 90 : 67, 0,
           round_bram((c->shram_words * word_bytes + 1023) / 1024, b->bram_gran_kb));
    for (int i = 0; i < c->n_mods; i++) {
        const ModSpec *m = &c->mods[i];
        if (m->count <= 0) continue;
        int mlut  = m->count * (ec ? (is64 ? m->ecp5_lut64 : m->ecp5_lut32) : (is64 ? m->xc7_lut64 : m->xc7_lut32));
        int mdsp  = m->count * (ec ? (is64 ? m->ecp5_dsp64 : m->ecp5_dsp32) : (is64 ? m->xc7_dsp64 : m->xc7_dsp32));
        int raw_bram = ec ? m->ecp5_bram_kb : m->xc7_bram_kb;
        if (!strcmp(m->id, "hdmi") || !strcmp(m->id, "vga")) {
            raw_bram = 48 * (c->fb_bpp / 8);
        }
        int mbram = m->count * round_bram(raw_bram, b->bram_gran_kb);
        char tbuf[16];
        if (m->tile_base == 0) strcpy(tbuf, "(mem/sys)");
        else if (m->count == 1) snprintf(tbuf, sizeof(tbuf), "0x%03X", m->tile_base);
        else snprintf(tbuf, sizeof(tbuf), "0x%03X..%03X", m->tile_base, m->tile_base + m->count - 1);
        printf("    %-11s  %-11s  %3d  %7d  %4d  %4dKB  %s\n",
               m->id, tbuf, m->count, mlut, mdsp, mbram, m->desc);
    }

    printf("\n  [Resource Budget]  (Cores:%d | RTL:%d | I/O:%d | Accel/Custom:%d %s)\n",
           r.core_luts, r.rtl_luts, r.io_luts, r.accel_luts, lut_unit);
    print_bar(lut_unit, r.luts,    b->luts,    lut_unit);
    print_bar("FF",     r.ffs,     b->ffs,     "FF");
    print_bar("DSP",    r.dsps,    b->dsps,    "DSP");
    print_bar("BRAM",   r.bram_kb, b->bram_kb, "KB");

    printf("\n  [Performance Estimate]\n");
    printf("    Est. Fmax: ~%d MHz  |  ~%.0f MIPS/default core  |  ~%.2f GIPS weighted aggregate (%d cores)\n",
           r.est_mhz, core_mips, tot_gips, c->n_cores);
    printf("    Status:    %s\n",
           !r.fits_hard ? "DOES NOT FIT - reduce cores, BRAM, or modules"
                        : (!r.fits_safe ? "FITS (TIGHT routing >80% LUT or >90% BRAM/DSP)"
                                        : "FITS COMFORTABLY (headroom for routing & future modules)"));
    printf("==============================================================================\n");
}

static void print_json(const Catalog *cat, const SocConfig *c) {
    const BoardSpec *b = &cat->boards[c->board_idx];
    UsageReport r = estimate_usage(cat, c);
    int n_small = 0;
    for (int i = 0; i < c->n_cores; i++) if (c->small_core_mask & (1u << i)) n_small++;
    printf("{\"board\":\"%s\",\"xlen\":%d,\"cores\":%d,\"small_cores\":%d,\"small_core_mask\":\"0x%X\","
           "\"bitops\":%d,\"has_eth\":%s,\"emu_threads\":%d,\"emu_quantum\":%d,"
           "\"luts\":%d,\"max_luts\":%d,\"ffs\":%d,\"max_ffs\":%d,"
           "\"dsps\":%d,\"max_dsps\":%d,\"bram_kb\":%d,\"max_bram_kb\":%d,"
           "\"est_mhz\":%d,\"fits_safe\":%s,\"fits_hard\":%s}\n",
           b->id, c->xlen, c->n_cores, n_small, c->small_core_mask,
           get_mod_count(c, "bitop"), get_mod_count(c, "eth-mac") > 0 ? "true" : "false",
           c->emu_threads, c->emu_quantum,
           r.luts, b->luts, r.ffs, b->ffs, r.dsps, b->dsps, r.bram_kb, b->bram_kb,
           r.est_mhz, r.fits_safe ? "true" : "false", r.fits_hard ? "true" : "false");
}

static int write_outputs(const Catalog *cat, const SocConfig *c,
                         const char *svh_path, const char *conf_path) {
    const BoardSpec *b = &cat->boards[c->board_idx];
    UsageReport r = estimate_usage(cat, c);

    FILE *f = fopen(svh_path, "w");
    if (!f) { perror(svh_path); return 1; }
    fprintf(f, "// Auto-generated by mayn_cfg for %s\n", b->name);
    fprintf(f, "// Est. usage: %d/%d %s, %d/%d DSP, %d/%d KB BRAM (~%d MHz)\n\n",
            r.luts, b->luts, (b->family == FAM_ECP5) ? "LUT4" : "LC",
            r.dsps, b->dsps, r.bram_kb, b->bram_kb, r.est_mhz);
    fprintf(f, "`define MAYN_CFG_XLEN           %d\n", c->xlen);
    fprintf(f, "`define MAYN_CFG_N_CORES        %d\n", c->n_cores);
    fprintf(f, "`define MAYN_CFG_SMALL_CORE_MASK %u\n", c->small_core_mask);
    fprintf(f, "`define MAYN_CFG_N_MBOX         %d\n", get_mod_count(c, "mbox"));
    fprintf(f, "`define MAYN_CFG_LOCAL_WORDS    %d\n", c->local_words);
    fprintf(f, "`define MAYN_CFG_SHRAM_WORDS    %d\n", c->shram_words);
    fprintf(f, "`define MAYN_CFG_HAS_DMA        1'b%d\n", get_mod_count(c, "dma") > 0 ? 1 : 0);
    fprintf(f, "`define MAYN_CFG_N_DMA          %d\n", get_mod_count(c, "dma"));
    fprintf(f, "`define MAYN_CFG_N_DIV          %d\n", get_mod_count(c, "div"));
    fprintf(f, "`define MAYN_CFG_N_FPU          %d\n", get_mod_count(c, "fpu"));
    fprintf(f, "`define MAYN_CFG_N_XALU         %d\n", get_mod_count(c, "xalu"));
    fprintf(f, "`define MAYN_CFG_N_BITOP        %d\n", get_mod_count(c, "bitop"));
    fprintf(f, "`define MAYN_CFG_N_RNG          %d\n", get_mod_count(c, "rng"));
    fprintf(f, "`define MAYN_CFG_HAS_LOCAL_MUL  1'b%d\n", c->mul_mode != 0 ? 1 : 0);
    fprintf(f, "`define MAYN_CFG_PIPE_LOCAL_MUL 1'b%d\n", c->mul_mode == 2 ? 1 : 0);
    fprintf(f, "`define MAYN_CFG_FPU_HALF_CLK   1'b%d\n", c->fpu_half_clk ? 1 : 0);
    const char *boot_hex = "";
    const char *work_hex = "";
    if (c->boot_mode == 1) {
        boot_hex = (c->xlen == 64) ? "build/boot64.hex" : "build/boot32.hex";
        work_hex = (c->xlen == 64) ? "build/worker64.hex"  : "build/worker32.hex";
    } else if (c->boot_mode == 2) {
        boot_hex = (c->xlen == 64) ? "build/image64.hex" : "build/image32.hex";
        work_hex = (c->xlen == 64) ? "build/worker64.hex"  : "build/worker32.hex";
    }
    fprintf(f, "`define MAYN_CFG_HAS_FB         1'b%d\n", (get_mod_count(c, "hdmi") > 0 || get_mod_count(c, "vga") > 0) ? 1 : 0);
    fprintf(f, "`define MAYN_CFG_FB_COLOR_BITS  %d\n", c->fb_bpp);
    fprintf(f, "`define MAYN_CFG_HAS_PS2        1'b%d\n", (get_mod_count(c, "ps2") > 0 || get_mod_count(c, "usb-hid") > 0) ? 1 : 0);
    fprintf(f, "`define MAYN_CFG_HAS_SD         1'b%d\n", get_mod_count(c, "sd-spi") > 0 ? 1 : 0);
    fprintf(f, "`define MAYN_CFG_HAS_ETH        1'b%d\n", get_mod_count(c, "eth-mac") > 0 ? 1 : 0);
    fprintf(f, "`define MAYN_CFG_BOOT_HEX       \"%s\"\n", boot_hex);
    fprintf(f, "`define MAYN_CFG_WORKER_HEX     \"%s\"\n", work_hex);
    fprintf(f, "`define MAYN_CFG_CLK_HZ         %d_000_000\n", r.est_mhz);
    fprintf(f, "\n// Peripheral & Expansion Module Counts\n");
    for (int i = 0; i < c->n_mods; i++) {
        const ModSpec *m = &c->mods[i];
        if (m->cat == CAT_RTL || m->count <= 0) continue;
        char uname[32];
        size_t j = 0;
        for (; m->id[j] && j < sizeof(uname) - 1; j++) {
            char ch = m->id[j];
            uname[j] = (ch == '-' || ch == '.') ? '_' : (char)toupper((unsigned char)ch);
        }
        uname[j] = '\0';
        fprintf(f, "`define MAYN_CFG_N_%-12s %d // tile 0x%03X\n", uname, m->count, m->tile_base);
    }
    fclose(f);

    if (conf_path && conf_path[0]) {
        FILE *cf = fopen(conf_path, "w");
        if (!cf) { perror(conf_path); return 1; }
        fprintf(cf, "# MAYN Modular SoC Configuration Manifest\n");
        fprintf(cf, "BOARD=%s\nXLEN=%d\nN_CORES=%d\nSMALL_CORE_MASK=0x%X\nLOCAL_WORDS=%d\nSHRAM_WORDS=%d\n",
                b->id, c->xlen, c->n_cores, c->small_core_mask, c->local_words, c->shram_words);
        for (int i = 0; i < c->n_core_groups; i++)
            fprintf(cf, "CORE_GROUP=%s:%d\n", c->cores[i].type, c->cores[i].count);
        for (int i = 0; i < c->n_mods; i++) {
            const ModSpec *m = &c->mods[i];
            if (m->count > 0) fprintf(cf, "MOD_%s=%d  # tile=0x%03X\n", m->id, m->count, m->tile_base);
        }
        int has_disp = get_mod_count(c, "hdmi") > 0 || get_mod_count(c, "vga") > 0;
        int has_eth  = get_mod_count(c, "eth-mac") > 0;
        fprintf(cf, "EMU_THREADS=%d\nEMU_QUANTUM=%d\n", c->emu_threads, c->emu_quantum);
        fprintf(cf, "EMU_BIN=%s\n", c->xlen == 64 ? "build/mayn_soc_emu" : "build/mayn32_soc_emu");
        fprintf(cf, "EMU_FLAGS=-n %d -m %d -s %d -b %d -D %d -F %d -A %d -K %d",
                c->n_cores, c->local_words, c->shram_words,
                get_mod_count(c, "mbox"), get_mod_count(c, "div"),
                get_mod_count(c, "fpu"), get_mod_count(c, "xalu"),
                get_mod_count(c, "bitop"));
        if (!has_eth) fprintf(cf, " -N none");
        if (c->emu_threads != 1) {
            fprintf(cf, " -j %d", c->emu_threads);
            if (c->emu_quantum != 1024) fprintf(cf, " --quantum %d", c->emu_quantum);
        }
        if (has_disp) fprintf(cf, " -G");
        fprintf(cf, "\n");
        fclose(cf);
    }
    printf("Wrote %s%s%s\n", svh_path, conf_path ? " and " : "", conf_path ? conf_path : "");
    return 0;
}

static void list_boards(const Catalog *cat) {
    printf("Available FPGA Board Presets (from catalog):\n");
    for (int i = 0; i < cat->n_boards; i++) {
        const BoardSpec *b = &cat->boards[i];
        printf("  %-15s  %-42s  %6d %-4s  %3d DSP  %3d KB BRAM\n",
               b->id, b->name, b->luts, b->family == FAM_ECP5 ? "LUT4" : "LC",
               b->dsps, b->bram_kb);
    }
}

static void list_mods(const SocConfig *c) {
    const char *cat_names[] = { "RTL (Synthesizable)", "PC I/O & Memory", "Accelerators (Planned)", "Custom" };
    for (int cat = 0; cat < 4; cat++) {
        int any = 0;
        for (int i = 0; i < c->n_mods; i++) if (c->mods[i].cat == (ModCat)cat) any = 1;
        if (!any) continue;
        printf("\n  [%s]\n", cat_names[cat]);
        for (int i = 0; i < c->n_mods; i++) {
            const ModSpec *m = &c->mods[i];
            if (m->cat != (ModCat)cat) continue;
            printf("    %-11s  qty=%-2d  tile=0x%03X  ECP5:%4d/%4d LUT4  XC7:%4d/%4d LC  DSP:%2d/%2d  BRAM:%2dKB  %s\n",
                   m->id, m->count, m->tile_base,
                   m->ecp5_lut32, m->ecp5_lut64, m->xc7_lut32, m->xc7_lut64,
                   m->ecp5_dsp32, m->ecp5_dsp64, m->ecp5_bram_kb, m->desc);
        }
    }
}

static void compare_boards(const Catalog *cat, const SocConfig *base) {
    printf("\nBoard Comparison (XLEN=%d, LRAM=%dw, SHRAM=%dw, current modules):\n",
           base->xlen, base->local_words, base->shram_words);
    printf("  %-15s  %5s  %7s  %7s  %7s  %6s  %6s\n",
           "Board", "Cores", "LUT%", "DSP%", "BRAM%", "MHz", "GIPS");
    printf("  ------------------------------------------------------------------\n");
    for (int i = 0; i < cat->n_boards; i++) {
        SocConfig tmp = *base;
        tmp.board_idx = i;
        autofit_cores(cat, &tmp);
        UsageReport r = estimate_usage(cat, &tmp);
        const BoardSpec *b = &cat->boards[i];
        double gips = r.fits_hard ? (tmp.n_cores * r.est_mhz * 0.75 / 1000.0) : 0.0;
        printf("  %-15s  %5d  %6.1f%%  %6.1f%%  %6.1f%%  %5d  %5.2f%s\n",
               b->id, r.fits_hard ? tmp.n_cores : 0,
               100.0 * r.luts / b->luts, 100.0 * r.dsps / b->dsps,
               100.0 * r.bram_kb / b->bram_kb, r.est_mhz, gips,
               r.fits_hard ? "" : " (NO FIT)");
    }
}

static int read_line(char *buf, size_t sz) {
    if (!fgets(buf, (int)sz, stdin)) return 0;
    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = '\0';
    return 1;
}

static void run_interactive(const Catalog *cat, SocConfig *c,
                            const char *svh_path, const char *conf_path) {
    char buf[128];
    for (;;) {
        print_report(cat, c);
        printf("  Commands (or type mod=qty directly, e.g. fpu=4,xalu=2):\n");
        printf("    [b] Board preset     [x] Toggle 32/64b    [c] Set cores       [e] Set core mix\n");
        printf("    [a] Autofit standard cores (resets mix)\n");
        printf("    [l] LRAM words       [s] SHRAM words      [u] Cycle MUL mode  [f] Toggle FPU CDC\n");
        printf("    [d] Cycle FB bpp     [r] Cycle boot mode  [j] Emu threads     [k] Emu quantum\n");
        printf("    [m] List all mods    [n] Add custom mod   [o] Load TOML       [v] Save TOML\n");
        printf("    [p] Compare boards   [w] Write RTL/conf   [q] Quit\n");
        printf("  > ");
        fflush(stdout);
        if (!read_line(buf, sizeof(buf))) break;
        if (!buf[0]) continue;
        if (strchr(buf, '=')) { apply_kv_list(c, buf); continue; }
        char cmd = (char)tolower((unsigned char)buf[0]);
        if (cmd == 'q') break;
        else if (cmd == 'b') {
            list_boards(cat);
            printf("  Enter board id: "); fflush(stdout);
            if (read_line(buf, sizeof(buf))) {
                int idx = find_board(cat, buf);
                if (idx >= 0) init_config_for_board(cat, c, idx, c->xlen);
                else printf("  Unknown board '%s'\n", buf);
            }
        } else if (cmd == 'x') c->xlen = (c->xlen == 32) ? 64 : 32;
        else if (cmd == 'c') {
            printf("  Cores (1..16): "); fflush(stdout);
            if (read_line(buf, sizeof(buf))) {
                int v = atoi(buf);
                if (v >= 1 && v <= 16) set_uniform_cores(c, v);
            }
        } else if (cmd == 'e') {
            printf("  Core mix (mayn_core=N,mayn_core_small=N): "); fflush(stdout);
            if (read_line(buf, sizeof(buf)) && buf[0]) set_core_mix(c, buf);
        } else if (cmd == 'a') autofit_cores(cat, c);
        else if (cmd == 'l') {
            printf("  Local RAM words per core (512..65536): "); fflush(stdout);
            if (read_line(buf, sizeof(buf))) {
                int v = atoi(buf);
                if (v >= 512 && v <= 65536) c->local_words = v;
            }
        } else if (cmd == 's') {
            printf("  Shared BRAM words (512..65535): "); fflush(stdout);
            if (read_line(buf, sizeof(buf))) {
                int v = atoi(buf);
                if (v >= 512 && v <= 65535) c->shram_words = v;
            }
        } else if (cmd == 'u') c->mul_mode = (c->mul_mode + 1) % 3;
        else if (cmd == 'f') c->fpu_half_clk = !c->fpu_half_clk;
        else if (cmd == 'd') c->fb_bpp = (c->fb_bpp == 8) ? 16 : (c->fb_bpp == 16 ? 24 : 8);
        else if (cmd == 'r') c->boot_mode = (c->boot_mode + 1) % 3;
        else if (cmd == 'j') {
            printf("  Emulator host threads (1=seq, 0=auto, N): "); fflush(stdout);
            if (read_line(buf, sizeof(buf))) {
                int v = atoi(buf);
                c->emu_threads = (v < 0) ? 0 : v;
            }
        } else if (cmd == 'k') {
            printf("  Emulator sync quantum (ticks >= 1): "); fflush(stdout);
            if (read_line(buf, sizeof(buf))) {
                int v = atoi(buf);
                if (v >= 1) c->emu_quantum = v;
            }
        } else if (cmd == 'm') {
            list_mods(c);
            printf("\n  Press Enter to continue..."); fflush(stdout);
            read_line(buf, sizeof(buf));
        } else if (cmd == 'n') {
            printf("  Custom module (name:qty:lut4:dsp:bram_kb[:tile_hex]): "); fflush(stdout);
            if (read_line(buf, sizeof(buf)) && buf[0]) add_custom_mod_spec(c, buf);
        } else if (cmd == 'o') {
            printf("  Load TOML path: "); fflush(stdout);
            if (read_line(buf, sizeof(buf)) && buf[0]) load_soc_toml(cat, c, buf);
        } else if (cmd == 'v') {
            printf("  Save TOML path (e.g. soc/my_pc.toml): "); fflush(stdout);
            if (read_line(buf, sizeof(buf)) && buf[0]) save_soc_toml(cat, c, buf);
        } else if (cmd == 'p') compare_boards(cat, c);
        else if (cmd == 'w') write_outputs(cat, c, svh_path, conf_path);
    }
}

static void usage(void) {
    printf("Usage: mayn_cfg [config.toml] [options]\n"
           "  --catalog <path>             Hardware catalog TOML (default: soc/catalog.toml)\n"
           "  --load <path.toml>           Load SoC configuration from TOML file\n"
           "  --save <path.toml>           Save resulting SoC configuration to TOML file\n"
           "  -i, --interactive            Interactive TUI configurator\n"
           "  --list-boards                List FPGA boards from catalog\n"
           "  --list-mods                  List all modules from catalog\n"
           "  --board <id>                 Board preset\n"
           "  --xlen <32|64>               Architecture width\n"
           "  --cores <1..16>              Number of MAYN cores\n"
           "  --core-mix <type=N,...>      Ordered mix of mayn_core and mayn_core_small\n"
           "  --autofit                    Maximize standard cores within resource limits\n"
           "  --lram <words>               Per-core local BRAM words\n"
           "  --sram <words>               Shared on-chip BRAM words\n"
           "  --set <mod=qty,...>          Set module counts\n"
           "  --mul <comb|pipe|none>       Per-core ALU multiplier mode\n"
           "  --fpu-half-clk / --fpu-sync  Run FPU on /2 CDC clock or sys_clk\n"
           "  --boot <uart|standalone|image>  Boot mode (UART-only, Stage-1 SD ROM, or baked OS)\n"
           "  --fb-bpp <8|16|24>           Framebuffer color depth (8=48KB, 16=96KB, 24=144KB BRAM)\n"
           "  --emu-threads <N>            Emulator host threads (1=seq, 0=auto, N)\n"
           "  --emu-quantum <ticks>        Emulator parallel sync quantum (default: 1024)\n"
           "  --custom <spec>              Add custom module (name:qty:lut4:dsp:bram_kb[:tile_hex])\n"
           "  --compare                    Compare autofit capacity across all boards\n"
           "  --json                       Print machine-readable JSON summary\n"
           "  --write                      Write rtl/mayn_soc_cfg.svh & build/mayn_soc.conf\n"
           "  --svh <path>                 Custom output path for .svh header\n"
           "  --conf <path>                Custom output path for .conf manifest\n");
}

int main(int argc, char **argv) {
    const char *cat_path  = "soc/catalog.toml";
    const char *svh_path  = "rtl/mayn_soc_cfg.svh";
    const char *conf_path = "build/mayn_soc.conf";
    const char *save_path = NULL;

    /* First pass: locate --catalog if overridden */
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--catalog") && i + 1 < argc) cat_path = argv[++i];
    }

    Catalog cat;
    if (load_catalog(&cat, cat_path) != 0) return 1;

    SocConfig cfg;
    init_config_for_board(&cat, &cfg, 0, 32);

    int interactive = 0, do_autofit = 0, do_write = 0, do_compare = 0, do_json = 0;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) { usage(); return 0; }
        else if (!strcmp(a, "--catalog") && i + 1 < argc) { i++; }
        else if (!strcmp(a, "--list-boards")) { list_boards(&cat); return 0; }
        else if (!strcmp(a, "--list-mods")) { list_mods(&cfg); return 0; }
        else if (!strcmp(a, "-i") || !strcmp(a, "--interactive")) interactive = 1;
        else if (!strcmp(a, "--autofit")) do_autofit = 1;
        else if (!strcmp(a, "--write")) do_write = 1;
        else if (!strcmp(a, "--compare")) do_compare = 1;
        else if (!strcmp(a, "--json")) do_json = 1;
        else if (!strcmp(a, "--load") && i + 1 < argc) {
            if (load_soc_toml(&cat, &cfg, argv[++i]) != 0) return 1;
        } else if (!strcmp(a, "--save") && i + 1 < argc) save_path = argv[++i];
        else if (!strcmp(a, "--board") && i + 1 < argc) {
            int idx = find_board(&cat, argv[++i]);
            if (idx < 0) { fprintf(stderr, "Unknown board: %s\n", argv[i]); return 1; }
            init_config_for_board(&cat, &cfg, idx, cfg.xlen);
        } else if (!strcmp(a, "--xlen") && i + 1 < argc) {
            int v = atoi(argv[++i]);
            if (v != 32 && v != 64) { fprintf(stderr, "xlen must be 32 or 64\n"); return 1; }
            cfg.xlen = v;
        } else if (!strcmp(a, "--cores") && i + 1 < argc) {
            set_uniform_cores(&cfg, atoi(argv[++i]));
        } else if (!strcmp(a, "--core-mix") && i + 1 < argc) {
            if (set_core_mix(&cfg, argv[++i]) != 0) return 1;
        } else if (!strcmp(a, "--lram") && i + 1 < argc) cfg.local_words = atoi(argv[++i]);
        else if (!strcmp(a, "--sram") && i + 1 < argc) cfg.shram_words = atoi(argv[++i]);
        else if (!strcmp(a, "--set") && i + 1 < argc) apply_kv_list(&cfg, argv[++i]);
        else if (!strcmp(a, "--mul") && i + 1 < argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "none")) cfg.mul_mode = 0;
            else if (!strcmp(v, "comb")) cfg.mul_mode = 1;
            else if (!strcmp(v, "pipe")) cfg.mul_mode = 2;
            else { fprintf(stderr, "Unknown mul mode: %s\n", v); return 1; }
        } else if (!strcmp(a, "--fpu-half-clk")) cfg.fpu_half_clk = 1;
        else if (!strcmp(a, "--fpu-sync")) cfg.fpu_half_clk = 0;
        else if (!strcmp(a, "--boot") && i + 1 < argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "uart")) cfg.boot_mode = 0;
            else if (!strcmp(v, "standalone")) cfg.boot_mode = 1;
            else if (!strcmp(v, "image")) cfg.boot_mode = 2;
            else { fprintf(stderr, "Unknown boot mode: %s\n", v); return 1; }
        }
        else if (!strcmp(a, "--fb-bpp") && i + 1 < argc) {
            int bpp = atoi(argv[++i]);
            if (bpp != 8 && bpp != 16 && bpp != 24) { fprintf(stderr, "fb-bpp must be 8, 16, or 24\n"); return 1; }
            cfg.fb_bpp = bpp;
        }
        else if (!strcmp(a, "--emu-threads") && i + 1 < argc) {
            int t = atoi(argv[++i]);
            cfg.emu_threads = (t < 0) ? 0 : t;
        }
        else if (!strcmp(a, "--emu-quantum") && i + 1 < argc) {
            int q = atoi(argv[++i]);
            if (q < 1) { fprintf(stderr, "emu-quantum must be >= 1\n"); return 1; }
            cfg.emu_quantum = q;
        }
        else if (!strcmp(a, "--custom") && i + 1 < argc) {
            if (add_custom_mod_spec(&cfg, argv[++i]) != 0) return 1;
        } else if (!strcmp(a, "--svh") && i + 1 < argc) svh_path = argv[++i];
        else if (!strcmp(a, "--conf") && i + 1 < argc) conf_path = argv[++i];
        else if (a[0] != '-') {
            /* Positional .toml config file */
            if (load_soc_toml(&cat, &cfg, a) != 0) return 1;
        } else {
            fprintf(stderr, "Unknown option: %s\n", a);
            usage();
            return 1;
        }
    }

    if (do_autofit) autofit_cores(&cat, &cfg);
    if (interactive) { run_interactive(&cat, &cfg, svh_path, conf_path); return 0; }

    if (do_json) print_json(&cat, &cfg);
    else if (do_compare) compare_boards(&cat, &cfg);
    else print_report(&cat, &cfg);

    if (save_path && save_soc_toml(&cat, &cfg, save_path) != 0) return 1;
    if (do_write) return write_outputs(&cat, &cfg, svh_path, conf_path);
    return 0;
}
