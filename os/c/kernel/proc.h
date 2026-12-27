#ifndef MAYNCOS_PROC_H
#define MAYNCOS_PROC_H

#include "mayn.h"
#include "string.h"

/* ============================================================================
 * Multi-Core Control & IPI (shared System Control Tile 0x380), SMP Dispatch, and
 * Real Hardware-Timer Preemptive Multitasking Scheduler (INT_PERIOD + INT_RETI)
 * ============================================================================ */

#define PROC_WIN        2
#define PROC_BASE       (3 * WIN_SIZE)
#define MBOX0_BASE      (2 * WIN_SIZE)
#define SMP_JOB_BASE    (SHRAM_BASE + 0x100)

/* ---- Hardware Core Control & IPI API (per-core blocks in Tile 0x380) ---- */

static void core_ctrl_map(int cid) {
    (void)cid;
    mux_map(PROC_WIN, TILE_SYSCTRL, 0);
}

static int core_ctrl_reg(int cid, int reg) {
    return PROC_BASE + SYS_CORE_BASE + cid * SYS_CORE_STRIDE + reg;
}

static void core_hold_reset(int cid)    { core_ctrl_map(cid); poke(core_ctrl_reg(cid, CCTRL_RST), 1); }
static void core_release_reset(int cid) { core_ctrl_map(cid); poke(core_ctrl_reg(cid, CCTRL_RST), 0); }
static int  core_is_halted(int cid)     { core_ctrl_map(cid); return peek(core_ctrl_reg(cid, CCTRL_HALTED)); }
static void core_send_ipi(int cid, int mask) { core_ctrl_map(cid); poke(core_ctrl_reg(cid, CCTRL_IPI), mask); }

static void core_boot_program(int cid, int *code, int n_words, int entry_addr,
                              int irq_vec, int irq_en) {
    int i;
    core_ctrl_map(cid);
    poke(core_ctrl_reg(cid, CCTRL_RST), 1);
    poke(core_ctrl_reg(cid, CCTRL_LOAD_ADDR), 0);
    poke(core_ctrl_reg(cid, CCTRL_LOAD_DATA), entry_addr);
    poke(core_ctrl_reg(cid, CCTRL_LOAD_ADDR), entry_addr);
    for (i = 0; i < n_words; i++) poke(core_ctrl_reg(cid, CCTRL_LOAD_DATA), code[i]);
    if (irq_vec != 0) {
        poke(core_ctrl_reg(cid, CCTRL_INT_VEC), irq_vec);
        poke(core_ctrl_reg(cid, CCTRL_INT_EN), irq_en);
    }
    poke(core_ctrl_reg(cid, CCTRL_RST), 0);
}

/* ---- Mailbox SMP Worker Dispatch (Cores running os/worker.masm) ---- */

static int smp_run_op(int op, int a, int b, int *out_wid) {
    int slot = 0;
    int ptr = SMP_JOB_BASE + slot * 8;
    poke(ptr + 0, op);
    poke(ptr + 1, a);
    poke(ptr + 2, b);
    poke(ptr + 3, 0);
    poke(ptr + 4, 0);
    poke(MBOX0_BASE + 0, slot);
    mux_map(PROC_WIN, TILE_MBOX0 + 1, 0);
    int done_slot = peek(PROC_BASE + 1);
    int rptr = SMP_JOB_BASE + done_slot * 8;
    if (out_wid) *out_wid = peek(rptr + 4);
    return peek(rptr + 3);
}

static void smp_shutdown_workers(void) {
    int n = core_count();
    int c;
    int ptr = SMP_JOB_BASE + 7 * 8;
    poke(ptr + 0, 0);
    for (c = 1; c < n; c++) {
        if (!core_is_halted(c)) poke(MBOX0_BASE + 0, 7);
    }
}

/* ============================================================================
 * Real Preemptive Multitasking Scheduler (4 Processes, Private 128-word Stacks)
 *   PID 0 = kernel / shell thread
 *   PID 1..3 = spawned concurrent C processes
 * Saves & restores full hardware context: IP, RP, SP, FP, RA, RB, RC, ALU_A, ALU_B
 * ============================================================================ */

#define MAX_PROCS     4
#define PROC_STK_SIZE 128

int  g_proc_state[MAX_PROCS]; /* 0=DONE/FREE, 1=READY */
char g_proc_name[64];         /* MAX_PROCS * 16 */
int  g_proc_ip[MAX_PROCS];
int  g_proc_rp[MAX_PROCS];
int  g_proc_sp[MAX_PROCS];
int  g_proc_fp[MAX_PROCS];
int  g_proc_ra[MAX_PROCS];
int  g_proc_rb[MAX_PROCS];
int  g_proc_rc[MAX_PROCS];
int  g_proc_alua[MAX_PROCS];
int  g_proc_alub[MAX_PROCS];
int  g_proc_ticks[MAX_PROCS];
int  g_proc_stacks[512];      /* MAX_PROCS * PROC_STK_SIZE */

int  g_cur_pid;
int  g_sched_irqs;
int  g_sched_switches;

/* ISR context-save scratch area + private ISR stack */
int g_isr_ra;
int g_isr_rb;
int g_isr_rc;
int g_isr_sp;
int g_isr_fp;
int g_isr_rp;
int g_isr_alua;
int g_isr_alub;
int g_isr_ip;
int g_isr_stack[64];

static void proc_init(void) {
    int i;
    for (i = 0; i < MAX_PROCS; i++) {
        g_proc_state[i] = 0;
        g_proc_ticks[i] = 0;
        g_proc_name[i * 16] = 0;
    }
    g_proc_state[0] = 1;
    m_strncpy(&g_proc_name[0], "kernel", 16);
    g_cur_pid = 0;
    g_sched_irqs = 0;
    g_sched_switches = 0;
    resource_init();
    mux_context_capture(0);
}

static void proc_exit_current(void) {
    resource_release(g_cur_pid);
    g_proc_state[g_cur_pid] = 0;
    /* Spin until next timer tick preempts away to another READY process */
    while (1) {}
}

static int proc_spawn(const char *name, int entry_addr) {
    int pid;
    for (pid = 1; pid < MAX_PROCS; pid++) {
        if (g_proc_state[pid] == 0) {
            int sp_top = (int)g_proc_stacks + pid * PROC_STK_SIZE + PROC_STK_SIZE - 4;
            m_strncpy(&g_proc_name[pid * 16], name, 16);
            g_proc_ip[pid]    = entry_addr;
            g_proc_rp[pid]    = fn_addr(proc_exit_current);
            g_proc_sp[pid]    = sp_top;
            g_proc_fp[pid]    = sp_top;
            g_proc_ra[pid]    = 0;
            g_proc_rb[pid]    = 0;
            g_proc_rc[pid]    = 0;
            g_proc_alua[pid]  = 0;
            g_proc_alub[pid]  = 0;
            g_proc_ticks[pid] = 0;
            resource_release(pid);
            g_proc_state[pid] = 1;
            return pid;
        }
    }
    return -1;
}

static int proc_any_user_ready(void) {
    int i;
    for (i = 1; i < MAX_PROCS; i++) {
        if (g_proc_state[i] == 1) return 1;
    }
    return 0;
}

/* Called on private g_isr_stack by _cos_preempt_isr */
static void sched_tick_c(void) {
    int cur = g_cur_pid;
    g_proc_ip[cur]   = g_isr_ip;
    g_proc_rp[cur]   = g_isr_rp;
    g_proc_sp[cur]   = g_isr_sp;
    g_proc_fp[cur]   = g_isr_fp;
    g_proc_ra[cur]   = g_isr_ra;
    g_proc_rb[cur]   = g_isr_rb;
    g_proc_rc[cur]   = g_isr_rc;
    g_proc_alua[cur] = g_isr_alua;
    g_proc_alub[cur] = g_isr_alub;
    g_proc_ticks[cur]++;
    g_sched_irqs++;

    /* Round-robin pick next READY process */
    int next = cur;
    int tries;
    for (tries = 1; tries <= MAX_PROCS; tries++) {
        int cand = (cur + tries) & 3;
        if (g_proc_state[cand] == 1) {
            next = cand;
            break;
        }
    }
    if (next != cur) {
        g_sched_switches++;
        g_cur_pid = next;
        mux_context_restore(next);
    }

    g_isr_ip   = g_proc_ip[g_cur_pid];
    g_isr_rp   = g_proc_rp[g_cur_pid];
    g_isr_sp   = g_proc_sp[g_cur_pid];
    g_isr_fp   = g_proc_fp[g_cur_pid];
    g_isr_ra   = g_proc_ra[g_cur_pid];
    g_isr_rb   = g_proc_rb[g_cur_pid];
    g_isr_rc   = g_proc_rc[g_cur_pid];
    g_isr_alua = g_proc_alua[g_cur_pid];
    g_isr_alub = g_proc_alub[g_cur_pid];
}

static void proc_run_preempt(int period) {
    asm("    JMP _cos_isr_end");
    asm("_cos_preempt_isr:");
    asm("    #RA ~> _g_g_isr_ra");
    asm("    #RB ~> _g_g_isr_rb");
    asm("    #RC ~> _g_g_isr_rc");
    asm("    #SP ~> _g_g_isr_sp");
    asm("    #FP ~> _g_g_isr_fp");
    asm("    #RP ~> _g_g_isr_rp");
    asm("    #ALU_A ~> _g_g_isr_alua");
    asm("    #ALU_B ~> _g_g_isr_alub");
    asm("    #0x3D ~> _g_g_isr_ip");
    asm("    1 ~> 0x3A");
    asm("    _g_g_isr_stack + 60 ~> SP");
    asm("    CALL fn_sched_tick_c");
    asm("    1 ~> 0x3A");
    asm("    #_g_g_isr_alua ~> ALU_A");
    asm("    #_g_g_isr_alub ~> ALU_B");
    asm("    #_g_g_isr_sp ~> SP");
    asm("    #_g_g_isr_fp ~> FP");
    asm("    #_g_g_isr_rp ~> RP");
    asm("    #_g_g_isr_ra ~> RA");
    asm("    #_g_g_isr_rb ~> RB");
    asm("    #_g_g_isr_rc ~> RC");
    asm("    #_g_g_isr_ip ~> 0x3E");
    asm("_cos_isr_end:");

    g_sched_irqs = 0;
    g_sched_switches = 0;
    g_cur_pid = 0;
    g_proc_state[0] = 1;
    asm("    _cos_preempt_isr ~> 0x38");
    poke(MMIO_INT_PEND, 1);
    poke(MMIO_INT_PERIOD, period);
    poke(MMIO_INT_ENABLE, 1);

    /* Wait while spawned user processes preemptively share Core 0 */
    while (proc_any_user_ready()) {}

    /* Disarm timer IRQ */
    poke(MMIO_INT_ENABLE, 0);
    poke(MMIO_INT_PERIOD, 0);
    poke(MMIO_INT_PEND, 1);
}

static void proc_list(void) {
    int i;
    prints("PID  NAME             STATE   TICKS\n");
    for (i = 0; i < MAX_PROCS; i++) {
        if (g_proc_name[i * 16] != 0) {
            prints("  "); print_int(i); prints("  ");
            char *nm = &g_proc_name[i * 16];
            int len = m_strlen(nm);
            int p;
            prints(nm);
            for (p = len; p < 17; p++) putc(' ');
            prints(g_proc_state[i] ? "READY   " : "DONE    ");
            print_int(g_proc_ticks[i]); putc('\n');
        }
    }
}

#endif
