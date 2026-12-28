# MAYN RTL Implementation, Synthesis & FPGA Guide

This document details the synthesizable SystemVerilog RTL in `rtl/`, exact measured Yosys synthesis metrics on **Lattice ECP5** and **Xilinx Artix-7**, the **TOML SoC Configurator (`mayn_cfg`)**, board-level capacity comparisons, and the emulator/Verilator verification workflow.

---

## 1. RTL Module Inventory (`rtl/`)

All active multi-core RTL modules are **Verilator 5 `-Wall` clean** (zero warnings) and **Yosys `read_verilog -sv` clean** for both `synth_ecp5` and `synth_xilinx -family xc7`.

| File | Role & Microarchitecture |
|---|---|
| `rtl/mayn_core.sv` | **2-Stage Pipelined Core (`XLEN = 32` or `64`).** Overlaps IF prefetch with EX/WB via split I/D bus for **1-cycle throughput** on immediate & register-source moves (`lit=1, src<8` fast-path) and 2 cycles on indirect loads. Area-optimized: 2 shared regfile read ports, 1 shared `+1` PC incrementer, `src_q` reused for loaded data (no `src_data_q`), decoupled `imem_addr` off `dst_eff`, and atomic RP-preserving `reti_req`. |
| `rtl/mayn_core_small.sv` | **Compact Sequential Core (`XLEN = 32` or `64`).** Implements the identical ISA and bus/interrupt contract with one shared register-read mux and one shared address adder. It trades throughput for substantially fewer LUTs and can be mixed per-core with `mayn_core`. |
| `rtl/mayn_alu.sv` | **Zero-Hop Local / Shared ALU.** Parameterized `XLEN`, `HAS_MUL` (`0` drops all 3/10 DSPs per core), and `PIPE_MUL` (`1` registers `op_a * op_b` into a dedicated FF/DSP stage with 1-cycle stall only on back-to-back `ALU_MUL` reads). |
| `rtl/mayn_muxer.sv` | **Per-Core 8-Window Programmable Muxer.** Slimmed `win_tile[11:0]` + `win_base[15:0]` + `win_valid[7:0]` + `CORE_ID` / `CORE_COUNT`. |
| `rtl/mayn_sram.sv` | **Shared Dual-Port BRAM (`Tile 0x100`)** + hardware atomic test-and-set `LOCK` at offset `0xFFFF`. Infers true `DP16KD` / `RAMB36E1`. |
| `rtl/mayn_mbox.sv` | **64-Entry Synchronous FWFT FIFO Mailbox (`Tiles 0x200+`).** Infers 1 `DP16KD` on ECP5 and 0 BRAM (SLICEM distributed RAM) on Artix-7. |
| `rtl/mayn_dma.sv` | **Autonomous DMA Engine (`Tile 0x500`).** Steals idle Shared SRAM cycles for zero-stall `COPY` and `FILL`. |
| `rtl/mayn_div.sv` | **Iterative Radix-2 Divider (`Tiles 0x600+`).** Signed/unsigned div & mod with `ready` stall. |
| `rtl/mayn_fpu.sv` | **2-Stage Pipelined IEEE-754 Single-Precision FPU (`Tiles 0x700+`).** 2-stage `FADD`/`FSUB`/`FMUL`/`ITOF`/`FTOI` + 25-cycle iterative `FDIV`. |
| `rtl/mayn_cdc_tile.sv` | **Async Clock-Domain Crossing (CDC) Bridge.** 2-phase toggle handshake with 2-FF synchronizers (~10 LUT4!). Decouples slow tiles like `mayn_fpu` onto an independent `/2` or PLL clock domain (`FPU_HALF_CLK = 1`). |
| `rtl/mayn_fb.sv` + `rtl/font8x8.hex` | **Display Framebuffer, 2D Blitter & VGA Scanout (`Tile 0x800`).** 256×192 dual-port BRAM with selectable `COLOR_BITS` (`8`=RGB332/48KB, `16`=RGB565/96KB, `24`=RGB888/144KB), autonomous 1 px/cyc `CLEAR`/`FILL_RECT`/`DRAW_CHAR` (with 96-glyph 8×8 font ROM & transparent bg), and 640×480@60Hz 2× centered integer scaler. |
| `rtl/mayn_tmds.sv` | **DVI/HDMI 8b/10b TMDS Channel Encoder.** Instantiate 3× (R, G, B) to drive ULX3S `GPDI` HDMI differential pairs. |
| `rtl/mayn_ps2.sv` | **PS/2 Keyboard & HID FIFO (`Tile 0x900`).** Synchronized 11-bit frame RX, odd-parity check, Set-2 scancode→ASCII decoder, 64-entry FWFT FIFO, plus `IN_INJECT`. |
| `rtl/mayn_spi_sd.sv` | **MicroSD SPI Master (`Tile 0x400`).** Mode-0 SPI engine + programmable clock divider + 512-byte sector staging RAM. |
| `rtl/mayn_sdram.sv` | **16-bit SDRAM Controller + Direct-Mapped BRAM Cache.** Full `MT48LC16M16` (ULX3S 32 MB) init/refresh/burst FSM with 1-cycle BRAM read-hit cache. |
| `rtl/mayn_uart.sv` | **115200-baud 8N1 UART TX/RX.** |
| `rtl/mayn_uart_boot.sv` | **Hardware USB-UART Program Loader.** Streams `'M','Y', core_id, len, words...` into any core's LRAM while holding `soc_rst_n` low, then releases reset. |
| `rtl/mayn_mp_soc.sv` | **Top-Level Multi-Core SoC.** Parameterized `XLEN`, `N_CORES` (1..16), per-core `SMALL_CORE_MASK`, tile counts/features, boot images, parallel per-tile crossbar, and one shared System Control/resource-discovery tile (`0x380`). |
| `rtl/mayn_portals.sv` | **Compact Portal Block.** Eight packed tile/base descriptors and a 32-word-per-slot low-address decoder. |
| `rtl/mayn_fpga_top.sv` | **FPGA Top-Level Shell.** Reads `rtl/mayn_soc_cfg.svh` under `-DMAYN_USE_CFG` and connects `mayn_mp_soc` + `mayn_uart` + `mayn_uart_boot` to physical pins. |

---

## 2. Measured Yosys Synthesis Results

All numbers below were measured directly with **Yosys 0.72** (`synth_ecp5` for Lattice ECP5 and `synth_xilinx -family xc7` for Xilinx Artix-7; 4-LUT FF-to-FF depth via `ltp -noff`):

| Module | ECP5 32b (`LUT4/FF/DSP/BRAM`) | ECP5 64b (`LUT4/FF/DSP/BRAM`) | Artix-7 32b (`LC/FF/DSP/BRAM`) | Artix-7 64b (`LC/FF/DSP/BRAM`) | 4-LUT Depth |
|---|---|---|---|---|---|
| `mayn_core` | 1,766 / 325 / 0 / 0 | 2,698 / 645 / 0 / 0 | 753 / 324 / 0 / 0 | 1,420 / 644 / 0 / 0 | 20 (32b) / 24 (64b) |
| `mayn_core_small` | 1,202 / 326 / 0 / 0 | 1,708 / 646 / 0 / 0 | 635 / 325 / 0 / 0 | 1,145 / 645 / 0 / 0 | Sequential shared datapath |
| `mayn_alu` (`comb`) | 886 / 64 / 3 / 0 | 1,858 / 128 / 10 / 0 | 570 / 64 / 3 / 0 | 1,064 / 128 / 10 / 0 | 17 (32b) / ~41 (64b) |
| `mayn_alu` (`pipe`) | ~886 / 97 / 3 / 0 | 1,852 / 193 / 10 / 0 | ~570 / 97 / 3 / 0 | ~1,064 / 193 / 10 / 0 | Registered DSP out |
| `mayn_muxer` | 661 / 235 / 0 / 0 | 661 / 235 / 0 / 0 | 382 / 235 / 0 / 0 | 382 / 235 / 0 / 0 | <10 |
| `mayn_dma` | 215 / 150 / 0 / 0 | ~340 / 260 / 0 / 0 | 220 / 150 / 0 / 0 | ~310 / 260 / 0 / 0 | <12 |
| `mayn_div` | 642 / 210 / 0 / 0 | 1,028 / 396 / 0 / 0 | 376 / 210 / 0 / 0 | 649 / 396 / 0 / 0 | <16 |
| `mayn_fpu` | 1,755 / 420 / 4 / 0 | 1,755 / 420 / 4 / 0 | 1,425 / 420 / 2 / 0 | 1,425 / 420 / 2 / 0 | 34 *(use CDC `/2`)* |
| `mayn_cdc_tile` | 10 / 112 / 0 / 0 | ~10 / 176 / 0 / 0 | ~8 / 112 / 0 / 0 | ~8 / 176 / 0 / 0 | <5 |
| `mayn_mbox` (64w) | 139 / 48 / 0 / 1 DP16KD | ~210 / 80 / 0 / 1 DP16KD | 67 / 48 / 0 / 0 *(SLICEM)* | ~110 / 80 / 0 / 0 | <10 |
| `mayn_uart` | 72 / 55 / 0 / 0 | 72 / 55 / 0 / 0 | 46 / 55 / 0 / 0 | 46 / 55 / 0 / 0 | <8 |
| `mayn_uart_boot` | 111 / 75 / 0 / 0 | ~140 / 107 / 0 / 0 | ~65 / 75 / 0 / 0 | ~85 / 107 / 0 / 0 | <8 |
| `mayn_fb` (8b + Font) | 1,088 / 231 / 0 / 24 DP16KD | 1,088 / 231 / 0 / 24 DP16KD | 212* / 214 / 0 / 12 RAMB36 | 212* / 214 / 0 / 12 RAMB36 | 11 |
| `mayn_fb` (16b / 24b) | 1,320 / 247 / 48 DP16KD *(16b)*; 1,286 / 263 / 72 DP16KD *(24b)* | same | 24 / 36 RAMB36 | 24 / 36 RAMB36 | 11 |
| `mayn_tmds` (×3 RGB) | 429 / 45 / 0 / 0 | 429 / 45 / 0 / 0 | 135 / 45 / 0 / 0 | 135 / 45 / 0 / 0 | 12 |
| `mayn_ps2` | 287 / 120 / 0 / 1 DP16KD | 287 / 120 / 0 / 1 DP16KD | 124 / 80 / 0 / 0 *(SLICEM)* | 124 / 80 / 0 / 0 | 10 |
| `mayn_spi_sd` | 122 / 113 / 0 / 1 DP16KD | 122 / 113 / 0 / 1 DP16KD | 56 / 72 / 0 / 0 *(SLICEM)* | 56 / 72 / 0 / 0 | 7 |
| `mayn_sdram` (+4KB$) | 322 / 346 / 0 / 3 DP16KD | ~380 / 410 / 0 / 5 DP16KD | 197 / 244 / 0 / 1.5 RAMB36 | ~240 / 310 / 0 / 2.5 RAMB36 | 9 |

*\*Artix-7 `mayn_fb` measured prior to Font ROM addition (+~1 BRAM).*

On the MAYN-CC suite, `mayn_core_small` takes about **1.84×** as many cycles as `mayn_core` (106,325 vs. 57,895 at 32-bit; 106,321 vs. 57,891 at 64-bit). In exchange, the isolated core uses **32%/37% fewer ECP5 LUT4s** at 32/64-bit and **16%/19% fewer Artix-7 LUT primitives**, with essentially unchanged FF count. The per-core ALU, Muxer, and local RAM remain separate SoC resources, so whole-tile savings are smaller than the isolated-core percentages.

---

## 3. FPGA Board Capacity Overview

Estimated capacity for a full PC (DMA + DIV + FPU on `/2` CDC + 4 Mailboxes + Display + Input + Storage + External RAM, 4K-word LRAM/core, 4K-word SHRAM, within 80% LUT / 90% BRAM+DSP):

| Board (FPGA) | Fabric (`LUT / DSP / BRAM`) | MAYN32 Cores | MAYN64 Cores | Est. Fmax | Toolchain (macOS ARM) |
|---|---|---|---|---|---|
| **ULX3S-85F** (`ECP5-85F`) | 83.6K LUT4 / 156 / 416 KB | **16** | **9–10** *(6 w/ 4 FPU + 4 XALU + Blitter + Custom)* | ~95–115 MHz | Native `nextpnr-ecp5` (~15s) |
| **ULX3S-45F** (`ECP5-45F`) | 43.8K LUT4 / 72 / 216 KB | **7–8** | **4** | ~100–115 MHz | Native `nextpnr-ecp5` |
| **Basys 3** (`XC7A35T`) | 20.8K LC / 90 / 200 KB | **6** *(+PSRAM PMOD)* | **2–3** | ~140–165 MHz | `openXC7` (Docker) / Vivado |
| **Arty A7-35T** (`XC7A35T`) | 20.8K LC / 90 / 200 KB | **4** *(w/ DDR3)* | **2** *(w/ DDR3)* | ~140–160 MHz | `openXC7` (Docker) / Vivado |
| **Arty / Nexys A7-100T** (`XC7A100T`) | 63.4K LC / 240 / 540 KB | **16+** | **12–14** | ~130–160 MHz | `openXC7` (Docker) / Vivado |

---

## 4. TOML SoC Configurator (`tools/mayn_cfg.c` & `soc/`)

`mayn_cfg` is a zero-dependency C tool that reads hardware specs from **[soc/catalog.toml](soc/catalog.toml)** and reads/writes SoC architectures in TOML (see [soc/ulx3s_64_workstation.toml](soc/ulx3s_64_workstation.toml) and [soc/basys3_32_pc.toml](soc/basys3_32_pc.toml)).

### Example TOML SoC Specification
```toml
[soc]
board        = "ulx3s-85f"
xlen         = 64
lram_words   = 4096
shram_words  = 4096
local_mul    = "pipe"        # "comb" | "pipe" | "none"
fpu_half_clk = true          # run FPU on independent /2 CDC clock domain
boot         = "standalone"  # "uart" | "standalone" | "image"
fb_bpp       = 8             # 8=RGB332 (48KB), 16=RGB565 (96KB), 24=RGB888 (144KB)

[[core]]
type  = "mayn_core"         # lowest core IDs; latency-sensitive work
count = 1

[[core]]
type  = "mayn_core_small"   # compact efficiency cores
count = 5

[modules]
mbox = 4
uart = 1
dma  = 1
div  = 2
fpu  = 4
xalu = 4
hdmi = 1
usb-hid = 1
sd-spi  = 1
sdram   = 1

[[custom]]
id      = "raytracer"
desc    = "Hardware Ray-Box Intersector"
qty     = 1
lut4    = 3200
dsp     = 8
bram_kb = 16
tile    = 0xF00
```

### Common `mayn_cfg` Commands
```sh
make config                                                    # Interactive TUI
./build/mayn_cfg soc/ulx3s_64_workstation.toml --write         # Generate rtl/mayn_soc_cfg.svh & build/mayn_soc.conf
./build/mayn_cfg --board basys3 --xlen 32 --autofit --save soc/my.toml
./build/mayn_cfg --board basys3 --core-mix mayn_core=1,mayn_core_small=5 --write
./build/mayn_cfg --xlen 64 --compare                           # Compare autofit capacity across all boards
./build/mayn_cfg soc/ulx3s_64_workstation.toml --json          # Machine-readable JSON for future GUI frontends
./build/mayn_cfg --list-boards                                 # Show boards from soc/catalog.toml
./build/mayn_cfg --list-mods                                   # Show all RTL, I/O, and accelerator tiles
```

The older `[soc] cores = N` form remains supported and selects `N` standard `mayn_core` instances. Core groups are ordered by core ID. Generated RTL uses `MAYN_CFG_SMALL_CORE_MASK`; each System Control core block reports its implementation ID and capabilities. The C emulator is ISA-functional and treats both implementations identically while retaining the mask in the generated manifest.

---

## 5. Emulators & Verification (`emu/`, `Makefile`)

### C Emulators (`emu/`)
- `build/mayn_emu` / `build/mayn32_emu`: Fast single-core emulators (`-d` dumps registers on halt).
- `build/mayn_soc_emu` / `build/mayn32_soc_emu`: Full multi-core SoC emulators:
  - `-n <cores>` — Number of cores (up to 64)
  - `-s <words>` — Shared SRAM word count
  - `-D <divs>` / `-F <fpus>` / `-A <xalus>` — Multi-instance Dividers (`0x600+`), FPUs (`0x700+`), Extra Shared ALUs (`0xA00+`)
  - `--cfg <build/mayn_soc.conf>` — Auto-load core and tile counts directly from `mayn_cfg --write`
  - `-c <id>:<bin>` — Load binary into specific core `id`
  - `-B <disk.img>` — Attach persistent block storage file (`Tile 0x400`)
  - `-I <out.img>` — Save Core 0 snapshot on `SAVE-IMAGE`
  - `-G` — Open live 3× SDL2 GUI window (`768×576`) for `Tile 0x800` + keyboard/mouse input (`Tile 0x900`)
  - `--fb-out <file.ppm>` — Dump framebuffer to PPM image on halt

### Verilator RTL Testbenches (`rtl/tb_mayn_mp.cpp`)
- `make rtl-mp` builds `build/mayn32_mp_rtl` and `build/mayn64_mp_rtl` with `-Wall` (zero warnings).
- Supports `-c <id>:<bin>`, `-v` (prints halt status & cycle count), and `--max-cycles <N>`.
- Standalone cold-boot verification: compile `mayn_mp_soc` with `-GBOOT_HEX="build/boot_sd32.hex"` (generated by `make boot-hex` via `tools/bin2hex.c`) and run with no `-c` flag.

---

## 6. Real FPGA Bitstream & USB-UART Upload Walkthrough

### Building an ECP5 Bitstream (e.g. Radiona ULX3S-85F)
1. **Generate config & boot hexes:**
   ```sh
   make build/mayn_cfg boot-hex
   ./build/mayn_cfg soc/ulx3s_64_workstation.toml --boot standalone --write
   ```
2. **Synthesize with Yosys** (using the generated `rtl/mayn_soc_cfg.svh`):
   ```sh
   yosys -p "read_verilog -sv -DMAYN_USE_CFG -Irtl \
     rtl/mayn_core.sv rtl/mayn_core_small.sv rtl/mayn_alu.sv rtl/mayn_muxer.sv rtl/mayn_sram.sv \
     rtl/mayn_mbox.sv rtl/mayn_dma.sv rtl/mayn_div.sv rtl/mayn_fpu.sv \
     rtl/mayn_cdc_tile.sv rtl/mayn_fb.sv rtl/mayn_ps2.sv rtl/mayn_spi_sd.sv \
     rtl/mayn_mp_soc.sv rtl/mayn_uart.sv rtl/mayn_uart_boot.sv rtl/mayn_fpga_top.sv; \
     synth_ecp5 -top mayn_fpga_top -json build/mayn_ulx3s.json"
   ```
3. **Place, route, pack, and flash** (requires `nextpnr-ecp5`, `ecppack`, `fujprog`, and your board's `.lpf` pin constraints):
   ```sh
   nextpnr-ecp5 --85k --package CABGA381 --json build/mayn_ulx3s.json \
     --lpf board/ulx3s_v316.lpf --textcfg build/mayn_ulx3s.config
   ecppack --compress build/mayn_ulx3s.config build/mayn_ulx3s.bit
   fujprog build/mayn_ulx3s.bit
   ```

### Hot-Reloading Programs Over USB-UART (`mayn_uart_boot.sv`)
With `boot_enable = 1`, you can upload a new `.bin` to any core over 115200-baud 8N1 serial without re-synthesizing the bitstream:
1. Send the 5-byte header: `0x4D` (`'M'`), `0x59` (`'Y'`), `core_id` (`0..15`), `n_words & 0xFF`, `(n_words >> 8) & 0xFF`.
2. Send `n_words` little-endian `XLEN`-bit words (`4` bytes/word for MAYN32, `8` bytes/word for MAYN64). *(Note: `.bin` files on disk are big-endian, so byte-swap each word when streaming.)*
3. `mayn_uart_boot` automatically holds `u_soc` in reset during transfer and releases reset on the final byte so the target core boots immediately.

