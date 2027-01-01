#include "Vmayn_fieldmul.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>

static Vmayn_fieldmul *dut;
static void tick() {
    dut->clk = 0; dut->eval();
    dut->clk = 1; dut->eval();
}
static void wr(unsigned off, uint64_t value) {
    dut->req = 1; dut->we = 1; dut->offset = off; dut->wdata = value;
    tick(); dut->req = 0; dut->we = 0; tick();
}
static uint64_t rd() {
    dut->req = 1; dut->we = 0; dut->offset = 2; dut->eval();
    while (!dut->ready) tick();
    uint64_t value = dut->rdata;
    tick(); dut->req = 0; tick();
    return value;
}
static void check(unsigned xlen, bool wide, bool square, uint64_t a0, uint64_t b0, uint64_t expected) {
    unsigned n = wide ? 10 : 20;
    for (unsigned i = 0; i < n; i++) wr(1, i == 0 ? a0 : 0);
    if (!square) for (unsigned i = 0; i < n; i++) wr(1, i == 0 ? b0 : 0);
    wr(0, (wide ? 2u : 0u) | (square ? 1u : 0u));
    for (unsigned i = 0; i < n; i++) {
        uint64_t value = rd();
        uint64_t want = (i == 0) ? expected : 0;
        if (value != want) {
            std::fprintf(stderr, "XLEN=%u wide=%u square=%u limb=%u got=%llu expected=%llu\n",
                         xlen, wide, square, i, (unsigned long long)value, (unsigned long long)want);
            std::exit(1);
        }
    }
}
int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    dut = new Vmayn_fieldmul;
    dut->clk = 0; dut->rst_n = 0; dut->req = 0; dut->we = 0; tick(); tick();
    dut->rst_n = 1; tick();
#if MAYN_XLEN == 64
    constexpr unsigned xlen = 64;
    check(xlen, true, false, 1, 2, 2);
    check(xlen, true, true, 7, 0, 49);
#else
    constexpr unsigned xlen = 32;
    check(xlen, false, false, 1, 2, 2);
    check(xlen, false, true, 7, 0, 49);
#endif
    std::puts("fieldmul RTL PASS");
    delete dut;
    return 0;
}
