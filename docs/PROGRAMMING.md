# MAYN Programmer & User Guide

This guide covers the active MAYN software layers: **Assembly (`mayn_as`)**, **Extended C (`mayn_cc`)**, and resource-aware **MAYNIX** executables.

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
   - This makes preemptive multitasking safe even if a task is preempted right after a `CALL` while holding a live return address in `RP`.

---

## 4. Programming Multi-Core Boot & Hardware IPIs

Any core can dynamically load, boot, and interrupt any other core `k` by mapping shared System Control Tile `0x380` (see `examples/08_core_boot_ipi.masm`):

1. Map `0x380` into a Muxer window and address core `k` at offset `0x0100 + k*0x20`.
2. Let `C = window_base + 0x0100 + k*0x20`; hold core `k` in reset with `1 ~> C+0`.
3. Write the entry vector to LRAM word `0` through `C+6` (loader address) and `C+7` (loader data).
4. Stream code words through `C+7`; the loader address auto-increments.
5. Optionally configure the IRQ vector at `C+4` and enable mask at `C+5`.
6. Boot with `0 ~> C+0`, send an IPI through `C+2`, and poll halted state at `C+1`.

## 5. Declaring and Allocating Hardware Resources

System Control publishes typed resource descriptors independently of physical tile IDs. MAYNIX discovers these at boot and leases matching devices atomically.

MAYNIX resource-aware `MXR2` executables carry seven-word requirement records. Its linker adds records with `--require class,min,preferred,max,placement,flags,caps`. A zero flag requests full Muxer windows; flag `2` requests compact portals. `placement` is the first window or portal (`255` means automatic). The kernel validates the complete manifest, leases matching descriptors, attaches them for the process, and restores both mappings and ownership after execution. Legacy `MEXE` and `MEX2` binaries remain valid.
