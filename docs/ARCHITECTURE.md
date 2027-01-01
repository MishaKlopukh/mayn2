# MAYN System Architecture

This document describes the complete hardware architecture of **MAYN** (both **MAYN64** and **MAYN32**): its pure-move instruction model, per-core local address space, programmable Muxer virtual memory, system tile map, register interfaces, boot sequence, and multi-core interconnect.

---

## 1. Core Architectural Philosophy

MAYN is a **Transport-Triggered / Pure-Move Architecture (TTA)** with a **single instruction**:

```
dst <- src
```

There are no opcodes for `ADD`, `JMP`, `CALL`, `PUSH`, `POP`, or `SYSCALL`. Instead:
- **Arithmetic & logic** happen by moving operands into a memory-mapped ALU (`0x0010..0x001F`) and reading the desired operation's result address (each operation has its own address, so zero opcode-select writes are needed).
- **Branches & calls** happen by moving an address into `IP` (`0x0000`). Writing to `IP` automatically saves the next instruction's address into `RP` (`0x0001`), turning every jump into a zero-overhead `CALL` if desired.
- **Conditional execution** happens through the hardware switch register `SW` (`0x0007`), which evaluates to `(RC != 0) ? RA : RB`. Moving `SW ~> IP` is a single-instruction conditional branch.
- **Halting** happens by moving `0 ~> IP`.
- **Stacks, pointers, and loops** use the core's built-in signed offset adders (`[base_reg + offset]`), avoiding ALU round-trips for pointer arithmetic.
- **I/O, shared memory, accelerators, and other cores** are all uniform **remote tiles** mapped into a core's address space via its programmable **Muxer**.

---

## 2. Instruction Encoding (64-bit & 32-bit)

Every instruction is either a **Single-Word Instruction (SWI, `swi = 1`)** or a **Double-Word Instruction (DWI, `swi = 0`)**. Words are stored **big-endian** in `.bin` files.

### MAYN64 (`XLEN = 64`)
- **SWI (`bit 63 = 1`, 1 word):**
  - `[63]` `swi = 1`
  - `[62:60]` `drs` (3-bit destination base register selector; `0` = none, `1..7` = `regs[~drs]`)
  - `[59:57]` `srs` (3-bit source base register selector; `0` = none, `1..7` = `regs[~srs]`)
  - `[56]` `lit` (`0` = move effective address/immediate `src_eff`, `1` = load memory/register at `src_eff`)
  - `[55:32]` `dst` (24-bit unsigned absolute address or signed relative offset)
  - `[31:0]` `src` (32-bit context-extended operand)
- **DWI (`bit 63 = 0`, 2 words):**
  - Word 0: `[63]=0`, `[62:60]=drs`, `[59:57]=srs`, `[56]=lit`, `[55:0]=dst` (56-bit signed offset)
  - Word 1: `[63:0]=src` (full 64-bit value/offset)

### MAYN32 (`XLEN = 32`)
- **SWI (`bit 31 = 1`, 1 word):**
  - `[31]=1`, `[30:28]=drs`, `[27:25]=srs`, `[24]=lit`, `[23:12]=dst` (12-bit unsigned absolute address or signed relative offset), `[11:0]=src` (12-bit context-extended operand)
- **DWI (`bit 31 = 0`, 2 words):**
  - Word 0: `[31]=0`, `[30:28]=drs`, `[27:25]=srs`, `[24]=lit`, `[23:0]=dst` (24-bit signed)
  - Word 1: `[31:0]=src` (full 32-bit value/offset)

### SWI Contextual Extension

SWI fields use all encoded bits for compact absolute addressing while retaining signed base-relative offsets:

- An unbased destination (`drs = 0`) is zero-extended; a based destination is sign-extended before adding its base register.
- An unbased indirect source (`lit = 1`, `srs = 0`) is zero-extended; a based source offset is sign-extended.
- An ordinary unbased immediate remains sign-extended.
- DWI extension rules are unchanged.

Consequently MAYN32 directly addresses every memory word in `0x000..0xFFF` with an SWI, rather than only `0x000..0x7FF`. MAYN64 similarly exposes the full 24-bit absolute destination and 32-bit absolute indirect-source fields. For example, `#0xFFF ~> RA` and `RA ~> 0xFFF` are single-word MAYN32 instructions, while `#FP-1 ~> RA`, `-1 ~> RA`, and immediate control-flow targets retain signed semantics. A target outside the signed source range uses an IP-relative SWI when reachable or a DWI.

### Core Shadow Registers (`0x0000..0x0007`)

| Addr | Name | `drs`/`srs` Code | Role |
|---|---|---|---|
| `0x0000` | `IP` | `7` (`~0`) | Instruction Pointer. Writing `X ~> IP` saves `IP_next` into `RP` and branches to `X`. Writing `0 ~> IP` halts the core. |
| `0x0001` | `RP` | `6` (`~1`) | Return Pointer (automatically written on every `IP` write). |
| `0x0002` | `SP` | `5` (`~2`) | Stack Pointer (general-purpose with offset addressing). |
| `0x0003` | `FP` | `4` (`~3`) | Frame Pointer (general-purpose). |
| `0x0004` | `RA` | `3` (`~4`) | General-purpose / `SW` true branch value. |
| `0x0005` | `RB` | `2` (`~5`) | General-purpose / `SW` false branch value. |
| `0x0006` | `RC` | `1` (`~6`) | General-purpose / `SW` condition (`RC != 0`). |
| `0x0007` | `SW` | — | Read-only hardware switch: `(RC != 0) ? RA : RB`. |

---

## 3. Per-Core Local Address Map (`0x0000..0xFFFF`)

Each core has a private 64K-word local window (`0x0000..0xFFFF`). Addresses `0x0000..0x003F` are zero-hop local hardware registers; `0x0040..0xFFFF` are private 1-cycle local RAM (LRAM).

| Address | Module | Registers |
|---|---|---|
| `0x0000..0x0007` | Core Regs | `IP`, `RP`, `SP`, `FP`, `RA`, `RB`, `RC`, `SW` |
| `0x0008..0x000F` | **Muxer + Portals** | `0x08`: `MUX_IDX`, `0x09`: `MUX_TILE`, `0x0A`: `MUX_OFFSET`, `0x0B`: `MUX_CTRL`, `0x0C`: `CORE_ID`, `0x0D`: `CORE_COUNT`, `0x0E`: `PORTAL_IDX`, `0x0F`: packed `PORTAL_CFG`. |
| `0x0010..0x001F` | **Local ALU** | `0x10`: `ALU_A`, `0x11`: `ALU_B`, `0x12`: `ALU_STATUS`, `0x14`: `ADD`, `0x15`: `SUB`, `0x16`: `MUL`, `0x17`: `AND`, `0x18`: `OR`, `0x19`: `XOR`, `0x1A`: `SHL`, `0x1B`: `SHR`, `0x1C`: `ASR`, `0x1D`: `EQ`, `0x1E`: `LT` (signed), `0x1F`: `LTU` (unsigned) |
| `0x0020..0x002F` | **Timer** | `0x20`: `TIMER_CYCLES` (R), `0x21`: `TIMER_WAKE` (W), `0x22`: `TIMER_WAIT` (R: stalls core until `cycles >= wake`) |
| `0x0030..0x0037` | **Local UART** | `0x30`: `UART_TX` (W), `0x31`: `UART_RX` (R), `0x32`: `UART_STATUS` (R: bit 0 = TX ready) |
| `0x0038..0x003F` | **INTC** | `0x38`: `INT_VEC` (R/W), `0x39`: `INT_ENABLE` (R/W), `0x3A`: `INT_PEND` (R; W1C clears bits), `0x3B`: `INT_PERIOD` (R/W: periodic timer IRQ bit 0), `0x3C`: `INT_SW_TRIG` (W: ORs into `INT_PEND`), `0x3D`: `INT_SAVED_IP` (R), `0x3E`: `INT_RETI` (W: clears `in_irq`; if non-zero, atomically sets `IP = val` without clobbering `RP`!), `0x3F`: `INT_FAULT_VEC` (W: hardware bus/window fault trap vector) / `INT_FAULT_ADDR` (R: faulting address) |
| `0x0040..0x0DFF` | **Low Local RAM** | 3,520 directly SWI-addressable private words on MAYN32. |
| `0x0E00..0x0EFF` | **Compact Portals** | Eight configurable 32-word remote-tile apertures; data accesses use ordinary one-word MAYN32 SWIs. Instruction fetches still see LRAM. |
| `0x0F00..0xFFFF` | **Local RAM** | Remaining private dual-port BRAM, including the conventional high stack. Word `0` holds the boot entry vector. |

---

## 4. Programmable Muxer & Virtual Segmentation

### Compact portals

Compact portals handle register-sized resources without spending a 512Kw/1Mw
window or a core register on a high-address base. `PORTAL_IDX` selects one of
eight slots. `PORTAL_CFG` packs `valid` in bit 31, a 12-bit tile ID in bits
27:16, and a 16-bit tile base in bits 15:0. Portal `p` is visible at
`0xE00 + p*0x20 .. +0x1F`.

Reset descriptors suggest portal 0 Shared RAM scratch, 1 Mailbox 0, 2 shared
UART, 3 System Control, 4 DMA, 5 Divider 0, 6 FPU 0, and 7 Input, but reset
leaves every portal disabled for compatibility with existing LRAM data. Software
enables or replaces the bindings explicitly.
System Control reports portal count and aperture size at offsets `0x0007` and
`0x0008`. Portal data overlays only data space, so the same LRAM addresses
remain executable and the reservation costs no instruction capacity.

The core decodes region selectors in bits 55:48 on MAYN64 and 23:20 on MAYN32. Selector 0 is local; selectors 1 onward select remote windows. Window offsets are 48 bits and 20 bits respectively. MAYNIX currently manages the first eight remote windows. The table below describes their reset mappings; the CPU base of window `n` is `(n + 1) * WIN_SIZE`.

| MAYN64 Virtual Range | MAYN32 Virtual Range | Window | Default Reset Mapping |
|---|---|---|---|
| `0x1000000000000` | `0x100000` | Window 0 | Tile `0x100` (Shared SRAM), offset `0`, enabled |
| `0x2000000000000` | `0x200000` | Window 1 | Tile `0x200` (Mailbox 0), offset `0`, enabled |
| `0x3000000000000` | `0x300000` | Window 2 | Disabled (available for dynamic mapping) |
| `0x4000000000000` onward | `0x400000` onward | Windows 3–7 | Disabled (available for dynamic mapping) |

`MUX_TILE` selects a tile and `MUX_OFFSET` sets its base. Mapping does not enforce per-process bounds; the RTL's RAM capacity and peripheral offset widths remain implementation limits.

---

## 5. System Remote Tile Map (`0x100`..`0xF00`)

| Tile ID | Module | RTL / Emu | Register / Memory Interface |
|---|---|---|---|
| `0x100` | **Shared SRAM** | Both | Configured word RAM; offsets `0xFFFF` and `WORDS` are atomic test-and-set lock aliases (read returns old value and sets `1`; write `0` releases). |
| `0x200..0x207` | **Mailboxes** | Both | `0x00`: `TX` (W: push word, stalls if full), `0x01`: `RX` (R: pop word, stalls if empty), `0x02`: `STATUS` (R: `[15:0]` = fill count, `bit 16` = empty, `bit 17` = full). 64-entry FWFT FIFO per mailbox. |
| `0x300` | **Shared UART** | Both | `0x00`: `TX` (W), `0x01`: `RX` (R), `0x02`: `STATUS` (R). Allows worker cores to print to console. |
| `0x380` | **Shared System Control** | Both | Global header at `0x0000`, per-core blocks at `0x0100 + k*0x20`, and resource descriptors at `0x1000 + i*8`; details below. |
| `0x400` | **Storage** | Both | **Emu (`mod_blk`, high-level LBA):** `0x00`: `BLK_LBA` (R/W), `0x01`: `BLK_CMD` (W: `1`=READ, `2`=WRITE), `0x02`: `BLK_STATUS` (R: `0`=OK), `0x03`: `BLK_COUNT` (R), `0x100..0x1FF`: 256-word block buffer. **RTL (`mayn_spi_sd`, raw MicroSD SPI):** `0x00`: `SD_STATUS`, `0x01`: `SD_CS`, `0x02`: `SD_CLKDIV`, `0x03`: `SD_XFER` (8-bit Mode-0 SPI, stalls on read until done), `0x100..0x17F`: 512B sector buffer. |
| `0x500..0x507` | **DMA engines** | Both | Word offsets 0 and 1 hold the source and destination. Offset 0 also holds the fill value. Write length to 2 and command to 3 (`1` copy, `2` fill). Read 4 for busy or 5 to wait. Offsets 6 and 7 select source and destination tiles. |
| `0x600..0x607` | **Divider** | Both | `0x00`: `DIV_A`, `0x01`: `DIV_B`, `0x04`: `UDIV`, `0x05`: `UMOD`, `0x06`: `SDIV`, `0x07`: `SMOD`. Iterative radix-2 in RTL (stalls `ready` until done). Up to 8 instances (`-D` in emu, `N_DIV` in RTL). |
| `0x700..0x707` | **IEEE-754 FPU** | Both | `0x00`: `FPU_A`, `0x01`: `FPU_B` (32-bit IEEE-754 bits), `0x04`: `FADD`, `0x05`: `FSUB`, `0x06`: `FMUL`, `0x07`: `FDIV`, `0x08`: `ITOF`, `0x09`: `FTOI`, `0x0A`: `FEQ`, `0x0B`: `FLT`. Optional independent `/2` CDC clock domain in RTL. Up to 8 instances (`-F` in emu, `N_FPU` in RTL). |
| `0x800` | **Display FB + 2D Blitter** | Both | `0x00`: `WIDTH` (256), `0x01`: `HEIGHT` (192), `0x02`: `CTRL` (`1`=PRESENT, `2`=CLEAR, `3`=FILL_RECT, `4`=DRAW_CHAR), `0x03`: `FRAME`, `0x04..0x0A`: `X`, `Y`, `W`, `H`, `COLOR`, `BG` (bit24=transparent), `CHAR`. `0x0100..0xC0FF`: Direct 256×192 VRAM. Configurable `COLOR_BITS` in RTL (`8`=RGB332/48KB, `16`=RGB565/96KB, `24`=RGB888/144KB) + 8×8 font ROM + 640×480@60Hz scanout. |
| `0x900` | **HID Input** | Both | `0x00`: `IN_COUNT`, `0x01`: `IN_POP`, `0x02`: `IN_WAIT` (blocking), `0x03..0x05`: `MOUSE_X/Y/BTN`, `0x06`: `IN_INJECT` (W). Packed 32-bit events `{type[7:0], data[23:0]}`. RTL (`mayn_ps2`) decodes Set-2 PS/2 scancodes to ASCII. |
| `0xA00..0xA07` | **Extra Shared ALUs** | Both | Remote `mayn_alu` instances (`0x00..0x0F` identical to Local ALU) for offloading heavy parallel integer/multiply work (`-A` in emu, `N_XALU` in RTL). |
| `0xD00..0xD07` | **Bit-Manip & Crypto (`mayn_bitop`)** | Both | Single-cycle 32-word crypto/bit-manipulation tile (fits one Compact Portal, resource class `0x000D`). `0x00..0x03`: `A`, `B`, `C`, `CAPS`; `0x04..0x0A`: `ROTL32`/`ROTR32`/`ROTL`/`ROTR`/`BSWAP32`/`BSWAP`/`BITREV`; `0x0B..0x0D`: `CLZ`/`CTZ`/`POPCNT`; `0x0E..0x11`: `MULHU`/`MULH`/`CLMUL`/`CLMULH`; `0x12..0x17`: `SHA256_SIG0`/`SIG1`/`SUM0`/`SUM1`/`CH`/`MAJ`; `0x18..0x1B`: `ANDN`/`CT_SEL`/`ADC_SUM`/`ADC_CARRY`; `0x1C..0x1D`: `AES_SBOX`/`AES_MIXCOL`. Up to 8 instances (`-K` in emu, `N_BITOP` in RTL). |
| `0xD40` | **Hardware Random Number Generator (`mayn_rng`)** | Both | Single-cycle 32-word entropy buffer (256 bytes) with LFSR-based entropy (resource class `0x000E`). `0x00`: `MAGIC` (`0x524E4731`), `0x01`: `STATUS` (`1`=READY, `2`=FAULT), `0x02`: `DATA` (consume 32-bit LE word and return it), `0x03`: `CAP_OS` (`1`). Reads at other offsets or writes stall the bus indefinitely. |
| `0xD50` | **X25519 Field Multiply/Square (`mayn_fieldmul`)** | Both | Streaming native-limb operands at `0x01`, command at `0x00`, reduced result limbs from `0x02`; resource class `0x000F`. One fixed 39-cycle radix-2^13 convolution handles multiply or square. MAYN64 transfers 10 alternating 26/25-bit limbs; MAYN32 transfers 20 radix-2^13 limbs. |
| `0xB00..0xF00` | **Expansion / Custom** | Catalog | Reserved in `soc/catalog.toml` for Audio (`0xB00`), GPIO/I²C (`0xB80`), Ethernet (`0xC00`), NPU (`0xE00`), and user `[[custom]]` tiles (`0xF00+`). |

---

### DMA routing and arbitration

MSYS publishes a class 6 descriptor for each controller. Capability bits
`0x1`, `0x2`, and `0x4` indicate copy, fill, and local RAM access. Both tile
selectors reset to shared SRAM (`0x100`). A core ID selects raw local RAM,
including while that core is held in software reset. These accesses bypass
the CPU's local MMIO and portal decoder. Use offsets below `LOCAL_WORDS`.

Each core has its own round-robin DMA arbiter on the data port. The loader
has priority, and a waiting CPU gets the next turn after a DMA access.
The instruction port stays independent. Shared SRAM rotates priority after
each completed word so a synchronous read retains its grant through the response.

`make rtl-mp` builds the four-core Verilator model with three controllers
and simulated block storage. Set `MP_DMA` to change the controller count.
`make test-dma-local` checks three concurrent copies and their return data
on both word sizes. FPGA builds use the configured `N_DMA` value.

## 6. Boot & Multi-Core Bring-Up Architecture

### Shared System Control ABI

System Control is one infrequently used shared tile, avoiding a complete tile endpoint and arbitration path per core. Its global words are `0x0000` magic `MSYS`, `0x0001` ABI version, `0x0002` core count, `0x0003` descriptor count, `0x0004` window count, `0x0005` window size, and `0x0006` shared-memory words.

Core `k` uses block `0x0100 + k*0x20`: reset, halted, IPI, pending IRQ, IRQ vector/enable, loader address/data, core ID, implementation ID, capability bits, and LRAM capacity occupy words `0x00..0x0B`. Standard cores report implementation `1` / capability `0x100`; compact cores report `2` / `0x200`.

Descriptor `i` uses `0x1000 + i*8`: 16-bit extensible class ID, instance number, physical tile ID, capability bits, capacity, and policy (`1` exclusive, `2` shared, `4` system). Standard classes are Core `1`, Memory `2`, Mailbox `3`, UART `4`, Storage `5`, DMA `6`, Divider `7`, FPU `8`, Display `9`, Input `10`, and Extra ALU `11`; vendor classes begin at `0x8000`. Class identity is therefore independent of physical tile numbering and adds only a constant address mux in System Control—not logic in every tile.

`mayn_mp_soc` supports heterogeneous cores through `SMALL_CORE_MASK`: a clear bit instantiates the standard pipelined `mayn_core`, while a set bit instantiates the compact sequential `mayn_core_small`. Both have the same MAYN32/MAYN64 ISA, memory map, interrupt behavior, and split-bus interface, so binaries are portable between them. Software can use each core descriptor/capability word to prefer latency-sensitive work on standard cores and background or throughput-parallel work on compact cores.

1. **Hardware Reset Vector:** On reset release, every core fetches word `0` of its private LRAM. If word `0 == 0`, the core enters `S_HALT`; otherwise `IP <= lram[0]` and execution begins.
2. **Three FPGA Boot Modes** (configurable in `soc/*.toml` or `mayn_cfg --boot`):
   - **`uart`:** Empty BRAM; host streams `.bin` packets (`'M','Y', core_id, len_lo, len_hi, words...`) over USB-UART to `mayn_uart_boot.sv`, which holds `soc_rst_n` low during load and releases reset automatically.
   - **`standalone`:** Preloads a boot image into Core 0 BRAM via `$readmemh`, while retaining live UART hot-reload support.
   - **`image`:** Preloads complete per-core application or OS images for immediate execution after reset.
3. **Dynamic Core Boot & Hardware IPI:** Any running core can map Tile `0x380`, select core block `0x0100 + k*0x20`, assert `CORE_RST = 1`, upload a binary into core `k`'s fast local LRAM, configure interrupts, release reset, and deliver an IPI.

---

## 7. Interconnect Scaling Notes

- **Current Interconnect:** Parallel per-tile round-robin crossbar in `rtl/mayn_mp_soc.sv`. Multiple cores access different tiles simultaneously in 1 cycle with zero contention.
- **Crossover Point:** Optimal up to **~8–10 cores / ~12 tiles** (1-cycle remote latency, compact LUTs). Beyond **12–16+ cores**, a **Clustered NoC** (2–4 cores + local FPU/XALU sharing a local crossbar per cluster, with 4–6 clusters joined by a registered Ring or 2×2 Mesh) avoids global crossbar mux congestion without incurring the ~30% LUT overhead of a full 5-port router-per-tile 2D mesh.

---

## 8. Hardware Random Number Generator (RNG) Module

The hardware RNG tile (`mayn_rng`) is a synthesizable module that provides entropy for the MAYN architecture. It follows the same interface as the emulator's RNG module, ensuring parity between software and hardware implementations.

### Features:
- 256-byte entropy buffer stored as 32-bit words
- LFSR-based entropy source (maximal-length Galois LFSR with taps x^32+x^22+x^2+x+1)
- Single-cycle data consumption (4 bytes per read)
- Stalls the bus on reads from empty/faulted buffers or writes to unmapped offsets
- Resource class `0x000E` with capacity `32`, policy `4`, and capability `1` (RNG_CAP_OS)

### Tile Interface:
The RNG tile is accessible at base address `0xD40` and supports the following registers:
- `0x00`: MAGIC (`0x524E4731`)
- `0x01`: STATUS (`1`=READY, `2`=FAULT)
- `0x02`: DATA (consume 32-bit LE word and return it)
- `0x03`: CAP_OS (`1`)

All other offsets or writes to the tile will cause the bus to stall indefinitely.
