#include "Vmayn_rng.h"
#include "verilated.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint64_t rd(Vmayn_rng *dut, uint8_t off) {
    dut->req = 1;
    dut->we = 0;
    dut->offset = off;
    dut->eval();
    assert(dut->ready == 1);
    uint64_t data = dut->rdata;
    dut->clk = 1; dut->eval();
    dut->clk = 0; dut->eval();
    return data;
}

static void wr(Vmayn_rng *dut, uint8_t off, uint64_t val) {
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
    Vmayn_rng dut;
    dut.rst_n = 0; dut.clk = 0; dut.req = 0; dut.we = 0; dut.eval();
    dut.clk = 1; dut.eval();
    dut.rst_n = 1; dut.clk = 0; dut.eval();

    // Test MAGIC register
    uint64_t magic = rd(&dut, 0x00);
    assert(magic == 0x524E4731); // RNG_MAGIC

    // Test CAP_OS register
    uint64_t cap = rd(&dut, 0x03);
    assert(cap == 1); // RNG_CAP_OS

    // Test DATA on empty FIFO should stall (ready=0)
    dut.req = 1;
    dut.we = 0;
    dut.offset = 0x02; // DATA offset
    dut.eval();
    assert(dut.ready == 0); // Should stall when empty

    // Test STATUS read to refill buffer (when not faulted)
    uint64_t status = rd(&dut, 0x01);
    assert(status == 1); // RNG_READY (buffer is now filled)

    // Now DATA should work
    uint64_t data = rd(&dut, 0x02);
    assert(data != 0); // Should return some random data

    // Test that we can read multiple words
    for (int i = 1; i < 64; i++) {
        uint64_t data = rd(&dut, 0x02);
        assert(data != 0);
    }

    assert(dut.ready == 0);
    assert(rd(&dut, 1) == 1);
    assert(rd(&dut, 2) != 0);

    // Test write stall behavior (should stall when writing to RNG)
    dut.req = 1;
    dut.we = 1;
    dut.offset = 0x00; // Any offset
    dut.wdata = 0x12345678;
    dut.clk = 0; dut.eval();
    dut.clk = 1; dut.eval();
    assert(dut.ready == 0); // Should stall on write

    // Test out-of-range read should stall (should not fault)
    dut.req = 1;
    dut.we = 0;
    dut.offset = 0x04; // Out of range
    dut.eval();
    assert(dut.ready == 0); // Should stall when reading out of range

    printf("All RNG tests passed!\n");
    return 0;
}