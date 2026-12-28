#include "Vmayn_mp_soc.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifndef MAYN_XLEN
#define MAYN_XLEN 32
#endif

#if MAYN_XLEN == 64
using word_t = uint64_t;
static inline word_t bswap_word(word_t v) { return __builtin_bswap64(v); }
#else
using word_t = uint32_t;
static inline word_t bswap_word(word_t v) { return __builtin_bswap32(v); }
#endif

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);

    const char *core_bins[4] = {nullptr, nullptr, nullptr, nullptr};
    uint64_t max_cycles = 200000000ULL;
    int verbose = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            char *spec = argv[++i];
            char *colon = strchr(spec, ':');
            if (!colon) { fprintf(stderr, "Bad -c spec: %s\n", spec); return 1; }
            int cid = atoi(spec);
            if (cid < 0 || cid >= 4) { fprintf(stderr, "Core id out of range: %d\n", cid); return 1; }
            core_bins[cid] = colon + 1;
        } else if (strcmp(argv[i], "--max-cycles") == 0 && i + 1 < argc) {
            max_cycles = strtoull(argv[++i], nullptr, 0);
        } else if (strcmp(argv[i], "-v") == 0) {
            verbose = 1;
        }
    }

    Vmayn_mp_soc *dut = new Vmayn_mp_soc;
    dut->clk = 0;
    dut->pix_clk = 0;
    dut->rst_n = 0;
    dut->load_we = 0;
    dut->load_core = 0;
    dut->load_addr = 0;
    dut->load_wdata = 0;
    dut->uart_rx_data = 0;
    dut->ps2_clk = 1;
    dut->ps2_data = 1;
    dut->sd_miso = 1;

    // Load each core's binary while in reset
    for (int c = 0; c < 4; c++) {
        if (!core_bins[c]) continue;
        FILE *f = fopen(core_bins[c], "rb");
        if (!f) { perror(core_bins[c]); return 1; }
        word_t w = 0;
        uint32_t addr = 0;
        while (fread(&w, sizeof(word_t), 1, f) == 1 && addr < 65536) {
            dut->load_we = 1;
            dut->load_core = c;
            dut->load_addr = addr++;
            dut->load_wdata = bswap_word(w);
            dut->clk = 0; dut->pix_clk = 0; dut->eval();
            dut->clk = 1; dut->pix_clk = 1; dut->eval();
        }
        fclose(f);
    }
    dut->load_we = 0;

    // Release reset
    dut->clk = 0; dut->eval();
    dut->rst_n = 1;

    uint64_t cycles = 0;
    while (!dut->all_halted && cycles < max_cycles) {
        dut->clk = 0;
        dut->pix_clk = 0;
        dut->eval();

        if (dut->uart_rx_req) {
            int ch = getchar();
            dut->uart_rx_data = (ch == EOF) ? 0 : (uint8_t)ch;
            dut->eval();
        }

        if (dut->uart_tx_valid) {
            putchar((int)dut->uart_tx_data);
            fflush(stdout);
        }

        dut->clk = 1;
        dut->pix_clk = 1;
        dut->eval();
        cycles++;
    }

    if (verbose) {
        fprintf(stderr, "MAYN%d 4-core RTL halted=%d cycles=%llu\n",
                MAYN_XLEN, (int)dut->all_halted, (unsigned long long)cycles);
    }

    int status = dut->all_halted ? 0 : 1;
    delete dut;
    return status;
}
