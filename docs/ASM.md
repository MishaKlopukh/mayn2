# MAYN Enhanced Assembly (`mayn_as`)

`tools/mayn_as` is a two-pass macro assembler for both MAYN64 and MAYN32.

## Usage

```sh
./build/mayn_as [-32] [-O0|-O1|-O2] [-v] [-o out.bin] [-s out.sym] <input.masm>
```

- `-32`: Emit 32-bit MAYN32 instructions (default is 64-bit MAYN64).
- `-O0`: Disable peephole/optimizing passes.
- `-O1`: Enable ISR-safe optimizations (`nop`, `fold`, `pushpop`, `dead`, `fwd`, `jnext`, `jthread`, `iprel`).
- `-O2`: Add `alu_cse` and `regadd` (best for C code; use `-O1` if asynchronous ISRs clobber `ALU_A`/`ALU_B` without saving them).
- `-v`: Print per-pass optimization statistics.
- `-o out.bin`: Output big-endian binary path (default `a.out`).
- `-s out.sym`: Optional symbol table output (`0x<addr> <label>`).

---

## Syntax Overview

- **Comments**: `//` to end of line.
- **Separators**: Newlines or `;` separate statements.
- **Case sensitivity**: Register names (`IP`..`SW`) and directives (`.org`, `.macro`, etc.) are case-insensitive. Labels, constants, and macro names are case-sensitive.

### Instructions & Sizing

| Arrow | Direction | Encoding |
| :--- | :--- | :--- |
| `->` / `<-` | `src -> dst` / `dst <- src` | Explicit 1-word (`SWI = 1`); errors on overflow |
| `=>` / `<=` | `src => dst` / `dst <= src` | Explicit 2-word (`SWI = 0`) |
| `~>` / `<~` | `src ~> dst` / `dst <~ src` | Auto-sized: starts at `SWI = 1`, promotes to `SWI = 0` during relaxation if needed |

- Prefix source with `#` for indirect (`MEM[src]`) or `@` (or omitted) for immediate/literal.
- Base-relative operands: `REG + <expr>` or `REG - <expr>` (all registers except `SW`).
- SWI absolute memory operands use the whole unsigned field: 12 bits on MAYN32 and the 24-bit destination/32-bit indirect-source fields on MAYN64. Relative offsets and all immediate values, including control-flow targets, are signed.

### Labels & Scoping

- **Global label**: `main:` defines a label at the current word address and sets the current local scope.
- **Local label**: `.loop:` is scoped to the most recent global label (stored as `main.loop`).
- **Current address**: `$` in an expression evaluates to the current word address.

### Expressions & Literals

- **Literals**: decimal (`42`), hex (`0x2a`), binary (`b'1010`), char (`'A'`, `'\n'`).
- **Operators** (low to high precedence): `|`, `^`, `&`, `<<` `>>`, `+` `-`, `*` `/` `%`, unary `-` `+` `~`, parentheses `()`.
- **Identifiers**: labels, `.const`/`.equ` names, and register names (`IP`..`SW` evaluate to `0`..`7`).

---

## Directives

| Directive | Description |
| :--- | :--- |
| `.org <expr>` | Pad forward with zero words to reach `<expr>` (cannot move backward) |
| `.const NAME <expr>` / `.equ NAME <expr>` | Define a named integer constant |
| `.include "path"` | Include another `.masm` file (relative to current file directory) |
| `.word <expr> [, <expr> ...]` / `.data` | Emit one or more data words |
| `.space <expr>` | Emit `<expr>` zero words |
| `.str "..."` | Emit one word per character (supports `\n`, `\r`, `\t`, `\0`, `\\`, `\"`) |
| `.macro name [p1, p2, ...]` ... `.endm` | Define a parameterized macro |

---

## Macros

Inside a `.macro` body:
- Parameter names are substituted as whole identifiers.
- `\@` expands to a unique per-invocation integer ID so internal labels never collide:

```asm
.macro JMP_IF cond, target
    cond ~> RC
    target ~> RA
    .done_\@ ~> RB
    #SW ~> IP
.done_\@:
.endm
```

---

## Standard Header (`std/soc.masm`)

Include [std/soc.masm](file:///Users/borisklopukh/src/mayn2/std/soc.masm) for SoC register constants (`MUX_*`, `ALU_*`, `TIMER_*`, `UART_*`) and common macros (`HALT`, `CALL`, `RET`, `JMP`, `JMP_IF`, `PUSH`, `POP`, `ADD`, `SUB`, `MUL`, `AND`, `OR`, `XOR`, `LT`, `PUTC`).

See [examples/](file:///Users/borisklopukh/src/mayn2/examples/) for complete working programs.
