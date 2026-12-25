# MAYN Emulator & Simulator Design

To test both single-core programs and multi-core SoC workloads before hardware/RTL, the emulator suite splits into a **bus-pluggable core** and **device/SoC harnesses**.

---

## 1. Bus-Pluggable Core (`mayn_emu` / `mayn32_emu`)

Instead of indexing a flat `mem[]` array directly, the core issues transactions through a bus interface that models `ready`/`stall`:

```c
typedef enum { BUS_OK = 0, BUS_STALL = 1, BUS_ERR = 2 } bus_status_t;

bus_status_t bus_read(void *ctx, uint32_t core_id, uint64_t addr, uint64_t *val);
bus_status_t bus_write(void *ctx, uint32_t core_id, uint64_t addr, uint64_t val);
```

- **Local Tile Decoding** (handled before hitting the NoC):
  - `0x0000 .. 0x0007`: Core registers (`IP..SW`)
  - `0x0008 .. 0x000F`: Programmable Muxer (segment table)
  - `0x0010 .. 0x001F`: Local Zero-Hop ALU (`OP_A`, `OP_B`, `STATUS`, `ADD..LTU`)
- **64-bit vs 32-bit**: Parameterized via `word_t` (`uint64_t` for MAYN64, `uint32_t` for MAYN32).

---

## 2. Multi-Core SoC Simulator (`mayn_soc_emu`)

Simulates a 2D mesh of tiles (`-mesh WxH`) in deterministic cycle ticks:

1. **Per-Cycle Tick**:
   - Step each non-halted core by 1 instruction (or 1 bus phase). If `bus_read`/`bus_write` returns `BUS_STALL`, the core holds its state for that cycle.
   - Advance all active NoC packets, timers, and multi-cycle module operations (e.g., `MUL`).
2. **Built-in Simulated Modules**:
   - **Shared SRAM** (with atomic `LOCK` register)
   - **Mailbox FIFOs** (inter-core `TX`/`RX`)
   - **Timer** (`CYCLES`, `WAKE_AT`, `WAIT`)
   - **UART** (`TX_DATA` -> host `stdout`, `RX_DATA` <- host `stdin`)
   - **System Directory** at `(0, 0)` for dynamic device leases

---

## 3. Assembler Support (`mayn_asm`)

- Extend `tools/mayn_asm.c` with a `-32` flag to emit 32-bit big-endian cells (`SWI=1`: `DST:12, SRC:12`; `SWI=0`: `DST:24 + SRC:32`) per `docs/ISA32.md`.
