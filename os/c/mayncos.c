/*
 * MAYN-C-OS v0.3 — Modular Multi-Core Operating System for MAYN64 & MAYN32
 *
 * Layered Architecture:
 *   std/mayn.h, string.h, math.h, gfx.h   — Standard C Hardware & Runtime Libraries
 *   os/c/kernel/kmem.h                    — Coalescing First-Fit Kernel Heap
 *   os/c/kernel/fs.h                      — RAMFS + Persistent Block Disk (Tile 0x400)
 *   os/c/kernel/proc.h                    — Shared System Control, Multi-Core IPI, SMP, Tasks
 *   os/c/drivers/dma.h                    — Hardware DMA Engine Driver (Tile 0x500)
 *   os/c/os_cc.h                          — On-Chip Self-Hosting Native C JIT Compiler
 *   os/c/apps/apps.h                      — Built-in User Programs (sysmon, bench, coreboot, mandel)
 */

#include "mayn.h"
#include "string.h"
#include "math.h"
#include "gfx.h"

#include "kernel/kmem.h"
#include "kernel/fs.h"
#include "kernel/resource.h"
#include "kernel/proc.h"
#include "drivers/dma.h"
#include "os_cc.h"
#include "apps/apps.h"

/* ============================================================================
 * Interactive Shell & Multi-Program Command Dispatcher
 * ============================================================================ */

static int read_line(char *buf, int cap) {
    int n = 0;
    for (;;) {
        int c = getc();
        if (c == 0 || c == -1) return n;
        if (c == '\r') continue;
        if (c == '\n') { buf[n] = 0; return n; }
        if (n < cap - 1) buf[n++] = c;
    }
}

static void exec_cmd(char *line) {
    while (*line == ' ') line++;
    if (*line == 0) return;

    if (m_strcmp(line, "help") == 0) {
        prints("Commands: help info cores mem ls cat write rm cc <f.c> [out] exec <bin>\n");
        prints("          disksave diskload ps preempt smp coreboot [cid] dma div fpu bench gui mandel halt\n");
        return;
    }
    if (m_strcmp(line, "info") == 0) {
        prints("Core "); print_int(core_id());
        prints(" of "); print_int(core_count());
        prints(" | cycles="); print_int(peek(MMIO_TIMER_CYCLES));
        putc('\n');
        return;
    }
    if (m_strcmp(line, "cores") == 0) { app_cores(); return; }
    if (m_strcmp(line, "mem") == 0)   { kmem_report(); return; }
    if (m_strcmp(line, "ls") == 0)    { fs_list(); return; }

    if (m_strncmp(line, "cat ", 4) == 0) {
        int idx = fs_find(line + 4);
        if (idx < 0) prints("Not found\n");
        else prints(fs_files[idx].data);
        return;
    }
    if (m_strncmp(line, "rm ", 3) == 0) {
        if (fs_delete(line + 3) < 0) prints("Not found\n");
        else prints("OK\n");
        return;
    }
    if (m_strncmp(line, "write ", 6) == 0) {
        char *p = line + 6;
        char name[FS_NAME_MAX];
        int i = 0;
        while (*p && *p != ' ' && i < FS_NAME_MAX - 1) name[i++] = *p++;
        name[i] = 0;
        if (*p == ' ') p++;
        if (fs_write(name, p) < 0) prints("FS full\n");
        else prints("OK\n");
        return;
    }
    if (m_strncmp(line, "cc ", 3) == 0) {
        char *p = line + 3;
        char src_name[FS_NAME_MAX], out_name[FS_NAME_MAX];
        int i = 0;
        while (*p && *p != ' ' && i < FS_NAME_MAX - 1) src_name[i++] = *p++;
        src_name[i] = 0;
        while (*p == ' ') p++;
        i = 0;
        while (*p && *p != ' ' && i < FS_NAME_MAX - 1) out_name[i++] = *p++;
        out_name[i] = 0;

        int idx = fs_find(src_name);
        if (idx < 0) { prints("cc: file not found\n"); return; }
        if (out_name[0] != 0) {
            /* AOT compile to persistent executable in RAMFS */
            int bidx = fs_alloc_bin(out_name);
            if (bidx < 0) { prints("cc: FS full\n"); return; }
            int nw = oc_compile_exe_to(fs_files[idx].data, fs_files[bidx].bin, FS_DATA_MAX);
            if (nw < 0) { fs_files[bidx].used = 0; return; }
            fs_files[bidx].size = nw;
            prints("Saved executable: "); prints(out_name); putc('\n');
        } else {
            oc_compile_and_run(fs_files[idx].data);
        }
        return;
    }
    if (m_strncmp(line, "exec ", 5) == 0) {
        int idx = fs_find(line + 5);
        if (idx < 0 || !fs_files[idx].is_bin) {
            prints("exec: binary not found\n");
            return;
        }
        int *img = fs_files[idx].bin;
        int *entry = img;
        int nreq = 0;
        resource_req_t req[MEXE_MAX_REQ];
        if (img[0] == MEXE_MAGIC && img[1] == MEXE_VERSION) {
            int i;
            nreq = img[4];
            if (nreq < 0 || nreq > MEXE_MAX_REQ || img[2] > fs_files[idx].size) {
                prints("exec: invalid image\n"); return;
            }
            for (i = 0; i < nreq; i++) {
                int *p = &img[6 + i * MEXE_REQ_WORDS];
                req[i].class_id = p[0]; req[i].minimum = p[1]; req[i].preferred = p[2];
                req[i].maximum = p[3]; req[i].first_window = p[4] == 255 ? RES_ANY_WINDOW : p[4];
                req[i].flags = p[5]; req[i].capabilities = p[6];
            }
            entry = img + img[3];
        }
        if (resource_bind(0, req, nreq) < 0) { prints("exec: resources unavailable\n"); return; }
        int res = call_addr((int)entry);
        resource_release(0);
        prints("=> "); print_int(res); putc('\n');
        return;
    }
    if (m_strcmp(line, "disksave") == 0) {
        int n = fs_disk_save();
        if (n < 0) prints("Disk: error\n");
        else { prints("Disk: saved "); print_int(n); prints(" files\n"); }
        return;
    }
    if (m_strcmp(line, "diskload") == 0) {
        int n = fs_disk_load();
        if (n < 0) prints("Disk: no image\n");
        else { prints("Disk: loaded "); print_int(n); prints(" files\n"); }
        return;
    }
    if (m_strcmp(line, "ps") == 0)      { proc_list(); return; }
    if (m_strcmp(line, "preempt") == 0 || m_strcmp(line, "run") == 0) { app_preempt(); return; }

    if (m_strcmp(line, "smp") == 0 || m_strncmp(line, "smp ", 4) == 0) {
        if (core_count() < 2) { prints("SMP: need >=2 cores\n"); return; }
        int op = 3, a = 6, b = 7; /* default: mul 6 7 = 42 */
        if (m_strncmp(line, "smp ", 4) == 0) {
            char *p = line + 4;
            if (m_strncmp(p, "add ", 4) == 0)      { op = 1; p += 4; }
            else if (m_strncmp(p, "sub ", 4) == 0) { op = 2; p += 4; }
            else if (m_strncmp(p, "mul ", 4) == 0) { op = 3; p += 4; }
            else if (m_strncmp(p, "xor ", 4) == 0) { op = 4; p += 4; }
            a = m_atoi(p);
            while (*p && *p != ' ') p++;
            while (*p == ' ') p++;
            if (*p) b = m_atoi(p);
        }
        int wid = 1;
        int res = smp_run_op(op, a, b, &wid);
        prints("[Core "); print_int(wid); prints("] result = "); print_int(res); putc('\n');
        return;
    }
    if (m_strcmp(line, "coreboot") == 0) {
        app_coreboot(core_count() >= 3 ? 2 : 1);
        return;
    }
    if (m_strncmp(line, "coreboot ", 9) == 0) {
        app_coreboot(m_atoi(line + 9));
        return;
    }
    if (m_strcmp(line, "dma") == 0) {
        dma_fill(0x100, 16, 0x1234);
        dma_copy(0x100, 0x120, 16);
        if (peek(SHRAM_BASE + 0x120) == 0x1234 && peek(SHRAM_BASE + 0x12F) == 0x1234) {
            prints("DMA OK (16w fill+copy)\n");
        } else {
            prints("DMA FAIL\n");
        }
        return;
    }
    if (m_strcmp(line, "div") == 0 || m_strncmp(line, "div ", 4) == 0) {
        int a = 1000, b = 23;
        if (m_strncmp(line, "div ", 4) == 0) {
            char *p = line + 4;
            a = m_atoi(p);
            while (*p && *p != ' ') p++;
            while (*p == ' ') p++;
            if (*p) b = m_atoi(p);
        }
        prints("HW-DIV: q="); print_int(hw_sdiv(a, b));
        prints(" r="); print_int(hw_smod(a, b)); putc('\n');
        return;
    }
    if (m_strcmp(line, "fpu") == 0) {
        int fa = fpu_itof(10), fb = fpu_itof(4), fc = fpu_itof(6), fd = fpu_itof(2);
        int res = fpu_ftoi(fpu_div(fpu_mul(fpu_add(fa, fb), fc), fd));
        prints("HW-FPU: ((10+4)*6)/2 = "); print_int(res); putc('\n');
        return;
    }
    if (m_strcmp(line, "bench") == 0)  { app_bench(); return; }
    if (m_strcmp(line, "gui") == 0 || m_strcmp(line, "sysmon") == 0) { app_sysmon(); return; }
    if (m_strcmp(line, "mandel") == 0) { app_mandel(); return; }

    if (m_strcmp(line, "halt") == 0) {
        smp_shutdown_workers();
        prints("MAYN-C-OS halted.\n");
        halt();
    }

    prints("Unknown command: "); prints(line); putc('\n');
}

int main(void) {
    kmem_init();
    fs_init_defaults();
    proc_init();

    /* Reserve a small kernel scratch buffer so `mem` shows live kernel allocation */
    int *kbuf = kmalloc(64);
    if (kbuf) kbuf[0] = 0;

    prints("=== MAYN-C-OS v0.3 (");
    print_int(core_count());
    prints(" cores, preemptive kernel + AOT C compiler) ===\n");

    char line[224];
    for (;;) {
        prints("cos> ");
        int len = read_line(line, 224);
        if (len == 0 && line[0] == 0) {
            /* EOF on stdin -> clean shutdown */
            smp_shutdown_workers();
            prints("MAYN-C-OS halted.\n");
            halt();
        }
        exec_cmd(line);
    }
    return 0;
}
