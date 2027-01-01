# MAYN Emulators & Simulators (`emu/`)

MAYN provides both fast **single-core** and full **multi-core SoC** C emulators (compiled for 64-bit and 32-bit via `-DMAYN_BITS=64|32`), sharing a common bus-pluggable core (`emu/mayn_core.c`) that models `BUS_OK`, `BUS_STALL`, and `BUS_ERR`.

---

## 1. Single-Core Emulators (`mayn_emu` / `mayn32_emu`)

Fast local-tile execution with Core Regs (`0x0000..0x0007`), Muxer (`0x0008..0x000F`), Local ALU (`0x0010..0x001F`), Timer (`0x0020..0x002F`), UART (`0x0030..0x0037`), and 64K-word Local RAM:

```sh
./build/mayn_emu   [-d] [-t] <program64.bin>
./build/mayn32_emu [-d] [-t] <program32.bin>
```

- `-d`: Dump core registers on halt.
- `-t`: Enable instruction execution trace.

---

## 2. Multi-Core SoC Emulators (`mayn_soc_emu` / `mayn32_soc_emu`)

Simulates up to 64 MAYN cores connected via per-core Muxers to all standard SoC tiles (`0x100` Shared SRAM + atomic `LOCK`, `0x200+` Mailboxes, `0x300` Shared UART, `0x380` shared System Control/resource discovery, `0x400` Block Disk, `0x500` DMA, `0x600` Divider, `0x700` IEEE-754 FPU, `0x800` Display FB + 2D Blitter, `0x900` HID Input):

The SoC emulators also model the RTL-compatible compact portals at
`0xE00..0xEFF`, including their disabled reset descriptors and packed configuration ABI.

The emulator is ISA-functional: `mayn_core` and `mayn_core_small` execute identically there. Their timing and area differences are verified in the Verilator and synthesis flows; the generated manifest records `SMALL_CORE_MASK` for tooling.

```sh
./build/mayn_soc_emu [options] [default.bin]
./build/mayn32_soc_emu [options] [default.bin]
```

| Flag | Description |
|---|---|
| `-n <cores>` | Number of cores (1..64, default 2) |
| `-j <threads>` | Host threads for optional parallel core execution (default 1 = sequential, 0 = auto-detect host CPUs, clamped to `n_cores`) |
| `--quantum <ticks>` | Ticks per synchronization epoch in parallel mode (default 1024) |
| `-b <mailboxes>` | Number of FIFO mailboxes (`0x200+`, default 4) |
| `-D <divs>` / `-F <fpus>` / `-A <xalus>` | Multi-instance Dividers (`0x600+`), FPUs (`0x700+`), Extra Shared ALUs (`0xA00+`) |
| `--cfg <soc.conf>` | Load core & tile counts directly from `mayn_cfg --write` (`build/mayn_soc.conf`) |
| `-s <words>` | Shared SRAM word count (default 65536) |
| `-c <id>:<bin>` | Load `<bin>` into specific core `<id>`'s private LRAM |
| `-B <disk.img>` | Attach persistent block-disk file for `Tile 0x400` (`mod_blk`) |
| `-I <out.img>` | Write Core 0 LRAM snapshot when OS executes `SAVE-IMAGE` |
| `-G` | Launch live 3× SDL2 GUI window (`768×576`) for `Tile 0x800` & `Tile 0x900` |
| `--fb-out <path.ppm>` | Export framebuffer (`Tile 0x800`) to a PPM image on halt |
| `-d` / `-t` | Dump registers on halt / trace instructions |

Graphics modules are optional. With no graphics settings or flags, the
emulator exposes neither framebuffer nor input tiles. `-G` or `--fb-out`
enables them by default. The same `--cfg` file supports `MOD_fb=0/1` and
`MOD_ps2=0/1`; omitted input follows the framebuffer. An explicit `MOD_fb=0`
removes the framebuffer's resource descriptor and bus mapping even if `-G`
or `--fb-out` is supplied. `MOD_fb=1` supports headless rendering.
`EMU_GUI=1` opens the SDL window from configuration; `-G` overrides
`EMU_GUI=0` regardless of option order. Maynix's default auto boot profile
starts the desktop when both display and input hardware are present.

See [docs/ARCHITECTURE.md](ARCHITECTURE.md) for the full Tile & Register Map and [docs/RTL_AND_FPGA.md](RTL_AND_FPGA.md) for the cycle-accurate Verilator RTL simulator (`mayn32_mp_rtl` / `mayn64_mp_rtl`).
