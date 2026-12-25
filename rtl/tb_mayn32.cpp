#include "Vmayn32_soc.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static inline uint32_t bswap32(uint32_t v) {
    return __builtin_bswap32(v);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);

    int dump = 0;
    const char *path = nullptr;
    uint64_t max_cycles = 50000000ULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-d") == 0) {
            dump = 1;
        } else if (strcmp(argv[i], "--max-cycles") == 0 && i + 1 < argc) {
            max_cycles = strtoull(argv[++i], nullptr, 0);
        } else if (argv[i][0] != '-') {
            path = argv[i];
        }
    }

    if (!path) {
        fprintf(stderr, "Usage: %s [-d] [--max-cycles N] <program32.bin>\n", argv[0]);
        return 1;
    }

    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return 1; }

    Vmayn32_soc *dut = new Vmayn32_soc;
    dut->clk = 0;
    dut->rst_n = 0;
    dut->load_we = 0;
    dut->load_addr = 0;
    dut->load_wdata = 0;
    dut->uart_rx_data = 0;

    // Load big-endian 32-bit binary into SRAM while in reset
    uint32_t word = 0;
    uint32_t addr = 0;
    while (fread(&word, sizeof(uint32_t), 1, f) == 1 && addr < 65536) {
        dut->load_we = 1;
        dut->load_addr = addr++;
        dut->load_wdata = bswap32(word);
        dut->clk = 0; dut->eval();
        dut->clk = 1; dut->eval();
    }
    fclose(f);
    dut->load_we = 0;

    // Release reset
    dut->clk = 0; dut->eval();
    dut->rst_n = 1;

    uint64_t cycles = 0;
    while (!dut->halted && cycles < max_cycles) {
        dut->clk = 0;
        dut->eval();

        // Feed UART RX combinatorially if core is requesting a character
        if (dut->uart_rx_req) {
            int c = getchar();
            dut->uart_rx_data = (c == EOF) ? 0 : (uint8_t)c;
            dut->eval();
        }

        // Capture UART TX on rising edge
        if (dut->uart_tx_valid) {
            putchar((int)dut->uart_tx_data);
            fflush(stdout);
        }

        dut->clk = 1;
        dut->eval();
        cycles++;
    }

    if (dump) {
        static const char *names[7] = {"IP", "RP", "SP", "FP", "RA", "RB", "RC"};
        for (int i = 0; i < 7; i++) {
            uint32_t v = dut->dbg_regs[i];
            fprintf(stderr, "%s: 0x%08x (%d)\n", names[i], v, (int32_t)v);
        }
        uint32_t sw = dut->dbg_regs[6] ? dut->dbg_regs[4] : dut->dbg_regs[5];
        fprintf(stderr, "SW: 0x%08x (%d)\n", sw, (int32_t)sw);
        fprintf(stderr, "RTL cycles: %llu\n", (unsigned long long)cycles);
    }

    delete dut;
    return 0;
}
