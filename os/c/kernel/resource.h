#ifndef MAYNCOS_RESOURCE_H
#define MAYNCOS_RESOURCE_H

#include "mayn.h"

#define RES_MAX_DESCRIPTORS 32
#define RES_MAX_PROCS        4
#define RES_FIRST_USER_WIN   4
#define RES_LAST_USER_WIN    7
#define RES_ANY_WINDOW      -1

typedef struct {
    int class_id, instance, tile, caps, capacity, policy;
} resource_desc_t;

typedef struct {
    int class_id, minimum, preferred, maximum, first_window, flags, capabilities;
} resource_req_t;

resource_desc_t g_resources[RES_MAX_DESCRIPTORS];
int g_resource_owner[RES_MAX_DESCRIPTORS];
int g_resource_count;
int g_mux_tile[32];
int g_mux_base[32];
int g_mux_valid[32];

static int resource_sys_addr(int off) { return win_addr(2) + off; }

static void resource_map_sysctrl(void) { mux_map(2, TILE_SYSCTRL, 0); }

static void resource_discover(void) {
    int i, n;
    resource_map_sysctrl();
    n = peek(resource_sys_addr(SYS_RESOURCE_COUNT));
    if (n < 0) n = 0;
    if (n > RES_MAX_DESCRIPTORS) n = RES_MAX_DESCRIPTORS;
    g_resource_count = n;
    for (i = 0; i < n; i++) {
        int b = resource_sys_addr(SYS_RESOURCE_BASE + i * SYS_RESOURCE_STRIDE);
        g_resources[i].class_id = peek(b + 0);
        g_resources[i].instance = peek(b + 1);
        g_resources[i].tile = peek(b + 2);
        g_resources[i].caps = peek(b + 3);
        g_resources[i].capacity = peek(b + 4);
        g_resources[i].policy = peek(b + 5);
        g_resource_owner[i] = -1;
    }
}

static void mux_context_capture(int pid) {
    int w;
    for (w = RES_FIRST_USER_WIN; w <= RES_LAST_USER_WIN; w++) {
        int p = pid * 8 + w;
        poke(MMIO_MUX_IDX, w);
        g_mux_tile[p] = peek(MMIO_MUX_TILE);
        g_mux_base[p] = peek(MMIO_MUX_OFFSET);
        g_mux_valid[p] = peek(MMIO_MUX_CTRL) & 1;
    }
}

static void mux_context_restore(int pid) {
    int w;
    for (w = RES_FIRST_USER_WIN; w <= RES_LAST_USER_WIN; w++) {
        int p = pid * 8 + w;
        mux_map(w, g_mux_tile[p], g_mux_base[p]);
        if (!g_mux_valid[p]) poke(MMIO_MUX_CTRL, 0);
    }
}

static void resource_release(int pid) {
    int i, w;
    for (i = 0; i < g_resource_count; i++)
        if (g_resource_owner[i] == pid) g_resource_owner[i] = -1;
    for (w = RES_FIRST_USER_WIN; w <= RES_LAST_USER_WIN; w++) {
        int p = pid * 8 + w;
        g_mux_tile[p] = g_mux_base[p] = g_mux_valid[p] = 0;
    }
    if (pid == 0) mux_context_restore(0);
}

static int resource_bind(int pid, resource_req_t *req, int nreq) {
    int r, i, allocated[RES_MAX_DESCRIPTORS], na = 0;
    int next_auto = RES_FIRST_USER_WIN;
    if (pid < 0 || pid >= RES_MAX_PROCS) return -1;
    for (r = 0; r < nreq; r++) {
        int got = 0;
        int want = req[r].preferred;
        int win = req[r].first_window;
        if (want < req[r].minimum) want = req[r].minimum;
        if (want > req[r].maximum) want = req[r].maximum;
        if (win == RES_ANY_WINDOW) win = next_auto;
        for (i = 0; i < g_resource_count && got < want; i++) {
            resource_desc_t *d = &g_resources[i];
            if (d->class_id != req[r].class_id) continue;
            if ((d->caps & req[r].capabilities) != req[r].capabilities) continue;
            if ((d->policy & MAYN_RES_EXCLUSIVE) && g_resource_owner[i] >= 0) continue;
            if (win + got > RES_LAST_USER_WIN) break;
            if (d->policy & MAYN_RES_EXCLUSIVE) g_resource_owner[i] = pid;
            int mp = pid * 8 + win + got;
            allocated[na++] = i;
            g_mux_tile[mp] = d->tile;
            g_mux_base[mp] = 0;
            g_mux_valid[mp] = 1;
            got++;
        }
        if (got < req[r].minimum) {
            while (na > 0) { na--; g_resource_owner[allocated[na]] = -1; }
            return -1;
        }
        if (win + got > next_auto) next_auto = win + got;
    }
    if (pid == 0) mux_context_restore(0);
    return 0;
}

static void resource_init(void) {
    int i;
    for (i = 0; i < RES_MAX_PROCS * 8; i++)
        g_mux_tile[i] = g_mux_base[i] = g_mux_valid[i] = 0;
    resource_discover();
}

#endif
