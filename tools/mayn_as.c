#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------- */
/* Endianness & Globals                                                       */
/* -------------------------------------------------------------------------- */

static int g_bits = 64;

static inline uint32_t bswap32_be(uint32_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return v;
#else
    return __builtin_bswap32(v);
#endif
}

static inline uint64_t bswap64_be(uint64_t v) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return v;
#else
    return __builtin_bswap64(v);
#endif
}

static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (!p) { perror("malloc"); exit(1); }
    memcpy(p, s, n);
    return p;
}

static char *xstrndup(const char *s, size_t n) {
    char *p = malloc(n + 1);
    if (!p) { perror("malloc"); exit(1); }
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static int fits_signed(int64_t v, int bits) {
    if (bits >= 64) return 1;
    int64_t min = -(int64_t)(1ULL << (bits - 1));
    int64_t max = (int64_t)((1ULL << (bits - 1)) - 1);
    return v >= min && v <= max;
}

static void fail_at(const char *file, int line, const char *msg) {
    fprintf(stderr, "mayn_as: %s:%d: %s\n", file ? file : "<input>", line, msg);
    exit(1);
}

static void fail_msg(const char *file, int line, const char *msg, const char *detail) {
    fprintf(stderr, "mayn_as: %s:%d: %s: %s\n", file ? file : "<input>", line, msg, detail);
    exit(1);
}

/* -------------------------------------------------------------------------- */
/* String / Path Helpers                                                      */
/* -------------------------------------------------------------------------- */

static const char *skip_ws(const char *s) {
    while (*s == ' ' || *s == '\t' || *s == '\r') s++;
    return s;
}

static void rtrim(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = '\0';
    }
}

static void strip_comment(char *s) {
    int in_str = 0;
    for (int i = 0; s[i]; i++) {
        if (s[i] == '"' && (i == 0 || s[i - 1] != '\\')) {
            in_str = !in_str;
        } else if (!in_str && s[i] == '/' && s[i + 1] == '/') {
            s[i] = '\0';
            break;
        }
    }
}

static int ieq_prefix(const char *s, const char *kw) {
    size_t n = strlen(kw);
    for (size_t i = 0; i < n; i++) {
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)kw[i])) return 0;
    }
    return s[n] == '\0' || isspace((unsigned char)s[n]) || s[n] == ',' || s[n] == ';';
}

static char *read_file_all(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { perror("malloc"); fclose(f); exit(1); }
    if (sz > 0 && fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        perror("fread");
        free(buf);
        fclose(f);
        exit(1);
    }
    buf[sz] = '\0';
    fclose(f);
    return buf;
}

static char *join_dir(const char *base_file, const char *inc_path) {
    if (inc_path[0] == '/') return xstrdup(inc_path);
    const char *slash = strrchr(base_file, '/');
    if (!slash) return xstrdup(inc_path);
    size_t dlen = (size_t)(slash - base_file) + 1;
    size_t ilen = strlen(inc_path);
    char *out = malloc(dlen + ilen + 1);
    if (!out) { perror("malloc"); exit(1); }
    memcpy(out, base_file, dlen);
    memcpy(out + dlen, inc_path, ilen + 1);
    return out;
}

/* -------------------------------------------------------------------------- */
/* Symbol Table (Labels & Constants)                                          */
/* -------------------------------------------------------------------------- */

typedef struct {
    char   *name;
    int64_t val;
    int     is_label;
    int     defined;
} Symbol;

static Symbol *g_syms = NULL;
static size_t  g_sym_count = 0, g_sym_cap = 0;

static Symbol *sym_find(const char *name) {
    for (size_t i = 0; i < g_sym_count; i++) {
        if (strcmp(g_syms[i].name, name) == 0) return &g_syms[i];
    }
    return NULL;
}

static void sym_set(const char *name, int64_t val, int is_label, const char *file, int line) {
    Symbol *s = sym_find(name);
    if (s) {
        if (is_label && s->defined && !s->is_label) {
            fail_msg(file, line, "label conflicts with constant", name);
        }
        s->val = val;
        s->is_label = is_label;
        s->defined = 1;
        return;
    }
    if (g_sym_count == g_sym_cap) {
        g_sym_cap = g_sym_cap ? g_sym_cap * 2 : 64;
        g_syms = realloc(g_syms, g_sym_cap * sizeof(Symbol));
        if (!g_syms) { perror("realloc"); exit(1); }
    }
    g_syms[g_sym_count].name = xstrdup(name);
    g_syms[g_sym_count].val = val;
    g_syms[g_sym_count].is_label = is_label;
    g_syms[g_sym_count].defined = 1;
    g_sym_count++;
}

static char g_scope[256] = "";

static char *resolve_label_name(const char *name) {
    if (name[0] == '.' && g_scope[0] != '\0') {
        size_t n = strlen(g_scope) + strlen(name) + 1;
        char *full = malloc(n);
        if (!full) { perror("malloc"); exit(1); }
        snprintf(full, n, "%s%s", g_scope, name);
        return full;
    }
    return xstrdup(name);
}

/* -------------------------------------------------------------------------- */
/* Macro Table                                                                */
/* -------------------------------------------------------------------------- */

typedef struct {
    char  *name;
    char **params;
    size_t param_count;
    char **lines;
    size_t line_count;
    size_t line_cap;
} Macro;

static Macro *g_macros = NULL;
static size_t g_macro_count = 0, g_macro_cap = 0;
static int    g_macro_uid = 0;

static Macro *macro_find(const char *name) {
    for (size_t i = 0; i < g_macro_count; i++) {
        if (strcmp(g_macros[i].name, name) == 0) return &g_macros[i];
    }
    return NULL;
}

static Macro *macro_create(const char *name) {
    if (g_macro_count == g_macro_cap) {
        g_macro_cap = g_macro_cap ? g_macro_cap * 2 : 32;
        g_macros = realloc(g_macros, g_macro_cap * sizeof(Macro));
        if (!g_macros) { perror("realloc"); exit(1); }
    }
    Macro *m = &g_macros[g_macro_count++];
    memset(m, 0, sizeof(*m));
    m->name = xstrdup(name);
    return m;
}

static void macro_add_line(Macro *m, const char *line) {
    if (m->line_count == m->line_cap) {
        m->line_cap = m->line_cap ? m->line_cap * 2 : 8;
        m->lines = realloc(m->lines, m->line_cap * sizeof(char *));
        if (!m->lines) { perror("realloc"); exit(1); }
    }
    m->lines[m->line_count++] = xstrdup(line);
}

static int is_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '.';
}

static char *expand_macro_line(const char *tmpl, Macro *m, char **args, size_t arg_count, int uid) {
    size_t cap = strlen(tmpl) * 2 + 64;
    size_t len = 0;
    char *out = malloc(cap);
    if (!out) { perror("malloc"); exit(1); }

    const char *p = tmpl;
    while (*p) {
        /* Unique invocation id: \@ */
        if (p[0] == '\\' && p[1] == '@') {
            char tmp[32];
            int n = snprintf(tmp, sizeof(tmp), "%d", uid);
            while (len + (size_t)n + 1 >= cap) { cap *= 2; out = realloc(out, cap); }
            memcpy(out + len, tmp, (size_t)n);
            len += (size_t)n;
            p += 2;
            continue;
        }
        /* Identifier: check macro parameter substitution */
        if (isalpha((unsigned char)*p) || *p == '_' || *p == '.') {
            const char *start = p;
            while (is_ident_char(*p)) p++;
            size_t tok_len = (size_t)(p - start);
            const char *rep = start;
            size_t rep_len = tok_len;
            for (size_t i = 0; i < m->param_count && i < arg_count; i++) {
                if (strlen(m->params[i]) == tok_len && strncmp(m->params[i], start, tok_len) == 0) {
                    rep = args[i];
                    rep_len = strlen(rep);
                    break;
                }
            }
            while (len + rep_len + 1 >= cap) { cap *= 2; out = realloc(out, cap); }
            memcpy(out + len, rep, rep_len);
            len += rep_len;
            continue;
        }
        if (len + 2 >= cap) { cap *= 2; out = realloc(out, cap); }
        out[len++] = *p++;
    }
    out[len] = '\0';
    return out;
}

/* -------------------------------------------------------------------------- */
/* Expression Parser                                                          */
/* -------------------------------------------------------------------------- */

typedef struct {
    const char *p;
    const char *file;
    int         line;
    int64_t     cur_addr;
    const char *scope;
    int         allow_undef;
    int         had_undef;
} ExprCtx;

static int64_t parse_expr_or(ExprCtx *ec);

static int64_t parse_expr_primary(ExprCtx *ec) {
    ec->p = skip_ws(ec->p);
    if (*ec->p == '(') {
        ec->p++;
        int64_t v = parse_expr_or(ec);
        ec->p = skip_ws(ec->p);
        if (*ec->p != ')') fail_at(ec->file, ec->line, "expected ')'");
        ec->p++;
        return v;
    }
    if (*ec->p == '-') {
        ec->p++;
        return -parse_expr_primary(ec);
    }
    if (*ec->p == '+') {
        ec->p++;
        return parse_expr_primary(ec);
    }
    if (*ec->p == '~') {
        ec->p++;
        return ~parse_expr_primary(ec);
    }
    if (*ec->p == '$') {
        ec->p++;
        return ec->cur_addr;
    }
    /* Character literal 'a' */
    if (*ec->p == '\'') {
        ec->p++;
        int64_t v = 0;
        if (*ec->p == '\\') {
            ec->p++;
            switch (*ec->p++) {
                case 'n': v = '\n'; break;
                case 'r': v = '\r'; break;
                case 't': v = '\t'; break;
                case '0': v = '\0'; break;
                case '\\': v = '\\'; break;
                case '\'': v = '\''; break;
                default: fail_at(ec->file, ec->line, "unknown escape in char literal");
            }
        } else {
            v = (unsigned char)*ec->p++;
        }
        if (*ec->p != '\'') fail_at(ec->file, ec->line, "expected closing quote");
        ec->p++;
        return v;
    }
    /* Hex: 0x... */
    if (ec->p[0] == '0' && (ec->p[1] == 'x' || ec->p[1] == 'X')) {
        ec->p += 2;
        if (!isxdigit((unsigned char)*ec->p)) fail_at(ec->file, ec->line, "expected hex digits");
        uint64_t v = 0;
        while (isxdigit((unsigned char)*ec->p)) {
            char c = *ec->p++;
            uint64_t d = (c >= '0' && c <= '9') ? (uint64_t)(c - '0')
                       : (c >= 'a' && c <= 'f') ? (uint64_t)(c - 'a' + 10)
                                                : (uint64_t)(c - 'A' + 10);
            v = (v << 4) | d;
        }
        return (int64_t)v;
    }
    /* Binary: b'0101 */
    if ((ec->p[0] == 'b' || ec->p[0] == 'B') && ec->p[1] == '\'') {
        ec->p += 2;
        if (*ec->p != '0' && *ec->p != '1') fail_at(ec->file, ec->line, "expected binary digits");
        uint64_t v = 0;
        while (*ec->p == '0' || *ec->p == '1') {
            v = (v << 1) | (uint64_t)(*ec->p++ - '0');
        }
        return (int64_t)v;
    }
    /* Decimal */
    if (isdigit((unsigned char)*ec->p)) {
        uint64_t v = 0;
        while (isdigit((unsigned char)*ec->p)) {
            v = v * 10 + (uint64_t)(*ec->p++ - '0');
        }
        return (int64_t)v;
    }
    /* Register names evaluate to their numeric address 0..7 in expressions */
    if (isalpha((unsigned char)ec->p[0]) && isalpha((unsigned char)ec->p[1]) && !is_ident_char(ec->p[2])) {
        char a = (char)toupper((unsigned char)ec->p[0]);
        char b = (char)toupper((unsigned char)ec->p[1]);
        int reg = -1;
        if (a == 'I' && b == 'P') reg = 0;
        else if (a == 'R' && b == 'P') reg = 1;
        else if (a == 'S' && b == 'P') reg = 2;
        else if (a == 'F' && b == 'P') reg = 3;
        else if (a == 'R' && b == 'A') reg = 4;
        else if (a == 'R' && b == 'B') reg = 5;
        else if (a == 'R' && b == 'C') reg = 6;
        else if (a == 'S' && b == 'W') reg = 7;
        if (reg >= 0) {
            ec->p += 2;
            return reg;
        }
    }
    /* Identifier (label or constant) */
    if (isalpha((unsigned char)*ec->p) || *ec->p == '_' || *ec->p == '.') {
        const char *start = ec->p;
        while (is_ident_char(*ec->p)) ec->p++;
        char *raw = xstrndup(start, (size_t)(ec->p - start));
        char *full = NULL;
        if (raw[0] == '.' && ec->scope && ec->scope[0] != '\0') {
            size_t n = strlen(ec->scope) + strlen(raw) + 1;
            full = malloc(n);
            snprintf(full, n, "%s%s", ec->scope, raw);
        } else {
            full = xstrdup(raw);
        }
        Symbol *s = sym_find(full);
        if (!s && full != raw) s = sym_find(raw);
        if (!s) {
            if (ec->allow_undef) {
                ec->had_undef = 1;
                free(raw);
                free(full);
                return 0;
            }
            fail_msg(ec->file, ec->line, "undefined symbol", full);
        }
        int64_t val = s->val;
        free(raw);
        free(full);
        return val;
    }

    fail_at(ec->file, ec->line, "unexpected token in expression");
    return 0;
}

static int64_t parse_expr_mul(ExprCtx *ec) {
    int64_t v = parse_expr_primary(ec);
    for (;;) {
        ec->p = skip_ws(ec->p);
        if (*ec->p == '*') { ec->p++; v *= parse_expr_primary(ec); }
        else if (*ec->p == '/') {
            ec->p++;
            int64_t r = parse_expr_primary(ec);
            if (r == 0) { if (ec->allow_undef) return 0; fail_at(ec->file, ec->line, "division by zero"); }
            v /= r;
        } else if (*ec->p == '%') {
            ec->p++;
            int64_t r = parse_expr_primary(ec);
            if (r == 0) { if (ec->allow_undef) return 0; fail_at(ec->file, ec->line, "modulo by zero"); }
            v %= r;
        } else break;
    }
    return v;
}

static int64_t parse_expr_add(ExprCtx *ec) {
    int64_t v = parse_expr_mul(ec);
    for (;;) {
        ec->p = skip_ws(ec->p);
        if (*ec->p == '+' && ec->p[1] != '>') { ec->p++; v += parse_expr_mul(ec); }
        else if (*ec->p == '-' && ec->p[1] != '>') { ec->p++; v -= parse_expr_mul(ec); }
        else break;
    }
    return v;
}

static int64_t parse_expr_shift(ExprCtx *ec) {
    int64_t v = parse_expr_add(ec);
    for (;;) {
        ec->p = skip_ws(ec->p);
        if (ec->p[0] == '<' && ec->p[1] == '<') { ec->p += 2; v = (int64_t)((uint64_t)v << (parse_expr_add(ec) & 63)); }
        else if (ec->p[0] == '>' && ec->p[1] == '>') { ec->p += 2; v = (int64_t)((uint64_t)v >> (parse_expr_add(ec) & 63)); }
        else break;
    }
    return v;
}

static int64_t parse_expr_and(ExprCtx *ec) {
    int64_t v = parse_expr_shift(ec);
    for (;;) {
        ec->p = skip_ws(ec->p);
        if (*ec->p == '&') { ec->p++; v &= parse_expr_shift(ec); }
        else break;
    }
    return v;
}

static int64_t parse_expr_xor(ExprCtx *ec) {
    int64_t v = parse_expr_and(ec);
    for (;;) {
        ec->p = skip_ws(ec->p);
        if (*ec->p == '^') { ec->p++; v ^= parse_expr_and(ec); }
        else break;
    }
    return v;
}

static int64_t parse_expr_or(ExprCtx *ec) {
    int64_t v = parse_expr_xor(ec);
    for (;;) {
        ec->p = skip_ws(ec->p);
        if (*ec->p == '|') { ec->p++; v |= parse_expr_xor(ec); }
        else break;
    }
    return v;
}

static int64_t eval_expr(const char *s, const char *file, int line, int64_t cur_addr,
                         const char *scope, int allow_undef, int *had_undef) {
    ExprCtx ec = { s, file, line, cur_addr, scope, allow_undef, 0 };
    int64_t v = parse_expr_or(&ec);
    ec.p = skip_ws(ec.p);
    if (*ec.p != '\0') {
        fail_msg(file, line, "trailing characters in expression", ec.p);
    }
    if (had_undef) *had_undef = ec.had_undef;
    return v;
}

/* -------------------------------------------------------------------------- */
/* Intermediate Representation (IR)                                           */
/* -------------------------------------------------------------------------- */

typedef enum {
    IR_ORG,
    IR_LABEL,
    IR_WORD,
    IR_SPACE,
    IR_INSTR
} ir_kind_t;

typedef struct {
    ir_kind_t kind;
    char     *file;
    int       line;
    char     *scope;
    int64_t   addr;       /* assigned during relaxation */
    /* For IR_LABEL */
    char     *label;
    /* For IR_WORD, IR_ORG, IR_SPACE */
    char     *expr;
    int64_t   val;
    /* For IR_INSTR */
    uint8_t   lit;
    uint8_t   drs;
    uint8_t   srs;
    int       auto_size;  /* 1 for ~> / <~ */
    int       swi;        /* 1 = 1-word, 0 = 2-word */
    char     *dst_expr;
    char     *src_expr;
    int64_t   dst_val;
    int64_t   src_val;
} IRItem;

static IRItem *g_ir = NULL;
static size_t  g_ir_count = 0, g_ir_cap = 0;

static IRItem *ir_push(ir_kind_t kind, const char *file, int line) {
    if (g_ir_count == g_ir_cap) {
        g_ir_cap = g_ir_cap ? g_ir_cap * 2 : 256;
        g_ir = realloc(g_ir, g_ir_cap * sizeof(IRItem));
        if (!g_ir) { perror("realloc"); exit(1); }
    }
    IRItem *it = &g_ir[g_ir_count++];
    memset(it, 0, sizeof(*it));
    it->kind = kind;
    it->file = xstrdup(file);
    it->line = line;
    it->scope = xstrdup(g_scope);
    return it;
}

static int parse_reg_prefix(const char *s, int *reg_out, const char **after) {
    s = skip_ws(s);
    if (!isalpha((unsigned char)s[0]) || !isalpha((unsigned char)s[1])) return 0;
    if (is_ident_char(s[2])) return 0;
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
    *reg_out = reg;
    *after = s + 2;
    return 1;
}

static void parse_operand_str(const char *raw, const char *file, int line, uint8_t *rel_out, char **expr_out) {
    const char *s = skip_ws(raw);
    int reg = -1;
    const char *after = NULL;
    if (parse_reg_prefix(s, &reg, &after)) {
        const char *t = skip_ws(after);
        if (*t == '\0') {
            *rel_out = 0;
            char buf[8];
            snprintf(buf, sizeof(buf), "%d", reg);
            *expr_out = xstrdup(buf);
            return;
        }
        if (*t == '+' || *t == '-') {
            if (reg == 7) fail_at(file, line, "invalid selector: SW cannot be used as base register");
            *rel_out = (uint8_t)((~reg) & 7);
            if (*t == '+') {
                *expr_out = xstrdup(skip_ws(t + 1));
            } else {
                size_t n = strlen(t + 1) + 5;
                char *buf = malloc(n);
                snprintf(buf, n, "-(%s)", skip_ws(t + 1));
                *expr_out = buf;
            }
            return;
        }
    }
    *rel_out = 0;
    *expr_out = xstrdup(s);
}

/* -------------------------------------------------------------------------- */
/* Preprocessing & Statement Parsing                                          */
/* -------------------------------------------------------------------------- */

static int find_arrow(const char *s, int *out_dir, int *out_swi, int *out_auto) {
    /* dir: 1 = forward (-> => ~>), -1 = backward (<- <= <~) */
    int paren = 0;
    for (int i = 0; s[i] && s[i + 1]; i++) {
        if (s[i] == '(') paren++;
        else if (s[i] == ')') paren--;
        if (paren != 0) continue;
        if (s[i] == '-' && s[i + 1] == '>') { *out_dir = 1; *out_swi = 1; *out_auto = 0; return i; }
        if (s[i] == '=' && s[i + 1] == '>') { *out_dir = 1; *out_swi = 0; *out_auto = 0; return i; }
        if (s[i] == '~' && s[i + 1] == '>') { *out_dir = 1; *out_swi = 1; *out_auto = 1; return i; }
        if (s[i] == '<' && s[i + 1] == '-') { *out_dir = -1; *out_swi = 1; *out_auto = 0; return i; }
        if (s[i] == '<' && s[i + 1] == '=') { *out_dir = -1; *out_swi = 0; *out_auto = 0; return i; }
        if (s[i] == '<' && s[i + 1] == '~') { *out_dir = -1; *out_swi = 1; *out_auto = 1; return i; }
    }
    return -1;
}

static void process_source(const char *src, const char *file, int base_line, int depth);

static void process_statement(char *stmt, const char *file, int line, int depth) {
    char *s = (char *)skip_ws(stmt);
    rtrim(s);
    if (*s == '\0') return;

    /* Label definition: name: [rest] */
    if (isalpha((unsigned char)*s) || *s == '_' || *s == '.') {
        char *p = s;
        while (is_ident_char(*p)) p++;
        if (*p == ':') {
            char *raw = xstrndup(s, (size_t)(p - s));
            if (raw[0] != '.') {
                strncpy(g_scope, raw, sizeof(g_scope) - 1);
                g_scope[sizeof(g_scope) - 1] = '\0';
            }
            char *full = resolve_label_name(raw);
            IRItem *it = ir_push(IR_LABEL, file, line);
            it->label = full;
            free(raw);
            s = (char *)skip_ws(p + 1);
            if (*s == '\0') return;
        }
    }

    /* Directives */
    if (*s == '.') {
        if (ieq_prefix(s, ".org")) {
            IRItem *it = ir_push(IR_ORG, file, line);
            it->expr = xstrdup(skip_ws(s + 4));
            return;
        }
        if (ieq_prefix(s, ".space")) {
            IRItem *it = ir_push(IR_SPACE, file, line);
            it->expr = xstrdup(skip_ws(s + 6));
            return;
        }
        if (ieq_prefix(s, ".const") || ieq_prefix(s, ".equ")) {
            char *p = (char *)skip_ws(s + (ieq_prefix(s, ".const") ? 6 : 4));
            char *ns = p;
            while (is_ident_char(*p)) p++;
            if (p == ns) fail_at(file, line, "expected constant name");
            char *name = xstrndup(ns, (size_t)(p - ns));
            char *expr = (char *)skip_ws(p);
            if (*expr == '=') expr = (char *)skip_ws(expr + 1);
            int64_t val = eval_expr(expr, file, line, 0, g_scope, 0, NULL);
            sym_set(name, val, 0, file, line);
            free(name);
            return;
        }
        if (ieq_prefix(s, ".word") || ieq_prefix(s, ".data")) {
            char *p = (char *)skip_ws(s + 5);
            while (*p) {
                char *start = p;
                int paren = 0;
                while (*p && (*p != ',' || paren != 0)) {
                    if (*p == '(') paren++;
                    else if (*p == ')') paren--;
                    p++;
                }
                char *part = xstrndup(start, (size_t)(p - start));
                rtrim(part);
                IRItem *it = ir_push(IR_WORD, file, line);
                it->expr = part;
                if (*p == ',') p++;
                p = (char *)skip_ws(p);
            }
            return;
        }
        if (ieq_prefix(s, ".str")) {
            char *p = (char *)skip_ws(s + 4);
            if (*p != '"') fail_at(file, line, "expected '\"' after .str");
            p++;
            while (*p && *p != '"') {
                unsigned char ch;
                if (*p == '\\') {
                    p++;
                    switch (*p++) {
                        case 'n': ch = '\n'; break;
                        case 'r': ch = '\r'; break;
                        case 't': ch = '\t'; break;
                        case '0': ch = '\0'; break;
                        case '\\': ch = '\\'; break;
                        case '"': ch = '"'; break;
                        default: fail_at(file, line, "unknown escape in .str"); ch = 0;
                    }
                } else {
                    ch = (unsigned char)*p++;
                }
                IRItem *it = ir_push(IR_WORD, file, line);
                char buf[8];
                snprintf(buf, sizeof(buf), "%u", (unsigned)ch);
                it->expr = xstrdup(buf);
            }
            if (*p != '"') fail_at(file, line, "unterminated string literal");
            return;
        }
        if (ieq_prefix(s, ".include")) {
            if (depth > 32) fail_at(file, line, "include recursion limit exceeded");
            char *p = (char *)skip_ws(s + 8);
            if (*p != '"') fail_at(file, line, "expected '\"' after .include");
            p++;
            char *end = strchr(p, '"');
            if (!end) fail_at(file, line, "unterminated .include path");
            char *rel = xstrndup(p, (size_t)(end - p));
            char *full = join_dir(file, rel);
            char *content = read_file_all(full);
            if (!content) {
                content = read_file_all(rel);
                if (!content) fail_msg(file, line, "cannot open include file", rel);
                free(full);
                full = xstrdup(rel);
            }
            free(rel);
            process_source(content, full, 1, depth + 1);
            free(content);
            free(full);
            return;
        }
    }

    /* Check macro invocation */
    if (isalpha((unsigned char)*s) || *s == '_') {
        char *p = s;
        while (is_ident_char(*p)) p++;
        char *name = xstrndup(s, (size_t)(p - s));
        Macro *m = macro_find(name);
        free(name);
        if (m) {
            if (depth > 64) fail_at(file, line, "macro recursion limit exceeded");
            char *args_str = (char *)skip_ws(p);
            char **args = NULL;
            size_t arg_count = 0;
            if (*args_str) {
                char *ap = args_str;
                while (*ap) {
                    char *start = ap;
                    int paren = 0;
                    while (*ap && (*ap != ',' || paren != 0)) {
                        if (*ap == '(') paren++;
                        else if (*ap == ')') paren--;
                        ap++;
                    }
                    char *arg = xstrndup(start, (size_t)(ap - start));
                    rtrim(arg);
                    args = realloc(args, (arg_count + 1) * sizeof(char *));
                    args[arg_count++] = (char *)xstrdup(skip_ws(arg));
                    free(arg);
                    if (*ap == ',') ap++;
                    ap = (char *)skip_ws(ap);
                }
            }
            if (arg_count != m->param_count) {
                fail_msg(file, line, "macro argument count mismatch", m->name);
            }
            int uid = ++g_macro_uid;
            for (size_t i = 0; i < m->line_count; i++) {
                char *exp = expand_macro_line(m->lines[i], m, args, arg_count, uid);
                process_statement(exp, file, line, depth + 1);
                free(exp);
            }
            for (size_t i = 0; i < arg_count; i++) free(args[i]);
            free(args);
            return;
        }
    }

    /* Instruction or raw word */
    int dir = 0, swi = 0, auto_size = 0;
    int pos = find_arrow(s, &dir, &swi, &auto_size);
    if (pos < 0) {
        IRItem *it = ir_push(IR_WORD, file, line);
        it->expr = xstrdup(s);
        return;
    }

    char *left = xstrndup(s, (size_t)pos);
    rtrim(left);
    char *right = xstrdup(skip_ws(s + pos + 2));
    rtrim(right);

    uint8_t lit = 0;
    char *src_raw = NULL, *dst_raw = NULL;

    if (dir == 1) {
        char *lp = (char *)skip_ws(left);
        if (*lp == '#') { lit = 1; lp++; }
        else if (*lp == '@') { lit = 0; lp++; }
        src_raw = lp;
        dst_raw = right;
    } else {
        char *rp = (char *)skip_ws(right);
        if (*rp == '#') { lit = 1; rp++; }
        else if (*rp == '@') { lit = 0; rp++; }
        dst_raw = left;
        src_raw = rp;
    }

    IRItem *it = ir_push(IR_INSTR, file, line);
    it->lit = lit;
    it->auto_size = auto_size;
    it->swi = swi;
    parse_operand_str(src_raw, file, line, &it->srs, &it->src_expr);
    parse_operand_str(dst_raw, file, line, &it->drs, &it->dst_expr);
    free(left);
    free(right);
}

static void process_source(const char *src, const char *file, int base_line, int depth) {
    char *buf = xstrdup(src);
    char *p = buf;
    int line = base_line;
    Macro *cur_macro = NULL;

    while (*p) {
        char *eol = strchr(p, '\n');
        if (eol) *eol = '\0';
        strip_comment(p);
        char *s = (char *)skip_ws(p);
        rtrim(s);

        if (cur_macro) {
            if (ieq_prefix(s, ".endm")) {
                cur_macro = NULL;
            } else if (*s != '\0') {
                macro_add_line(cur_macro, s);
            }
        } else if (ieq_prefix(s, ".macro")) {
            char *mp = (char *)skip_ws(s + 6);
            char *ns = mp;
            while (is_ident_char(*mp)) mp++;
            if (mp == ns) fail_at(file, line, "expected macro name");
            char *name = xstrndup(ns, (size_t)(mp - ns));
            cur_macro = macro_create(name);
            free(name);
            mp = (char *)skip_ws(mp);
            while (*mp) {
                char *ps = mp;
                while (is_ident_char(*mp)) mp++;
                if (mp > ps) {
                    cur_macro->params = realloc(cur_macro->params, (cur_macro->param_count + 1) * sizeof(char *));
                    cur_macro->params[cur_macro->param_count++] = xstrndup(ps, (size_t)(mp - ps));
                }
                mp = (char *)skip_ws(mp);
                if (*mp == ',') mp = (char *)skip_ws(mp + 1);
                else if (*mp) fail_at(file, line, "expected ',' in macro parameter list");
            }
        } else {
            /* Split on ';' outside quotes */
            char *sp = s;
            while (*sp) {
                char *start = sp;
                int in_str = 0;
                while (*sp && (*sp != ';' || in_str)) {
                    if (*sp == '"' && (sp == start || sp[-1] != '\\')) in_str = !in_str;
                    sp++;
                }
                char saved = *sp;
                *sp = '\0';
                process_statement(start, file, line, depth);
                if (saved == ';') sp++;
            }
        }

        if (!eol) break;
        p = eol + 1;
        line++;
    }

    if (cur_macro) fail_at(file, line, "unterminated .macro (missing .endm)");
    free(buf);
}

/* -------------------------------------------------------------------------- */
/* Relaxation & Code Emission                                                 */
/* -------------------------------------------------------------------------- */

static void emit_cell(FILE *out, uint64_t cell) {
    if (g_bits == 32) {
        uint32_t be = bswap32_be((uint32_t)cell);
        if (fwrite(&be, sizeof(uint32_t), 1, out) != 1) { perror("fwrite"); exit(1); }
    } else {
        uint64_t be = bswap64_be(cell);
        if (fwrite(&be, sizeof(uint64_t), 1, out) != 1) { perror("fwrite"); exit(1); }
    }
}

static void relax(void) {
    int dst_bits = (g_bits == 32) ? 12 : 24;
    int src_bits = (g_bits == 32) ? 12 : 32;

    for (int iter = 0; iter < 64; iter++) {
        int changed = 0;
        int64_t addr = 0;

        for (size_t i = 0; i < g_ir_count; i++) {
            IRItem *it = &g_ir[i];
            it->addr = addr;

            switch (it->kind) {
                case IR_LABEL: {
                    Symbol *s = sym_find(it->label);
                    if (!s || s->val != addr) {
                        sym_set(it->label, addr, 1, it->file, it->line);
                        changed = 1;
                    }
                    break;
                }
                case IR_ORG: {
                    int64_t target = eval_expr(it->expr, it->file, it->line, addr, it->scope, 0, NULL);
                    if (target < addr) fail_at(it->file, it->line, ".org cannot move backward");
                    it->val = target;
                    addr = target;
                    break;
                }
                case IR_SPACE: {
                    int64_t n = eval_expr(it->expr, it->file, it->line, addr, it->scope, 0, NULL);
                    if (n < 0) fail_at(it->file, it->line, ".space size must be non-negative");
                    it->val = n;
                    addr += n;
                    break;
                }
                case IR_WORD:
                    addr += 1;
                    break;
                case IR_INSTR: {
                    if (it->auto_size && it->swi) {
                        int ud = 0, us = 0;
                        int64_t dv = eval_expr(it->dst_expr, it->file, it->line, addr, it->scope, 1, &ud);
                        int64_t sv = eval_expr(it->src_expr, it->file, it->line, addr, it->scope, 1, &us);
                        if (!ud && !us && (!fits_signed(dv, dst_bits) || !fits_signed(sv, src_bits))) {
                            it->swi = 0;
                            changed = 1;
                        }
                    }
                    addr += it->swi ? 1 : 2;
                    break;
                }
            }
        }
        if (!changed) break;
    }

    /* Final resolution pass (no undefined symbols allowed) */
    for (size_t i = 0; i < g_ir_count; i++) {
        IRItem *it = &g_ir[i];
        if (it->kind == IR_WORD) {
            it->val = eval_expr(it->expr, it->file, it->line, it->addr, it->scope, 0, NULL);
        } else if (it->kind == IR_INSTR) {
            it->dst_val = eval_expr(it->dst_expr, it->file, it->line, it->addr, it->scope, 0, NULL);
            it->src_val = eval_expr(it->src_expr, it->file, it->line, it->addr, it->scope, 0, NULL);
            if (it->swi) {
                if (!fits_signed(it->dst_val, dst_bits)) {
                    fail_at(it->file, it->line, "destination operand overflows single-word instruction (use => / <= or ~> / <~)");
                }
                if (!fits_signed(it->src_val, src_bits)) {
                    fail_at(it->file, it->line, "source operand overflows single-word instruction (use => / <= or ~> / <~)");
                }
            }
        }
    }
}

static void emit_all(FILE *out) {
    int64_t addr = 0;
    for (size_t i = 0; i < g_ir_count; i++) {
        IRItem *it = &g_ir[i];
        switch (it->kind) {
            case IR_LABEL:
                break;
            case IR_ORG:
                while (addr < it->val) { emit_cell(out, 0); addr++; }
                break;
            case IR_SPACE:
                for (int64_t k = 0; k < it->val; k++) { emit_cell(out, 0); addr++; }
                break;
            case IR_WORD:
                emit_cell(out, (uint64_t)it->val);
                addr++;
                break;
            case IR_INSTR:
                if (g_bits == 32) {
                    uint32_t hdr = ((uint32_t)(it->swi & 1) << 31) |
                                   ((uint32_t)(it->drs & 7) << 28) |
                                   ((uint32_t)(it->srs & 7) << 25) |
                                   ((uint32_t)(it->lit & 1) << 24);
                    if (it->swi) {
                        uint32_t w = hdr | (((uint32_t)it->dst_val & 0xFFFU) << 12) | ((uint32_t)it->src_val & 0xFFFU);
                        emit_cell(out, w);
                        addr += 1;
                    } else {
                        emit_cell(out, hdr | ((uint32_t)it->dst_val & 0xFFFFFFU));
                        emit_cell(out, (uint32_t)it->src_val);
                        addr += 2;
                    }
                } else {
                    uint64_t hdr = ((uint64_t)(it->swi & 1) << 63) |
                                   ((uint64_t)(it->drs & 7) << 60) |
                                   ((uint64_t)(it->srs & 7) << 57) |
                                   ((uint64_t)(it->lit & 1) << 56);
                    if (it->swi) {
                        uint64_t w = hdr | (((uint64_t)it->dst_val & 0xFFFFFFULL) << 32) | ((uint64_t)it->src_val & 0xFFFFFFFFULL);
                        emit_cell(out, w);
                        addr += 1;
                    } else {
                        emit_cell(out, hdr | ((uint64_t)it->dst_val & 0x00FFFFFFFFFFFFFFULL));
                        emit_cell(out, (uint64_t)it->src_val);
                        addr += 2;
                    }
                }
                break;
        }
    }
}

static void emit_symtab(const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) { perror("fopen"); exit(1); }
    for (size_t i = 0; i < g_sym_count; i++) {
        if (g_syms[i].is_label) {
            fprintf(f, "0x%016llx %s\n", (unsigned long long)g_syms[i].val, g_syms[i].name);
        }
    }
    fclose(f);
}

int main(int argc, char **argv) {
    const char *in_path = NULL;
    const char *out_path = "a.out";
    const char *sym_path = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-32") == 0) {
            g_bits = 32;
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            sym_path = argv[++i];
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "Usage: %s [-32] [-o out.bin] [-s out.sym] <input.masm>\n", argv[0]);
            return 1;
        } else {
            in_path = argv[i];
        }
    }

    if (!in_path) {
        fprintf(stderr, "Usage: %s [-32] [-o out.bin] [-s out.sym] <input.masm>\n", argv[0]);
        return 1;
    }

    char *src = read_file_all(in_path);
    if (!src) fail_msg(in_path, 0, "cannot open input file", in_path);

    process_source(src, in_path, 1, 0);
    free(src);

    relax();

    FILE *fout = fopen(out_path, "wb");
    if (!fout) { perror("fopen"); return 1; }
    emit_all(fout);
    fclose(fout);

    if (sym_path) emit_symtab(sym_path);
    return 0;
}
