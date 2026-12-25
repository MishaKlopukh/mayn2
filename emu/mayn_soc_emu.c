#include "mayn_core.h"
#include "mod_alu.h"
#include "mod_blk.h"
#include "mod_mailbox.h"
#include "mod_muxer.h"
#include "mod_sram.h"
#include "mod_timer.h"
#include "mod_uart.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CORES     64
#define MAX_MAILBOXES 16

#define TILE_SHARED_SRAM  0x100
#define TILE_MAILBOX_BASE 0x200
#define TILE_SHARED_UART  0x300
#define TILE_BLK_DEV      0x400

typedef struct {
    mayn_core_t  core;
    mod_alu_t    alu;
    mod_muxer_t  muxer;
    mod_timer_t  timer;
    mayn_word_t *local_ram;
    mayn_word_t  local_cells;
} core_tile_t;

typedef struct {
    core_tile_t   tiles[MAX_CORES];
    uint32_t      n_cores;
    mod_sram_t    shared_sram;
    mod_mailbox_t mailboxes[MAX_MAILBOXES];
    uint32_t      n_mailboxes;
    mod_blk_t     blk;
    const char   *save_img_path;
    mayn_word_t   win_size;
} soc_t;

static void save_core_image(soc_t *soc, uint32_t core_id, mayn_word_t words) {
    if (!soc->save_img_path) return;
    core_tile_t *t = &soc->tiles[core_id];
    if (words > t->local_cells) words = t->local_cells;
    FILE *f = fopen(soc->save_img_path, "wb");
    if (!f) { perror(soc->save_img_path); return; }
    for (mayn_word_t i = 0; i < words; i++) {
        mayn_word_t be = mayn_bswap(t->local_ram[i]);
        fwrite(&be, sizeof(mayn_word_t), 1, f);
    }
    fclose(f);
}

static bus_status_t route_tile_read(soc_t *soc, mayn_word_t tile, mayn_word_t offset, mayn_word_t *val) {
    if (tile == TILE_SHARED_SRAM) {
        return mod_sram_read(&soc->shared_sram, offset, val);
    }
    if (tile >= TILE_MAILBOX_BASE && tile < TILE_MAILBOX_BASE + soc->n_mailboxes) {
        return mod_mailbox_read(&soc->mailboxes[tile - TILE_MAILBOX_BASE], offset, val);
    }
    if (tile == TILE_SHARED_UART) {
        return mod_uart_read(offset, val);
    }
    if (tile == TILE_BLK_DEV) {
        return mod_blk_read(&soc->blk, offset, val);
    }
    if (tile < soc->n_cores) {
        core_tile_t *t = &soc->tiles[tile];
        if (offset < t->local_cells) {
            *val = t->local_ram[offset];
            return BUS_OK;
        }
    }
    fprintf(stderr, "mayn_soc_emu: unmapped read tile=0x%" MAYN_PRIx " offset=0x%" MAYN_PRIx "\n", tile, offset);
    return BUS_ERR;
}

static bus_status_t route_tile_write(soc_t *soc, mayn_word_t tile, mayn_word_t offset, mayn_word_t val) {
    if (tile == TILE_SHARED_SRAM) {
        return mod_sram_write(&soc->shared_sram, offset, val);
    }
    if (tile >= TILE_MAILBOX_BASE && tile < TILE_MAILBOX_BASE + soc->n_mailboxes) {
        return mod_mailbox_write(&soc->mailboxes[tile - TILE_MAILBOX_BASE], offset, val);
    }
    if (tile == TILE_SHARED_UART) {
        return mod_uart_write(offset, val);
    }
    if (tile == TILE_BLK_DEV) {
        return mod_blk_write(&soc->blk, offset, val);
    }
    if (tile < soc->n_cores) {
        core_tile_t *t = &soc->tiles[tile];
        if (offset < t->local_cells) {
            t->local_ram[offset] = val;
            return BUS_OK;
        }
    }
    fprintf(stderr, "mayn_soc_emu: unmapped write tile=0x%" MAYN_PRIx " offset=0x%" MAYN_PRIx "\n", tile, offset);
    return BUS_ERR;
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
        if (addr >= 0x0030 && addr <= 0x003F) return mod_uart_read(addr - 0x0030, val);
        if (addr < t->local_cells) {
            *val = t->local_ram[addr];
            return BUS_OK;
        }
        return BUS_ERR;
    }

    mayn_word_t win_idx = (addr / soc->win_size) - 1;
    if (win_idx >= MUXER_WINDOWS || !(t->muxer.win[win_idx].ctrl & 1)) {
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
        if (addr == 0x000E) { save_core_image(soc, core_id, val); return BUS_OK; }
        if (addr >= 0x0008 && addr <= 0x000F) return mod_muxer_write(&t->muxer, addr - 0x0008, val);
        if (addr >= 0x0010 && addr <= 0x001F) return mod_alu_write(&t->alu, addr - 0x0010, val);
        if (addr >= 0x0020 && addr <= 0x002F) return mod_timer_write(&t->timer, addr - 0x0020, val);
        if (addr >= 0x0030 && addr <= 0x003F) return mod_uart_write(addr - 0x0030, val);
        if (addr < t->local_cells) {
            t->local_ram[addr] = val;
            return BUS_OK;
        }
        return BUS_ERR;
    }

    mayn_word_t win_idx = (addr / soc->win_size) - 1;
    if (win_idx >= MUXER_WINDOWS || !(t->muxer.win[win_idx].ctrl & 1)) {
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

static void usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [options] [default.bin]\n"
            "  -n <cores>        Number of cores (default 2, max %d)\n"
            "  -b <mailboxes>    Number of mailboxes (default 4, max %d)\n"
            "  -m <cells>        Per-core local RAM cells (default 65536)\n"
            "  -s <cells>        Shared SRAM cells (default 65536)\n"
            "  -w <win_size>     Muxer window size in words (default 65536)\n"
            "  -c <id>:<file>    Load binary into specific core\n"
            "  -B <disk.img>     Attach persistent block device (tile 0x400)\n"
            "  -I <save.img>     Output path for SYS_SAVE_IMG (0x000E)\n"
            "  --max-cycles <N>  Stop after N ticks (0 = unlimited)\n"
            "  -d                Dump all cores' registers on halt\n"
            "  -t                Trace instructions\n",
            prog, MAX_CORES, MAX_MAILBOXES);
    exit(1);
}

int main(int argc, char **argv) {
    uint32_t n_cores = 2;
    uint32_t n_mailboxes = 4;
    mayn_word_t local_cells = 65536;
    mayn_word_t shared_cells = 65536;
    mayn_word_t win_size = 65536;
    uint64_t max_cycles = 0;
    int dump = 0, trace = 0;
    const char *default_bin = NULL;
    const char *core_bins[MAX_CORES] = {0};
    const char *blk_path = NULL;
    const char *save_img_path = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) n_cores = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) n_mailboxes = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-m") == 0 && i + 1 < argc) local_cells = (mayn_word_t)strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) shared_cells = (mayn_word_t)strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) win_size = (mayn_word_t)strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "-B") == 0 && i + 1 < argc) blk_path = argv[++i];
        else if (strcmp(argv[i], "-I") == 0 && i + 1 < argc) save_img_path = argv[++i];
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

    soc_t *soc = calloc(1, sizeof(soc_t));
    if (!soc) { perror("calloc"); return 1; }
    soc->n_cores = n_cores;
    soc->n_mailboxes = n_mailboxes;
    soc->win_size = win_size;
    soc->save_img_path = save_img_path;
    mod_blk_init(&soc->blk, blk_path);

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

        const char *bin = core_bins[i] ? core_bins[i] : default_bin;
        if (bin && load_bin(t, bin) != 0) return 1;
    }

    uint64_t ticks = 0;
    for (;;) {
        int active = 0;
        for (uint32_t i = 0; i < n_cores; i++) {
            mod_timer_tick(&soc->tiles[i].timer);
            if (mayn_core_step(&soc->tiles[i].core)) active = 1;
        }
        ticks++;
        if (!active) break;
        if (max_cycles && ticks >= max_cycles) {
            fprintf(stderr, "mayn_soc_emu: reached max cycles (%llu)\n", (unsigned long long)max_cycles);
            break;
        }
    }

    if (dump) {
        for (uint32_t i = 0; i < n_cores; i++) {
            fprintf(stderr, "=== Core %u ===\n", i);
            mayn_core_dump(&soc->tiles[i].core);
        }
        fprintf(stderr, "Total ticks: %llu\n", (unsigned long long)ticks);
    }

    for (uint32_t i = 0; i < n_cores; i++) free(soc->tiles[i].local_ram);
    mod_blk_close(&soc->blk);
    mod_sram_free(&soc->shared_sram);
    free(soc);
    return 0;
}
