#include "mayn_core.h"
#include "mod_alu.h"
#include "mod_muxer.h"
#include "mod_timer.h"
#include "mod_uart.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEFAULT_MEM_CELLS (1024 * 1024)

typedef struct {
    mayn_word_t *ram;
    mayn_word_t  ram_cells;
    mod_alu_t    alu;
    mod_muxer_t  muxer;
    mod_timer_t  timer;
} soc_ctx_t;

static bus_status_t soc_read(void *ctx, uint32_t core_id, mayn_word_t addr, mayn_word_t *val) {
    (void)core_id;
    soc_ctx_t *s = (soc_ctx_t *)ctx;
    if (addr >= 0x0008 && addr <= 0x000F) return mod_muxer_read(&s->muxer, addr - 0x0008, val);
    if (addr >= 0x0010 && addr <= 0x001F) return mod_alu_read(&s->alu, addr - 0x0010, val);
    if (addr >= 0x0020 && addr <= 0x002F) return mod_timer_read(&s->timer, addr - 0x0020, val);
    if (addr >= 0x0030 && addr <= 0x003F) return mod_uart_read(addr - 0x0030, val);
    if (addr >= s->ram_cells) {
        fprintf(stderr, "mayn_emu: out-of-bounds read at 0x%" MAYN_PRIx "\n", addr);
        return BUS_ERR;
    }
    *val = s->ram[addr];
    return BUS_OK;
}

static bus_status_t soc_write(void *ctx, uint32_t core_id, mayn_word_t addr, mayn_word_t val) {
    (void)core_id;
    soc_ctx_t *s = (soc_ctx_t *)ctx;
    if (addr >= 0x0008 && addr <= 0x000F) return mod_muxer_write(&s->muxer, addr - 0x0008, val);
    if (addr >= 0x0010 && addr <= 0x001F) return mod_alu_write(&s->alu, addr - 0x0010, val);
    if (addr >= 0x0020 && addr <= 0x002F) return mod_timer_write(&s->timer, addr - 0x0020, val);
    if (addr >= 0x0030 && addr <= 0x003F) return mod_uart_write(addr - 0x0030, val);
    if (addr >= s->ram_cells) {
        fprintf(stderr, "mayn_emu: out-of-bounds write at 0x%" MAYN_PRIx "\n", addr);
        return BUS_ERR;
    }
    s->ram[addr] = val;
    return BUS_OK;
}

static void usage(const char *prog) {
    fprintf(stderr, "Usage: %s [-m cells] [-d] [-t] <program.bin>\n", prog);
    exit(1);
}

int main(int argc, char **argv) {
    mayn_word_t mem_cells = DEFAULT_MEM_CELLS;
    int dump = 0, trace = 0;
    const char *path = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-m") == 0 && i + 1 < argc) {
            mem_cells = (mayn_word_t)strtoull(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "-d") == 0) {
            dump = 1;
        } else if (strcmp(argv[i], "-t") == 0) {
            trace = 1;
        } else if (argv[i][0] == '-') {
            usage(argv[0]);
        } else {
            path = argv[i];
        }
    }

    if (!path || mem_cells < 64) usage(argv[0]);

    soc_ctx_t soc;
    soc.ram = calloc(mem_cells, sizeof(mayn_word_t));
    if (!soc.ram) { perror("calloc"); return 1; }
    soc.ram_cells = mem_cells;
    mod_alu_init(&soc.alu);
    mod_muxer_init(&soc.muxer);
    mod_timer_init(&soc.timer);

    FILE *f = fopen(path, "rb");
    if (!f) { perror("fopen"); free(soc.ram); return 1; }
    size_t nread = fread(soc.ram, sizeof(mayn_word_t), mem_cells, f);
    fclose(f);
    for (size_t i = 0; i < nread; i++) soc.ram[i] = mayn_bswap(soc.ram[i]);

    mayn_bus_t bus = { soc_read, soc_write, &soc };
    mayn_core_t core;
    mayn_core_init(&core, 0, bus, trace);
    for (int i = 0; i < 7; i++) core.regs[i] = soc.ram[i];

    while (mayn_core_step(&core)) {
        mod_timer_tick(&soc.timer);
    }

    if (dump) mayn_core_dump(&core);
    free(soc.ram);
    return 0;
}
