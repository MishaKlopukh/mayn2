# MAYN Programmer & User Guide

This guide covers writing software for MAYN across all four programming layers: **Assembly (`mayn_as`)**, **Extended C (`mayn_cc`)**, **Forth-2012 & MAYN-OS (`forth/`, `os/forth/maynos.fth`)**, and **MAYN-C-OS with its on-chip self-hosting C JIT (`os/c/mayncos.c`)**.

---

## 1. MAYN Assembly (`tools/mayn_as.c`)

`mayn_as` is a macro & optimizing assembler targeting both 64-bit (default) and 32-bit (`-32`) MAYN binaries.

SWI operands are context-extended: unbased absolute memory addresses use the complete unsigned encoded fields, while base-relative offsets and immediate values remain signed. This makes all `0x000..0xFFF` compact absolute memory addresses available on MAYN32.

### Core Syntax
```asm
.org 0
.word main
.include "../std/soc.masm"

.org 0x40
main:
    42 ~> RA             // Immediate move (lit=0): RA = 42
    #RA ~> RB            // Register read (lit=1): RB = RA
    SP+1 ~> SP           // Offset arithmetic (zero ALU use!): SP = SP + 1
    #SP+0 ~> FP          // Indirect memory load: FP = mem[SP + 0]
    #FP ~> SP-1          // Indirect memory store: mem[SP - 1] = FP
    IP+0 ~> IP           // Position-independent spin loop
    HALT                 // 0 ~> IP
```

### Key Directives & Macros
- `.org <addr>`, `.word <expr>`, `.str "text"` (follow with `.word 0` for NUL-terminated strings), `.const NAME <expr>`, `.include "file.masm"`, `.macro NAME arg1, arg2 ... .endm`
- `std/soc.masm` provides `PUTC`, `JMP`, `JMP_IF`, `CALL`, `RET`, `HALT`, and all standard register constants (`MUX_*`, `ALU_*`, `TIMER_*`, `UART_*`, `INT_*`).

### Optimization Levels (`-O0`, `-O1`, `-O2`, `-v`)
- **`-O0`:** Direct 1:1 emission, no transformations.
- **`-O1` (ISR-safe):** Removes self-moves (`nop`), folds immediate chains (`fold`), eliminates redundant push/pop pairs (`pushpop`), removes dead stores (`dead`), forwards proven-live copies (`fwd`), eliminates fall-through jumps (`jnext`, RP-guarded), threads internal `_L` jump chains (`jthread`), and shortens nearby targets via `IP+delta` (`iprel`).
- **`-O2` (default for C code):** Adds `alu_cse` (elides redundant writes to `ALU_A`/`ALU_B` when already holding the same value) and `regadd` (fuses `r +/- C` through core offset adders instead of ALU). *Note: use `-O1` for programs with asynchronous ISRs that share `ALU_A`/`ALU_B` without saving them.*

```sh
./build/mayn_as -O2 -v -o build/prog64.bin prog.masm
./build/mayn_as -32 -O2 -o build/prog32.bin prog.masm
```

---

## 2. MAYN Extended C Compiler (`tools/mayn_cc.c`)

`mayn_cc` compiles an extensive C subset directly to MAYN assembly (`-O2` default, `-O0` for unoptimized output) for both 64-bit and 32-bit targets.

### Supported Language Features
- **Preprocessor:** `#include`, `#define` (object-like & function-like), `#ifdef` / `#ifndef` / `#else` / `#endif`
- **Types & Data:** `int`, `char`, `void`, pointers (`*`, multi-level), arrays (global & local initializers), `struct` (with `s.field`, `p->field`, scaled struct arrays), `typedef`, `enum`, `sizeof`, casts
- **Control Flow:** `if`/`else`, `while`, `do { ... } while (...)`, `for`, `switch`/`case`/`default`, `break`, `continue`, `return`, ternary `?:`
- **Operators:** Full arithmetic (`+`, `-`, `*`, `/`, `%`), bitwise (`&`, `|`, `^`, `~`, `<<`, `>>`), logical (`&&`, `||`, `!`), comparisons, compound assignments (`+=`, `-=`, `*=`, `/=`, `%=`, `<<=`, `>>=`, `&=`, `|=`, `^=`), prefix & postfix `++`/`--`
- **Built-in Intrinsics:** `call_addr(addr)` (indirect call to dynamically compiled or loaded native code), inline MMIO via `*(int *)addr`

### Compiler Optimizations (`-O2`)
- AST constant folding & algebraic strength reduction (`* 2^k` → shift, `/ 2^k`, etc.)
- Hoisted function stack frames (eliminates per-block `SP` adjustments)
- Direct-operand ALU chaining & branch fusion
- Constant-offset lvalue folding (`try_const_lval`) & assembly peephole pass
- Combined with `mayn_as -O2`, delivers **~4.4× speedup** on compute benchmarks (e.g., `examples/c/02_mandelbrot.c`: 21.77M cycles vs. 95.43M naive).

- **Standard Library (`std/`):** `std/mayn.h` (MMIO, Muxer, SMP, DMA, DIV, FPU, Core Control), `std/string.h`, `std/math.h`, `std/gfx.h`.
- **Inline Assembly & Function Addresses:** `asm("...")` emits raw MAYN assembly instructions directly into the output stream (enabling native ISRs and low-level hardware control in C), and `fn_addr(fn)` / `&fn` evaluates to the function's native code address for `proc_spawn()` or `call_addr()`.
Include `std/mayn.h` for zero-overhead hardware access:
- **Console:** `putc`, `getc`, `puts`, `putnum`, `puthex`
- **Muxer & Multi-Core:** `mux_map(win, tile, offset)`, `core_id()`, `core_count()`, `shram_lock()` / `shram_unlock()`
- **Hardware Accelerators:** `dma_copy`, `dma_fill`, `hw_sdiv`, `hw_smod`, `fpu_add`, `fpu_sub`, `fpu_mul`, `fpu_div`, `fpu_itof`, `fpu_ftoi`
- **GUI Display & Input:** `fb_clear`, `fb_rect`, `fb_char`, `fb_text`, `fb_present`, `in_count`, `in_pop`

### Compile & Run a C Program
```sh
./build/mayn_cc -O2 -o build/app.masm examples/c/03_full_c.c
./build/mayn_as -32 -O2 -o build/app32.bin build/app.masm
./build/mayn32_soc_emu -n 4 -c 0:build/app32.bin
./build/mayn32_mp_rtl -v -c 0:build/app32.bin
```

### C Calling Convention / ABI (`mayn_cc`)
Use this convention when mixing C and Assembly, writing native functions for `call_addr()`, or dispatching jobs to worker cores:

- **Function labels:** C function `foo` compiles to assembly label `fn_foo:`.
- **Stack growth:** Downward (`SP` points to the top-most occupied word).
- **Arguments:** Caller pushes arguments **left-to-right** (`arg0`, `arg1`, …, `argN-1`), then calls `fn_foo`. Inside the callee, `arg(N-1)` sits at `FP + 2` and `arg0` sits at `FP + 2 + (N - 1)`. The **caller** cleans up the arguments (`SP + N ~> SP`) after return.
- **Prologue / Frame layout:**
  ```asm
  fn_foo:
      PUSH #RP             // saved RP at FP + 1
      PUSH #FP             // saved FP at FP + 0
      #SP ~> FP            // establish frame pointer
      SP - locals ~> SP    // locals live at FP - 1, FP - 2, ...
  ```
- **Return value:** Returned in **`RA`**.
- **Epilogue:** `#FP ~> SP`, `POP FP`, `POP RP`, `RET` (`#RP ~> IP`).
- **Register preservation:** `RA`, `RB`, `RC` are caller-saved scratch; `SP`, `FP`, and `RP` are preserved across calls.

---

## 3. Interrupts & Preemptive Multitasking Protocol

Every core has a local Interrupt Controller at `0x0038..0x003F`:

1. **Setup:** Write your ISR entry address to `INT_VEC` (`0x38`), set an enable bitmask in `INT_ENABLE` (`0x39`: bit `0` = periodic timer, bit `1` = hardware IPI / software trigger), and optionally write a cycle count to `INT_PERIOD` (`0x3B`).
2. **Delivery:** At a clean instruction boundary (`S_FETCH0`), when `!in_irq && INT_VEC != 0 && (INT_PEND & INT_ENABLE) != 0`, hardware atomically saves `IP` into `INT_SAVED_IP` (`0x3D`), sets `in_irq = 1` (masking nested IRQs), and jumps to `INT_VEC`.
3. **ISR Body:**
   - Acknowledge the interrupt source by writing its bitmask to `INT_PEND` (`0x3A`, write-1-to-clear).
   - Save any registers (`SP`, `FP`, `RA`, `RB`, `RC`, and `ALU_A`/`ALU_B` if the interrupted code uses `-O2` `alu_cse`) before modifying them.
   - *(Tip: if your ISR does not save `ALU_A`/`ALU_B`, assemble the interrupted program with `mayn_as -O1` so `alu_cse` does not assume ALU operands persist across interrupts.)*
4. **Atomic Return (`INT_RETI`, `0x3E`):**
   - Writing a **non-zero** address `target_ip` to `INT_RETI` atomically clears `in_irq = 0` **and** sets `IP = target_ip` **without clobbering `RP`**!
   - This is what makes preemptive multitasking (`os/forth/maynos.fth`) safe even if a task is preempted right after a `CALL` while holding a live return address in `RP`.

---

## 4. MAYN-Forth 2012 & MAYN-OS (`forth/`, `os/forth/maynos.fth`)

MAYN-Forth is a **unified 32-bit and 64-bit self-bootstrapping Forth-2012 system**.

### Bootstrap Layer Cake
1. `forth/boot.masm` — Minimal hand-auditable bootstrap kernel (only enough primitives to parse & compile).
2. `forth/pre.fth` + `forth/arch64.fth` / `forth/arch32.fth` — Early comments (`\` and `( )`), cell width, and bit-level instruction encoders (`SWI1,`, `DWI,`).
3. `forth/prims.fth` — Core Forth primitives defined *inside Forth* using the inline assembler (`CODE ... END-CODE`).
4. `forth/core.fth` — Full Forth-2012 core & extension wordset (control structures, pictured numeric output `<# #S #>`, `CREATE`/`DOES>`, strings, vocabularies).
5. `forth/soc.fth` — Muxer, Shared SRAM, Mailboxes, Block Disk, DMA, INTC, Divider, FPU, Display (`Tile 0x800`), and Input (`Tile 0x900`) drivers.
6. `forth/nc.fth` — Native code compiler (`NC:` compiles Forth definitions straight to MAYN machine code).
7. `forth/gui.fth` — Window/widget library for the 256×192 framebuffer.

### MAYN-OS (`os/forth/maynos.fth`)
Built directly on MAYN-Forth:
- **Preemptive Multitasking:** Hardware timer IRQ (`INT_PERIOD`) + atomic RP-preserving `INT_RETI` context switch (`PREEMPT-ON`, `PREEMPT-OFF`, `IRQ-TICKS@`).
- **Multi-Core SMP:** `SMP-EXEC` dispatches Forth/native code to worker cores (`1..N-1`) running `os/worker.masm` and collects results via hardware mailboxes.
- **Persistent Block Disk:** `DISK-WRITE-STR`, `DISK-READ-STR` backed by `-B disk.img`.
- **Instant-Boot Images:** `SAVE-IMAGE` snapshots the live OS dictionary to `build/maynos64.img` / `build/maynos32.img` for instant cold-boot without re-parsing source.
- **GUI Desktop:** `make run-gui` launches `os/forth/gui_demo.fth` in a live 3× SDL2 window (`768×576`).

---

## 5. MAYN-C-OS v0.3 — Preemptive Kernel & On-Chip AOT C Compiler (`os/c/`)

MAYN-C-OS v0.3 is a modular, multi-core preemptive operating system written entirely in C (compiled by `mayn_cc`) that runs identically on the 64-bit & 32-bit C emulators and 4-core Verilator RTL:
- `os/c/kernel/kmem.h` — First-fit coalescing `kmalloc`/`kfree` heap allocator.
- `os/c/kernel/fs.h` — RAMFS (`TXT` and native `BIN` executables) + persistent Block Disk (`Tile 0x400`) save/load.
- `os/c/kernel/proc.h` — Hardware-timer preemptive round-robin scheduler (4 processes, private 128-word stacks, full 9-register context save/restore including `ALU_A`/`ALU_B`, atomic `INT_RETI`), plus shared System Control, dynamic core boot/IPI, and SMP Mailbox dispatch.
- `os/c/os_cc.h` — On-chip self-hosting native C compiler supporting both **AOT compilation to persistent executables** (`cc <src.c> <out>` → `exec <out>`) and **in-place JIT execution** (`cc <src.c>`).
- `os/c/drivers/dma.h` & `os/c/apps/apps.h` — Hardware DMA driver and built-in apps (`gui`, `mandel`, `bench`, `cores`, `coreboot`, `preempt`).

### Shell Commands
| Command | Description |
|---|---|
| `info` / `mem` | Core count, cycle counter, and kernel heap statistics (`used`, `free`, `blocks`). |
| `ls` / `cat <f>` / `write <f> <text>` / `rm <f>` | RAMFS file management (`TXT` source/text and `BIN` native executables). |
| `disksave` / `diskload` | Persists and restores all RAMFS `TXT` and `BIN` files across reboots via Block Disk (`Tile 0x400`). |
| **`cc <src.c> <out>`** | **On-chip AOT C compiler:** compiles C source from RAMFS into a persistent native 64-bit or 32-bit `BIN` executable saved in RAMFS (and persisted by `disksave`). |
| **`exec <bin>`** | Loads and executes a compiled native `BIN` executable from RAMFS (`=> 55`, `=> 720`). |
| `cc <src.c>` | Compiles and immediately executes C source in-place (JIT convenience mode). |
| **`preempt`** | Spawns two concurrent C processes (`alpha`, `beta`) on private stacks and runs the hardware-timer preemptive scheduler (`INT_PERIOD` + `INT_RETI`), reporting interleaves, context switches, and IRQs. |
| `ps` | Displays the process table (`PID`, `NAME`, `STATE`, `TICKS`). |
| `cores` / `coreboot <k>` | Inspects the per-core blocks in System Control (`Tile 0x380`) and dynamically uploads/boots a native program + fires a hardware IPI to Core `k`. |
| `smp <op> <a> <b>` | Dispatches an SMP job (`add`/`sub`/`mul`/`xor`) to worker cores over Mailbox 1. |
| `dma` / `div` / `fpu` / `bench` | Tests and benchmarks hardware DMA, Divider, and IEEE-754 FPU tiles. |
| `gui` / `mandel` | Renders the live graphical dashboard or fixed-point Mandelbrot set via Display Blitter (`Tile 0x800`). |
| `halt` | Cleanly shuts down worker cores and halts Core 0. |

### Run MAYN-C-OS Interactively
```sh
make run-cos
```

---

## 6. Programming Multi-Core Boot & Hardware IPIs

Any core can dynamically load, boot, and interrupt any other core `k` by mapping shared System Control Tile `0x380` (see `examples/08_core_boot_ipi.masm`):

1. Map `0x380` into a Muxer window and address core `k` at offset `0x0100 + k*0x20`.
2. Let `C = window_base + 0x0100 + k*0x20`; hold core `k` in reset with `1 ~> C+0`.
3. Write the entry vector to LRAM word `0` through `C+6` (loader address) and `C+7` (loader data).
4. Stream code words through `C+7`; the loader address auto-increments.
5. Optionally configure the IRQ vector at `C+4` and enable mask at `C+5`.
6. Boot with `0 ~> C+0`, send an IPI through `C+2`, and poll halted state at `C+1`.

## 7. Declaring and Allocating Hardware Resources

System Control publishes typed resource descriptors independently of physical tile IDs. MAYN-C-OS discovers these at boot, leases exclusive devices atomically, assigns the requested Muxer windows, saves/restores per-process window state during scheduling, and releases leases on exit.

The on-chip C compiler accepts a compile-time declaration (it emits no runtime call):

```c
mayn_require(MAYN_RES_XALU, 1, 2, 2, 255, 0, MAYN_CAP_STATEFUL);
```

The fields are class, minimum, preferred, maximum, first window (`255` means automatic), flags, and required capability bits. The resulting `MXE1` header precedes the payload; execution fails cleanly if the minimum cannot be satisfied.

MAYNIX supports the same seven-word requirement record in backward-compatible `MXR2` executables. Its linker adds records with `--require class,min,preferred,max,window,flags,caps`. Flag `2` requests a compact portal rather than a large window; the placement field is then portal `0..7` (`255` remains automatic). The kernel validates the manifest, atomically leases matching descriptors across cores, temporarily attaches them, and restores the previous mappings and ownership after execution. Legacy `MEXE` and `MEX2` binaries remain valid.
