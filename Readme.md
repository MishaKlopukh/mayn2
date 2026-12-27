# MAYN — Modular Pure-Move Multi-Core Computer Architecture

**MAYN** is a complete, vertically integrated 64-bit and 32-bit computer system built around a **single-instruction, pure-move architecture** (`dst <- src`). Every computation, branch, memory access, peripheral interaction, and inter-core operation is expressed as a memory-mapped data move routed through a per-core **programmable Muxer**.

The repository contains the entire stack from silicon to operating system — written in C, SystemVerilog, MAYN Assembly, and self-bootstrapping Forth-2012 (with zero Python dependencies):

- **Heterogeneous Multi-Core SystemVerilog RTL (`rtl/`):** Mix the standard 2-stage `mayn_core` and compact sequential `mayn_core_small` freely in one 32-bit or 64-bit SoC, with a parallel per-tile crossbar, DMA, INTC, iterative divider, 2-stage IEEE-754 FPU with optional async clock-domain bridge, display, input, storage, external-memory, and boot support.
- **TOML-Driven SoC Configurator (`tools/mayn_cfg.c`, `soc/`):** Models FPGA fabric budgets (LUT, FF, DSP, BRAM, Fmax) calibrated to measured Yosys synthesis on Lattice ECP5 and Xilinx Artix-7, auto-generates `rtl/mayn_soc_cfg.svh` and tile maps, and supports arbitrary module counts and custom future tiles.
- **Modular C Emulators (`emu/`):** Single-core (`mayn_emu`, `mayn32_emu`) and multi-core SoC (`mayn_soc_emu`, `mayn32_soc_emu`) emulators with live SDL2 GUI display (`-G`), PPM screenshot export, persistent block disk (`-B`), and instant-boot image saving (`-I`).
- **Shared System Control & Resource ABI:** One low-cost Tile `0x380` exposes global topology, per-core reset/IPI/loader blocks, and extensible typed resource descriptors. Kernels can lease multiple ALUs or other devices by class/capability and attach them to process Muxer windows.
- **Optimizing Toolchain (`tools/`):** Macro & optimizing assembler (`mayn_as`, `-O0/-O1/-O2`), optimizing extended-C compiler (`mayn_cc`, `-O0/-O2`), and binary-to-hex BRAM converter (`bin2hex`).
- **Two Multi-Core Operating Systems (`forth/`, `os/`):**
  - **MAYN-OS (`os/forth/maynos.fth`):** Built on a unified 32b/64b self-bootstrapping **Forth-2012** system with an inline assembler, native code compiler, preemptive multitasking, SMP worker dispatch, persistent block disk, and GUI desktop.
  - **MAYN-C-OS (`os/c/mayncos.c` + `os/c/os_cc.h`):** Written in C with an interactive shell, coalescing heap allocator, RAMFS + persistent disk, cooperative tasks, 4-core SMP, DMA/DIV/FPU/GUI commands, and an **on-chip self-hosting native C JIT compiler** (`cc <file.c>`).
- **MAYNIX (`maynix/`, separate Git submodule):** Active Unix-like OS development with descriptor-driven hardware discovery, atomic resource leasing, and backward-compatible resource-aware `MXR2` executables.

---

## Documentation Index

| Document | Audience & Contents |
|---|---|
| **[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)** | System architecture, 64b/32b ISA summary, Muxer segmentation, complete Tile & Register Map (`0x0000`..`0xF00`), boot process, dynamic core boot & IPI, and interconnect scaling. |
| **[docs/PROGRAMMING.md](docs/PROGRAMMING.md)** | Programmer & user guide for `mayn_as`, `mayn_cc`, `std/mayn.h`, MAYN-Forth 2012, MAYN-OS, and MAYN-C-OS (including the on-chip C JIT). |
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

# Self-bootstrapping Forth-2012 suite & native compiler
make test-forth test-forth-soc test-nc

# Multi-core preemptive MAYN-OS + persistent disk
make test-os

# Optimizing C compiler suite (including Mandelbrot & Full-C on Verilator RTL)
make test-cc

# Multi-core MAYN-C-OS + on-chip C JIT (C emulator + 32b & 64b Verilator RTL)
make test-cos

# Hardware DMA, INTC, Divider, FPU, and 4-core SMP RTL tests
make test-dma-intc test-div-fpu test-rtl-mp

# Launch live SDL2 GUI desktop (requires SDL2)
make run-gui

# Launch interactive TOML SoC Configurator
make config

# Generate standalone cold-boot .hex images (Stage-1 SD ROM, worker, MAYN-C-OS)
make boot-hex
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
├── forth/         Unified 32b/64b self-bootstrapping Forth-2012 + native compiler + GUI
├── os/
│   ├── forth/     MAYN-OS (Forth-2012 OS, GUI desktop demo, test suite)
│   ├── c/         MAYN-C-OS (C OS + on-chip self-hosting C JIT compiler)
│   └── ...        Shared worker.masm & Stage-1 boot_sd.masm ROM
├── examples/      Reference assembly & C test suites (01..08, examples/c/)
└── build/         All compiled binaries, .hex images, and Verilator objects (gitignored)
```
