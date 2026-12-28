# MAYN Standard Memory-Mapped Modules

All MAYN modules expose a uniform word-addressed `req`/`we`/`offset`/`wdata`/`rdata`/`ready` interface. Writes are non-blocking where possible, and reads stall (`ready = 0` / `BUS_STALL`) whenever a multi-cycle operation or FIFO is not ready.

> For the complete system-wide Tile Address Map (`0x100..0xF00`), per-core local map (`0x0000..0x003F`), and measured FPGA resource costs, see **[docs/ARCHITECTURE.md](ARCHITECTURE.md)** and **[docs/RTL_AND_FPGA.md](RTL_AND_FPGA.md)**.

---

## Per-Core Local Modules (`0x0008..0x003F`)

- **Muxer + Compact Portals (`0x0008..0x000F`):** window registers through `0x0B`, `CORE_ID`/`CORE_COUNT` at `0x0C/0x0D`, and `PORTAL_IDX`/packed `PORTAL_CFG` at `0x0E/0x0F`. Eight 32-word portals occupy data addresses `0xE00..0xEFF`.
- **Local Zero-Hop ALU (`0x0010..0x001F`):** `OP_A` (`0x00`), `OP_B` (`0x01`), `STATUS` (`0x02`), `ADD` (`0x04`), `SUB` (`0x05`), `MUL` (`0x06`, configurable `comb`/`pipe`/`none` in RTL), `AND` (`0x07`), `OR` (`0x08`), `XOR` (`0x09`), `SHL` (`0x0A`), `SHR` (`0x0B`), `ASR` (`0x0C`), `EQ` (`0x0D`), `LT` (`0x0E`), `LTU` (`0x0F`).
- **Timer (`0x0020..0x002F`):** `CYCLES` (`0x00`), `WAKE_AT` (`0x01`), `WAIT` (`0x02`, stalls until `CYCLES >= WAKE_AT`).
- **Local UART (`0x0030..0x0037`):** `TX_DATA` (`0x00`), `RX_DATA` (`0x01`), `STATUS` (`0x02`).
- **Interrupt Controller (`0x0038..0x003F`):** `INT_VEC` (`0x00`), `INT_ENABLE` (`0x01`), `INT_PEND` (`0x02`, W1C), `INT_PERIOD` (`0x03`), `INT_SW_TRIG` (`0x04`), `INT_SAVED_IP` (`0x05`), `INT_RETI` (`0x06`, atomic RP-preserving return), `INT_FAULT_VEC`/`INT_FAULT_ADDR` (`0x07`, hardware fault trapping).

---

## Standard Remote Tiles (`0x100..0xA00+`)

| Tile | Module | Summary |
|---|---|---|
| `0x100` | **Shared SRAM** | Dual-port shared RAM (`0x0000..0xFFFE`) + atomic test-and-set `LOCK` (`0xFFFF`). |
| `0x200..0x207` | **Mailboxes** | 64-entry FWFT FIFOs: `0x00` `TX` (W), `0x01` `RX` (R), `0x02` `STATUS` (`[15:0]=count`, `bit 16=empty`, `bit 17=full`). |
| `0x300` | **Shared UART** | Console TX/RX accessible from worker cores. |
| `0x380` | **Shared System Control** | Global ABI/topology header, per-core reset/IPI/LRAM-loader blocks at `0x0100 + core*0x20`, and an extensible resource descriptor table at `0x1000 + index*8`. |
| `0x400` | **Storage** | Emulator: LBA block disk (`mod_blk`). RTL: Mode-0 MicroSD SPI master + 512B sector buffer (`mayn_spi_sd`). |
| `0x500` | **DMA Engine** | Autonomous `COPY` and `FILL` engine stealing idle Shared SRAM cycles. |
| `0x600..0x607` | **Divider** | Iterative radix-2 signed/unsigned division & modulo (`UDIV`, `UMOD`, `SDIV`, `SMOD`). |
| `0x700..0x707` | **IEEE-754 FPU** | 2-stage pipelined single-precision `FADD`, `FSUB`, `FMUL`, `FDIV`, `ITOF`, `FTOI`, `FEQ`, `FLT`; optional `/2` async CDC clock domain in RTL. |
| `0x800` | **Display FB + 2D Blitter** | 256×192 framebuffer (`COLOR_BITS = 8|16|24` in RTL for 48/96/144 KB BRAM), hardware `CLEAR`/`FILL_RECT`/`DRAW_CHAR` (8×8 font ROM), 640×480@60Hz VGA/TMDS scanout. |
| `0x900` | **HID Input** | 64/256-entry packed event FIFO (`IN_COUNT`, `IN_POP`, `IN_WAIT`, `MOUSE_X/Y/BTN`, `IN_INJECT`); PS/2 Set-2 keyboard receiver in RTL. |
| `0xA00..0xA07` | **Extra Shared ALUs** | Additional remote `mayn_alu` tiles for parallel integer/multiply offloading. |
| `ext RAM` | **SDRAM Controller** | 16-bit `MT48LC16M16` SDRAM controller + direct-mapped BRAM cache (`rtl/mayn_sdram.sv`). |
