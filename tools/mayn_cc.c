/*
 * mayn_cc — C-Subset Compiler targeting MAYN64 & MAYN32 (emits mayn_as assembly)
 *
 * Usage: mayn_cc [-o out.masm] input.c
 *
 * Supported C subset:
 *   - Types: int (native 64b/32b word), void, pointers (int *), 1D arrays (int a[N])
 *   - Globals (with optional initializer), string literals, local variables & arrays
 *   - Functions with arbitrary parameters & recursion (FP/SP frame convention)
 *   - Operators: + - * / % << >> & | ^ == != < <= > >= && || ! ~ unary- *p &x a[i]
 *                = += -= *= &= |= ^= ++ -- (prefix)
 *   - Control flow: if/else, while, for, break, continue, return
 *   - Built-in SoC intrinsics: putc(c), getc(), peek(addr), poke(addr, val),
 *                              cycles(), mux_map(win, tile, base), halt()
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------- */
/* Lexer                                                                      */
/* -------------------------------------------------------------------------- */
typedef enum {
    TK_EOF = 0,
    TK_IDENT, TK_NUM, TK_STR,
    TK_INT, TK_VOID, TK_IF, TK_ELSE, TK_WHILE, TK_FOR, TK_RETURN, TK_BREAK, TK_CONTINUE,
    TK_LPAREN, TK_RPAREN, TK_LBRACE, TK_RBRACE, TK_LBRACK, TK_RBRACK,
    TK_SEMI, TK_COMMA,
    TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_PERCENT,
    TK_AMP, TK_PIPE, TK_CARET, TK_TILDE, TK_BANG,
    TK_ASSIGN, TK_PLUSEQ, TK_MINUSEQ, TK_STAREQ, TK_AMPEQ, TK_PIPEEQ, TK_CARETEQ,
    TK_INC, TK_DEC,
    TK_EQ, TK_NE, TK_LT, TK_LE, TK_GT, TK_GE,
    TK_SHL, TK_SHR, TK_ANDAND, TK_OROR
} tok_kind_t;

typedef struct {
    tok_kind_t kind;
    char       text[128];
    int64_t    num;
    int        line;
} token_t;

static const char *src_buf;
static size_t      src_pos;
static int         src_line = 1;
static token_t     cur_tok;
static FILE       *out;

static void die(const char *fmt, ...) {
    va_list ap;
    fprintf(stderr, "mayn_cc error (line %d): ", cur_tok.line ? cur_tok.line : src_line);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    exit(1);
}

static void emit(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(out, fmt, ap);
    va_end(ap);
    fputc('\n', out);
}

static int parse_escape(void) {
    char c = src_buf[src_pos++];
    switch (c) {
        case 'n':  return '\n';
        case 'r':  return '\r';
        case 't':  return '\t';
        case '0':  return '\0';
        case '\\': return '\\';
        case '\'': return '\'';
        case '"':  return '"';
        default:   return (unsigned char)c;
    }
}

static void next_tok(void) {
    for (;;) {
        char c = src_buf[src_pos];
        if (!c) { cur_tok.kind = TK_EOF; cur_tok.line = src_line; return; }
        if (c == '\n') { src_line++; src_pos++; continue; }
        if (isspace((unsigned char)c)) { src_pos++; continue; }
        if (c == '/' && src_buf[src_pos + 1] == '/') {
            src_pos += 2;
            while (src_buf[src_pos] && src_buf[src_pos] != '\n') src_pos++;
            continue;
        }
        if (c == '/' && src_buf[src_pos + 1] == '*') {
            src_pos += 2;
            while (src_buf[src_pos] && !(src_buf[src_pos] == '*' && src_buf[src_pos + 1] == '/')) {
                if (src_buf[src_pos] == '\n') src_line++;
                src_pos++;
            }
            if (src_buf[src_pos]) src_pos += 2;
            continue;
        }
        break;
    }

    cur_tok.line = src_line;
    char c = src_buf[src_pos];
    char n = src_buf[src_pos + 1];

    if (isalpha((unsigned char)c) || c == '_') {
        size_t len = 0;
        while (isalnum((unsigned char)src_buf[src_pos]) || src_buf[src_pos] == '_') {
            if (len < sizeof(cur_tok.text) - 1) cur_tok.text[len++] = src_buf[src_pos];
            src_pos++;
        }
        cur_tok.text[len] = '\0';
        if (strcmp(cur_tok.text, "int") == 0) cur_tok.kind = TK_INT;
        else if (strcmp(cur_tok.text, "void") == 0) cur_tok.kind = TK_VOID;
        else if (strcmp(cur_tok.text, "if") == 0) cur_tok.kind = TK_IF;
        else if (strcmp(cur_tok.text, "else") == 0) cur_tok.kind = TK_ELSE;
        else if (strcmp(cur_tok.text, "while") == 0) cur_tok.kind = TK_WHILE;
        else if (strcmp(cur_tok.text, "for") == 0) cur_tok.kind = TK_FOR;
        else if (strcmp(cur_tok.text, "return") == 0) cur_tok.kind = TK_RETURN;
        else if (strcmp(cur_tok.text, "break") == 0) cur_tok.kind = TK_BREAK;
        else if (strcmp(cur_tok.text, "continue") == 0) cur_tok.kind = TK_CONTINUE;
        else cur_tok.kind = TK_IDENT;
        return;
    }

    if (isdigit((unsigned char)c)) {
        char *end = NULL;
        cur_tok.num = (int64_t)strtoll(src_buf + src_pos, &end, 0);
        src_pos = (size_t)(end - src_buf);
        cur_tok.kind = TK_NUM;
        return;
    }

    if (c == '\'') {
        src_pos++;
        int v = (src_buf[src_pos] == '\\') ? (src_pos++, parse_escape()) : (unsigned char)src_buf[src_pos++];
        if (src_buf[src_pos] != '\'') die("unterminated char literal");
        src_pos++;
        cur_tok.num = v;
        cur_tok.kind = TK_NUM;
        return;
    }

    if (c == '"') {
        src_pos++;
        size_t len = 0;
        while (src_buf[src_pos] && src_buf[src_pos] != '"') {
            int ch = (src_buf[src_pos] == '\\') ? (src_pos++, parse_escape()) : (unsigned char)src_buf[src_pos++];
            if (len < sizeof(cur_tok.text) - 1) cur_tok.text[len++] = (char)ch;
        }
        if (src_buf[src_pos] != '"') die("unterminated string literal");
        src_pos++;
        cur_tok.text[len] = '\0';
        cur_tok.kind = TK_STR;
        return;
    }

    /* Two-character operators */
    if (c == '=' && n == '=') { src_pos += 2; cur_tok.kind = TK_EQ; return; }
    if (c == '!' && n == '=') { src_pos += 2; cur_tok.kind = TK_NE; return; }
    if (c == '<' && n == '=') { src_pos += 2; cur_tok.kind = TK_LE; return; }
    if (c == '>' && n == '=') { src_pos += 2; cur_tok.kind = TK_GE; return; }
    if (c == '<' && n == '<') { src_pos += 2; cur_tok.kind = TK_SHL; return; }
    if (c == '>' && n == '>') { src_pos += 2; cur_tok.kind = TK_SHR; return; }
    if (c == '&' && n == '&') { src_pos += 2; cur_tok.kind = TK_ANDAND; return; }
    if (c == '|' && n == '|') { src_pos += 2; cur_tok.kind = TK_OROR; return; }
    if (c == '+' && n == '+') { src_pos += 2; cur_tok.kind = TK_INC; return; }
    if (c == '-' && n == '-') { src_pos += 2; cur_tok.kind = TK_DEC; return; }
    if (c == '+' && n == '=') { src_pos += 2; cur_tok.kind = TK_PLUSEQ; return; }
    if (c == '-' && n == '=') { src_pos += 2; cur_tok.kind = TK_MINUSEQ; return; }
    if (c == '*' && n == '=') { src_pos += 2; cur_tok.kind = TK_STAREQ; return; }
    if (c == '&' && n == '=') { src_pos += 2; cur_tok.kind = TK_AMPEQ; return; }
    if (c == '|' && n == '=') { src_pos += 2; cur_tok.kind = TK_PIPEEQ; return; }
    if (c == '^' && n == '=') { src_pos += 2; cur_tok.kind = TK_CARETEQ; return; }

    src_pos++;
    switch (c) {
        case '(': cur_tok.kind = TK_LPAREN; break;
        case ')': cur_tok.kind = TK_RPAREN; break;
        case '{': cur_tok.kind = TK_LBRACE; break;
        case '}': cur_tok.kind = TK_RBRACE; break;
        case '[': cur_tok.kind = TK_LBRACK; break;
        case ']': cur_tok.kind = TK_RBRACK; break;
        case ';': cur_tok.kind = TK_SEMI; break;
        case ',': cur_tok.kind = TK_COMMA; break;
        case '+': cur_tok.kind = TK_PLUS; break;
        case '-': cur_tok.kind = TK_MINUS; break;
        case '*': cur_tok.kind = TK_STAR; break;
        case '/': cur_tok.kind = TK_SLASH; break;
        case '%': cur_tok.kind = TK_PERCENT; break;
        case '&': cur_tok.kind = TK_AMP; break;
        case '|': cur_tok.kind = TK_PIPE; break;
        case '^': cur_tok.kind = TK_CARET; break;
        case '~': cur_tok.kind = TK_TILDE; break;
        case '!': cur_tok.kind = TK_BANG; break;
        case '=': cur_tok.kind = TK_ASSIGN; break;
        case '<': cur_tok.kind = TK_LT; break;
        case '>': cur_tok.kind = TK_GT; break;
        default: die("unexpected character '%c'", c);
    }
}

static void expect(tok_kind_t k, const char *what) {
    if (cur_tok.kind != k) die("expected %s", what);
    next_tok();
}

static int accept(tok_kind_t k) {
    if (cur_tok.kind == k) { next_tok(); return 1; }
    return 0;
}

/* -------------------------------------------------------------------------- */
/* Symbol Tables & Label Generation                                           */
/* -------------------------------------------------------------------------- */
#define MAX_LOCALS  128
#define MAX_GLOBALS 256
#define MAX_STRINGS 256
#define MAX_LOOPS   32

typedef struct {
    char name[64];
    int  offset;   /* FP-relative: params >= +2, locals <= -1 */
    int  is_array;
} local_t;

typedef struct {
    char    name[64];
    int     is_array;
    int     size;
    int64_t init_val;
} global_t;

typedef struct {
    char label[32];
    char data[128];
} str_lit_t;

static local_t   locals[MAX_LOCALS];
static int       n_locals;
static int       local_words;

static global_t  globals[MAX_GLOBALS];
static int       n_globals;

static str_lit_t strings[MAX_STRINGS];
static int       n_strings;

static int       lbl_seq = 1;
static int       cur_ret_lbl;

static int       break_stack[MAX_LOOPS];
static int       cont_stack[MAX_LOOPS];
static int       loop_words[MAX_LOOPS];
static int       loop_depth;

static int new_lbl(void) { return lbl_seq++; }

static local_t *find_local(const char *name) {
    for (int i = n_locals - 1; i >= 0; i--) {
        if (strcmp(locals[i].name, name) == 0) return &locals[i];
    }
    return NULL;
}

static global_t *find_global(const char *name) {
    for (int i = 0; i < n_globals; i++) {
        if (strcmp(globals[i].name, name) == 0) return &globals[i];
    }
    return NULL;
}

static const char *add_string(const char *s) {
    if (n_strings >= MAX_STRINGS) die("too many string literals");
    str_lit_t *sl = &strings[n_strings++];
    snprintf(sl->label, sizeof(sl->label), "_str_%d", n_strings);
    snprintf(sl->data, sizeof(sl->data), "%s", s);
    return sl->label;
}

/* -------------------------------------------------------------------------- */
/* Expression Code Generation (result always ends up in RA!)                  */
/* -------------------------------------------------------------------------- */
static void parse_expr(void);
static void parse_assign(void);

static void emit_fp_addr(int off) {
    if (off >= 0) emit("    FP+%d ~> RA", off);
    else          emit("    FP-%d ~> RA", -off);
}

static void emit_fp_load(int off) {
    if (off >= 0) emit("    #FP+%d ~> RA", off);
    else          emit("    #FP-%d ~> RA", -off);
}

/* Compute address of an lvalue into RA; returns 1 if valid lvalue */
static void parse_primary(void);
static void parse_unary(void);

/* Helper: emit conditional jump if RA == 0 -> lbl_zero */
static void emit_jz(int lbl_zero) {
    int lbl_cont = new_lbl();
    emit("    JMP_IF #RA, _L%d", lbl_cont);
    emit("    JMP _L%d", lbl_zero);
    emit("_L%d:", lbl_cont);
}

static void emit_jnz(int lbl_nz) {
    emit("    JMP_IF #RA, _L%d", lbl_nz);
}

/* Parse an lvalue address into RA (handles ident, ident[idx], *ptr) */
static void emit_var_addr(const char *name) {
    local_t *l = find_local(name);
    if (l) { emit_fp_addr(l->offset); return; }
    global_t *g = find_global(name);
    if (g) { emit("    _g_%s ~> RA", g->name); return; }
    die("undefined variable '%s'", name);
}

static void parse_call(const char *name) {
    /* Handle built-in SoC intrinsics directly */
    if (strcmp(name, "putc") == 0) {
        parse_assign();
        expect(TK_RPAREN, "')'");
        emit("    #RA ~> UART_TX");
        return;
    }
    if (strcmp(name, "getc") == 0) {
        expect(TK_RPAREN, "')'");
        emit("    #UART_RX ~> RA");
        return;
    }
    if (strcmp(name, "cycles") == 0) {
        expect(TK_RPAREN, "')'");
        emit("    #TIMER_CYCLES ~> RA");
        return;
    }
    if (strcmp(name, "halt") == 0) {
        expect(TK_RPAREN, "')'");
        emit("    HALT");
        return;
    }
    if (strcmp(name, "peek") == 0) {
        parse_assign();
        expect(TK_RPAREN, "')'");
        emit("    #RA+0 ~> RA");
        return;
    }
    if (strcmp(name, "poke") == 0) {
        parse_assign();
        emit("    PUSH #RA");
        expect(TK_COMMA, "','");
        parse_assign();
        expect(TK_RPAREN, "')'");
        emit("    POP RB");
        emit("    #RA ~> RB+0");
        return;
    }
    if (strcmp(name, "mux_map") == 0) {
        parse_assign(); emit("    #RA ~> MUX_IDX"); expect(TK_COMMA, "','");
        parse_assign(); emit("    #RA ~> MUX_TILE"); expect(TK_COMMA, "','");
        parse_assign(); emit("    #RA ~> MUX_OFFSET"); expect(TK_RPAREN, "')'");
        emit("    1 ~> MUX_CTRL");
        return;
    }

    /* Normal C function call: evaluate args left-to-right, push on stack,
       then reverse? Even simpler: store args in temp stack slots by pushing
       each arg, and callee accesses arg[i] at FP + 2 + (n_args - 1 - i)?
       No — push args by collecting expressions? Since this is single-pass,
       just push args left-to-right and have caller reverse? No, even cleaner:
       if we push args left-to-right, arg0 is deepest and arg_{k-1} is at SP+0.
       Wait: callee knows its own param count K! So param i (0..K-1) is at:
       FP + 2 + (K - 1 - i)!! Zero reversing needed, single-pass! */
    int nargs = 0;
    if (cur_tok.kind != TK_RPAREN) {
        for (;;) {
            parse_assign();
            emit("    PUSH #RA");
            nargs++;
            if (!accept(TK_COMMA)) break;
        }
    }
    expect(TK_RPAREN, "')'");
    emit("    CALL fn_%s", name);
    if (nargs > 0) emit("    SP+%d ~> SP", nargs);
}

static void parse_primary(void) {
    if (cur_tok.kind == TK_NUM) {
        int64_t v = cur_tok.num;
        next_tok();
        emit("    %lld ~> RA", (long long)v);
        return;
    }
    if (cur_tok.kind == TK_STR) {
        const char *lbl = add_string(cur_tok.text);
        next_tok();
        emit("    %s ~> RA", lbl);
        return;
    }
    if (accept(TK_LPAREN)) {
        parse_expr();
        expect(TK_RPAREN, "')'");
        return;
    }
    if (cur_tok.kind == TK_IDENT) {
        char name[64];
        snprintf(name, sizeof(name), "%s", cur_tok.text);
        next_tok();
        if (accept(TK_LPAREN)) {
            parse_call(name);
            return;
        }
        local_t *l = find_local(name);
        if (l) {
            if (l->is_array) emit_fp_addr(l->offset);
            else             emit_fp_load(l->offset);
            return;
        }
        global_t *g = find_global(name);
        if (g) {
            if (g->is_array) emit("    _g_%s ~> RA", g->name);
            else             emit("    #_g_%s ~> RA", g->name);
            return;
        }
        die("undefined identifier '%s'", name);
    }
    die("unexpected token in expression");
}

static void parse_postfix(void) {
    parse_primary();
    while (accept(TK_LBRACK)) {
        emit("    PUSH #RA");
        parse_expr();
        expect(TK_RBRACK, "']'");
        emit("    POP RB");
        emit("    ADD #RB, #RA, RA");
        emit("    #RA+0 ~> RA");
    }
}

static void parse_unary(void) {
    if (accept(TK_MINUS)) {
        parse_unary();
        emit("    SUB 0, #RA, RA");
        return;
    }
    if (accept(TK_TILDE)) {
        parse_unary();
        emit("    XOR #RA, -1, RA");
        return;
    }
    if (accept(TK_BANG)) {
        parse_unary();
        emit("    ALU_OP ALU_EQ, #RA, 0, RA");
        return;
    }
    if (accept(TK_STAR)) {
        parse_unary();
        emit("    #RA+0 ~> RA");
        return;
    }
    if (accept(TK_AMP)) {
        if (cur_tok.kind != TK_IDENT) die("expected identifier after '&'");
        char name[64];
        snprintf(name, sizeof(name), "%s", cur_tok.text);
        next_tok();
        emit_var_addr(name);
        if (accept(TK_LBRACK)) {
            emit("    PUSH #RA");
            parse_expr();
            expect(TK_RBRACK, "']'");
            emit("    POP RB");
            emit("    ADD #RB, #RA, RA");
        }
        return;
    }
    if (accept(TK_INC) || accept(TK_DEC)) {
        int delta = (src_buf[src_pos - 1] == '+') ? 1 : -1;
        if (cur_tok.kind != TK_IDENT) die("expected identifier after ++/--");
        char name[64];
        snprintf(name, sizeof(name), "%s", cur_tok.text);
        next_tok();
        emit_var_addr(name);
        emit("    #RA+0 ~> RB");
        emit("    ADD #RB, %d, RB", delta);
        emit("    #RB ~> RA+0");
        emit("    #RB ~> RA");
        return;
    }
    parse_postfix();
}

static void parse_mul(void) {
    parse_unary();
    while (cur_tok.kind == TK_STAR || cur_tok.kind == TK_SLASH || cur_tok.kind == TK_PERCENT) {
        tok_kind_t op = cur_tok.kind;
        next_tok();
        emit("    PUSH #RA");
        parse_unary();
        emit("    POP RB"); /* RB = lhs, RA = rhs */
        if (op == TK_STAR) {
            emit("    MUL #RB, #RA, RA");
        } else if (op == TK_SLASH) {
            emit("    PUSH #RB");
            emit("    PUSH #RA");
            emit("    CALL __rt_sdiv");
            emit("    SP+2 ~> SP");
        } else {
            emit("    PUSH #RB");
            emit("    PUSH #RA");
            emit("    CALL __rt_smod");
            emit("    SP+2 ~> SP");
        }
    }
}

static void parse_add(void) {
    parse_mul();
    while (cur_tok.kind == TK_PLUS || cur_tok.kind == TK_MINUS) {
        tok_kind_t op = cur_tok.kind;
        next_tok();
        emit("    PUSH #RA");
        parse_mul();
        emit("    POP RB");
        if (op == TK_PLUS) emit("    ADD #RB, #RA, RA");
        else               emit("    SUB #RB, #RA, RA");
    }
}

static void parse_shift(void) {
    parse_add();
    while (cur_tok.kind == TK_SHL || cur_tok.kind == TK_SHR) {
        tok_kind_t op = cur_tok.kind;
        next_tok();
        emit("    PUSH #RA");
        parse_add();
        emit("    POP RB");
        if (op == TK_SHL) emit("    ALU_OP ALU_SHL, #RB, #RA, RA");
        else              emit("    ALU_OP ALU_ASR, #RB, #RA, RA");
    }
}

static void parse_rel(void) {
    parse_shift();
    while (cur_tok.kind == TK_LT || cur_tok.kind == TK_LE ||
           cur_tok.kind == TK_GT || cur_tok.kind == TK_GE) {
        tok_kind_t op = cur_tok.kind;
        next_tok();
        emit("    PUSH #RA");
        parse_shift();
        emit("    POP RB"); /* RB = lhs, RA = rhs */
        if (op == TK_LT)      emit("    LT #RB, #RA, RA");
        else if (op == TK_GT) emit("    LT #RA, #RB, RA");
        else if (op == TK_LE) { emit("    LT #RA, #RB, RA"); emit("    ALU_OP ALU_EQ, #RA, 0, RA"); }
        else                  { emit("    LT #RB, #RA, RA"); emit("    ALU_OP ALU_EQ, #RA, 0, RA"); }
    }
}

static void parse_eq(void) {
    parse_rel();
    while (cur_tok.kind == TK_EQ || cur_tok.kind == TK_NE) {
        tok_kind_t op = cur_tok.kind;
        next_tok();
        emit("    PUSH #RA");
        parse_rel();
        emit("    POP RB");
        emit("    ALU_OP ALU_EQ, #RB, #RA, RA");
        if (op == TK_NE) emit("    ALU_OP ALU_EQ, #RA, 0, RA");
    }
}

static void parse_bitand(void) {
    parse_eq();
    while (accept(TK_AMP)) {
        emit("    PUSH #RA");
        parse_eq();
        emit("    POP RB");
        emit("    AND #RB, #RA, RA");
    }
}

static void parse_bitxor(void) {
    parse_bitand();
    while (accept(TK_CARET)) {
        emit("    PUSH #RA");
        parse_bitand();
        emit("    POP RB");
        emit("    XOR #RB, #RA, RA");
    }
}

static void parse_bitor(void) {
    parse_bitxor();
    while (accept(TK_PIPE)) {
        emit("    PUSH #RA");
        parse_bitxor();
        emit("    POP RB");
        emit("    OR #RB, #RA, RA");
    }
}

static void parse_logand(void) {
    parse_bitor();
    while (accept(TK_ANDAND)) {
        int l_false = new_lbl(), l_end = new_lbl();
        emit_jz(l_false);
        parse_bitor();
        emit_jz(l_false);
        emit("    1 ~> RA");
        emit("    JMP _L%d", l_end);
        emit("_L%d:", l_false);
        emit("    0 ~> RA");
        emit("_L%d:", l_end);
    }
}

static void parse_logor(void) {
    parse_logand();
    while (accept(TK_OROR)) {
        int l_true = new_lbl(), l_end = new_lbl();
        emit_jnz(l_true);
        parse_logand();
        emit_jnz(l_true);
        emit("    0 ~> RA");
        emit("    JMP _L%d", l_end);
        emit("_L%d:", l_true);
        emit("    1 ~> RA");
        emit("_L%d:", l_end);
    }
}

static int is_assign_op(tok_kind_t k) {
    return k == TK_ASSIGN || k == TK_PLUSEQ || k == TK_MINUSEQ ||
           k == TK_STAREQ || k == TK_AMPEQ  || k == TK_PIPEEQ  || k == TK_CARETEQ;
}

static void emit_compound_store(tok_kind_t op) {
    /* Stack top has lvalue addr; RA has rhs */
    emit("    POP RB");
    if (op != TK_ASSIGN) {
        emit("    #RB+0 ~> RC");
        if (op == TK_PLUSEQ)  emit("    ADD #RC, #RA, RA");
        if (op == TK_MINUSEQ) emit("    SUB #RC, #RA, RA");
        if (op == TK_STAREQ)  emit("    MUL #RC, #RA, RA");
        if (op == TK_AMPEQ)   emit("    AND #RC, #RA, RA");
        if (op == TK_PIPEEQ)  emit("    OR  #RC, #RA, RA");
        if (op == TK_CARETEQ) emit("    XOR #RC, #RA, RA");
    }
    emit("    #RA ~> RB+0");
}

static void parse_assign(void) {
    /* Lookahead for lvalue assignment: ident [= | [idx] =] or *unary = */
    size_t saved_pos = src_pos;
    int    saved_line = src_line;
    token_t saved_tok = cur_tok;

    if (cur_tok.kind == TK_IDENT) {
        char name[64];
        snprintf(name, sizeof(name), "%s", cur_tok.text);
        next_tok();
        if (is_assign_op(cur_tok.kind)) {
            tok_kind_t op = cur_tok.kind;
            next_tok();
            emit_var_addr(name);
            emit("    PUSH #RA");
            parse_assign();
            emit_compound_store(op);
            return;
        }
        if (cur_tok.kind == TK_LBRACK) {
            /* Scan ahead to see if matching ']' is followed by an assign op */
            int depth = 1;
            size_t scan = src_pos;
            while (src_buf[scan] && depth > 0) {
                if (src_buf[scan] == '[') depth++;
                else if (src_buf[scan] == ']') depth--;
                scan++;
            }
            while (isspace((unsigned char)src_buf[scan])) scan++;
            int is_asgn = (src_buf[scan] == '=' && src_buf[scan + 1] != '=') ||
                          ((src_buf[scan] == '+' || src_buf[scan] == '-' || src_buf[scan] == '*' ||
                            src_buf[scan] == '&' || src_buf[scan] == '|' || src_buf[scan] == '^') &&
                           src_buf[scan + 1] == '=');
            if (is_asgn) {
                next_tok(); /* consume '[' */
                /* Base address: if array, address of first elem; if pointer, value of pointer */
                local_t *l = find_local(name);
                global_t *g = l ? NULL : find_global(name);
                if (l) {
                    if (l->is_array) emit_fp_addr(l->offset);
                    else             emit_fp_load(l->offset);
                } else if (g) {
                    if (g->is_array) emit("    _g_%s ~> RA", g->name);
                    else             emit("    #_g_%s ~> RA", g->name);
                } else die("undefined '%s'", name);
                emit("    PUSH #RA");
                parse_expr();
                expect(TK_RBRACK, "']'");
                emit("    POP RB");
                emit("    ADD #RB, #RA, RA");
                emit("    PUSH #RA");
                tok_kind_t op = cur_tok.kind;
                if (!is_assign_op(op)) die("expected assignment operator");
                next_tok();
                parse_assign();
                emit_compound_store(op);
                return;
            }
        }
        /* Restore and parse normal expression */
        src_pos = saved_pos; src_line = saved_line; cur_tok = saved_tok;
    } else if (cur_tok.kind == TK_STAR) {
        /* Check if *ptr = ... */
        next_tok();
        if (cur_tok.kind == TK_IDENT) {
            char name[64];
            snprintf(name, sizeof(name), "%s", cur_tok.text);
            next_tok();
            if (is_assign_op(cur_tok.kind)) {
                tok_kind_t op = cur_tok.kind;
                next_tok();
                local_t *l = find_local(name);
                if (l) emit_fp_load(l->offset);
                else {
                    global_t *g = find_global(name);
                    if (!g) die("undefined '%s'", name);
                    emit("    #_g_%s ~> RA", g->name);
                }
                emit("    PUSH #RA");
                parse_assign();
                emit_compound_store(op);
                return;
            }
        }
        src_pos = saved_pos; src_line = saved_line; cur_tok = saved_tok;
    }

    parse_logor();
}

static void parse_expr(void) {
    parse_assign();
}

/* -------------------------------------------------------------------------- */
/* Statements & Functions                                                     */
/* -------------------------------------------------------------------------- */
static void parse_stmt(void);

static void parse_local_decl(void) {
    /* 'int' already consumed */
    for (;;) {
        while (accept(TK_STAR)) {}
        if (cur_tok.kind != TK_IDENT) die("expected local variable name");
        if (n_locals >= MAX_LOCALS) die("too many local variables");
        local_t *l = &locals[n_locals++];
        snprintf(l->name, sizeof(l->name), "%s", cur_tok.text);
        next_tok();
        if (accept(TK_LBRACK)) {
            if (cur_tok.kind != TK_NUM || cur_tok.num <= 0) die("array size must be positive constant");
            int sz = (int)cur_tok.num;
            next_tok();
            expect(TK_RBRACK, "']'");
            l->is_array = 1;
            local_words += sz;
            l->offset = -local_words;
            emit("    SP-%d ~> SP", sz);
        } else {
            l->is_array = 0;
            local_words += 1;
            l->offset = -local_words;
            if (accept(TK_ASSIGN)) {
                parse_assign();
                emit("    PUSH #RA");
            } else {
                emit("    PUSH 0");
            }
        }
        if (!accept(TK_COMMA)) break;
    }
    expect(TK_SEMI, "';'");
}

static void parse_block(void) {
    int saved_locals = n_locals;
    int saved_words  = local_words;
    expect(TK_LBRACE, "'{'");
    while (cur_tok.kind != TK_RBRACE && cur_tok.kind != TK_EOF) {
        if (accept(TK_INT)) parse_local_decl();
        else                parse_stmt();
    }
    expect(TK_RBRACE, "'}'");
    if (local_words > saved_words) {
        emit("    SP+%d ~> SP", local_words - saved_words);
    }
    n_locals    = saved_locals;
    local_words = saved_words;
}

static void parse_stmt(void) {
    if (cur_tok.kind == TK_LBRACE) {
        parse_block();
        return;
    }
    if (accept(TK_IF)) {
        int l_else = new_lbl(), l_end = new_lbl();
        expect(TK_LPAREN, "'('");
        parse_expr();
        expect(TK_RPAREN, "')'");
        emit_jz(l_else);
        parse_stmt();
        if (accept(TK_ELSE)) {
            emit("    JMP _L%d", l_end);
            emit("_L%d:", l_else);
            parse_stmt();
            emit("_L%d:", l_end);
        } else {
            emit("_L%d:", l_else);
        }
        return;
    }
    if (accept(TK_WHILE)) {
        int l_top = new_lbl(), l_end = new_lbl();
        break_stack[loop_depth] = l_end;
        cont_stack[loop_depth]  = l_top;
        loop_words[loop_depth]  = local_words;
        loop_depth++;
        emit("_L%d:", l_top);
        expect(TK_LPAREN, "'('");
        parse_expr();
        expect(TK_RPAREN, "')'");
        emit_jz(l_end);
        parse_stmt();
        emit("    JMP _L%d", l_top);
        emit("_L%d:", l_end);
        loop_depth--;
        return;
    }
    if (accept(TK_FOR)) {
        int saved_locals = n_locals;
        int saved_words  = local_words;
        int l_cond = new_lbl(), l_body = new_lbl(), l_step = new_lbl(), l_end = new_lbl();
        expect(TK_LPAREN, "'('");
        if (accept(TK_INT)) {
            parse_local_decl();
        } else if (!accept(TK_SEMI)) {
            parse_expr();
            expect(TK_SEMI, "';'");
        }
        emit("_L%d:", l_cond);
        if (cur_tok.kind != TK_SEMI) {
            parse_expr();
            emit_jz(l_end);
        }
        expect(TK_SEMI, "';'");
        emit("    JMP _L%d", l_body);
        emit("_L%d:", l_step);
        if (cur_tok.kind != TK_RPAREN) {
            parse_expr();
        }
        expect(TK_RPAREN, "')'");
        emit("    JMP _L%d", l_cond);

        break_stack[loop_depth] = l_end;
        cont_stack[loop_depth]  = l_step;
        loop_words[loop_depth]  = local_words;
        loop_depth++;
        emit("_L%d:", l_body);
        parse_stmt();
        emit("    JMP _L%d", l_step);
        emit("_L%d:", l_end);
        loop_depth--;

        if (local_words > saved_words) emit("    SP+%d ~> SP", local_words - saved_words);
        n_locals    = saved_locals;
        local_words = saved_words;
        return;
    }
    if (accept(TK_BREAK)) {
        if (loop_depth <= 0) die("'break' outside loop");
        expect(TK_SEMI, "';'");
        int drop = local_words - loop_words[loop_depth - 1];
        if (drop > 0) emit("    SP+%d ~> SP", drop);
        emit("    JMP _L%d", break_stack[loop_depth - 1]);
        return;
    }
    if (accept(TK_CONTINUE)) {
        if (loop_depth <= 0) die("'continue' outside loop");
        expect(TK_SEMI, "';'");
        int drop = local_words - loop_words[loop_depth - 1];
        if (drop > 0) emit("    SP+%d ~> SP", drop);
        emit("    JMP _L%d", cont_stack[loop_depth - 1]);
        return;
    }
    if (accept(TK_RETURN)) {
        if (cur_tok.kind != TK_SEMI) parse_expr();
        expect(TK_SEMI, "';'");
        emit("    JMP _L%d", cur_ret_lbl);
        return;
    }
    if (accept(TK_SEMI)) return;
    parse_expr();
    expect(TK_SEMI, "';'");
}

static void parse_top(void) {
    if (!accept(TK_INT) && !accept(TK_VOID)) die("expected top-level 'int' or 'void'");
    while (accept(TK_STAR)) {}
    if (cur_tok.kind != TK_IDENT) die("expected function or global name");
    char name[64];
    snprintf(name, sizeof(name), "%s", cur_tok.text);
    next_tok();

    if (accept(TK_LPAREN)) {
        /* Function definition */
        n_locals = 0;
        local_words = 0;
        char pnames[32][64];
        int  nparams = 0;
        if (cur_tok.kind != TK_RPAREN && !(cur_tok.kind == TK_VOID && src_buf[src_pos] == ')')) {
            for (;;) {
                if (!accept(TK_INT)) die("expected parameter type 'int'");
                while (accept(TK_STAR)) {}
                if (cur_tok.kind != TK_IDENT) die("expected parameter name");
                snprintf(pnames[nparams++], 64, "%s", cur_tok.text);
                next_tok();
                if (!accept(TK_COMMA)) break;
            }
        } else if (cur_tok.kind == TK_VOID) {
            next_tok();
        }
        expect(TK_RPAREN, "')'");

        if (accept(TK_SEMI)) return; /* forward declaration */

        /* Register params: pushed left-to-right, so param i is at FP + 2 + (nparams - 1 - i) */
        for (int i = 0; i < nparams; i++) {
            local_t *l = &locals[n_locals++];
            snprintf(l->name, sizeof(l->name), "%s", pnames[i]);
            l->offset   = 2 + (nparams - 1 - i);
            l->is_array = 0;
        }

        cur_ret_lbl = new_lbl();
        emit("\nfn_%s:", name);
        emit("    PUSH #RP");
        emit("    PUSH #FP");
        emit("    #SP ~> FP");
        parse_block();
        emit("_L%d:", cur_ret_lbl);
        emit("    #FP ~> SP");
        emit("    POP FP");
        emit("    POP RP");
        emit("    RET");
    } else {
        /* Global variable or array */
        if (n_globals >= MAX_GLOBALS) die("too many globals");
        global_t *g = &globals[n_globals++];
        snprintf(g->name, sizeof(g->name), "%s", name);
        g->is_array = 0;
        g->size     = 1;
        g->init_val = 0;
        if (accept(TK_LBRACK)) {
            if (cur_tok.kind != TK_NUM || cur_tok.num <= 0) die("global array size must be constant");
            g->is_array = 1;
            g->size     = (int)cur_tok.num;
            next_tok();
            expect(TK_RBRACK, "']'");
        } else if (accept(TK_ASSIGN)) {
            int neg = accept(TK_MINUS);
            if (cur_tok.kind != TK_NUM) die("global initializer must be constant");
            g->init_val = neg ? -cur_tok.num : cur_tok.num;
            next_tok();
        }
        expect(TK_SEMI, "';'");
    }
}

/* -------------------------------------------------------------------------- */
/* Runtime Support (Startup + Signed Div/Mod)                                 */
/* -------------------------------------------------------------------------- */
static void emit_runtime(void) {
    emit("// --- MAYN-CC Runtime: Signed Division & Modulo ---");
    emit("__rt_sdiv:");
    emit("    PUSH #RP");
    emit("    PUSH #FP");
    emit("    #SP ~> FP");
    /* FP+3 = dividend (a), FP+2 = divisor (b) */
    emit("    PUSH 0");      /* FP-1: neg flag */
    emit("    PUSH 0");      /* FP-2: quot */
    emit("    PUSH #FP+3");  /* FP-3: a (remaining dividend) */
    emit("    PUSH #FP+2");  /* FP-4: d (shifted divisor) */
    emit("    PUSH 1");      /* FP-5: bit */
    emit("    ALU_OP ALU_EQ, #FP-4, 0, RC");
    emit("    JMP_IF #RC, __sdiv_zero");
    emit("    LT #FP-3, 0, RC");
    emit("    JMP_IF #RC, __sdiv_na");
    emit("    JMP __sdiv_ca");
    emit("__sdiv_na:");
    emit("    SUB 0, #FP-3, FP-3");
    emit("    XOR #FP-1, 1, FP-1");
    emit("__sdiv_ca:");
    emit("    LT #FP-4, 0, RC");
    emit("    JMP_IF #RC, __sdiv_nb");
    emit("    JMP __sdiv_sh");
    emit("__sdiv_nb:");
    emit("    SUB 0, #FP-4, FP-4");
    emit("    XOR #FP-1, 1, FP-1");
    emit("__sdiv_sh:");
    emit("    ALU_OP ALU_SHL, #FP-4, 1, RC");
    emit("    LT #FP-3, #RC, RB");
    emit("    JMP_IF #RB, __sdiv_lp");
    emit("    ALU_OP ALU_SHL, #FP-4, 1, RC");
    emit("    LT #RC, #FP-4, RB");
    emit("    JMP_IF #RB, __sdiv_lp");
    emit("    ALU_OP ALU_SHL, #FP-4, 1, FP-4");
    emit("    ALU_OP ALU_SHL, #FP-5, 1, FP-5");
    emit("    JMP __sdiv_sh");
    emit("__sdiv_lp:");
    emit("    JMP_IF #FP-5, __sdiv_step");
    emit("    JMP __sdiv_done");
    emit("__sdiv_step:");
    emit("    LT #FP-3, #FP-4, RC");
    emit("    JMP_IF #RC, __sdiv_skip");
    emit("    SUB #FP-3, #FP-4, FP-3");
    emit("    OR #FP-2, #FP-5, FP-2");
    emit("__sdiv_skip:");
    emit("    ALU_OP ALU_SHR, #FP-4, 1, FP-4");
    emit("    ALU_OP ALU_SHR, #FP-5, 1, FP-5");
    emit("    JMP __sdiv_lp");
    emit("__sdiv_done:");
    emit("    JMP_IF #FP-1, __sdiv_neg");
    emit("    #FP-2 ~> RA");
    emit("    JMP __sdiv_ret");
    emit("__sdiv_neg:");
    emit("    SUB 0, #FP-2, RA");
    emit("    JMP __sdiv_ret");
    emit("__sdiv_zero:");
    emit("    0 ~> RA");
    emit("__sdiv_ret:");
    emit("    #FP ~> SP");
    emit("    POP FP");
    emit("    POP RP");
    emit("    RET");

    emit("__rt_smod:");
    emit("    PUSH #RP");
    emit("    PUSH #FP");
    emit("    #SP ~> FP");
    emit("    PUSH #FP+3");
    emit("    PUSH #FP+2");
    emit("    CALL __rt_sdiv");
    emit("    SP+2 ~> SP");
    emit("    MUL #RA, #FP+2, RB");
    emit("    SUB #FP+3, #RB, RA");
    emit("    #FP ~> SP");
    emit("    POP FP");
    emit("    POP RP");
    emit("    RET");
}

int main(int argc, char **argv) {
    const char *in_path = NULL;
    const char *out_path = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) out_path = argv[++i];
        else if (argv[i][0] == '-') { fprintf(stderr, "Usage: %s [-o out.masm] input.c\n", argv[0]); return 1; }
        else in_path = argv[i];
    }
    if (!in_path) { fprintf(stderr, "Usage: %s [-o out.masm] input.c\n", argv[0]); return 1; }

    FILE *f = fopen(in_path, "rb");
    if (!f) { perror(in_path); return 1; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { perror("malloc"); return 1; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { perror("fread"); return 1; }
    buf[sz] = '\0';
    fclose(f);

    out = out_path ? fopen(out_path, "wb") : stdout;
    if (!out) { perror(out_path); return 1; }

    src_buf = buf;
    src_pos = 0;
    src_line = 1;

    emit("// Generated by mayn_cc from %s", in_path);
    emit(".org 0");
    emit(".word _start");
    emit(".include \"%s\"", (out_path && strchr(out_path, '/')) ? "../std/soc.masm" : "std/soc.masm");
    emit(".org 0x40");
    emit("_start:");
    emit("    0xF000 ~> SP");
    emit("    0xF000 ~> FP");
    emit("    CALL fn_main");
    emit("    HALT");

    next_tok();
    while (cur_tok.kind != TK_EOF) {
        parse_top();
    }

    emit_runtime();

    /* Emit globals & string literals */
    if (n_globals > 0 || n_strings > 0) {
        emit("\n// --- Globals & String Literals ---");
        for (int i = 0; i < n_globals; i++) {
            emit("_g_%s:", globals[i].name);
            if (globals[i].is_array) {
                for (int k = 0; k < globals[i].size; k++) emit("    .word 0");
            } else {
                emit("    .word %lld", (long long)globals[i].init_val);
            }
        }
        for (int i = 0; i < n_strings; i++) {
            emit("%s:", strings[i].label);
            for (const char *p = strings[i].data; *p; p++) {
                emit("    .word %d", (unsigned char)*p);
            }
            emit("    .word 0");
        }
    }

    if (out_path) fclose(out);
    free(buf);
    return 0;
}
