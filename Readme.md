# MAYN — Modular Pure-Move Multi-Core Computer Architecture

**MAYN** is a complete, vertically integrated 64-bit and 32-bit computer system built around a **single-instruction, pure-move architecture** (`dst <- src`). Every computation, branch, memory access, peripheral interaction, and inter-core operation is expressed as a memory-mapped data move routed through a per-core **programmable Muxer**.

The main branch contains the actively developed stack from silicon to operating system, written in C, SystemVerilog, and MAYN Assembly (with zero Python dependencies):

- **Heterogeneous Multi-Core SystemVerilog RTL (`rtl/`):** Mix the standard 2-stage `mayn_core` and compact sequential `mayn_core_small` freely in one 32-bit or 64-bit SoC, with a parallel per-tile crossbar, DMA, INTC, iterative divider, 2-stage IEEE-754 FPU with optional async clock-domain bridge, display, input, storage, external-memory, and boot support.
- **TOML-Driven SoC Configurator (`tools/mayn_cfg.c`, `soc/`):** Models FPGA fabric budgets (LUT, FF, DSP, BRAM, Fmax) calibrated to measured Yosys synthesis on Lattice ECP5 and Xilinx Artix-7, auto-generates `rtl/mayn_soc_cfg.svh` and tile maps, and supports arbitrary module counts and custom future tiles.
- **Modular C Emulators (`emu/`):** Single-core (`mayn_emu`, `mayn32_emu`) and multi-core SoC (`mayn_soc_emu`, `mayn32_soc_emu`) emulators with live SDL2 GUI display (`-G`), PPM screenshot export, and persistent block disk (`-B`).
- **Shared System Control & Resource ABI:** One low-cost Tile `0x380` exposes global topology, per-core reset/IPI/loader blocks, and extensible typed resource descriptors. Kernels can lease multiple ALUs or other devices by class/capability and attach them to process Muxer windows.
- **Optimizing Toolchain (`tools/`):** Macro & optimizing assembler (`mayn_as`, `-O0/-O1/-O2`), optimizing extended-C compiler (`mayn_cc`, `-O0/-O2`), and binary-to-hex BRAM converter (`bin2hex`).
- **MAYNIX (`maynix/`, separate Git submodule):** Active Unix-like OS development with descriptor-driven hardware discovery, atomic resource leasing, and backward-compatible resource-aware `MXR2` executables.

The inactive Forth stack and MAYN-C-OS snapshot remain available on the `archive/forth` and `archive/mayn-c-os` branches respectively; they are intentionally absent from the active main-branch build.

---

## Documentation Index

| Document | Audience & Contents |
|---|---|
| **[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)** | System architecture, 64b/32b ISA summary, Muxer segmentation, complete Tile & Register Map (`0x0000`..`0xF00`), boot process, dynamic core boot & IPI, and interconnect scaling. |
| **[docs/PROGRAMMING.md](docs/PROGRAMMING.md)** | Programmer guide for `mayn_as`, `mayn_cc`, `std/mayn.h`, multi-core control, compact portals, and resource-aware MAYNIX executables. |
| **[docs/RTL_AND_FPGA.md](docs/RTL_AND_FPGA.md)** | RTL microarchitecture, measured Yosys LUT/FF/DSP/BRAM/depth tables (ECP5 & Artix-7), FPGA board comparison, TOML SoC Configurator guide, and emulator/Verilator verification reference. |
| **[docs/ISA.md](docs/ISA.md)** & **[docs/ISA32.md](docs/ISA32.md)** | Bit-level 64-bit and 32-bit instruction encoding specifications. |
| **[docs/ASM.md](docs/ASM.md)** | Detailed `mayn_as` assembly syntax and directive reference. |
| **[docs/NETWORK.md](docs/NETWORK.md)** & **[docs/MODULES.md](docs/MODULES.md)** | Original programmable network & modular tile design notes. |
| **[docs/EMULATORS.md](docs/EMULATORS.md)** | Emulator architecture and CLI flag notes. |

---

## Quick Start

### Prerequisites
- C compiler (`cc` / Clang or GCC) and `make`
- Optional: **SDL2** (for live GUI window `-G`), **Verilator 5+** (for RTL simulation), **Yosys** (for FPGA synthesis & resource analysis)

### Build & Run Tests
```sh
# Build all C tools & emulators (output in build/)
make all

# Core assembly & multi-core emulator tests (64b & 32b)
make test

# Optimizing C compiler suite (including Mandelbrot & Full-C on Verilator RTL)
make test-cc

# Hardware DMA, INTC, Divider, FPU, and mixed-core RTL tests
make test-dma-intc test-div-fpu test-rtl-mixed

# Build and test the active operating system
make test-maynix

# Launch interactive TOML SoC Configurator
make config

```

---

## Repository Layout

```
mayn2/
├── docs/          Architecture, programming, RTL/FPGA, and ISA documentation
├── rtl/           Synthesizable SystemVerilog RTL + Verilator C++ testbenches
├── soc/           TOML hardware catalog (catalog.toml) and example SoC configs
├── emu/           Modular 64b/32b single-core & multi-core C emulators
├── tools/         mayn_as, mayn_cc, mayn_cfg, bin2hex, mayn_asm
├── std/           Standard assembly (soc.masm) and C (mayn.h) headers
├── maynix/        Active Unix-like OS (separate Git submodule)
├── examples/      Reference assembly & C test suites (including compact portals)
└── build/         All compiled binaries, .hex images, and Verilator objects (gitignored)
```
