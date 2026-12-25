# MAYN-OS v0.2 (Multi-Core)

A cooperative multitasking + multi-core SMP Forth operating system running identically on both **MAYN64** and **MAYN32** SoCs.

## Features

- **[maynos.fth](maynos.fth)**:
  - **Cooperative Multitasking Scheduler**: Up to 8 tasks with per-task data & return stacks, an 8-instruction native `CODE (SWITCH)` context switcher, `SPAWN`, `YIELD`, non-blocking `TASK-SLEEP`, `TASK-EXIT`, `RUN-TASKS`, and `PS`.
  - **Multi-Core SMP Dispatcher**: Dispatches parallel compute jobs over Shared SRAM + Mailbox 0/1 to worker cores (`SMP-INIT`, `SMP-SUBMIT`, `SMP-WAIT`, `SMP-SHUTDOWN`, `CORES`).
  - **SoC Resource Manager**: Dynamic muxer window allocator (`DEV-ACQUIRE`, `DEV-RELEASE`, `DEVS`) built on `MUX-MAP`/`MUX-UNMAP`.
  - **RAM Filesystem (RAMFS)**: Named in-memory files with `FWRITE`, `LS`, `CAT`, and `EXEC-FILE` (runs stored Forth scripts via `EVALUATE`).
- **[worker.masm](worker.masm)**: Native MAYN worker kernel running on Cores `1..N-1`, pulling job slots from Mailbox 0, executing on each core's local zero-hop ALU, writing `(result, core_id)` to Shared SRAM, and signaling Core 0 via Mailbox 1.

## Running

```sh
make test-os   # Boots 4-core MAYN-OS on both 64-bit and 32-bit SoCs
```
