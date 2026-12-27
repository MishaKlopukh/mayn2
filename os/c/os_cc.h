/*
 * os/os_cc.h — On-Chip Native C-Subset JIT Compiler for MAYN-C-OS
 *
 * Compiles C source files from RAMFS directly into native MAYN64 or MAYN32
 * machine code in g_jit[] and executes them natively on the CPU via call_addr()!
 *
 * Supported on-chip C:
 *   - Optional `int main() { ... }` wrapper
 *   - Local variables: `int x;` / `int x = expr;`
 *   - Assignments: `x = expr;`
 *   - Expressions: + - * & | ^ << >> == != < <= > >= unary - ! (expr)
 *   - Control flow: if (...) { ... } [else { ... }], while (...) { ... }, return expr;
 *   - Built-ins: putc(c), cycles(), peek(a), poke(a, v)
 */

#ifndef OS_CC_H
#define OS_CC_H

#define JIT_CAP 1024
#define MEXE_MAGIC 0x4D584531 /* "MXE1" */
#define MEXE_VERSION 1
#define MEXE_MAX_REQ 4
#define MEXE_REQ_WORDS 7
#define MEXE_HEADER_WORDS (6 + MEXE_MAX_REQ * MEXE_REQ_WORDS)
int  g_jit[JIT_CAP];
int *g_jit_out = 0;
int  g_jit_cap = JIT_CAP;
int  g_jit_len = 0;
int  g_jit_is64 = 0;
int  g_jit_err = 0;
int  g_exe_req_count = 0;
int  g_exe_req[28];

/* Register IDs & relative selectors */
#define CC_IP 0
#define CC_RP 1
#define CC_SP 2
#define CC_FP 3
#define CC_RA 4
#define CC_RB 5
#define CC_RC 6
#define CC_SW 7

#define CC_REL_SP 5  /* (~2)&7 */
#define CC_REL_FP 4  /* (~3)&7 */
#define CC_REL_RA 3  /* (~4)&7 */
#define CC_REL_RB 2  /* (~5)&7 */

static void jit_w(int w) {
    if (g_jit_len < g_jit_cap) g_jit_out[g_jit_len++] = w;
    else g_jit_err = 1;
}

static void jit_swi1(int drs, int srs, int lit, int dst, int src) {
    int one = 1;
    if (g_jit_is64) {
        int m24 = (1 << 24) - 1;
        int m32 = ((one << 31) << 1) - 1;
        int w = (one << 63) | (drs << 60) | (srs << 57) | (lit << 56) |
                ((dst & m24) << 32) | (src & m32);
        jit_w(w);
    } else {
        int w = (one << 31) | (drs << 28) | (srs << 25) | (lit << 24) |
                ((dst & 4095) << 12) | (src & 4095);
        jit_w(w);
    }
}

static int jit_swi0(int drs, int srs, int lit, int dst, int src) {
    int one = 1;
    if (g_jit_is64) {
        int m56 = (one << 56) - 1;
        int w = (drs << 60) | (srs << 57) | (lit << 56) | (dst & m56);
        jit_w(w);
    } else {
        int m24 = (1 << 24) - 1;
        int w = (drs << 28) | (srs << 25) | (lit << 24) | (dst & m24);
        jit_w(w);
    }
    int slot = g_jit_len;
    jit_w(src);
    return slot; /* index of literal word for backpatching */
}

static void jit_push_ra(void) {
    jit_swi1(0, CC_REL_SP, 0, CC_SP, -1);     /* SP-1 -> SP */
    jit_swi1(CC_REL_SP, 0, 1, 0, CC_RA);      /* #RA  -> SP+0 */
}

static void jit_pop_reg(int r) {
    jit_swi1(0, CC_REL_SP, 1, r, 0);          /* #SP+0 -> r */
    jit_swi1(0, CC_REL_SP, 0, CC_SP, 1);      /* SP+1  -> SP */
}

static void jit_imm_ra(int v) {
    if (v >= -2048 && v <= 2047) jit_swi1(0, 0, 0, CC_RA, v);
    else                         jit_swi0(0, 0, 0, CC_RA, v);
}

/* --- On-Chip Lexer --- */
enum OcTok {
    OT_EOF = 0, OT_ID, OT_NUM,
    OT_INT, OT_IF, OT_ELSE, OT_WHILE, OT_RET,
    OT_LP, OT_RP, OT_LB, OT_RB, OT_SEMI, OT_COMMA,
    OT_PLUS, OT_MINUS, OT_STAR, OT_AMP, OT_PIPE, OT_CARET, OT_BANG,
    OT_EQ, OT_NE, OT_LT, OT_LE, OT_GT, OT_GE, OT_SHL, OT_SHR, OT_ASGN
};

const char *oc_src;
int  oc_pos;
int  oc_tok;
int  oc_num;
char oc_id[32];

static int oc_is_alpha(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static int oc_is_alnum(int c) {
    return oc_is_alpha(c) || (c >= '0' && c <= '9');
}

static void oc_next(void) {
    while (oc_src[oc_pos] == ' ' || oc_src[oc_pos] == '\t' ||
           oc_src[oc_pos] == '\n' || oc_src[oc_pos] == '\r') oc_pos++;
    int c = oc_src[oc_pos];
    if (c == 0) { oc_tok = OT_EOF; return; }
    int n = oc_src[oc_pos + 1];

    if (oc_is_alpha(c)) {
        int k = 0;
        while (oc_is_alnum(oc_src[oc_pos])) {
            if (k < 31) oc_id[k++] = oc_src[oc_pos];
            oc_pos++;
        }
        oc_id[k] = 0;
        if (streq(oc_id, "int"))         oc_tok = OT_INT;
        else if (streq(oc_id, "if"))     oc_tok = OT_IF;
        else if (streq(oc_id, "else"))   oc_tok = OT_ELSE;
        else if (streq(oc_id, "while"))  oc_tok = OT_WHILE;
        else if (streq(oc_id, "return")) oc_tok = OT_RET;
        else                             oc_tok = OT_ID;
        return;
    }
    if (c >= '0' && c <= '9') {
        int v = 0;
        while (oc_src[oc_pos] >= '0' && oc_src[oc_pos] <= '9') {
            v = v * 10 + (oc_src[oc_pos] - '0');
            oc_pos++;
        }
        oc_num = v;
        oc_tok = OT_NUM;
        return;
    }
    if (c == '=' && n == '=') { oc_pos += 2; oc_tok = OT_EQ; return; }
    if (c == '!' && n == '=') { oc_pos += 2; oc_tok = OT_NE; return; }
    if (c == '<' && n == '=') { oc_pos += 2; oc_tok = OT_LE; return; }
    if (c == '>' && n == '=') { oc_pos += 2; oc_tok = OT_GE; return; }
    if (c == '<' && n == '<') { oc_pos += 2; oc_tok = OT_SHL; return; }
    if (c == '>' && n == '>') { oc_pos += 2; oc_tok = OT_SHR; return; }

    oc_pos++;
    switch (c) {
        case '(': oc_tok = OT_LP; break;
        case ')': oc_tok = OT_RP; break;
        case '{': oc_tok = OT_LB; break;
        case '}': oc_tok = OT_RB; break;
        case ';': oc_tok = OT_SEMI; break;
        case ',': oc_tok = OT_COMMA; break;
        case '+': oc_tok = OT_PLUS; break;
        case '-': oc_tok = OT_MINUS; break;
        case '*': oc_tok = OT_STAR; break;
        case '&': oc_tok = OT_AMP; break;
        case '|': oc_tok = OT_PIPE; break;
        case '^': oc_tok = OT_CARET; break;
        case '!': oc_tok = OT_BANG; break;
        case '=': oc_tok = OT_ASGN; break;
        case '<': oc_tok = OT_LT; break;
        case '>': oc_tok = OT_GT; break;
        default:  g_jit_err = 1; oc_tok = OT_EOF; break;
    }
}

/* --- On-Chip Local Variable Table --- */
#define OC_MAX_LOC 16
typedef struct OcVar {
    char name[16];
    int  off; /* negative FP offset: -1, -2, ... */
} OcVar;

OcVar oc_vars[OC_MAX_LOC];
int   oc_nvars = 0;
int   oc_ret_patches[16];
int   oc_nret = 0;

static int oc_find_var(const char *name) {
    for (int i = oc_nvars - 1; i >= 0; i--) {
        if (streq(oc_vars[i].name, name)) return oc_vars[i].off;
    }
    return 0;
}

static void oc_expr(void);

static void oc_primary(void) {
    if (oc_tok == OT_NUM) {
        jit_imm_ra(oc_num);
        oc_next();
        return;
    }
    if (oc_tok == OT_LP) {
        oc_next();
        oc_expr();
        if (oc_tok == OT_RP) oc_next();
        return;
    }
    if (oc_tok == OT_ID) {
        char nm[16];
        strcpy_lim(nm, oc_id, 16);
        oc_next();
        if (streq(nm, "mayn_require") && oc_tok == OT_LP) {
            int vals[MEXE_REQ_WORDS];
            int k;
            oc_next();
            for (k = 0; k < MEXE_REQ_WORDS; k++) {
                if (oc_tok != OT_NUM) { g_jit_err = 1; return; }
                vals[k] = oc_num;
                oc_next();
                if (k + 1 < MEXE_REQ_WORDS) {
                    if (oc_tok != OT_COMMA) { g_jit_err = 1; return; }
                    oc_next();
                }
            }
            if (oc_tok != OT_RP) { g_jit_err = 1; return; }
            oc_next();
            if (oc_tok == OT_SEMI) oc_next();
            if (g_exe_req_count >= MEXE_MAX_REQ) { g_jit_err = 1; return; }
            for (k = 0; k < MEXE_REQ_WORDS; k++)
                g_exe_req[g_exe_req_count * MEXE_REQ_WORDS + k] = vals[k];
            g_exe_req_count++;
            return;
        }
        if (oc_tok == OT_LP) {
            oc_next();
            if (streq(nm, "putc")) {
                oc_expr();
                if (oc_tok == OT_RP) oc_next();
                jit_swi1(0, 0, 1, 48, CC_RA); /* #RA -> UART_TX (0x30) */
                return;
            }
            if (streq(nm, "cycles")) {
                if (oc_tok == OT_RP) oc_next();
                jit_swi1(0, 0, 1, CC_RA, 32); /* #TIMER_CYCLES (0x20) -> RA */
                return;
            }
            if (streq(nm, "peek")) {
                oc_expr();
                if (oc_tok == OT_RP) oc_next();
                jit_swi1(0, CC_REL_RA, 1, CC_RA, 0); /* #RA+0 -> RA */
                return;
            }
            if (streq(nm, "poke")) {
                oc_expr();
                jit_push_ra();
                if (oc_tok == OT_COMMA) oc_next();
                oc_expr();
                if (oc_tok == OT_RP) oc_next();
                jit_pop_reg(CC_RB);
                jit_swi1(CC_REL_RB, 0, 1, 0, CC_RA); /* #RA -> RB+0 */
                return;
            }
            g_jit_err = 1;
            return;
        }
        int off = oc_find_var(nm);
        if (off == 0) { g_jit_err = 1; return; }
        jit_swi1(0, CC_REL_FP, 1, CC_RA, off); /* #FP+off -> RA */
        return;
    }
    g_jit_err = 1;
}

static void oc_unary(void) {
    if (oc_tok == OT_MINUS) {
        oc_next();
        oc_unary();
        jit_swi1(0, 0, 0, 16, 0);     /* 0 -> ALU_A */
        jit_swi1(0, 0, 1, 17, CC_RA); /* #RA -> ALU_B */
        jit_swi1(0, 0, 1, CC_RA, 21); /* #ALU_SUB -> RA */
        return;
    }
    if (oc_tok == OT_BANG) {
        oc_next();
        oc_unary();
        jit_swi1(0, 0, 1, 16, CC_RA);
        jit_swi1(0, 0, 0, 17, 0);
        jit_swi1(0, 0, 1, CC_RA, 29); /* #ALU_EQ -> RA */
        return;
    }
    oc_primary();
}

static void oc_mul(void) {
    oc_unary();
    while (oc_tok == OT_STAR) {
        oc_next();
        jit_push_ra();
        oc_unary();
        jit_pop_reg(CC_RB);
        jit_swi1(0, 0, 1, 16, CC_RB);
        jit_swi1(0, 0, 1, 17, CC_RA);
        jit_swi1(0, 0, 1, CC_RA, 22); /* #ALU_MUL -> RA */
    }
}

static void oc_add(void) {
    oc_mul();
    while (oc_tok == OT_PLUS || oc_tok == OT_MINUS) {
        int op = oc_tok; oc_next();
        jit_push_ra();
        oc_mul();
        jit_pop_reg(CC_RB);
        jit_swi1(0, 0, 1, 16, CC_RB);
        jit_swi1(0, 0, 1, 17, CC_RA);
        jit_swi1(0, 0, 1, CC_RA, (op == OT_PLUS) ? 20 : 21);
    }
}

static void oc_shift(void) {
    oc_add();
    while (oc_tok == OT_SHL || oc_tok == OT_SHR) {
        int op = oc_tok; oc_next();
        jit_push_ra();
        oc_add();
        jit_pop_reg(CC_RB);
        jit_swi1(0, 0, 1, 16, CC_RB);
        jit_swi1(0, 0, 1, 17, CC_RA);
        jit_swi1(0, 0, 1, CC_RA, (op == OT_SHL) ? 26 : 28);
    }
}

static void oc_rel(void) {
    oc_shift();
    while (oc_tok == OT_LT || oc_tok == OT_LE || oc_tok == OT_GT ||
           oc_tok == OT_GE || oc_tok == OT_EQ || oc_tok == OT_NE) {
        int op = oc_tok; oc_next();
        jit_push_ra();
        oc_shift();
        jit_pop_reg(CC_RB); /* RB=lhs, RA=rhs */
        if (op == OT_LT) {
            jit_swi1(0, 0, 1, 16, CC_RB); jit_swi1(0, 0, 1, 17, CC_RA);
            jit_swi1(0, 0, 1, CC_RA, 30); /* ALU_LT */
        } else if (op == OT_GT) {
            jit_swi1(0, 0, 1, 16, CC_RA); jit_swi1(0, 0, 1, 17, CC_RB);
            jit_swi1(0, 0, 1, CC_RA, 30);
        } else if (op == OT_LE) {
            jit_swi1(0, 0, 1, 16, CC_RA); jit_swi1(0, 0, 1, 17, CC_RB);
            jit_swi1(0, 0, 1, 16, 30); jit_swi1(0, 0, 0, 17, 0);
            jit_swi1(0, 0, 1, CC_RA, 29);
        } else if (op == OT_GE) {
            jit_swi1(0, 0, 1, 16, CC_RB); jit_swi1(0, 0, 1, 17, CC_RA);
            jit_swi1(0, 0, 1, 16, 30); jit_swi1(0, 0, 0, 17, 0);
            jit_swi1(0, 0, 1, CC_RA, 29);
        } else if (op == OT_EQ) {
            jit_swi1(0, 0, 1, 16, CC_RB); jit_swi1(0, 0, 1, 17, CC_RA);
            jit_swi1(0, 0, 1, CC_RA, 29);
        } else {
            jit_swi1(0, 0, 1, 16, CC_RB); jit_swi1(0, 0, 1, 17, CC_RA);
            jit_swi1(0, 0, 1, 16, 29); jit_swi1(0, 0, 0, 17, 0);
            jit_swi1(0, 0, 1, CC_RA, 29);
        }
    }
}

static void oc_bit(void) {
    oc_rel();
    while (oc_tok == OT_AMP || oc_tok == OT_PIPE || oc_tok == OT_CARET) {
        int op = oc_tok; oc_next();
        jit_push_ra();
        oc_rel();
        jit_pop_reg(CC_RB);
        jit_swi1(0, 0, 1, 16, CC_RB);
        jit_swi1(0, 0, 1, 17, CC_RA);
        jit_swi1(0, 0, 1, CC_RA, (op == OT_AMP) ? 23 : (op == OT_PIPE) ? 24 : 25);
    }
}

static void oc_expr(void) {
    oc_bit();
}

/* Emit branch-if-RA==0 to patched target; returns patch slot index in g_jit */
static int jit_jz_patch(void) {
    jit_swi1(0, 0, 1, CC_RC, CC_RA);          /* #RA -> RC */
    int p_ok = jit_swi0(0, 0, 0, CC_RA, 0);   /* ok_addr -> RA */
    int p_z  = jit_swi0(0, 0, 0, CC_RB, 0);   /* false_addr -> RB */
    jit_swi1(0, 0, 1, CC_IP, CC_SW);          /* #SW -> IP */
    g_jit_out[p_ok] = (int)g_jit_out + g_jit_len;
    return p_z;
}

static void oc_stmt(void);

static void oc_block(void) {
    if (oc_tok == OT_LB) oc_next();
    while (oc_tok != OT_RB && oc_tok != OT_EOF && !g_jit_err) oc_stmt();
    if (oc_tok == OT_RB) oc_next();
}

static void oc_stmt(void) {
    if (oc_tok == OT_LB) { oc_block(); return; }
    if (oc_tok == OT_INT) {
        oc_next();
        if (oc_tok != OT_ID || oc_nvars >= OC_MAX_LOC) { g_jit_err = 1; return; }
        int idx = oc_nvars++;
        strcpy_lim(oc_vars[idx].name, oc_id, 16);
        oc_vars[idx].off = -(idx + 1);
        oc_next();
        if (oc_tok == OT_ASGN) {
            oc_next();
            oc_expr();
            jit_swi1(CC_REL_FP, 0, 1, oc_vars[idx].off, CC_RA);
        } else {
            jit_swi1(CC_REL_FP, 0, 0, oc_vars[idx].off, 0);
        }
        if (oc_tok == OT_SEMI) oc_next();
        return;
    }
    if (oc_tok == OT_IF) {
        oc_next();
        if (oc_tok == OT_LP) oc_next();
        oc_expr();
        if (oc_tok == OT_RP) oc_next();
        int p_else = jit_jz_patch();
        oc_stmt();
        if (oc_tok == OT_ELSE) {
            oc_next();
            int p_end = jit_swi0(0, 0, 0, CC_IP, 0);
            g_jit_out[p_else] = (int)g_jit_out + g_jit_len;
            oc_stmt();
            g_jit_out[p_end] = (int)g_jit_out + g_jit_len;
        } else {
            g_jit_out[p_else] = (int)g_jit_out + g_jit_len;
        }
        return;
    }
    if (oc_tok == OT_WHILE) {
        oc_next();
        int loop_addr = (int)g_jit_out + g_jit_len;
        if (oc_tok == OT_LP) oc_next();
        oc_expr();
        if (oc_tok == OT_RP) oc_next();
        int p_end = jit_jz_patch();
        oc_stmt();
        jit_swi0(0, 0, 0, CC_IP, loop_addr);
        g_jit_out[p_end] = (int)g_jit_out + g_jit_len;
        return;
    }
    if (oc_tok == OT_RET) {
        oc_next();
        if (oc_tok != OT_SEMI) oc_expr();
        else jit_imm_ra(0);
        if (oc_tok == OT_SEMI) oc_next();
        if (oc_nret < 16) oc_ret_patches[oc_nret++] = jit_swi0(0, 0, 0, CC_IP, 0);
        return;
    }
    if (oc_tok == OT_ID) {
        int save_pos = oc_pos;
        char nm[16];
        strcpy_lim(nm, oc_id, 16);
        oc_next();
        if (oc_tok == OT_ASGN) {
            oc_next();
            oc_expr();
            int off = oc_find_var(nm);
            if (off == 0) { g_jit_err = 1; return; }
            jit_swi1(CC_REL_FP, 0, 1, off, CC_RA);
            if (oc_tok == OT_SEMI) oc_next();
            return;
        }
        /* Restore and parse expression statement (e.g. putc(...);) */
        oc_pos = save_pos;
        strcpy_lim(oc_id, nm, 16);
        oc_tok = OT_ID;
    }
    oc_expr();
    if (oc_tok == OT_SEMI) oc_next();
}

static int oc_compile_to(const char *src, int *out_buf, int cap) {
    int one = 1;
    g_jit_out  = out_buf;
    g_jit_cap  = cap;
    g_jit_is64 = ((one << 31) > 0);
    g_jit_len  = 0;
    g_jit_err  = 0;
    g_exe_req_count = 0;
    oc_nvars   = 0;
    oc_nret    = 0;
    oc_src     = src;
    oc_pos     = 0;

    /* Prologue: PUSH #RP; PUSH #FP; #SP -> FP; SP - 16 -> SP */
    jit_swi1(0, CC_REL_SP, 0, CC_SP, -1);
    jit_swi1(CC_REL_SP, 0, 1, 0, CC_RP);
    jit_swi1(0, CC_REL_SP, 0, CC_SP, -1);
    jit_swi1(CC_REL_SP, 0, 1, 0, CC_FP);
    jit_swi1(0, 0, 1, CC_FP, CC_SP);
    jit_swi1(0, CC_REL_SP, 0, CC_SP, -OC_MAX_LOC);

    oc_next();
    /* Optional `int main() { ... }` wrapper */
    if (oc_tok == OT_INT) {
        int sp = oc_pos;
        oc_next();
        if (oc_tok == OT_ID && streq(oc_id, "main")) {
            oc_next();
            if (oc_tok == OT_LP) oc_next();
            if (oc_tok == OT_RP) oc_next();
            oc_block();
        } else {
            oc_pos = sp; oc_tok = OT_INT;
            while (oc_tok != OT_EOF && !g_jit_err) oc_stmt();
        }
    } else {
        while (oc_tok != OT_EOF && !g_jit_err) oc_stmt();
    }

    /* Epilogue */
    int ep_addr = (int)g_jit_out + g_jit_len;
    for (int i = 0; i < oc_nret; i++) g_jit_out[oc_ret_patches[i]] = ep_addr;
    jit_swi1(0, 0, 1, CC_SP, CC_FP);          /* #FP -> SP */
    jit_pop_reg(CC_FP);                       /* POP FP */
    jit_pop_reg(CC_RP);                       /* POP RP */
    jit_swi1(0, 0, 1, CC_IP, CC_RP);          /* #RP -> IP */

    if (g_jit_err) {
        prints("cc: compile error\n");
        return -1;
    }
    prints("cc: compiled ");
    print_int(g_jit_len);
    prints(" words (");
    print_int(g_jit_is64 ? 64 : 32);
    prints("-bit native)\n");
    return g_jit_len;
}

static int oc_compile_exe_to(const char *src, int *out_buf, int cap) {
    int i, payload;
    if (cap <= MEXE_HEADER_WORDS) return -1;
    payload = oc_compile_to(src, out_buf + MEXE_HEADER_WORDS, cap - MEXE_HEADER_WORDS);
    if (payload < 0) return -1;
    for (i = 0; i < MEXE_HEADER_WORDS; i++) out_buf[i] = 0;
    out_buf[0] = MEXE_MAGIC;
    out_buf[1] = MEXE_VERSION;
    out_buf[2] = MEXE_HEADER_WORDS;
    out_buf[3] = MEXE_HEADER_WORDS;
    out_buf[4] = g_exe_req_count;
    out_buf[5] = payload;
    for (i = 0; i < g_exe_req_count * MEXE_REQ_WORDS; i++) out_buf[6 + i] = g_exe_req[i];
    return MEXE_HEADER_WORDS + payload;
}

static int oc_compile_and_run(const char *src) {
    int n = oc_compile_to(src, g_jit, JIT_CAP);
    if (n < 0) return -1;
    resource_req_t req[MEXE_MAX_REQ];
    for (int i = 0; i < g_exe_req_count; i++) {
        int *p = &g_exe_req[i * MEXE_REQ_WORDS];
        req[i].class_id = p[0]; req[i].minimum = p[1]; req[i].preferred = p[2];
        req[i].maximum = p[3]; req[i].first_window = p[4] == 255 ? RES_ANY_WINDOW : p[4];
        req[i].flags = p[5]; req[i].capabilities = p[6];
    }
    if (resource_bind(0, req, g_exe_req_count) < 0) { prints("cc: resources unavailable\n"); return -1; }
    int res = call_addr((int)g_jit);
    resource_release(0);
    prints("=> ");
    print_int(res);
    putc('\n');
    return res;
}

#endif
