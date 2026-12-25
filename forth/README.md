# MAYN-Forth (Unified Self-Bootstrapping Forth-2012)

A **Direct-Threaded Code (DTC)** Forth-2012 system sharing a single codebase across **MAYN64** and **MAYN32**—only the 20-line instruction emitter (`arch64.fth` / `arch32.fth`) is width-specific.

## Architecture

1. **[boot.masm](boot.masm)**: Unified 5-word bootstrap kernel (`EXIT`, `LIT`, `@`, `!`, `HEADER`) + outer interpreter (`QUIT`). Compiled with `mayn_as` (64-bit) and `mayn_as -32` (32-bit).
2. **[pre.fth](pre.fth)**: Shared Stage-1 bootstrap (`;`, `:`, `IMMEDIATE`, early branchless `\`, ALU ops, I/O, `HERE`, `,`, `CODE`, registers).
3. **[arch64.fth](arch64.fth)** / **[arch32.fth](arch32.fth)**: Width-specific `SWI1,` and `SWI0,` machine-code emitters (the only difference between 64-bit and 32-bit).
4. **[prims.fth](prims.fth)**: Shared Stage-2 native primitives (`NEXT,`, `END-CODE`, `BRANCH`, `0BRANCH`, `IF`/`ELSE`/`THEN`, `BEGIN`..`REPEAT`, `(`, `DUP`, `DROP`, `SWAP`, `OVER`, `ROT`, `>R`, `R>`, `R@`, `EXECUTE`).
5. **[core.fth](core.fth)**: Shared Forth-2012 Core (6.1) & Core Extension (6.2) library (`FIND`, `'`, `[']`, `POSTPONE`, `DOES>`, `:NONAME`, `VALUE`/`TO`, `DEFER`/`IS`/`ACTION-OF`, `MARKER`, `DO`/`?DO`/`LOOP`/`+LOOP`/`LEAVE`, `CASE`/`OF`/`ENDOF`/`ENDCASE`, `UM*`/`M*`/`UM/MOD`/`SM/REM`/`FM/MOD`, `<# # #S #>`, `S"`, `C"`, `."`, `EVALUATE`, `ACCEPT`, `>NUMBER`, etc.).

## Running

```sh
make forth
# 64-bit interactive REPL:
cat forth/pre.fth forth/arch64.fth forth/prims.fth forth/core.fth - | ./build/mayn_emu build/forth64.bin
# 32-bit interactive REPL:
cat forth/pre.fth forth/arch32.fth forth/prims.fth forth/core.fth - | ./build/mayn32_emu build/forth32.bin
# Automated tests:
make test-forth
make test-asm
```
