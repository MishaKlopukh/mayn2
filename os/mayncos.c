/*
 * MAYN-C-OS v0.1 — Multi-Core Operating System written in C for MAYN64 & MAYN32
 *
 * Subsystems:
 *   1. Interactive UART Command Shell (help, info, ls, write, cat, rm, ps, run,
 *                                      smp, dma, calc, gui, halt)
 *   2. RAM Filesystem (RAMFS, 8 files, struct-based)
 *   3. Cooperative Round-Robin Task Scheduler (struct Task protothreads)
 *   4. Multi-Core SMP Job Dispatcher (Core 0 -> Worker Cores 1..3 via Mailboxes)
 *   5. Hardware DMA Self-Test (Tile 0x500)
 *   6. Framebuffer System Dashboard (Tile 0x800, 256x192 RGB)
 */

#include "mayn.h"

/* Local MMIO addresses */
#define CORE_ID_ADDR   12
#define CORE_CNT_ADDR  13

/* Muxer window base addresses (win_size = 0x10000) */
#define SHRAM_BASE     0x10000
#define MBOX0_BASE     0x20000
#define MBOX1_BASE     0x30000
#define DMA_BASE       0x40000
#define FB_BASE        0x50000

/* Worker core opcodes (matches os/worker.masm) */
enum SmpOp {
    OP_HALT = 0,
    OP_ADD  = 1,
    OP_SUB  = 2,
    OP_MUL  = 3,
    OP_XOR  = 4
};

/* -------------------------------------------------------------------------- */
/* String & Parsing Helpers                                                   */
/* -------------------------------------------------------------------------- */
static int streq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

static void strcpy_lim(char *dst, const char *src, int max_len) {
    int i = 0;
    while (src[i] && i < max_len - 1) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
}

static int strlen_c(const char *s) {
    int n = 0;
    while (s[n]) n++;
    return n;
}

static int parse_int(const char *s) {
    int neg = 0;
    int v = 0;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        s++;
    }
    return neg ? -v : v;
}

static int readline(char *buf, int max_len) {
    int n = 0;
    for (;;) {
        int ch = getc();
        if (ch == 0) {
            if (n == 0) return -1; /* EOF */
            break;
        }
        if (ch == '\r') continue;
        if (ch == '\n') break;
        if (n < max_len - 1) buf[n++] = ch;
    }
    buf[n] = 0;
    return n;
}

/* Split line into space-separated tokens (up to 4 tokens; last token gets rest if keep_tail) */
static int split_args(char *line, char **argv, int max_args, int keep_tail) {
    int argc = 0;
    char *p = line;
    while (*p && argc < max_args) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        argv[argc++] = p;
        if (keep_tail && argc == max_args) break;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) {
            *p = 0;
            p++;
        }
    }
    return argc;
}

/* -------------------------------------------------------------------------- */
/* 1. RAM Filesystem (RAMFS)                                                  */
/* -------------------------------------------------------------------------- */
#define MAX_FILES 8
#define NAME_LEN  16
#define DATA_LEN  64

typedef struct FileEntry {
    int  used;
    int  len;
    char name[NAME_LEN];
    char data[DATA_LEN];
} FileEntry;

FileEntry g_files[MAX_FILES];

static void fs_init(void) {
    for (int i = 0; i < MAX_FILES; i++) g_files[i].used = 0;
}

static int fs_find(const char *name) {
    for (int i = 0; i < MAX_FILES; i++) {
        if (g_files[i].used && streq(g_files[i].name, name)) return i;
    }
    return -1;
}

static int fs_write(const char *name, const char *text) {
    int idx = fs_find(name);
    if (idx < 0) {
        for (int i = 0; i < MAX_FILES; i++) {
            if (!g_files[i].used) { idx = i; break; }
        }
    }
    if (idx < 0) return -1;
    g_files[idx].used = 1;
    strcpy_lim(g_files[idx].name, name, NAME_LEN);
    strcpy_lim(g_files[idx].data, text, DATA_LEN);
    g_files[idx].len = strlen_c(g_files[idx].data);
    return idx;
}

static void cmd_ls(void) {
    prints("NAME             SIZE\n");
    for (int i = 0; i < MAX_FILES; i++) {
        if (g_files[i].used) {
            prints(g_files[i].name);
            int pad = 17 - strlen_c(g_files[i].name);
            for (int k = 0; k < pad; k++) putc(' ');
            print_int(g_files[i].len);
            putc('\n');
        }
    }
}

/* -------------------------------------------------------------------------- */
/* 2. Cooperative Round-Robin Task Scheduler                                  */
/* -------------------------------------------------------------------------- */
#define MAX_TASKS 4

enum TaskState {
    T_FREE  = 0,
    T_READY = 1,
    T_DONE  = 2
};

typedef struct Task {
    int  state;
    int  kind;   /* 1=counter, 2=fib-stepper */
    int  step;
    int  limit;
    int  acc;
    char name[16];
} Task;

Task g_tasks[MAX_TASKS];

static void sched_init(void) {
    for (int i = 0; i < MAX_TASKS; i++) g_tasks[i].state = T_FREE;
    g_tasks[0].state = T_READY;
    g_tasks[0].kind  = 0;
    g_tasks[0].step  = 0;
    strcpy_lim(g_tasks[0].name, "shell", 16);
}

static int task_spawn(const char *name, int kind, int limit) {
    for (int i = 1; i < MAX_TASKS; i++) {
        if (g_tasks[i].state == T_FREE || g_tasks[i].state == T_DONE) {
            g_tasks[i].state = T_READY;
            g_tasks[i].kind  = kind;
            g_tasks[i].step  = 0;
            g_tasks[i].limit = limit;
            g_tasks[i].acc   = (kind == 2) ? 1 : 0;
            strcpy_lim(g_tasks[i].name, name, 16);
            return i;
        }
    }
    return -1;
}

static void cmd_ps(void) {
    prints("TID  NAME        STATE   STEP\n");
    for (int i = 0; i < MAX_TASKS; i++) {
        if (g_tasks[i].state != T_FREE) {
            print_int(i);
            prints("    ");
            prints(g_tasks[i].name);
            int pad = 12 - strlen_c(g_tasks[i].name);
            for (int k = 0; k < pad; k++) putc(' ');
            switch (g_tasks[i].state) {
                case T_READY: prints("READY   "); break;
                case T_DONE:  prints("DONE    "); break;
                default:      prints("OTHER   "); break;
            }
            print_int(g_tasks[i].step);
            putc('\n');
        }
    }
}

static void cmd_run_tasks(void) {
    task_spawn("alpha", 1, 3);
    task_spawn("beta",  2, 3);
    int active = 1;
    while (active) {
        active = 0;
        for (int i = 1; i < MAX_TASKS; i++) {
            if (g_tasks[i].state == T_READY) {
                active = 1;
                g_tasks[i].step++;
                if (g_tasks[i].kind == 1) g_tasks[i].acc += g_tasks[i].step;
                else                      g_tasks[i].acc *= 2;
                putc('[');
                prints(g_tasks[i].name);
                putc(':');
                print_int(g_tasks[i].acc);
                prints("] ");
                if (g_tasks[i].step >= g_tasks[i].limit) g_tasks[i].state = T_DONE;
            }
        }
    }
    putc('\n');
}

/* -------------------------------------------------------------------------- */
/* 3. Multi-Core SMP Job Dispatcher (Cores 1..N-1 running os/worker.masm)     */
/* -------------------------------------------------------------------------- */
int g_smp_slot = 0;

static void smp_init(void) {
    mux_map(2, TILE_MBOX0 + 1, 0); /* Window 2 @ 0x30000 -> Mailbox 1 (results) */
    g_smp_slot = 0;
}

static int smp_submit(int op, int a, int b) {
    int slot = g_smp_slot;
    g_smp_slot = (g_smp_slot + 1) & 15;
    int desc = SHRAM_BASE + 256 + (slot << 3);
    poke(desc + 0, op);
    poke(desc + 1, a);
    poke(desc + 2, b);
    poke(MBOX0_BASE + 0, slot); /* TX to Mailbox 0 */
    return slot;
}

static void smp_run_one(int op, int a, int b) {
    if (peek(CORE_CNT_ADDR) < 2) {
        prints("SMP requires >= 2 cores\n");
        return;
    }
    smp_submit(op, a, b);
    int done_slot = peek(MBOX1_BASE + 1); /* blocking RX from Mailbox 1 */
    int desc = SHRAM_BASE + 256 + (done_slot << 3);
    int res = peek(desc + 3);
    int wid = peek(desc + 4);
    prints("[Core ");
    print_int(wid);
    prints("] result = ");
    print_int(res);
    putc('\n');
}

static void smp_shutdown(void) {
    int ncores = peek(CORE_CNT_ADDR);
    for (int i = 1; i < ncores; i++) {
        smp_submit(OP_HALT, 0, 0);
    }
}

/* -------------------------------------------------------------------------- */
/* 4. Hardware DMA Engine Self-Test (Tile 0x500)                              */
/* -------------------------------------------------------------------------- */
static void cmd_dma(void) {
    mux_map(3, TILE_DMA, 0); /* Window 3 @ 0x40000 -> DMA */
    /* FILL 16 words at SHRAM+0 with 77 */
    poke(DMA_BASE + 0, 77);
    poke(DMA_BASE + 1, 0);
    poke(DMA_BASE + 2, 16);
    poke(DMA_BASE + 3, 2); /* FILL */
    peek(DMA_BASE + 5);    /* WAIT */
    /* COPY 16 words SHRAM+0 -> SHRAM+32 */
    poke(DMA_BASE + 0, 0);
    poke(DMA_BASE + 1, 32);
    poke(DMA_BASE + 2, 16);
    poke(DMA_BASE + 3, 1); /* COPY */
    peek(DMA_BASE + 5);    /* WAIT */
    int ok = (peek(SHRAM_BASE + 32) == 77 && peek(SHRAM_BASE + 47) == 77);
    prints(ok ? "DMA OK (16w fill+copy verified)\n" : "DMA FAIL\n");
}

/* -------------------------------------------------------------------------- */
/* 5. Framebuffer System Dashboard (Tile 0x800, 256x192 RGB)                  */
/* -------------------------------------------------------------------------- */
static void fb_rect(int x, int y, int w, int h, int col) {
    poke(FB_BASE + 4, x);
    poke(FB_BASE + 5, y);
    poke(FB_BASE + 6, w);
    poke(FB_BASE + 7, h);
    poke(FB_BASE + 8, col);
    poke(FB_BASE + 2, 3);
}

static void fb_text(const char *s, int x, int y, int fg) {
    poke(FB_BASE + 4, x);
    poke(FB_BASE + 5, y);
    poke(FB_BASE + 8, fg);
    poke(FB_BASE + 9, 0x01000000); /* transparent bg */
    while (*s) {
        poke(FB_BASE + 10, *s++);
        poke(FB_BASE + 2, 4); /* DRAW_CHAR */
    }
}

static void cmd_gui(void) {
    mux_map(4, TILE_FB, 0); /* Window 4 @ 0x50000 -> Display Tile */
    /* Clear background */
    poke(FB_BASE + 8, 0x101828);
    poke(FB_BASE + 2, 2);
    /* Top header bar */
    fb_rect(0, 0, 256, 16, 0x1E3A5F);
    fb_text("MAYN-C-OS v0.1 Dashboard", 8, 4, 0x38BDF8);
    /* System card */
    fb_rect(8, 24, 240, 56, 0x1D2939);
    fb_text("CPU: MAYN Multi-Core SoC", 16, 32, 0xE2E8F0);
    fb_text("Kernel: Pure C (mayn_cc -O2)", 16, 46, 0x4ADE80);
    fb_text("Subsystems: RAMFS SMP DMA GUI", 16, 60, 0xFACC15);
    /* Files card */
    fb_rect(8, 88, 240, 92, 0x1D2939);
    fb_text("RAMFS Files:", 16, 96, 0x38BDF8);
    int y = 112;
    for (int i = 0; i < MAX_FILES; i++) {
        if (g_files[i].used && y < 172) {
            fb_text(g_files[i].name, 20, y, 0xFFFFFF);
            fb_text(g_files[i].data, 108, y, 0x94A3B8);
            y += 12;
        }
    }
    poke(FB_BASE + 2, 1); /* PRESENT */
    prints("GUI dashboard rendered (frame ");
    print_int(peek(FB_BASE + 3));
    prints(")\n");
}

/* -------------------------------------------------------------------------- */
/* 6. Main Kernel & Interactive Shell                                         */
/* -------------------------------------------------------------------------- */
int main(void) {
    fs_init();
    sched_init();
    smp_init();
    fs_write("welcome.txt", "Hello from MAYN-C-OS!");

    prints("=== MAYN-C-OS v0.1 (");
    print_int(peek(CORE_CNT_ADDR));
    prints(" cores) ===\n");

    char line[96];
    char *argv[4];
    int running = 1;

    while (running) {
        prints("cos> ");
        int len = readline(line, 96);
        if (len < 0) break;
        if (len == 0) continue;

        /* Check 'write <name> <rest of line>' before splitting */
        int is_write = (line[0] == 'w' && line[1] == 'r' && line[2] == 'i' &&
                        line[3] == 't' && line[4] == 'e' && line[5] == ' ');
        int argc = split_args(line, argv, is_write ? 3 : 4, is_write);
        if (argc == 0) continue;

        if (streq(argv[0], "help")) {
            prints("Commands: help info ls write cat rm ps run smp dma calc gui halt\n");
        } else if (streq(argv[0], "info")) {
            prints("Core "); print_int(peek(CORE_ID_ADDR));
            prints(" of ");    print_int(peek(CORE_CNT_ADDR));
            prints(" | cycles="); print_int(cycles());
            putc('\n');
        } else if (streq(argv[0], "ls")) {
            cmd_ls();
        } else if (streq(argv[0], "write") && argc >= 3) {
            if (fs_write(argv[1], argv[2]) < 0) prints("RAMFS full\n");
            else prints("OK\n");
        } else if (streq(argv[0], "cat") && argc >= 2) {
            int idx = fs_find(argv[1]);
            if (idx < 0) prints("Not found\n");
            else { prints(g_files[idx].data); putc('\n'); }
        } else if (streq(argv[0], "rm") && argc >= 2) {
            int idx = fs_find(argv[1]);
            if (idx < 0) prints("Not found\n");
            else { g_files[idx].used = 0; prints("Removed\n"); }
        } else if (streq(argv[0], "ps")) {
            cmd_ps();
        } else if (streq(argv[0], "run")) {
            cmd_run_tasks();
        } else if (streq(argv[0], "smp") && argc >= 4) {
            int op = streq(argv[1], "add") ? OP_ADD :
                     streq(argv[1], "sub") ? OP_SUB :
                     streq(argv[1], "mul") ? OP_MUL : OP_XOR;
            smp_run_one(op, parse_int(argv[2]), parse_int(argv[3]));
        } else if (streq(argv[0], "dma")) {
            cmd_dma();
        } else if (streq(argv[0], "calc") && argc >= 4) {
            int a = parse_int(argv[1]);
            int b = parse_int(argv[3]);
            int opch = argv[2][0];
            int r = 0;
            switch (opch) {
                case '+': r = a + b; break;
                case '-': r = a - b; break;
                case '*': r = a * b; break;
                case '/': r = (b != 0) ? (a / b) : 0; break;
                case '%': r = (b != 0) ? (a % b) : 0; break;
                default: break;
            }
            print_int(r);
            putc('\n');
        } else if (streq(argv[0], "gui")) {
            cmd_gui();
        } else if (streq(argv[0], "halt") || streq(argv[0], "exit")) {
            running = 0;
        } else {
            prints("Unknown command: ");
            prints(argv[0]);
            putc('\n');
        }
    }

    smp_shutdown();
    prints("MAYN-C-OS halted.\n");
    return 0;
}
