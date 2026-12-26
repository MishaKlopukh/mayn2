# MAYN Example Programs

These programs both test emulator/assembler functionality and serve as a reference for writing MAYN assembly with `tools/mayn_as` and `std/soc.masm`.

| Example | What it teaches | Run (64-bit) |
| :--- | :--- | :--- |
| `01_hello.masm` | Program layout, `.str`, loops, `JMP_IF` (`SW`), `PUTC` | `./build/mayn_as -o build/01.bin examples/01_hello.masm && ./build/mayn_emu build/01.bin` |
| `02_alu_and_stack.masm` | Local ALU ops, `PUSH`/`POP` stack, `CALL`/`RET` subroutines | `./build/mayn_as -o build/02.bin examples/02_alu_and_stack.masm && ./build/mayn_emu -d build/02.bin` |
| `03_timer.masm` | `TIMER_CYCLES`, `TIMER_WAKE`, blocking `TIMER_WAIT` sleep | `./build/mayn_as -o build/03.bin examples/03_timer.masm && ./build/mayn_emu -d build/03.bin` |
| `04_multicore_core0.masm` / `core1.masm` | Multi-core Shared SRAM + blocking Mailbox FIFO | `./build/mayn_soc_emu -n 2 -c 0:build/04_c0.bin -c 1:build/04_c1.bin -d` |
| `05_provision_muxer.masm` | Runtime resource provisioning via programmable muxer windows | `./build/mayn_soc_emu -n 1 build/05.bin -d` |
| `09_compact_absolute32.masm` / `09_compact_absolute64.masm` | Full-width unsigned SWI absolute-address boundaries | `make test-addressing` |

Pass `-32` to `build/mayn_as` and use `build/mayn32_emu` / `build/mayn32_soc_emu` to run any example in 32-bit mode.
