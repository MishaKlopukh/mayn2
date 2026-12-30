#include "Vmayn_bitop.h"
#include "verilated.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint64_t rd(Vmayn_bitop *dut, uint8_t off) {
    dut->req = 1;
    dut->we = 0;
    dut->offset = off;
    dut->eval();
    assert(dut->ready == 1);
    return (uint64_t)dut->rdata;
}

static void wr(Vmayn_bitop *dut, uint8_t off, uint64_t val) {
    dut->req = 1;
    dut->we = 1;
    dut->offset = off;
    dut->wdata = val;
    dut->clk = 0; dut->eval();
    dut->clk = 1; dut->eval();
    dut->we = 0; dut->req = 0;
    dut->eval();
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    Vmayn_bitop dut;
    dut.rst_n = 0; dut.clk = 0; dut.req = 0; dut.we = 0; dut.eval();
    dut.clk = 1; dut.eval();
    dut.rst_n = 1; dut.clk = 0; dut.eval();

    uint64_t caps = rd(&dut, 0x03);
    int bits = (caps == 0x1F) ? 64 : 32;
    uint64_t mask = (bits == 64) ? ~UINT64_C(0) : UINT64_C(0xFFFFFFFF);

    wr(&dut, 0x00, 0x12345678u);
    wr(&dut, 0x01, 4);
    assert(rd(&dut, 0x04) == 0x23456781u);
    assert(rd(&dut, 0x05) == 0x81234567u);

    wr(&dut, 0x00, 0x01020304u);
    assert(rd(&dut, 0x08) == 0x04030201u);
    if (bits == 64) {
        wr(&dut, 0x00, UINT64_C(0x0102030405060708));
        assert(rd(&dut, 0x09) == UINT64_C(0x0807060504030201));
    } else {
        assert(rd(&dut, 0x09) == 0x04030201u);
    }

    wr(&dut, 0x00, 0);
    assert(rd(&dut, 0x0B) == (uint64_t)bits);
    assert(rd(&dut, 0x0C) == (uint64_t)bits);
    assert(rd(&dut, 0x0D) == 0);
    wr(&dut, 0x00, 0x00F0u);
    assert(rd(&dut, 0x0B) == (uint64_t)(bits - 8));
    assert(rd(&dut, 0x0C) == 4);
    assert(rd(&dut, 0x0D) == 4);

    wr(&dut, 0x00, mask);
    wr(&dut, 0x01, 2);
    assert(rd(&dut, 0x0E) == 1);
    wr(&dut, 0x00, (uint64_t)-2 & mask);
    wr(&dut, 0x01, 3);
    assert(rd(&dut, 0x0F) == ((uint64_t)-1 & mask));

    wr(&dut, 0x00, 0x05u);
    wr(&dut, 0x01, 0x03u);
    assert(rd(&dut, 0x10) == 0x0Fu);
    assert(rd(&dut, 0x11) == 0u);
    wr(&dut, 0x00, UINT64_C(1) << (bits - 1));
    wr(&dut, 0x01, 2);
    assert(rd(&dut, 0x10) == 0u);
    assert(rd(&dut, 0x11) == 1u);

    wr(&dut, 0x00, 0x6a09e667u);
    assert(rd(&dut, 0x12) == 0xce20b47eu);
    wr(&dut, 0x00, 0x510e527fu);
    wr(&dut, 0x01, 0x9b05688cu);
    wr(&dut, 0x02, 0x1f83d9abu);
    assert(rd(&dut, 0x16) == 0x1f85c98cu);
    wr(&dut, 0x00, 0x6a09e667u);
    wr(&dut, 0x01, 0xbb67ae85u);
    wr(&dut, 0x02, 0x3c6ef372u);
    assert(rd(&dut, 0x17) == 0x3a6fe667u);

    wr(&dut, 0x00, 0xF0u);
    wr(&dut, 0x01, 0x3Cu);
    wr(&dut, 0x02, 0);
    assert(rd(&dut, 0x18) == 0xC0u);
    assert(rd(&dut, 0x19) == 0x3Cu);
    wr(&dut, 0x02, 1);
    assert(rd(&dut, 0x19) == 0xF0u);
    wr(&dut, 0x00, mask);
    wr(&dut, 0x01, 0);
    wr(&dut, 0x02, 1);
    assert(rd(&dut, 0x1A) == 0u);
    assert(rd(&dut, 0x1B) == 1u);

    wr(&dut, 0x00, 0x00010203u);
    assert(rd(&dut, 0x1C) == 0x637c777bu);
    wr(&dut, 0x00, 0xdb135345u);
    assert(rd(&dut, 0x1D) == 0x8e4da1bcu);

    printf("tb_bitop%d (Verilator): PASS\n", bits);
    return 0;
}
