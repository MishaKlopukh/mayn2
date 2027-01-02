#include "mayn_core.h"
#include "mod_alu.h"
#include "mod_bitop.h"
#include "mod_fieldmul.h"
#include "mod_rng.h"
#include "mod_spi.h"
#include "mod_spi_sd_dev.h"
#include "mod_div.h"
#include "mod_dma.h"
#include "mod_eth.h"
#include "mod_fb.h"
#include "mod_fpu.h"
#include "mod_input.h"
#include "mod_mailbox.h"
#include "mod_muxer.h"
#include "mod_sram.h"
#include "mod_timer.h"
#include "mod_uart.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_CORES     64
#define MAX_MAILBOXES 16
#define MAX_COMP_TILES 8

#define TILE_SHARED_SRAM    0x100
#define TILE_MAILBOX_BASE   0x200
#define TILE_SHARED_UART    0x300
#define TILE_CORE_CTRL_BASE 0x380
#define TILE_BLK_DEV        0x400
#define TILE_DMA            0x500
#define TILE_DIV_BASE       0x600
#define TILE_FPU_BASE       0x700
#define TILE_FB             0x800
#define TILE_INPUT          0x900
#define TILE_XALU_BASE      0xA00
#define TILE_ETH            0xC00
#define TILE_BITOP_BASE     0xD00
#define TILE_RNG        0xD40
#define TILE_FIELDMUL    0xD50

typedef struct {
    mayn_word_t vec;
    mayn_word_t enable;
    mayn_word_t pend;
    mayn_word_t period;
    mayn_word_t counter;
    mayn_word_t saved_ip;
    mayn_word_t fault_vec;
    mayn_word_t fault_addr;
    int         faulted;
    int         in_irq;
} mod_intc_t;

typedef struct {
    mayn_core_t  core;
    mod_alu_t    alu;
    mod_muxer_t  muxer;
    mod_timer_t  timer;
    mod_intc_t   intc;
    mayn_word_t *local_ram;
    mayn_word_t  local_cells;
    int          sw_rst;
    mayn_word_t  load_addr;
} core_tile_t;

typedef struct {
    core_tile_t     tiles[MAX_CORES];
    uint32_t        n_cores;
    uint32_t        n_threads;
    uint64_t        small_core_mask;
    pthread_mutex_t io_lock;
    pthread_mutex_t mbox_locks[MAX_MAILBOXES];
    mod_sram_t      shared_sram;
    mod_mailbox_t   mailboxes[MAX_MAILBOXES];
    uint32_t        n_mailboxes;
    uint32_t        n_uarts;
    mod_spi_t       blks[MAX_COMP_TILES];
    sd_spi_dev_t    sd_devs[MAX_COMP_TILES];
    uint32_t        n_blks;
    mod_dma_t       dmas[MAX_COMP_TILES];
    uint32_t        n_dmas;
    mod_div_t       divs[MAX_COMP_TILES];
    uint32_t        n_divs;
    mod_fpu_t       fpus[MAX_COMP_TILES];
    uint32_t        n_fpus;
    mod_alu_t       xalus[MAX_COMP_TILES];
    uint32_t        n_xalus;
    mod_bitop_t     bitops[MAX_COMP_TILES];
    uint32_t        n_bitops;
    mod_fieldmul_t  fieldmul;
    uint32_t        has_fieldmul;
    mod_rng_t   rng;
    uint32_t        has_rng;
    mod_input_t     input;
    uint32_t        has_fb, has_input;
    mod_fb_t        fb;
    mod_eth_t       eth;
    uint32_t        has_eth;
    mayn_word_t     win_size;
} soc_t;

static uint32_t resource_count(const soc_t *soc) {
    return soc->n_cores + 1 + soc->n_mailboxes + soc->n_uarts + soc->n_blks +
           soc->n_dmas + soc->n_divs + soc->n_fpus + soc->has_fb + soc->has_input + soc->n_xalus + soc->has_eth +
           soc->n_bitops + soc->has_rng + soc->has_fieldmul;
}

static void resource_desc(const soc_t *soc, uint32_t index, uint32_t *class_id,
                          uint32_t *instance, uint32_t *tile, uint32_t *caps,
                          mayn_word_t *capacity, uint32_t *policy) {
    uint32_t cur = 0;
    *class_id = *instance = *tile = *caps = *policy = 0;
    *capacity = 0;
#define RANGE_DESC(n, cls, base, cp, pol, capval) do { \
    uint32_t nr_ = (n); \
    if (index >= cur && index < cur + nr_) { \
        *class_id = (cls); *instance = index - cur; *tile = (base) + index - cur; \
        *caps = (cp); *policy = (pol); *capacity = (mayn_word_t)(capval); return; \
    } \
    cur += nr_; \
} while (0)
    if (index < soc->n_cores) {
        *class_id = 1; *instance = index; *tile = TILE_CORE_CTRL_BASE;
        *caps = (soc->small_core_mask & (1ull << index)) ? 0x200u : 0x100u;
        *capacity = soc->tiles[index].local_cells; *policy = 1; return;
    }
    cur += soc->n_cores;
    RANGE_DESC(1, 2, TILE_SHARED_SRAM, 0, 2, soc->shared_sram.cells);
    RANGE_DESC(soc->n_mailboxes, 3, TILE_MAILBOX_BASE, 4, 1, 64);
    RANGE_DESC(soc->n_uarts, 4, TILE_SHARED_UART, 0, 4, 0);
    RANGE_DESC(soc->n_blks, 5, TILE_BLK_DEV, 1, 1, 256);
    /* The emulator routes DMA to core-local RAM by core ID as well as
     * to shared memory and peripherals. RTL without that route reports 3. */
    RANGE_DESC(soc->n_dmas, 6, TILE_DMA, 7, 1, 0);
    RANGE_DESC(soc->n_divs, 7, TILE_DIV_BASE, 1, 1, 0);
    RANGE_DESC(soc->n_fpus, 8, TILE_FPU_BASE, 1, 1, 0);
    RANGE_DESC(soc->has_fb, 9, TILE_FB, 0, 4, ((uint32_t)soc->fb.width | ((uint32_t)soc->fb.height << 16)));
    RANGE_DESC(soc->has_input, 10, TILE_INPUT, 4, 4, 0);
    RANGE_DESC(soc->n_xalus, 11, TILE_XALU_BASE, 1, 1, 0);
    RANGE_DESC(soc->has_eth, 12, TILE_ETH, 4, 4, 1536);
    RANGE_DESC(soc->n_bitops, 13, TILE_BITOP_BASE, (MAYN_BITS == 64) ? 0x1F : 0x0F, 1, 0);
    RANGE_DESC(soc->has_rng, 14, TILE_RNG, RNG_CAP_OS, 4, 32);
    RANGE_DESC(soc->has_fieldmul, 15, TILE_FIELDMUL, 3, 1, 0);
#undef RANGE_DESC
}

static bus_status_t route_tile_read(soc_t *soc, mayn_word_t tile, mayn_word_t offset, mayn_word_t *val) {
    if (tile == TILE_SHARED_SRAM) {
        return mod_sram_read(&soc->shared_sram, offset, val);
    }
    if (tile >= TILE_MAILBOX_BASE && tile < TILE_MAILBOX_BASE + soc->n_mailboxes) {
        uint32_t idx = (uint32_t)(tile - TILE_MAILBOX_BASE);
        if (soc->n_threads > 1) pthread_mutex_lock(&soc->mbox_locks[idx]);
        bus_status_t st = mod_mailbox_read(&soc->mailboxes[idx], offset, val);
        if (soc->n_threads > 1) pthread_mutex_unlock(&soc->mbox_locks[idx]);
        return st;
    }
    bus_status_t st = BUS_ERR;
    if (soc->n_threads > 1) pthread_mutex_lock(&soc->io_lock);
    if (tile >= TILE_SHARED_UART && tile < TILE_SHARED_UART + soc->n_uarts) {
        st = mod_uart_read(offset, val);
    } else if (tile == TILE_CORE_CTRL_BASE) {
        st = BUS_OK;
        if (offset < 0x100) {
            switch (offset) {
                case 0: *val = 0x4D535953u; break; /* "MSYS" */
                case 1: *val = 1; break;
                case 2: *val = soc->n_cores; break;
                case 3: *val = resource_count(soc); break;
                case 4: *val = MUXER_WINDOWS; break;
                case 5: *val = soc->win_size; break;
                case 6: *val = soc->shared_sram.cells; break;
                case 7: *val = COMPACT_PORTALS; break;
                case 8: *val = PORTAL_WORDS; break;
                default: *val = 0; break;
            }
        } else if (offset >= 0x100 && offset < 0x1000) {
            uint32_t cid = (uint32_t)((offset - 0x100) >> 5);
            uint32_t reg = (uint32_t)(offset & 31);
            if (cid >= soc->n_cores) {
                *val = 0;
            } else {
                core_tile_t *t = &soc->tiles[cid];
                switch (reg) {
                case 0: *val = (mayn_word_t)(__atomic_load_n(&t->sw_rst, __ATOMIC_ACQUIRE) ? 1 : 0); break;
                case 1: *val = (mayn_word_t)(t->core.halted ? 1 : 0); break;
                case 3: *val = __atomic_load_n(&t->intc.pend, __ATOMIC_ACQUIRE); break;
                case 4: *val = t->intc.vec; break;
                case 5: *val = t->intc.enable; break;
                case 6: *val = t->load_addr; break;
                case 8: *val = cid; break;
                case 9: *val = (soc->small_core_mask & (1ull << cid)) ? 2 : 1; break;
                case 10: *val = (soc->small_core_mask & (1ull << cid)) ? 0x200 : 0x100; break;
                case 11: *val = t->local_cells; break;
                default: *val = 0; break;
                }
            }
        } else if (offset >= 0x1000) {
            uint32_t ri = (uint32_t)((offset - 0x1000) >> 3), field = (uint32_t)(offset & 7);
            uint32_t cls, inst, ptile, caps, policy;
            mayn_word_t capacity;
            if (ri >= resource_count(soc)) {
                *val = 0;
            } else {
                resource_desc(soc, ri, &cls, &inst, &ptile, &caps, &capacity, &policy);
                switch (field) {
                    case 0: *val = cls; break; case 1: *val = inst; break;
                    case 2: *val = ptile; break; case 3: *val = caps; break;
                    case 4: *val = capacity; break; case 5: *val = policy; break;
                    default: *val = 0; break;
                }
            }
        } else {
            *val = 0;
        }
    } else if (tile >= TILE_BLK_DEV && tile < TILE_BLK_DEV + soc->n_blks) {
        st = mod_spi_read(&soc->blks[tile - TILE_BLK_DEV], offset, val);
    } else if (tile >= TILE_DMA && tile < TILE_DMA + soc->n_dmas) {
        st = mod_dma_read(&soc->dmas[tile - TILE_DMA], offset, val);
    } else if (tile >= TILE_DIV_BASE && tile < TILE_DIV_BASE + soc->n_divs) {
        st = mod_div_read(&soc->divs[tile - TILE_DIV_BASE], offset, val);
    } else if (tile >= TILE_FPU_BASE && tile < TILE_FPU_BASE + soc->n_fpus) {
        st = mod_fpu_read(&soc->fpus[tile - TILE_FPU_BASE], offset, val);
    } else if (tile >= TILE_XALU_BASE && tile < TILE_XALU_BASE + soc->n_xalus) {
        st = mod_alu_read(&soc->xalus[tile - TILE_XALU_BASE], offset, val);
    } else if (tile == TILE_FB && soc->has_fb) {
        st = mod_fb_read(&soc->fb, offset, val);
    } else if (tile == TILE_INPUT && soc->has_input) {
        st = mod_input_read(&soc->input, offset, val);
    } else if (tile == TILE_ETH && soc->has_eth) {
        st = mod_eth_read(&soc->eth, offset, val);
    } else if (tile >= TILE_BITOP_BASE && tile < TILE_BITOP_BASE + soc->n_bitops) {
        st = mod_bitop_read(&soc->bitops[tile - TILE_BITOP_BASE], offset, val);
    } else if (tile == TILE_FIELDMUL && soc->has_fieldmul) {
        st = mod_fieldmul_read(&soc->fieldmul, offset, val);
    } else if (tile == TILE_RNG && soc->has_rng) {
        st = mod_rng_read(&soc->rng, offset, val);
    } else if (tile < soc->n_cores && offset < soc->tiles[tile].local_cells) {
        *val = __atomic_load_n(&soc->tiles[tile].local_ram[offset], __ATOMIC_RELAXED);
        st = BUS_OK;
    } else {
        fprintf(stderr, "mayn_soc_emu: unmapped read tile=0x%" MAYN_PRIx " offset=0x%" MAYN_PRIx "\n", tile, offset);
        st = BUS_ERR;
    }
    if (soc->n_threads > 1) pthread_mutex_unlock(&soc->io_lock);
    return st;
}

static bus_status_t route_tile_write(soc_t *soc, mayn_word_t tile, mayn_word_t offset, mayn_word_t val) {
    if (tile == TILE_SHARED_SRAM) {
        return mod_sram_write(&soc->shared_sram, offset, val);
    }
    if (tile >= TILE_MAILBOX_BASE && tile < TILE_MAILBOX_BASE + soc->n_mailboxes) {
        uint32_t idx = (uint32_t)(tile - TILE_MAILBOX_BASE);
        if (soc->n_threads > 1) pthread_mutex_lock(&soc->mbox_locks[idx]);
        bus_status_t st = mod_mailbox_write(&soc->mailboxes[idx], offset, val);
        if (soc->n_threads > 1) pthread_mutex_unlock(&soc->mbox_locks[idx]);
        return st;
    }
    bus_status_t st = BUS_ERR;
    if (soc->n_threads > 1) pthread_mutex_lock(&soc->io_lock);
    if (tile >= TILE_SHARED_UART && tile < TILE_SHARED_UART + soc->n_uarts) {
        st = mod_uart_write(offset, val);
    } else if (tile == TILE_CORE_CTRL_BASE && offset >= 0x100 && offset < 0x1000) {
        uint32_t cid = (uint32_t)((offset - 0x100) >> 5);
        uint32_t reg = (uint32_t)(offset & 31);
        if (cid >= soc->n_cores) {
            st = BUS_ERR;
        } else {
            core_tile_t *t = &soc->tiles[cid];
            st = BUS_OK;
            switch (reg) {
                case 0: {
                    int new_rst = (val & 1) ? 1 : 0;
                    if (new_rst) {
                        __atomic_store_n(&t->sw_rst, 1, __ATOMIC_RELEASE);
                        t->core.halted = 0;
                        __atomic_store_n(&t->intc.pend, 0, __ATOMIC_RELEASE);
                        t->intc.period = 0;
                        t->intc.counter = 0;
                        t->intc.saved_ip = 0;
                        t->intc.in_irq = 0;
                    } else if (__atomic_load_n(&t->sw_rst, __ATOMIC_ACQUIRE)) {
                        mayn_bus_t bus = t->core.bus;
                        int tr = t->core.trace;
                        mayn_core_init(&t->core, cid, bus, tr);
                        mod_alu_init(&t->alu);
                        mod_muxer_init(&t->muxer);
                        mod_timer_init(&t->timer);
                        t->muxer.win[0].tile = TILE_SHARED_SRAM;
                        t->muxer.win[0].base = 0;
                        t->muxer.win[0].ctrl = 1;
                        if (soc->n_mailboxes > 0) {
                            t->muxer.win[1].tile = TILE_MAILBOX_BASE;
                            t->muxer.win[1].base = 0;
                            t->muxer.win[1].ctrl = 1;
                        }
                        /* Load boot vector from local_ram[0] (matches RTL S_BOOT) */
                        t->core.regs[0] = __atomic_load_n(&t->local_ram[0], __ATOMIC_RELAXED);
                        if (t->core.regs[0] == 0) t->core.halted = 1;
                        __atomic_store_n(&t->sw_rst, 0, __ATOMIC_RELEASE);
                    }
                    break;
                }
                case 2: __atomic_fetch_or(&t->intc.pend, val, __ATOMIC_RELEASE); break;
                case 4: t->intc.vec = val; break;
                case 5: t->intc.enable = val; break;
                case 6: t->load_addr = val & (t->local_cells - 1); break;
                case 7:
                    if (t->load_addr < t->local_cells)
                        __atomic_store_n(&t->local_ram[t->load_addr], val, __ATOMIC_RELAXED);
                    t->load_addr = (t->load_addr + 1) & (t->local_cells - 1);
                    break;
                default: break;
            }
        }
    } else if (tile >= TILE_BLK_DEV && tile < TILE_BLK_DEV + soc->n_blks) {
        st = mod_spi_write(&soc->blks[tile - TILE_BLK_DEV], offset, val);
    } else if (tile >= TILE_DMA && tile < TILE_DMA + soc->n_dmas) {
        st = mod_dma_write(&soc->dmas[tile - TILE_DMA], offset, val);
    } else if (tile >= TILE_DIV_BASE && tile < TILE_DIV_BASE + soc->n_divs) {
        st = mod_div_write(&soc->divs[tile - TILE_DIV_BASE], offset, val);
    } else if (tile >= TILE_FPU_BASE && tile < TILE_FPU_BASE + soc->n_fpus) {
        st = mod_fpu_write(&soc->fpus[tile - TILE_FPU_BASE], offset, val);
    } else if (tile >= TILE_XALU_BASE && tile < TILE_XALU_BASE + soc->n_xalus) {
        st = mod_alu_write(&soc->xalus[tile - TILE_XALU_BASE], offset, val);
    } else if (tile == TILE_FB && soc->has_fb) {
        st = mod_fb_write(&soc->fb, offset, val);
    } else if (tile == TILE_INPUT && soc->has_input) {
        st = mod_input_write(&soc->input, offset, val);
    } else if (tile == TILE_ETH && soc->has_eth) {
        st = mod_eth_write(&soc->eth, offset, val);
    } else if (tile >= TILE_BITOP_BASE && tile < TILE_BITOP_BASE + soc->n_bitops) {
        st = mod_bitop_write(&soc->bitops[tile - TILE_BITOP_BASE], offset, val);
    } else if (tile == TILE_FIELDMUL && soc->has_fieldmul) {
        st = mod_fieldmul_write(&soc->fieldmul, offset, val);
    } else if (tile < soc->n_cores && offset < soc->tiles[tile].local_cells) {
        __atomic_store_n(&soc->tiles[tile].local_ram[offset], val, __ATOMIC_RELAXED);
        st = BUS_OK;
    } else {
        fprintf(stderr, "mayn_soc_emu: unmapped write tile=0x%" MAYN_PRIx " offset=0x%" MAYN_PRIx "\n", tile, offset);
        st = BUS_ERR;
    }
    if (soc->n_threads > 1) pthread_mutex_unlock(&soc->io_lock);
    return st;
}

static bus_status_t soc_bus_read(void *ctx, uint32_t core_id, mayn_word_t addr, mayn_word_t *val) {
    soc_t *soc = (soc_t *)ctx;
    core_tile_t *t = &soc->tiles[core_id];

    if (addr < soc->win_size) {
        if (addr == 0x000C) { *val = (mayn_word_t)core_id; return BUS_OK; }
        if (addr == 0x000D) { *val = (mayn_word_t)soc->n_cores; return BUS_OK; }
        if (addr >= 0x0008 && addr <= 0x000F) return mod_muxer_read(&t->muxer, addr - 0x0008, val);
        if (addr >= 0x0010 && addr <= 0x001F) return mod_alu_read(&t->alu, addr - 0x0010, val);
        if (addr >= 0x0020 && addr <= 0x002F) return mod_timer_read(&t->timer, addr - 0x0020, val);
        if (addr >= 0x0030 && addr <= 0x0037) {
            if (soc->n_threads > 1) pthread_mutex_lock(&soc->io_lock);
            bus_status_t st = mod_uart_read(addr - 0x0030, val);
            if (soc->n_threads > 1) pthread_mutex_unlock(&soc->io_lock);
            return st;
        }
        if (addr >= 0x0038 && addr <= 0x003F) {
            switch (addr - 0x0038) {
                case 0: *val = t->intc.vec; return BUS_OK;
                case 1: *val = t->intc.enable; return BUS_OK;
                case 2: *val = __atomic_load_n(&t->intc.pend, __ATOMIC_ACQUIRE); return BUS_OK;
                case 3: *val = t->intc.period; return BUS_OK;
                case 5: *val = t->intc.saved_ip; return BUS_OK;
                case 7: *val = t->intc.fault_addr; return BUS_OK;
                default: *val = 0; return BUS_OK;
            }
        }
        if (addr >= PORTAL_BASE_ADDR && addr < PORTAL_BASE_ADDR + COMPACT_PORTALS * PORTAL_WORDS) {
            mayn_word_t p = (addr - PORTAL_BASE_ADDR) / PORTAL_WORDS;
            if (t->muxer.portal[p].ctrl & 1)
                return route_tile_read(soc, t->muxer.portal[p].tile,
                                       t->muxer.portal[p].base + ((addr - PORTAL_BASE_ADDR) % PORTAL_WORDS), val);
        }
        if (addr < t->local_cells) {
            *val = __atomic_load_n(&t->local_ram[addr], __ATOMIC_RELAXED);
            return BUS_OK;
        }
        return BUS_ERR;
    }

    mayn_word_t win_idx = (addr / soc->win_size) - 1;
    if (win_idx >= MUXER_WINDOWS || !(t->muxer.win[win_idx].ctrl & 1)) {
        t->intc.fault_addr = addr;
        t->intc.faulted = 1;
        if (!t->intc.fault_vec)
            fprintf(stderr, "mayn_soc_emu: [core %u] unmapped window read addr=0x%" MAYN_PRIx "\n", core_id, addr);
        return BUS_ERR;
    }
    mayn_word_t offset = t->muxer.win[win_idx].base + (addr % soc->win_size);
    return route_tile_read(soc, t->muxer.win[win_idx].tile, offset, val);
}

static bus_status_t soc_bus_write(void *ctx, uint32_t core_id, mayn_word_t addr, mayn_word_t val) {
    soc_t *soc = (soc_t *)ctx;
    core_tile_t *t = &soc->tiles[core_id];

    if (addr < soc->win_size) {
        if (addr >= 0x0008 && addr <= 0x000F) return mod_muxer_write(&t->muxer, addr - 0x0008, val);
        if (addr >= 0x0010 && addr <= 0x001F) return mod_alu_write(&t->alu, addr - 0x0010, val);
        if (addr >= 0x0020 && addr <= 0x002F) return mod_timer_write(&t->timer, addr - 0x0020, val);
        if (addr >= 0x0030 && addr <= 0x0037) {
            if (soc->n_threads > 1) pthread_mutex_lock(&soc->io_lock);
            bus_status_t st = mod_uart_write(addr - 0x0030, val);
            if (soc->n_threads > 1) pthread_mutex_unlock(&soc->io_lock);
            return st;
        }
        if (addr >= 0x0038 && addr <= 0x003F) {
            switch (addr - 0x0038) {
                case 0: t->intc.vec = val; return BUS_OK;
                case 1: t->intc.enable = val; return BUS_OK;
                case 2: __atomic_fetch_and(&t->intc.pend, ~val, __ATOMIC_ACQ_REL); return BUS_OK; /* write-1-to-clear */
                case 3: t->intc.period = val; t->intc.counter = 0; return BUS_OK;
                case 4: __atomic_fetch_or(&t->intc.pend, val, __ATOMIC_RELEASE); return BUS_OK;  /* software trigger */
                case 6:
                    t->intc.in_irq = 0;
                    if (val != 0) t->core.regs[0] = val;
                    return BUS_OK;   /* atomic RP-preserving RETI */
                case 7: t->intc.fault_vec = val; return BUS_OK;
                default: return BUS_OK;
            }
        }
        if (addr >= PORTAL_BASE_ADDR && addr < PORTAL_BASE_ADDR + COMPACT_PORTALS * PORTAL_WORDS) {
            mayn_word_t p = (addr - PORTAL_BASE_ADDR) / PORTAL_WORDS;
            if (t->muxer.portal[p].ctrl & 1)
                return route_tile_write(soc, t->muxer.portal[p].tile,
                                        t->muxer.portal[p].base + ((addr - PORTAL_BASE_ADDR) % PORTAL_WORDS), val);
        }
        if (addr < t->local_cells) {
            __atomic_store_n(&t->local_ram[addr], val, __ATOMIC_RELAXED);
            return BUS_OK;
        }
        return BUS_ERR;
    }

    mayn_word_t win_idx = (addr / soc->win_size) - 1;
    if (win_idx >= MUXER_WINDOWS || !(t->muxer.win[win_idx].ctrl & 1)) {
        t->intc.fault_addr = addr;
        t->intc.faulted = 1;
        if (!t->intc.fault_vec)
            fprintf(stderr, "mayn_soc_emu: [core %u] unmapped window write addr=0x%" MAYN_PRIx "\n", core_id, addr);
        return BUS_ERR;
    }
    mayn_word_t offset = t->muxer.win[win_idx].base + (addr % soc->win_size);
    return route_tile_write(soc, t->muxer.win[win_idx].tile, offset, val);
}

static int load_bin(core_tile_t *t, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return -1; }
    size_t nread = fread(t->local_ram, sizeof(mayn_word_t), t->local_cells, f);
    fclose(f);
    for (size_t i = 0; i < nread; i++) t->local_ram[i] = mayn_bswap(t->local_ram[i]);
    for (int i = 0; i < 7; i++) t->core.regs[i] = t->local_ram[i];
    return 0;
}

static int step_core(core_tile_t *t) {
    if (__atomic_load_n(&t->sw_rst, __ATOMIC_ACQUIRE)) return 0;
    mod_timer_tick(&t->timer);
    if (t->intc.period > 0 && !t->core.halted) {
        if (++t->intc.counter >= t->intc.period) {
            t->intc.counter = 0;
            __atomic_fetch_or(&t->intc.pend, (mayn_word_t)1, __ATOMIC_RELEASE);
        }
    }
    if (!t->core.halted && t->core.regs[0] != 0 &&
        !t->intc.in_irq && t->intc.vec != 0 &&
        (__atomic_load_n(&t->intc.pend, __ATOMIC_ACQUIRE) & t->intc.enable) != 0) {
        t->intc.saved_ip = t->core.regs[0];
        t->intc.in_irq = 1;
        t->core.regs[0] = t->intc.vec;
    }
    if (mayn_core_step(&t->core)) {
        return 1;
    } else if (t->intc.faulted && t->intc.fault_vec != 0) {
        /* Hardware fault trap: deliver to kernel instead of halting the machine! */
        t->intc.faulted = 0;
        t->intc.saved_ip = t->core.regs[0];
        t->intc.in_irq = 1;
        t->core.halted = 0;
        t->core.regs[0] = t->intc.fault_vec;
        return 1;
    }
    return 0;
}

typedef struct par_pool par_pool_t;

typedef struct {
    par_pool_t *pool;
    uint32_t    start;
    uint32_t    end;
    pthread_t   thread;
} par_worker_t;

struct par_pool {
    soc_t           *soc;
    par_worker_t    *workers;
    uint32_t         n_workers;
    pthread_mutex_t  mu;
    pthread_cond_t   cv_start;
    pthread_cond_t   cv_done;
    uint64_t         epoch;
    uint64_t         epoch_ticks;
    int              stop;
    uint32_t         done_count;
    int              any_active;
};

static int run_slice_ticks(soc_t *soc, uint32_t start, uint32_t end, uint64_t nticks) {
    int active = 0;
    for (uint64_t k = 0; k < nticks; k++) {
        int tick_active = 0;
        for (uint32_t i = start; i < end; i++) {
            if (step_core(&soc->tiles[i])) tick_active = 1;
        }
        if (tick_active) {
            active = 1;
        } else {
            break;
        }
    }
    return active;
}

static void *par_worker_fn(void *arg) {
    par_worker_t *w = (par_worker_t *)arg;
    par_pool_t *p = w->pool;
    uint64_t seen_epoch = 0;

    for (;;) {
        pthread_mutex_lock(&p->mu);
        while (!p->stop && p->epoch == seen_epoch) {
            pthread_cond_wait(&p->cv_start, &p->mu);
        }
        if (p->stop) {
            pthread_mutex_unlock(&p->mu);
            break;
        }
        seen_epoch = p->epoch;
        uint64_t nticks = p->epoch_ticks;
        pthread_mutex_unlock(&p->mu);

        int active = run_slice_ticks(p->soc, w->start, w->end, nticks);

        pthread_mutex_lock(&p->mu);
        if (active) p->any_active = 1;
        p->done_count++;
        if (p->done_count == p->n_workers) {
            pthread_cond_signal(&p->cv_done);
        }
        pthread_mutex_unlock(&p->mu);
    }
    return NULL;
}

static void usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [options] [default.bin]\n"
            "  -n <cores>        Number of cores (default 2, max %d)\n"
            "  -j <threads>      Host threads for parallel execution (default 1, 0 = auto)\n"
            "  --quantum <ticks> Sync epoch ticks in parallel mode (default 1024)\n"
            "  -b <mailboxes>    Number of mailboxes (default 4, max %d)\n"
            "  -U <uarts>        Number of UARTs (0x300+, default 1, max 8)\n"
            "  -D <divs>         Number of hardware dividers (0x600+, default 1, max 8)\n"
            "  -F <fpus>         Number of hardware FPUs (0x700+, default 1, max 8)\n"
            "  -A <xalus>        Number of extra shared ALUs (0xA00+, default 0, max 8)\n"
            "  -K <bitops>       Number of bit-manip tiles (0xD00+, default 1, max 8)\n"
            "  --cfg <soc.conf>  Load counts from mayn_cfg manifest (build/mayn_soc.conf)\n"
            "  -m <cells>        Per-core local RAM cells (default 65536)\n"
            "  -s <cells>        Shared SRAM cells (default 65536)\n"
            "  -w <win_size>     Muxer window size in words (default 65536)\n"
            "  -c <id>:<file>    Load binary into specific core\n"
            "  -B <disk.img>     Attach persistent block device (tile 0x400)\n"
            "  -N <mode>         Ethernet (nat[:hostport:guestport[,hostport:guestport]]|loopback|udp:lport:host:rport|none)\n"
            "  -G                Enable graphics and SDL2 window (unless MOD_fb=0)\n"
            "  --fb-out <f.ppm>  Save rendered framebuffer to PPM on exit\n"
            "  --max-cycles <N>  Stop after N ticks (0 = unlimited)\n"
            "  -d                Dump all cores' registers on halt\n"
            "  -t                Trace instructions\n",
            prog, MAX_CORES, MAX_MAILBOXES);
    exit(1);
}

int main(int argc, char **argv) {
    uint32_t n_cores = 2;
    uint32_t n_threads = 1;
    uint64_t quantum = 1024;
    uint32_t n_mailboxes = 4;
    uint32_t n_uarts = 1;
    uint32_t n_blks = 0;
    uint32_t n_dmas = 1;
    uint32_t n_divs = 1;
    uint32_t n_fpus = 1;
    uint32_t n_xalus = 0;
    uint32_t n_bitops = 1;
    uint32_t has_rng = 1;
    uint32_t has_fieldmul = 1;
    int graphics = -1, input = -1, gui_explicit = 0;
    uint64_t small_core_mask = 0;
#if MAYN_BITS == 32
    mayn_word_t local_cells = 65536;
    mayn_word_t shared_cells = 262144;
    mayn_word_t win_size = 0x100000; /* 20-bit word offset */
#else
    mayn_word_t local_cells = 262144; /* 256Kw (2 MB) per-core local RAM */
    mayn_word_t shared_cells = 4194304; /* 4Mw (32 MB) default Shared RAM */
    mayn_word_t win_size = UINT64_C(0x1000000000000); /* 48-bit word offset */
#endif
    uint64_t max_cycles = 0;
    int dump = 0, trace = 0, gui = 0;
    const char *default_bin = NULL;
    const char *core_bins[MAX_CORES] = {0};
    const char *blk_paths[MAX_COMP_TILES] = {0};
    const char *fb_out_path = NULL;
    const char *net_mode = "nat";
    int net_mode_explicit = 0, threads_explicit = 0, quantum_explicit = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) n_cores = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-j") == 0 && i + 1 < argc) { n_threads = (uint32_t)strtoul(argv[++i], NULL, 0); threads_explicit = 1; }
        else if (strcmp(argv[i], "--quantum") == 0 && i + 1 < argc) { quantum = strtoull(argv[++i], NULL, 0); quantum_explicit = 1; }
        else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) n_mailboxes = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-U") == 0 && i + 1 < argc) n_uarts = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-D") == 0 && i + 1 < argc) n_divs = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-F") == 0 && i + 1 < argc) n_fpus = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-A") == 0 && i + 1 < argc) n_xalus = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-K") == 0 && i + 1 < argc) n_bitops = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--cfg") == 0 && i + 1 < argc) {
            FILE *cf = fopen(argv[++i], "r");
            if (!cf) { perror(argv[i]); return 1; }
            char ln[256];
            while (fgets(ln, sizeof(ln), cf)) {
                unsigned long v = 0;
                if (sscanf(ln, "N_CORES=%lu", &v) == 1) n_cores = (uint32_t)v;
                else if (!strncmp(ln, "SMALL_CORE_MASK=", 16)) small_core_mask = strtoull(ln + 16, NULL, 0);
                else if (sscanf(ln, "LOCAL_WORDS=%lu", &v) == 1 && v >= 512) local_cells = (mayn_word_t)v;
                else if (sscanf(ln, "SHRAM_WORDS=%lu", &v) == 1 && v >= 4096) shared_cells = (mayn_word_t)v;
                else if (sscanf(ln, "MOD_mbox=%lu", &v) == 1) n_mailboxes = (uint32_t)v;
                else if (sscanf(ln, "MOD_uart=%lu", &v) == 1) n_uarts = (uint32_t)v;
                else if (sscanf(ln, "MOD_dma=%lu", &v) == 1) n_dmas = (uint32_t)v;
                else if (sscanf(ln, "MOD_div=%lu", &v) == 1) n_divs = (uint32_t)v;
                else if (sscanf(ln, "MOD_fpu=%lu", &v) == 1) n_fpus = (uint32_t)v;
                else if (sscanf(ln, "MOD_xalu=%lu", &v) == 1) n_xalus = (uint32_t)v;
                else if (sscanf(ln, "MOD_bitop=%lu", &v) == 1) n_bitops = (uint32_t)v;
                else if (sscanf(ln, "MOD_fb=%lu", &v) == 1) graphics = v != 0;
                else if (sscanf(ln, "MOD_ps2=%lu", &v) == 1) input = v != 0;
                else if (sscanf(ln, "EMU_GUI=%lu", &v) == 1 && !gui_explicit) gui = v != 0;
                else if (sscanf(ln, "MOD_rng=%lu", &v) == 1) has_rng = v != 0;
                else if (sscanf(ln, "MOD_fieldmul=%lu", &v) == 1) has_fieldmul = v != 0;
                else if (sscanf(ln, "MOD_eth-mac=%lu", &v) == 1 && !net_mode_explicit) {
                    if (v == 0) net_mode = "none";
                    else if (strcmp(net_mode, "none") == 0) net_mode = "nat";
                }
                else if (sscanf(ln, "EMU_THREADS=%lu", &v) == 1 && !threads_explicit) n_threads = (uint32_t)v;
                else if (sscanf(ln, "EMU_QUANTUM=%lu", &v) == 1 && !quantum_explicit) quantum = (uint64_t)v;
            }
            fclose(cf);
        }
        else if (strcmp(argv[i], "-m") == 0 && i + 1 < argc) local_cells = (mayn_word_t)strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) shared_cells = (mayn_word_t)strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) win_size = (mayn_word_t)strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-B") == 0 && i + 1 < argc) {
            if (n_blks < MAX_COMP_TILES) blk_paths[n_blks++] = argv[++i];
            else i++;
        }
        else if (strcmp(argv[i], "-N") == 0 && i + 1 < argc) { net_mode = argv[++i]; net_mode_explicit = 1; }
        else if (strcmp(argv[i], "-G") == 0) { gui = 1; gui_explicit = 1; }
        else if (strcmp(argv[i], "--fb-out") == 0 && i + 1 < argc) fb_out_path = argv[++i];
        else if (strcmp(argv[i], "--max-cycles") == 0 && i + 1 < argc) max_cycles = strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            char *spec = argv[++i];
            char *colon = strchr(spec, ':');
            if (!colon) usage(argv[0]);
            uint32_t cid = (uint32_t)strtoul(spec, NULL, 0);
            if (cid >= MAX_CORES) usage(argv[0]);
            core_bins[cid] = colon + 1;
        } else if (strcmp(argv[i], "-d") == 0) dump = 1;
        else if (strcmp(argv[i], "-t") == 0) trace = 1;
        else if (argv[i][0] == '-') usage(argv[0]);
        else default_bin = argv[i];
    }

    if (n_cores == 0 || n_cores > MAX_CORES || n_mailboxes > MAX_MAILBOXES || win_size < 64) {
        usage(argv[0]);
    }

    if (n_threads == 0) {
        long cpus = sysconf(_SC_NPROCESSORS_ONLN);
        n_threads = (cpus > 1) ? (uint32_t)cpus : 1;
    }
    if (n_threads > n_cores) n_threads = n_cores;
    if (n_threads < 1) n_threads = 1;
    if (quantum == 0) quantum = 1;

    soc_t *soc = calloc(1, sizeof(soc_t));
    if (!soc) { perror("calloc"); return 1; }
    soc->n_cores = n_cores;
    soc->n_threads = n_threads;
    if (soc->n_threads > 1) {
        pthread_mutex_init(&soc->io_lock, NULL);
        for (uint32_t i = 0; i < MAX_MAILBOXES; i++) {
            pthread_mutex_init(&soc->mbox_locks[i], NULL);
        }
    }
    soc->small_core_mask = small_core_mask;
    soc->n_mailboxes = n_mailboxes;
    if (n_uarts == 0) n_uarts = 1;
    if (n_uarts > MAX_COMP_TILES) n_uarts = MAX_COMP_TILES;
    soc->n_uarts = n_uarts;
    soc->win_size = win_size;
    if (n_blks == 0) n_blks = 1;
    soc->n_blks = n_blks;
    for (uint32_t i = 0; i < n_blks; i++) {
        sd_spi_dev_init(&soc->sd_devs[i], blk_paths[i]);
        mod_spi_init(&soc->blks[i], sd_spi_dev_xfer, &soc->sd_devs[i]);
    }
    if (n_dmas > MAX_COMP_TILES) n_dmas = MAX_COMP_TILES;
    soc->n_dmas = n_dmas;
    for (uint32_t i = 0; i < soc->n_dmas; i++) mod_dma_init(&soc->dmas[i]);
    if (n_divs > MAX_COMP_TILES) n_divs = MAX_COMP_TILES;
    if (n_fpus > MAX_COMP_TILES) n_fpus = MAX_COMP_TILES;
    if (n_xalus > MAX_COMP_TILES) n_xalus = MAX_COMP_TILES;
    if (n_bitops > MAX_COMP_TILES) n_bitops = MAX_COMP_TILES;
    soc->n_divs = n_divs;
    soc->n_fpus = n_fpus;
    soc->n_xalus = n_xalus;
    soc->n_bitops = n_bitops;
    soc->has_rng = has_rng;
    soc->has_fieldmul = has_fieldmul;
    if (has_rng) mod_rng_init(&soc->rng);
    for (uint32_t i = 0; i < n_divs; i++) mod_div_init(&soc->divs[i]);
    for (uint32_t i = 0; i < n_fpus; i++) mod_fpu_init(&soc->fpus[i]);
    for (uint32_t i = 0; i < n_xalus; i++) mod_alu_init(&soc->xalus[i]);
    for (uint32_t i = 0; i < n_bitops; i++) mod_bitop_init(&soc->bitops[i]);
    mod_fieldmul_init(&soc->fieldmul);
    /* An explicit module setting wins over display/output requests. Otherwise
     * -G and --fb-out opt into graphics; a plain headless boot has no tiles. */
    soc->has_fb = graphics < 0 ? (gui || fb_out_path != NULL) : graphics;
    soc->has_input = input < 0 ? soc->has_fb : input;
    if (!soc->has_fb && (gui || fb_out_path)) {
        fprintf(stderr, "mayn_soc_emu: graphics disabled by MOD_fb=0\n");
        gui = 0;
        fb_out_path = NULL;
    }
    if (soc->has_input) mod_input_init(&soc->input);
    if (soc->has_fb) mod_fb_init(&soc->fb, gui, fb_out_path,
                                soc->has_input ? &soc->input : NULL);
    soc->fb.defer_sdl = (soc->n_threads > 1) ? 1 : 0;
    if (strcmp(net_mode, "none") == 0) {
        soc->has_eth = 0;
    } else {
        soc->has_eth = 1;
        mod_eth_init(&soc->eth, net_mode);
    }

    if (mod_sram_init(&soc->shared_sram, shared_cells) != 0) {
        perror("shared_sram");
        free(soc);
        return 1;
    }
    for (uint32_t i = 0; i < n_mailboxes; i++) mod_mailbox_init(&soc->mailboxes[i]);

    mayn_bus_t bus = { soc_bus_read, soc_bus_write, soc };
    for (uint32_t i = 0; i < n_cores; i++) {
        core_tile_t *t = &soc->tiles[i];
        t->local_cells = local_cells;
        t->local_ram = calloc(local_cells, sizeof(mayn_word_t));
        if (!t->local_ram) { perror("calloc"); return 1; }
        mayn_core_init(&t->core, i, bus, trace);
        mod_alu_init(&t->alu);
        mod_muxer_init(&t->muxer);
        mod_timer_init(&t->timer);

        /* Default window 0 -> Shared SRAM (0x100), window 1 -> Mailbox 0 (0x200) */
        t->muxer.win[0].tile = TILE_SHARED_SRAM;
        t->muxer.win[0].base = 0;
        t->muxer.win[0].ctrl = 1;
        if (n_mailboxes > 0) {
            t->muxer.win[1].tile = TILE_MAILBOX_BASE;
            t->muxer.win[1].base = 0;
            t->muxer.win[1].ctrl = 1;
        }
        /* Compact portals: SHRAM, mailbox, UART, system control, DMA,
         * divider, FPU, and input.  Software may rebind every entry. */
        const mayn_word_t portal_tiles[COMPACT_PORTALS] = {
            TILE_SHARED_SRAM, TILE_MAILBOX_BASE, TILE_SHARED_UART,
            TILE_CORE_CTRL_BASE, TILE_DMA, TILE_DIV_BASE, TILE_FPU_BASE, TILE_INPUT
        };
        for (int p = 0; p < COMPACT_PORTALS; p++) {
            t->muxer.portal[p].tile = portal_tiles[p];
            t->muxer.portal[p].base = 0;
            t->muxer.portal[p].ctrl = 0;
        }

        const char *bin = core_bins[i] ? core_bins[i] : default_bin;
        if (bin && load_bin(t, bin) != 0) return 1;
    }

    uint64_t ticks = 0;
    if (soc->n_threads <= 1) {
        for (;;) {
            int active = 0;
            if (gui && (ticks & 4095) == 0) mod_fb_poll(&soc->fb);
            if (soc->has_eth && (ticks & 255) == 0) mod_eth_poll(&soc->eth);
            for (uint32_t d = 0; d < soc->n_dmas; d++) {
                mod_dma_tick(&soc->dmas[d], soc,
                             (dma_tile_read_fn)route_tile_read,
                             (dma_tile_write_fn)route_tile_write);
            }
            for (uint32_t i = 0; i < n_cores; i++) {
                if (step_core(&soc->tiles[i])) active = 1;
            }
            ticks++;
            if (!active) break;
            if (max_cycles && ticks >= max_cycles) {
                fprintf(stderr, "mayn_soc_emu: reached max cycles (%llu)\n", (unsigned long long)max_cycles);
                break;
            }
        }
    } else {
        uint32_t n_workers = soc->n_threads - 1;
        par_pool_t pool;
        memset(&pool, 0, sizeof(pool));
        pool.soc = soc;
        pool.n_workers = n_workers;
        pool.workers = calloc(n_workers, sizeof(par_worker_t));
        if (!pool.workers) { perror("calloc"); return 1; }
        pthread_mutex_init(&pool.mu, NULL);
        pthread_cond_init(&pool.cv_start, NULL);
        pthread_cond_init(&pool.cv_done, NULL);

        uint32_t base = n_cores / soc->n_threads;
        uint32_t rem = n_cores % soc->n_threads;
        uint32_t main_start = 0;
        uint32_t main_end = base + (rem > 0 ? 1 : 0);
        uint32_t cur = main_end;
        for (uint32_t w = 0; w < n_workers; w++) {
            uint32_t len = base + ((w + 1) < rem ? 1 : 0);
            pool.workers[w].pool = &pool;
            pool.workers[w].start = cur;
            pool.workers[w].end = cur + len;
            cur += len;
            if (pthread_create(&pool.workers[w].thread, NULL, par_worker_fn, &pool.workers[w]) != 0) {
                perror("pthread_create");
                return 1;
            }
        }

        for (;;) {
            uint64_t epoch_ticks = quantum;
            if (max_cycles && ticks + epoch_ticks > max_cycles) {
                epoch_ticks = max_cycles - ticks;
            }
            if (gui) {
                pthread_mutex_lock(&soc->io_lock);
                mod_fb_poll(&soc->fb);
                pthread_mutex_unlock(&soc->io_lock);
            }
            if (soc->has_eth) {
                pthread_mutex_lock(&soc->io_lock);
                mod_eth_poll(&soc->eth);
                pthread_mutex_unlock(&soc->io_lock);
            }
            for (uint32_t d = 0; d < soc->n_dmas; d++) {
                for (uint64_t k = 0; k < epoch_ticks && soc->dmas[d].cmd != 0; k++) {
                    mod_dma_tick(&soc->dmas[d], soc,
                                 (dma_tile_read_fn)route_tile_read,
                                 (dma_tile_write_fn)route_tile_write);
                }
            }

            pthread_mutex_lock(&pool.mu);
            pool.epoch_ticks = epoch_ticks;
            pool.done_count = 0;
            pool.any_active = 0;
            pool.epoch++;
            pthread_cond_broadcast(&pool.cv_start);
            pthread_mutex_unlock(&pool.mu);

            int local_active = run_slice_ticks(soc, main_start, main_end, epoch_ticks);

            pthread_mutex_lock(&pool.mu);
            while (pool.done_count < pool.n_workers) {
                pthread_cond_wait(&pool.cv_done, &pool.mu);
            }
            int active = local_active | pool.any_active;
            pthread_mutex_unlock(&pool.mu);

            ticks += epoch_ticks;
            if (!active) break;
            if (max_cycles && ticks >= max_cycles) {
                fprintf(stderr, "mayn_soc_emu: reached max cycles (%llu)\n", (unsigned long long)max_cycles);
                break;
            }
        }

        pthread_mutex_lock(&pool.mu);
        pool.stop = 1;
        pthread_cond_broadcast(&pool.cv_start);
        pthread_mutex_unlock(&pool.mu);
        for (uint32_t w = 0; w < n_workers; w++) {
            pthread_join(pool.workers[w].thread, NULL);
        }
        pthread_cond_destroy(&pool.cv_done);
        pthread_cond_destroy(&pool.cv_start);
        pthread_mutex_destroy(&pool.mu);
        free(pool.workers);
    }

    if (dump) {
        for (uint32_t i = 0; i < n_cores; i++) {
            fprintf(stderr, "=== Core %u ===\n", i);
            mayn_core_dump(&soc->tiles[i].core);
            fprintf(stderr, "INTC: vec=0x%llx en=%llu pend=%llu per=%llu in_irq=%d saved_ip=0x%llx\n",
                    (unsigned long long)soc->tiles[i].intc.vec,
                    (unsigned long long)soc->tiles[i].intc.enable,
                    (unsigned long long)soc->tiles[i].intc.pend,
                    (unsigned long long)soc->tiles[i].intc.period,
                    soc->tiles[i].intc.in_irq,
                    (unsigned long long)soc->tiles[i].intc.saved_ip);
        }
        fprintf(stderr, "Total ticks: %llu\n", (unsigned long long)ticks);
    }

    if (soc->n_threads > 1) {
        for (uint32_t i = 0; i < MAX_MAILBOXES; i++) {
            pthread_mutex_destroy(&soc->mbox_locks[i]);
        }
        pthread_mutex_destroy(&soc->io_lock);
    }
    for (uint32_t i = 0; i < n_cores; i++) free(soc->tiles[i].local_ram);
    if (soc->has_eth) mod_eth_close(&soc->eth);
    if (soc->has_rng) mod_rng_close(&soc->rng);
    if (soc->has_fb) mod_fb_close(&soc->fb);
    for (uint32_t i = 0; i < soc->n_blks; i++) sd_spi_dev_close(&soc->sd_devs[i]);
    mod_sram_free(&soc->shared_sram);
    free(soc);
    return 0;
}
