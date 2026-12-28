CC ?= cc
CFLAGS ?= -O3 -Wall -Wextra -Werror
BUILD = build

SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null)
SDL_LIBS   := $(shell pkg-config --libs sdl2 2>/dev/null)
ifneq ($(strip $(SDL_LIBS)),)
SOC_SDL_FLAGS := -DMAYN_SDL2 $(SDL_CFLAGS)
SOC_SDL_LIBS  := $(SDL_LIBS)
endif

EMU_SRCS = emu/mayn_emu.c emu/mayn_core.c emu/mod_alu.c emu/mod_muxer.c emu/mod_timer.c emu/mod_uart.c
SOC_SRCS = emu/mayn_soc_emu.c emu/mayn_core.c emu/mod_alu.c emu/mod_muxer.c emu/mod_timer.c emu/mod_uart.c emu/mod_mailbox.c emu/mod_sram.c emu/mod_blk.c emu/mod_dma.c emu/mod_div.c emu/mod_fpu.c emu/mod_input.c emu/mod_fb.c
EMU_HDRS = $(wildcard emu/*.h)

BINS = $(BUILD)/mayn_emu $(BUILD)/mayn32_emu $(BUILD)/mayn_soc_emu $(BUILD)/mayn32_soc_emu $(BUILD)/mayn_asm $(BUILD)/mayn_as $(BUILD)/mayn_cc $(BUILD)/mayn_cfg $(BUILD)/bin2hex

.PHONY: all clean test test-addressing forth os-image rtl rtl-mp rtl-mixed test-forth test-forth-soc test-asm test-nc test-os test-rtl test-rtl-mp test-rtl-mixed test-dma-intc test-div-fpu test-gui run-gui test-cc test-cos run-cos config boot-hex

all: $(BINS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/mayn_emu: $(EMU_SRCS) $(EMU_HDRS) | $(BUILD)
	$(CC) $(CFLAGS) -DMAYN_BITS=64 $(EMU_SRCS) -o $@

$(BUILD)/mayn32_emu: $(EMU_SRCS) $(EMU_HDRS) | $(BUILD)
	$(CC) $(CFLAGS) -DMAYN_BITS=32 $(EMU_SRCS) -o $@

$(BUILD)/mayn_soc_emu: $(SOC_SRCS) $(EMU_HDRS) | $(BUILD)
	$(CC) $(CFLAGS) $(SOC_SDL_FLAGS) -DMAYN_BITS=64 $(SOC_SRCS) $(SOC_SDL_LIBS) -o $@

$(BUILD)/mayn32_soc_emu: $(SOC_SRCS) $(EMU_HDRS) | $(BUILD)
	$(CC) $(CFLAGS) $(SOC_SDL_FLAGS) -DMAYN_BITS=32 $(SOC_SRCS) $(SOC_SDL_LIBS) -o $@

$(BUILD)/mayn_asm: tools/mayn_asm.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

$(BUILD)/mayn_as: tools/mayn_as.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

$(BUILD)/mayn_cc: tools/mayn_cc.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

$(BUILD)/mayn_cfg: tools/mayn_cfg.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

$(BUILD)/bin2hex: tools/bin2hex.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

boot-hex: $(BUILD)/mayn_as $(BUILD)/mayn_cc $(BUILD)/bin2hex
	$(BUILD)/mayn_as -o $(BUILD)/boot_sd64.bin os/boot_sd.masm
	$(BUILD)/mayn_as -32 -o $(BUILD)/boot_sd32.bin os/boot_sd.masm
	$(BUILD)/mayn_as -DWIN_SIZE=0x100000 -o $(BUILD)/worker64.bin os/worker.masm
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x80000 -o $(BUILD)/worker32.bin os/worker.masm
	$(BUILD)/mayn_cc -O2 -D__MAYN64__=1 -o $(BUILD)/mayncos64.masm os/c/mayncos.c
	$(BUILD)/mayn_cc -O2 -D__MAYN32__=1 -o $(BUILD)/mayncos32.masm os/c/mayncos.c
	$(BUILD)/mayn_as -O2 -o $(BUILD)/mayncos64.bin $(BUILD)/mayncos64.masm
	$(BUILD)/mayn_as -32 -O2 -o $(BUILD)/mayncos32.bin $(BUILD)/mayncos32.masm
	$(BUILD)/bin2hex -64 $(BUILD)/boot_sd64.bin $(BUILD)/boot_sd64.hex
	$(BUILD)/bin2hex -32 $(BUILD)/boot_sd32.bin $(BUILD)/boot_sd32.hex
	$(BUILD)/bin2hex -64 $(BUILD)/worker64.bin  $(BUILD)/worker64.hex
	$(BUILD)/bin2hex -32 $(BUILD)/worker32.bin  $(BUILD)/worker32.hex
	$(BUILD)/bin2hex -64 $(BUILD)/mayncos64.bin $(BUILD)/mayncos64.hex
	$(BUILD)/bin2hex -32 $(BUILD)/mayncos32.bin $(BUILD)/mayncos32.hex

config: $(BUILD)/mayn_cfg
	$(BUILD)/mayn_cfg -i

test-addressing: $(BUILD)/mayn_as | $(BUILD)
	$(CC) $(CFLAGS) -DMAYN_BITS=64 emu/test_absolute.c emu/mayn_core.c -o $(BUILD)/test_absolute64
	$(CC) $(CFLAGS) -DMAYN_BITS=32 emu/test_absolute.c emu/mayn_core.c -o $(BUILD)/test_absolute32
	$(BUILD)/test_absolute64
	$(BUILD)/test_absolute32
	$(BUILD)/mayn_as -32 -o $(BUILD)/compact_absolute32.bin examples/09_compact_absolute32.masm
	test `wc -c < $(BUILD)/compact_absolute32.bin` -eq 16
	$(BUILD)/mayn_as -o $(BUILD)/compact_absolute64.bin examples/09_compact_absolute64.masm
	test `wc -c < $(BUILD)/compact_absolute64.bin` -eq 32

test: all test-addressing
	@echo "--- 01_hello (64b & 32b) ---"
	$(BUILD)/mayn_as -o $(BUILD)/01.bin examples/01_hello.masm
	$(BUILD)/mayn_emu $(BUILD)/01.bin
	$(BUILD)/mayn_as -32 -o $(BUILD)/01_32.bin examples/01_hello.masm
	$(BUILD)/mayn32_emu $(BUILD)/01_32.bin
	@echo "--- 02_alu_and_stack (64b & 32b) ---"
	$(BUILD)/mayn_as -o $(BUILD)/02.bin examples/02_alu_and_stack.masm
	$(BUILD)/mayn_emu -d $(BUILD)/02.bin
	$(BUILD)/mayn_as -32 -o $(BUILD)/02_32.bin examples/02_alu_and_stack.masm
	$(BUILD)/mayn32_emu -d $(BUILD)/02_32.bin
	@echo "--- 03_timer (64b & 32b) ---"
	$(BUILD)/mayn_as -o $(BUILD)/03.bin examples/03_timer.masm
	$(BUILD)/mayn_emu -d $(BUILD)/03.bin
	$(BUILD)/mayn_as -32 -o $(BUILD)/03_32.bin examples/03_timer.masm
	$(BUILD)/mayn32_emu -d $(BUILD)/03_32.bin
	@echo "--- 04_multicore (64b & 32b) ---"
	$(BUILD)/mayn_as -DWIN_SIZE=0x100000 -o $(BUILD)/04_c0.bin examples/04_multicore_core0.masm
	$(BUILD)/mayn_as -DWIN_SIZE=0x100000 -o $(BUILD)/04_c1.bin examples/04_multicore_core1.masm
	$(BUILD)/mayn_soc_emu -n 2 -c 0:$(BUILD)/04_c0.bin -c 1:$(BUILD)/04_c1.bin | grep '^M$$'
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x80000 -o $(BUILD)/04_c0_32.bin examples/04_multicore_core0.masm
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x80000 -o $(BUILD)/04_c1_32.bin examples/04_multicore_core1.masm
	$(BUILD)/mayn32_soc_emu -n 2 -c 0:$(BUILD)/04_c0_32.bin -c 1:$(BUILD)/04_c1_32.bin | grep '^M$$'
	@echo "--- 05_provision_muxer (64b & 32b) ---"
	$(BUILD)/mayn_as -DWIN_SIZE=0x100000 -o $(BUILD)/05.bin examples/05_provision_muxer.masm
	$(BUILD)/mayn_soc_emu -n 1 $(BUILD)/05.bin | grep '^P$$'
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x80000 -o $(BUILD)/05_32.bin examples/05_provision_muxer.masm
	$(BUILD)/mayn32_soc_emu -n 1 $(BUILD)/05_32.bin | grep '^P$$'
	@echo "--- 10_compact_portal (64b & 32b) ---"
	$(BUILD)/mayn_as -o $(BUILD)/10.bin examples/10_compact_portal.masm
	$(BUILD)/mayn_soc_emu -n 1 $(BUILD)/10.bin | grep '^P$$'
	$(BUILD)/mayn_as -32 -o $(BUILD)/10_32.bin examples/10_compact_portal.masm
	$(BUILD)/mayn32_soc_emu -n 1 $(BUILD)/10_32.bin | grep '^P$$'

FORTH64_SRCS = forth/pre.fth forth/arch64.fth forth/prims.fth forth/core.fth
FORTH32_SRCS = forth/pre.fth forth/arch32.fth forth/prims.fth forth/core.fth

forth: $(BUILD)/mayn_as
	$(BUILD)/mayn_as -o $(BUILD)/forth64.bin forth/boot.masm
	$(BUILD)/mayn_as -32 -o $(BUILD)/forth32.bin forth/boot.masm

test-forth: all forth
	@echo "--- MAYN-Forth 2012 Suite (64b) ---"
	@cat $(FORTH64_SRCS) forth/test_forth2012.fth | $(BUILD)/mayn_emu $(BUILD)/forth64.bin
	@echo "--- MAYN-Forth 2012 Suite (32b) ---"
	@cat $(FORTH32_SRCS) forth/test_forth2012.fth | $(BUILD)/mayn32_emu $(BUILD)/forth32.bin

test-forth-soc: all forth
	@echo "--- MAYN-Forth SoC Modules (64b) ---"
	@cat $(FORTH64_SRCS) forth/soc.fth forth/test_soc.fth | $(BUILD)/mayn_soc_emu -n 1 -s 65535 $(BUILD)/forth64.bin
	@echo "--- MAYN-Forth SoC Modules (32b) ---"
	@cat $(FORTH32_SRCS) forth/soc.fth forth/test_soc.fth | $(BUILD)/mayn32_soc_emu -n 1 -s 65535 $(BUILD)/forth32.bin

os-image: all forth
	$(BUILD)/mayn_as -DWIN_SIZE=0x100000 -o $(BUILD)/worker64.bin os/worker.masm
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x80000 -o $(BUILD)/worker32.bin os/worker.masm
	@printf 'SAVE-IMAGE BYE\n' | cat $(FORTH64_SRCS) forth/soc.fth os/forth/maynos.fth - | $(BUILD)/mayn_soc_emu -n 1 -I $(BUILD)/maynos64.img $(BUILD)/forth64.bin
	@printf 'SAVE-IMAGE BYE\n' | cat $(FORTH32_SRCS) forth/soc.fth os/forth/maynos.fth - | $(BUILD)/mayn32_soc_emu -n 1 -I $(BUILD)/maynos32.img $(BUILD)/forth32.bin

test-nc: all forth
	@echo "--- MAYN-Forth Native Compiler (64b) ---"
	@cat $(FORTH64_SRCS) forth/soc.fth forth/nc.fth forth/test_nc.fth | $(BUILD)/mayn_emu $(BUILD)/forth64.bin
	@echo "--- MAYN-Forth Native Compiler (32b) ---"
	@cat $(FORTH32_SRCS) forth/soc.fth forth/nc.fth forth/test_nc.fth | $(BUILD)/mayn32_emu $(BUILD)/forth32.bin

test-os: os-image
	@rm -f $(BUILD)/disk64.img $(BUILD)/disk32.img
	@echo "--- MAYN-OS Instant-Boot Multi-Core + Persistent Disk (64b, 4 cores) ---"
	@cat os/forth/test_os.fth | $(BUILD)/mayn_soc_emu -n 4 -s 65535 -B $(BUILD)/disk64.img -c 0:$(BUILD)/maynos64.img -c 1:$(BUILD)/worker64.bin -c 2:$(BUILD)/worker64.bin -c 3:$(BUILD)/worker64.bin
	@printf 'OS-BOOT ." Persisted: " 0 DISK-READ-STR TYPE CR SMP-SHUTDOWN BYE\n' | $(BUILD)/mayn_soc_emu -n 4 -s 65535 -B $(BUILD)/disk64.img -c 0:$(BUILD)/maynos64.img -c 1:$(BUILD)/worker64.bin -c 2:$(BUILD)/worker64.bin -c 3:$(BUILD)/worker64.bin
	@echo "--- MAYN-OS Instant-Boot Multi-Core + Persistent Disk (32b, 4 cores) ---"
	@cat os/forth/test_os.fth | $(BUILD)/mayn32_soc_emu -n 4 -s 65535 -B $(BUILD)/disk32.img -c 0:$(BUILD)/maynos32.img -c 1:$(BUILD)/worker32.bin -c 2:$(BUILD)/worker32.bin -c 3:$(BUILD)/worker32.bin
	@printf 'OS-BOOT ." Persisted: " 0 DISK-READ-STR TYPE CR SMP-SHUTDOWN BYE\n' | $(BUILD)/mayn32_soc_emu -n 4 -s 65535 -B $(BUILD)/disk32.img -c 0:$(BUILD)/maynos32.img -c 1:$(BUILD)/worker32.bin -c 2:$(BUILD)/worker32.bin -c 3:$(BUILD)/worker32.bin

test-asm: all forth
	@echo "--- MAYN-Forth Native CODE Word (64b) ---"
	@printf 'CODE INC1\n  0 rSP >REL 1 rRA 0 SWI1,\n  0 rRA >REL 0 rRA 1 SWI1,\n  rSP >REL 0 1 0 rRA SWI1,\nEND-CODE\n41 INC1 . CR BYE\n' | cat $(FORTH64_SRCS) - | $(BUILD)/mayn_emu $(BUILD)/forth64.bin
	@echo "--- MAYN-Forth Native CODE Word (32b) ---"
	@printf 'CODE INC1\n  0 rSP >REL 1 rRA 0 SWI1,\n  0 rRA >REL 0 rRA 1 SWI1,\n  rSP >REL 0 1 0 rRA SWI1,\nEND-CODE\n41 INC1 . CR BYE\n' | cat $(FORTH32_SRCS) - | $(BUILD)/mayn32_emu $(BUILD)/forth32.bin

rtl: | $(BUILD)
	verilator --cc --exe --build -j 0 -Wall --Mdir $(BUILD)/verilator \
		--top-module mayn32_soc \
		rtl/mayn32_soc.sv rtl/mayn32_core.sv rtl/mayn32_alu.sv rtl/tb_mayn32.cpp \
		-o ../mayn32_rtl

test-rtl: all forth rtl
	@echo "--- RTL Sim: 01_hello ---"
	$(BUILD)/mayn_as -32 -o $(BUILD)/01_32.bin examples/01_hello.masm
	$(BUILD)/mayn32_rtl $(BUILD)/01_32.bin
	@echo "--- RTL Sim: 02_alu_and_stack ---"
	$(BUILD)/mayn_as -32 -o $(BUILD)/02_32.bin examples/02_alu_and_stack.masm
	$(BUILD)/mayn32_rtl -d $(BUILD)/02_32.bin
	@echo "--- RTL Sim: 03_timer ---"
	$(BUILD)/mayn_as -32 -o $(BUILD)/03_32.bin examples/03_timer.masm
	$(BUILD)/mayn32_rtl -d $(BUILD)/03_32.bin
	@echo "--- RTL Sim: MAYN-Forth on Silicon! ---"
	@printf ': SQUARE DUP * ;\n6 SQUARE . CR\n-42 . CR\nBYE\n' | cat $(FORTH32_SRCS) - | $(BUILD)/mayn32_rtl $(BUILD)/forth32.bin

MP_RTL_SRCS = rtl/mayn_mp_soc.sv rtl/mayn_core.sv rtl/mayn_core_small.sv rtl/mayn_alu.sv rtl/mayn_muxer.sv rtl/mayn_portals.sv rtl/mayn_mbox.sv rtl/mayn_sram.sv rtl/mayn_dma.sv rtl/mayn_div.sv rtl/mayn_fpu.sv rtl/mayn_cdc_tile.sv rtl/mayn_fb.sv rtl/mayn_ps2.sv rtl/mayn_spi_sd.sv

rtl-mp: | $(BUILD)
	verilator --cc --exe --build -j 0 -Wall -GXLEN=32 --Mdir $(BUILD)/verilator_mp32 \
		-CFLAGS "-DMAYN_XLEN=32" --top-module mayn_mp_soc \
		$(MP_RTL_SRCS) rtl/tb_mayn_mp.cpp -o ../mayn32_mp_rtl
	verilator --cc --exe --build -j 0 -Wall -GXLEN=64 --Mdir $(BUILD)/verilator_mp64 \
		-CFLAGS "-DMAYN_XLEN=64" --top-module mayn_mp_soc \
		$(MP_RTL_SRCS) rtl/tb_mayn_mp.cpp -o ../mayn64_mp_rtl

rtl-mixed: | $(BUILD)
	verilator --cc --exe --build -j 0 -Wall -GXLEN=32 "-GSMALL_CORE_MASK=4'b1101" --Mdir $(BUILD)/verilator_mixed32 \
		-CFLAGS "-DMAYN_XLEN=32" --top-module mayn_mp_soc \
		$(MP_RTL_SRCS) rtl/tb_mayn_mp.cpp -o ../mayn32_mixed_rtl
	verilator --cc --exe --build -j 0 -Wall -GXLEN=64 "-GSMALL_CORE_MASK=4'b1101" --Mdir $(BUILD)/verilator_mixed64 \
		-CFLAGS "-DMAYN_XLEN=64" --top-module mayn_mp_soc \
		$(MP_RTL_SRCS) rtl/tb_mayn_mp.cpp -o ../mayn64_mixed_rtl

test-rtl-mp: os-image rtl-mp
	@echo "--- 4-Core Pipelined MAYN32 RTL: MAYN-OS + Arbitrary-Code SMP ---"
	@printf 'OS-BOOT CORES\nSMP-KERNEL 0 rSP >REL 1 16 1 SWI1, 0 rSP >REL 1 17 1 SWI1, 0 0 1 16 22 SWI1, 0 rSP >REL 1 17 2 SWI1, 0 0 1 rFP 20 SWI1, END-KERNEL CONSTANT K-SQ\n: T K-SQ 6 6 SMP-CALL DROP K-SQ 10 23 SMP-CALL DROP 2 0 DO SMP-WAIT SWAP ." [Core " . ." ] = " . CR LOOP ; T\nSMP-SHUTDOWN BYE\n' | $(BUILD)/mayn32_mp_rtl -v -c 0:$(BUILD)/maynos32.img -c 1:$(BUILD)/worker32.bin -c 2:$(BUILD)/worker32.bin -c 3:$(BUILD)/worker32.bin
	@echo "--- 4-Core Pipelined MAYN64 RTL: MAYN-OS + Arbitrary-Code SMP ---"
	@printf 'OS-BOOT CORES\nSMP-KERNEL 0 rSP >REL 1 16 1 SWI1, 0 rSP >REL 1 17 1 SWI1, 0 0 1 16 22 SWI1, 0 rSP >REL 1 17 2 SWI1, 0 0 1 rFP 20 SWI1, END-KERNEL CONSTANT K-SQ\n: T K-SQ 6 6 SMP-CALL DROP K-SQ 10 23 SMP-CALL DROP 2 0 DO SMP-WAIT SWAP ." [Core " . ." ] = " . CR LOOP ; T\nSMP-SHUTDOWN BYE\n' | $(BUILD)/mayn64_mp_rtl -v -c 0:$(BUILD)/maynos64.img -c 1:$(BUILD)/worker64.bin -c 2:$(BUILD)/worker64.bin -c 3:$(BUILD)/worker64.bin

test-rtl-mixed: os-image rtl-mixed
	$(BUILD)/mayn_cc -o $(BUILD)/c01.masm examples/c/01_suite.c
	$(BUILD)/mayn_as -32 -o $(BUILD)/c01_32.bin $(BUILD)/c01.masm
	$(BUILD)/mayn_as -o $(BUILD)/c01_64.bin $(BUILD)/c01.masm
	@echo "--- Compact core: MAYN-CC suite (32b and 64b) ---"
	$(BUILD)/mayn32_mixed_rtl -v -c 0:$(BUILD)/c01_32.bin
	$(BUILD)/mayn64_mixed_rtl -v -c 0:$(BUILD)/c01_64.bin
	@echo "--- Mixed MAYN32 RTL: 1 mayn_core + 3 mayn_core_small ---"
	@printf 'OS-BOOT CORES\nSMP-KERNEL 0 rSP >REL 1 16 1 SWI1, 0 rSP >REL 1 17 1 SWI1, 0 0 1 16 22 SWI1, 0 rSP >REL 1 17 2 SWI1, 0 0 1 rFP 20 SWI1, END-KERNEL CONSTANT K-SQ\n: T K-SQ 6 6 SMP-CALL DROP K-SQ 10 23 SMP-CALL DROP 2 0 DO SMP-WAIT SWAP ." [Core " . ." ] = " . CR LOOP ; T\nSMP-SHUTDOWN BYE\n' | $(BUILD)/mayn32_mixed_rtl -v -c 0:$(BUILD)/maynos32.img -c 1:$(BUILD)/worker32.bin -c 2:$(BUILD)/worker32.bin -c 3:$(BUILD)/worker32.bin
	@echo "--- Mixed MAYN64 RTL: 1 mayn_core + 3 mayn_core_small ---"
	@printf 'OS-BOOT CORES\nSMP-KERNEL 0 rSP >REL 1 16 1 SWI1, 0 rSP >REL 1 17 1 SWI1, 0 0 1 16 22 SWI1, 0 rSP >REL 1 17 2 SWI1, 0 0 1 rFP 20 SWI1, END-KERNEL CONSTANT K-SQ\n: T K-SQ 6 6 SMP-CALL DROP K-SQ 10 23 SMP-CALL DROP 2 0 DO SMP-WAIT SWAP ." [Core " . ." ] = " . CR LOOP ; T\nSMP-SHUTDOWN BYE\n' | $(BUILD)/mayn64_mixed_rtl -v -c 0:$(BUILD)/maynos64.img -c 1:$(BUILD)/worker64.bin -c 2:$(BUILD)/worker64.bin -c 3:$(BUILD)/worker64.bin

test-dma-intc: all rtl-mp
	$(BUILD)/mayn_as -o $(BUILD)/06_64.bin examples/06_dma_and_intc.masm
	$(BUILD)/mayn_as -32 -o $(BUILD)/06_32.bin examples/06_dma_and_intc.masm
	@echo "--- DMA + INTC on C Emulator (64b & 32b) ---"
	$(BUILD)/mayn_soc_emu -n 1 $(BUILD)/06_64.bin
	$(BUILD)/mayn32_soc_emu -n 1 $(BUILD)/06_32.bin
	@echo "--- DMA + INTC on Pipelined Verilator RTL (32b & 64b) ---"
	$(BUILD)/mayn32_mp_rtl -v -c 0:$(BUILD)/06_32.bin
	$(BUILD)/mayn64_mp_rtl -v -c 0:$(BUILD)/06_64.bin

test-div-fpu: all rtl-mp
	$(BUILD)/mayn_as -o $(BUILD)/07_64.bin examples/07_div_and_fpu.masm
	$(BUILD)/mayn_as -32 -o $(BUILD)/07_32.bin examples/07_div_and_fpu.masm
	@echo "--- Divider + FPU on C Emulator (64b & 32b) ---"
	$(BUILD)/mayn_soc_emu -n 1 $(BUILD)/07_64.bin
	$(BUILD)/mayn32_soc_emu -n 1 $(BUILD)/07_32.bin
	@echo "--- Divider + FPU on Pipelined Verilator RTL (32b & 64b) ---"
	$(BUILD)/mayn32_mp_rtl -v -c 0:$(BUILD)/07_32.bin
	$(BUILD)/mayn64_mp_rtl -v -c 0:$(BUILD)/07_64.bin

test-gui: os-image
	@echo "--- MAYN-GUI Display & Input Automated Test (64b & 32b) ---"
	@printf 'OS-BOOT GUI-TEST SMP-SHUTDOWN BYE\n' | cat forth/gui.fth os/forth/gui_demo.fth - | $(BUILD)/mayn_soc_emu -n 2 --fb-out $(BUILD)/gui_test64.ppm -c 0:$(BUILD)/maynos64.img -c 1:$(BUILD)/worker64.bin
	@printf 'OS-BOOT GUI-TEST SMP-SHUTDOWN BYE\n' | cat forth/gui.fth os/forth/gui_demo.fth - | $(BUILD)/mayn32_soc_emu -n 2 --fb-out $(BUILD)/gui_test32.ppm -c 0:$(BUILD)/maynos32.img -c 1:$(BUILD)/worker32.bin

run-gui: os-image
	@printf 'OS-BOOT GUI-RUN SMP-SHUTDOWN BYE\n' | cat forth/gui.fth os/forth/gui_demo.fth - | $(BUILD)/mayn_soc_emu -n 2 -G -c 0:$(BUILD)/maynos64.img -c 1:$(BUILD)/worker64.bin

test-cc: all rtl-mp
	@echo "--- MAYN-CC C Suite (64b, 32b, and 32b/64b Verilator RTL) ---"
	$(BUILD)/mayn_cc -o $(BUILD)/c01.masm examples/c/01_suite.c
	$(BUILD)/mayn_as -o $(BUILD)/c01_64.bin $(BUILD)/c01.masm
	$(BUILD)/mayn_as -32 -o $(BUILD)/c01_32.bin $(BUILD)/c01.masm
	$(BUILD)/mayn_soc_emu -n 1 $(BUILD)/c01_64.bin
	$(BUILD)/mayn32_soc_emu -n 1 $(BUILD)/c01_32.bin
	$(BUILD)/mayn32_mp_rtl -v -c 0:$(BUILD)/c01_32.bin
	$(BUILD)/mayn64_mp_rtl -v -c 0:$(BUILD)/c01_64.bin
	@echo "--- MAYN-CC Mandelbrot Fractal on Display Tile (64b & 32b) ---"
	$(BUILD)/mayn_cc -o $(BUILD)/c02.masm examples/c/02_mandelbrot.c
	$(BUILD)/mayn_as -o $(BUILD)/c02_64.bin $(BUILD)/c02.masm
	$(BUILD)/mayn_as -32 -o $(BUILD)/c02_32.bin $(BUILD)/c02.masm
	$(BUILD)/mayn_soc_emu -n 1 --fb-out $(BUILD)/mandelbrot64.ppm $(BUILD)/c02_64.bin
	$(BUILD)/mayn32_soc_emu -n 1 --fb-out $(BUILD)/mandelbrot32.ppm $(BUILD)/c02_32.bin
	@echo "--- MAYN-CC Full-C Features (structs, switch, #include, enum, ?:, ++, sizeof) ---"
	$(BUILD)/mayn_cc -o $(BUILD)/c03.masm examples/c/03_full_c.c
	$(BUILD)/mayn_as -O2 -o $(BUILD)/c03_64.bin $(BUILD)/c03.masm
	$(BUILD)/mayn_as -32 -O2 -o $(BUILD)/c03_32.bin $(BUILD)/c03.masm
	$(BUILD)/mayn_soc_emu -n 1 $(BUILD)/c03_64.bin
	$(BUILD)/mayn32_soc_emu -n 1 $(BUILD)/c03_32.bin
	$(BUILD)/mayn32_mp_rtl -v -c 0:$(BUILD)/c03_32.bin
	$(BUILD)/mayn64_mp_rtl -v -c 0:$(BUILD)/c03_64.bin

cos: all
	$(BUILD)/mayn_as -DWIN_SIZE=0x100000 -o $(BUILD)/worker64.bin os/worker.masm
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x80000 -o $(BUILD)/worker32.bin os/worker.masm
	$(BUILD)/mayn_cc -O2 -D__MAYN64__=1 -o $(BUILD)/mayncos64.masm os/c/mayncos.c
	$(BUILD)/mayn_cc -O2 -D__MAYN32__=1 -o $(BUILD)/mayncos32.masm os/c/mayncos.c
	$(BUILD)/mayn_as -O2 -o $(BUILD)/mayncos64.bin $(BUILD)/mayncos64.masm
	$(BUILD)/mayn_as -32 -O2 -o $(BUILD)/mayncos32.bin $(BUILD)/mayncos32.masm

test-cos: cos rtl-mp
	@rm -f $(BUILD)/cos_disk64.img $(BUILD)/cos_disk32.img
	@echo "--- MAYN-C-OS v0.3 (64b, 4-core + Preemptive Kernel + AOT C Compiler + Disk + GUI) ---"
	@printf 'info\nmem\npreempt\nps\ncc sum.c sum\nexec sum\nwrite fact.c int main() { int f = 1; int n = 6; while (n > 1) { f = f * n; n = n - 1; } return f; }\ncc fact.c fact\nexec fact\ndisksave\nsmp mul 6 7\ndma\ndiv 1000 23\nfpu\ngui\nhalt\n' | $(BUILD)/mayn_soc_emu -n 4 -B $(BUILD)/cos_disk64.img --fb-out $(BUILD)/cos_dash64.ppm -c 0:$(BUILD)/mayncos64.bin -c 1:$(BUILD)/worker64.bin -c 2:$(BUILD)/worker64.bin -c 3:$(BUILD)/worker64.bin
	@echo "--- MAYN-C-OS v0.3 Reboot Persistence (64b, load & exec saved AOT binary) ---"
	@printf 'diskload\nls\nexec fact\nhalt\n' | $(BUILD)/mayn_soc_emu -n 4 -B $(BUILD)/cos_disk64.img -c 0:$(BUILD)/mayncos64.bin -c 1:$(BUILD)/worker64.bin -c 2:$(BUILD)/worker64.bin -c 3:$(BUILD)/worker64.bin
	@echo "--- MAYN-C-OS v0.3 (32b, 4-core + Preemptive Kernel + AOT C Compiler) ---"
	@printf 'info\nmem\npreempt\ncc sum.c sum\nexec sum\nsmp mul 6 7\ndma\ndiv 1000 23\nfpu\nhalt\n' | $(BUILD)/mayn32_soc_emu -n 4 -c 0:$(BUILD)/mayncos32.bin -c 1:$(BUILD)/worker32.bin -c 2:$(BUILD)/worker32.bin -c 3:$(BUILD)/worker32.bin
	@echo "--- MAYN-C-OS v0.3 on 4-Core Verilator RTL (32b & 64b) ---"
	@printf 'info\npreempt\ncc sum.c sum\nexec sum\nsmp mul 6 7\ndma\ndiv 1000 23\nfpu\nhalt\n' | $(BUILD)/mayn32_mp_rtl -v -c 0:$(BUILD)/mayncos32.bin -c 1:$(BUILD)/worker32.bin -c 2:$(BUILD)/worker32.bin -c 3:$(BUILD)/worker32.bin
	@printf 'info\npreempt\ncc sum.c sum\nexec sum\nsmp mul 6 7\ndma\ndiv 1000 23\nfpu\nhalt\n' | $(BUILD)/mayn64_mp_rtl -v -c 0:$(BUILD)/mayncos64.bin -c 1:$(BUILD)/worker64.bin -c 2:$(BUILD)/worker64.bin -c 3:$(BUILD)/worker64.bin

run-cos: cos
	$(BUILD)/mayn_soc_emu -n 4 -G -c 0:$(BUILD)/mayncos64.bin -c 1:$(BUILD)/worker64.bin -c 2:$(BUILD)/worker64.bin -c 3:$(BUILD)/worker64.bin

maynix: all
	$(BUILD)/mayn_as -DWIN_SIZE=0x100000 -o $(BUILD)/worker64.bin os/worker.masm
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x80000 -o $(BUILD)/worker32.bin os/worker.masm
	$(MAKE) -C maynix all

test-maynix: maynix rtl-mp
	$(MAKE) -C maynix test

run-maynix: maynix
	$(MAKE) -C maynix run

clean:
	rm -rf $(BUILD)
