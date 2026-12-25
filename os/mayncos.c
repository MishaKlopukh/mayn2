/*
 * MAYN-C-OS v0.2 — Multi-Core Self-Hosting C OS for MAYN64 & MAYN32
 *
 * Subsystems:
 *   1. Interactive Command Shell + Batch Script Runner (`exec <file>`)
 *   2. RAM Filesystem (RAMFS, 8 files, up to 192 chars/file)
 *   3. Persistent Block Disk Storage (`disksave` / `diskload`, Tile 0x400)
 *   4. Dynamic Heap Allocator (`kmalloc` / `kfree` / `mem`)
 *   5. Cooperative Round-Robin Task Scheduler (`ps` / `run`)
 *   6. 4-Core SMP Job Dispatcher (`smp`, Cores 1..3 via Mailboxes)
 *   7. Hardware DMA (`dma`), Hardware Divider (`div`), & IEEE-754 FPU (`fpu`)
 *   8. Framebuffer System Dashboard (`gui`, Tile 0x800, 256x192 RGB)
 *   9. On-Chip Self-Hosting Native C Compiler (`cc <file.c>`)!
 */

#include "mayn.h"

/* Local MMIO addresses */
#define CORE_ID_ADDR   12
#define CORE_CNT_ADDR  13

/* Muxer window base addresses (win_size = 0x10000) */
#define SHRAM_BASE     0x10000
#define MBOX0_BASE     0x20000
#define MBOX1_BASE     0x30000
#define AUX_BASE       0x40000  /* dynamically remapped for DMA / BLK / DIV / FPU */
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
        a++; b++;
    }
    return *a == *b;
}

static void strcpy_lim(char *dst, const char *src, int max_len) {
    int i = 0;
    while (src[i] && i < max_len - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static int strlen_c(const char *s) {
    int n = 0;
    while (s[n]) n++;
    return n;
}

static int parse_int(const char *s) {
    int neg = 0, v = 0;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}

static int readline(char *buf, int max_len) {
    int n = 0;
    for (;;) {
        int ch = getc();
        if (ch == 0) {
            if (n == 0) return -1;
            break;
        }
        if (ch == '\r') continue;
        if (ch == '\n') break;
        if (n < max_len - 1) buf[n++] = ch;
    }
    buf[n] = 0;
    return n;
}

static int split_args(char *line, char **argv, int max_args, int keep_tail) {
    int argc = 0;
    char *p = line;
    while (*p && argc < max_args) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        argv[argc++] = p;
        if (keep_tail && argc == max_args) break;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) { *p = 0; p++; }
    }
    return argc;
}

/* Include our On-Chip Native C-Subset Compiler! */
#include "os_cc.h"

/* -------------------------------------------------------------------------- */
/* 1. Dynamic Heap Allocator (First-Fit with Coalescing)                      */
/* -------------------------------------------------------------------------- */
#define HEAP_WORDS 2048
int g_heap[HEAP_WORDS]; /* Each block: [0]=size (words), [1]=free (1/0), [2..]=payload */

static void heap_init(void) {
    g_heap[0] = HEAP_WORDS - 2;
    g_heap[1] = 1;
}

static int *kmalloc(int words) {
    if (words <= 0) return 0;
    int off = 0;
    while (off < HEAP_WORDS) {
        int bsz = g_heap[off];
        int is_free = g_heap[off + 1];
        if (is_free && bsz >= words) {
            if (bsz >= words + 4) {
                g_heap[off] = words;
                g_heap[off + 1] = 0;
                int nxt = off + 2 + words;
                g_heap[nxt] = bsz - words - 2;
                g_heap[nxt + 1] = 1;
            } else {
                g_heap[off + 1] = 0;
            }
            return &g_heap[off + 2];
        }
        off += 2 + bsz;
    }
    return 0;
}

static void kfree(int *ptr) {
    if (!ptr) return;
    int off = (int)ptr - (int)g_heap - 2;
    if (off < 0 || off >= HEAP_WORDS) return;
    g_heap[off + 1] = 1;
    /* Coalesce adjacent free blocks */
    int p = 0;
    while (p < HEAP_WORDS) {
        int bsz = g_heap[p];
        int nxt = p + 2 + bsz;
        if (g_heap[p + 1] && nxt < HEAP_WORDS && g_heap[nxt + 1]) {
            g_heap[p] = bsz + 2 + g_heap[nxt];
        } else {
            p = nxt;
        }
    }
}

static void cmd_mem(void) {
    int used = 0, avail = 0, blks = 0;
    int p = 0;
    while (p < HEAP_WORDS) {
        int bsz = g_heap[p];
        if (g_heap[p + 1]) avail += bsz;
        else               used  += bsz;
        blks++;
        p += 2 + bsz;
    }
    prints("Heap: used="); print_int(used);
    prints(" free=");      print_int(avail);
    prints(" blocks=");    print_int(blks);
    putc('\n');
}

/* -------------------------------------------------------------------------- */
/* 2. RAM Filesystem (RAMFS) + Persistent Block Disk (Tile 0x400)             */
/* -------------------------------------------------------------------------- */
#define MAX_FILES 8
#define NAME_LEN  16
#define DATA_LEN  192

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

/* Persist all 8 RAMFS entries to Block Device LBAs 0..7 (1 block = 256 words) */
static void cmd_disksave(void) {
    mux_map(3, TILE_BLK, 0);
    int saved = 0;
    for (int i = 0; i < MAX_FILES; i++) {
        int buf = AUX_BASE + 256;
        poke(buf + 0, g_files[i].used ? 0xC05F : 0); /* magic header */
        poke(buf + 1, g_files[i].len);
        for (int k = 0; k < NAME_LEN; k++) poke(buf + 2 + k, g_files[i].name[k]);
        for (int k = 0; k < DATA_LEN; k++) poke(buf + 18 + k, g_files[i].data[k]);
        poke(AUX_BASE + 0, i); /* LBA = i */
        poke(AUX_BASE + 1, 2); /* CMD = WRITE */
        if (g_files[i].used) saved++;
    }
    prints("Disk: saved "); print_int(saved); prints(" files\n");
}

static void cmd_diskload(void) {
    mux_map(3, TILE_BLK, 0);
    int loaded = 0;
    for (int i = 0; i < MAX_FILES; i++) {
        poke(AUX_BASE + 0, i); /* LBA = i */
        poke(AUX_BASE + 1, 1); /* CMD = READ */
        int buf = AUX_BASE + 256;
        if (peek(buf + 0) == 0xC05F) {
            g_files[i].used = 1;
            g_files[i].len  = peek(buf + 1);
            for (int k = 0; k < NAME_LEN; k++) g_files[i].name[k] = peek(buf + 2 + k);
            for (int k = 0; k < DATA_LEN; k++) g_files[i].data[k] = peek(buf + 18 + k);
            loaded++;
        } else {
            g_files[i].used = 0;
        }
    }
    prints("Disk: loaded "); print_int(loaded); prints(" files\n");
}

/* -------------------------------------------------------------------------- */
/* 3. Cooperative Round-Robin Task Scheduler                                  */
/* -------------------------------------------------------------------------- */
#define MAX_TASKS 4

enum TaskState { T_FREE = 0, T_READY = 1, T_DONE = 2 };

typedef struct Task {
    int  state;
    int  kind;
    int  step;
    int  limit;
    int  acc;
    char name[16];
} Task;

Task g_tasks[MAX_TASKS];

static void sched_init(void) {
    for (int i = 0; i < MAX_TASKS; i++) g_tasks[i].state = T_FREE;
    g_tasks[0].state = T_READY;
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
            print_int(i); prints("    "); prints(g_files[0].used ? g_tasks[i].name : g_tasks[i].name);
            int pad = 12 - strlen_c(g_tasks[i].name);
            for (int k = 0; k < pad; k++) putc(' ');
            switch (g_tasks[i].state) {
                case T_READY: prints("READY   "); break;
                case T_DONE:  prints("DONE    "); break;
                default:      prints("OTHER   "); break;
            }
            print_int(g_tasks[i].step); putc('\n');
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
                putc('['); prints(g_tasks[i].name); putc(':');
                print_int(g_tasks[i].acc); prints("] ");
                if (g_tasks[i].step >= g_tasks[i].limit) g_tasks[i].state = T_DONE;
            }
        }
    }
    putc('\n');
}

/* -------------------------------------------------------------------------- */
/* 4. Multi-Core SMP + Hardware DMA + Hardware Divider + FPU                  */
/* -------------------------------------------------------------------------- */
int g_smp_slot = 0;

static void smp_init(void) {
    mux_map(2, TILE_MBOX0 + 1, 0);
    g_smp_slot = 0;
}

static int smp_submit(int op, int a, int b) {
    int slot = g_smp_slot;
    g_smp_slot = (g_smp_slot + 1) & 15;
    int desc = SHRAM_BASE + 256 + (slot << 3);
    poke(desc + 0, op);
    poke(desc + 1, a);
    poke(desc + 2, b);
    poke(MBOX0_BASE + 0, slot);
    return slot;
}

static void smp_run_one(int op, int a, int b) {
    if (peek(CORE_CNT_ADDR) < 2) { prints("SMP requires >= 2 cores\n"); return; }
    smp_submit(op, a, b);
    int done_slot = peek(MBOX1_BASE + 1);
    int desc = SHRAM_BASE + 256 + (done_slot << 3);
    prints("[Core "); print_int(peek(desc + 4));
    prints("] result = "); print_int(peek(desc + 3)); putc('\n');
}

static void smp_shutdown(void) {
    int ncores = peek(CORE_CNT_ADDR);
    for (int i = 1; i < ncores; i++) smp_submit(OP_HALT, 0, 0);
}

static void cmd_dma(void) {
    mux_map(3, TILE_DMA, 0);
    poke(AUX_BASE + 0, 77); poke(AUX_BASE + 1, 0); poke(AUX_BASE + 2, 16); poke(AUX_BASE + 3, 2);
    peek(AUX_BASE + 5);
    poke(AUX_BASE + 0, 0);  poke(AUX_BASE + 1, 32); poke(AUX_BASE + 2, 16); poke(AUX_BASE + 3, 1);
    peek(AUX_BASE + 5);
    int ok = (peek(SHRAM_BASE + 32) == 77 && peek(SHRAM_BASE + 47) == 77);
    prints(ok ? "DMA OK (16w fill+copy)\n" : "DMA FAIL\n");
}

static void cmd_hwdiv(int a, int b) {
    mux_map(3, TILE_DIV, 0);
    poke(AUX_BASE + 0, a);
    poke(AUX_BASE + 1, b);
    prints("HW-DIV: q="); print_int(peek(AUX_BASE + 6));
    prints(" r=");       print_int(peek(AUX_BASE + 7)); putc('\n');
}

static void cmd_fpu_demo(void) {
    mux_map(3, TILE_FPU, 0);
    poke(AUX_BASE + 0, 10); int f10 = peek(AUX_BASE + 8); /* itof(10) */
    poke(AUX_BASE + 0, 4);  int f4  = peek(AUX_BASE + 8); /* itof(4) */
    poke(AUX_BASE + 0, 6);  int f6  = peek(AUX_BASE + 8); /* itof(6) */
    poke(AUX_BASE + 0, 2);  int f2  = peek(AUX_BASE + 8); /* itof(2) */
    poke(AUX_BASE + 0, f10); poke(AUX_BASE + 1, f4); int f14 = peek(AUX_BASE + 4); /* 10+4 */
    poke(AUX_BASE + 0, f14); poke(AUX_BASE + 1, f6); int f84 = peek(AUX_BASE + 6); /* 14*6 */
    poke(AUX_BASE + 0, f84); poke(AUX_BASE + 1, f2); int f42 = peek(AUX_BASE + 7); /* 84/2 */
    poke(AUX_BASE + 0, f42);
    prints("HW-FPU: ((10+4)*6)/2 = "); print_int(peek(AUX_BASE + 9)); putc('\n');
}

/* -------------------------------------------------------------------------- */
/* 5. Framebuffer System Dashboard (Tile 0x800)                               */
/* -------------------------------------------------------------------------- */
static void fb_rect(int x, int y, int w, int h, int col) {
    poke(FB_BASE + 4, x); poke(FB_BASE + 5, y);
    poke(FB_BASE + 6, w); poke(FB_BASE + 7, h);
    poke(FB_BASE + 8, col); poke(FB_BASE + 2, 3);
}

static void fb_text(const char *s, int x, int y, int fg) {
    poke(FB_BASE + 4, x); poke(FB_BASE + 5, y);
    poke(FB_BASE + 8, fg); poke(FB_BASE + 9, 0x01000000);
    while (*s) { poke(FB_BASE + 10, *s++); poke(FB_BASE + 2, 4); }
}

static void cmd_gui(void) {
    mux_map(4, TILE_FB, 0);
    poke(FB_BASE + 8, 0x101828); poke(FB_BASE + 2, 2);
    fb_rect(0, 0, 256, 16, 0x1E3A5F);
    fb_text("MAYN-C-OS v0.2 (Self-Hosting)", 8, 4, 0x38BDF8);
    fb_rect(8, 24, 240, 56, 0x1D2939);
    fb_text("Kernel: Pure C + On-Chip JIT", 16, 32, 0x4ADE80);
    fb_text("Heap + DiskFS + SMP + DMA",    16, 46, 0xE2E8F0);
    fb_text("HW Divider + IEEE-754 FPU",    16, 60, 0xFACC15);
    fb_rect(8, 88, 240, 92, 0x1D2939);
    fb_text("RAMFS Files:", 16, 96, 0x38BDF8);
    int y = 112;
    for (int i = 0; i < MAX_FILES; i++) {
        if (g_files[i].used && y < 172) {
            fb_text(g_files[i].name, 20, y, 0xFFFFFF);
            y += 12;
        }
    }
    poke(FB_BASE + 2, 1);
    prints("GUI dashboard rendered (frame ");
    print_int(peek(FB_BASE + 3)); prints(")\n");
}

/* -------------------------------------------------------------------------- */
/* 6. Command Dispatcher & Interactive Shell                                  */
/* -------------------------------------------------------------------------- */
int g_running = 1;

static void dispatch_line(char *line) {
    char *argv[4];
    int is_write = (line[0] == 'w' && line[1] == 'r' && line[2] == 'i' &&
                    line[3] == 't' && line[4] == 'e' && line[5] == ' ');
    int argc = split_args(line, argv, is_write ? 3 : 4, is_write);
    if (argc == 0) return;

    if (streq(argv[0], "help")) {
        prints("help info mem ls write cat rm disksave diskload cc ps run smp dma div fpu gui halt\n");
    } else if (streq(argv[0], "info")) {
        prints("Core "); print_int(peek(CORE_ID_ADDR));
        prints(" of ");    print_int(peek(CORE_CNT_ADDR));
        prints(" | cycles="); print_int(cycles()); putc('\n');
    } else if (streq(argv[0], "mem")) {
        int *p = kmalloc(64);
        cmd_mem();
        kfree(p);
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
    } else if (streq(argv[0], "disksave")) {
        cmd_disksave();
    } else if (streq(argv[0], "diskload")) {
        cmd_diskload();
    } else if (streq(argv[0], "cc") && argc >= 2) {
        int idx = fs_find(argv[1]);
        if (idx < 0) prints("cc: file not found\n");
        else oc_compile_and_run(g_files[idx].data);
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
    } else if (streq(argv[0], "div") && argc >= 3) {
        cmd_hwdiv(parse_int(argv[1]), parse_int(argv[2]));
    } else if (streq(argv[0], "fpu")) {
        cmd_fpu_demo();
    } else if (streq(argv[0], "gui")) {
        cmd_gui();
    } else if (streq(argv[0], "halt") || streq(argv[0], "exit")) {
        g_running = 0;
    } else {
        prints("Unknown: "); prints(argv[0]); putc('\n');
    }
}

int main(void) {
    heap_init();
    fs_init();
    sched_init();
    smp_init();
    fs_write("welcome.txt", "MAYN-C-OS v0.2!");
    fs_write("sum.c", "int main() { int s = 0; int i = 1; while (i <= 10) { s = s + i; i = i + 1; } return s; }");

    prints("=== MAYN-C-OS v0.2 (");
    print_int(peek(CORE_CNT_ADDR));
    prints(" cores, on-chip C JIT) ===\n");

    char line[224];
    while (g_running) {
        prints("cos> ");
        int len = readline(line, 224);
        if (len < 0) break;
        if (len == 0) continue;
        dispatch_line(line);
    }

    smp_shutdown();
    prints("MAYN-C-OS halted.\n");
    return 0;
}
