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

.PHONY: all clean test test-addressing rtl rtl-mp rtl-mixed test-rtl test-rtl-mixed test-dma-intc test-div-fpu test-cc config maynix test-maynix run-maynix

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

rtl: | $(BUILD)
	verilator --cc --exe --build -j 0 -Wall --Mdir $(BUILD)/verilator \
		--top-module mayn32_soc \
		rtl/mayn32_soc.sv rtl/mayn32_core.sv rtl/mayn32_alu.sv rtl/tb_mayn32.cpp \
		-o ../mayn32_rtl

test-rtl: all rtl
	@echo "--- RTL Sim: 01_hello ---"
	$(BUILD)/mayn_as -32 -o $(BUILD)/01_32.bin examples/01_hello.masm
	$(BUILD)/mayn32_rtl $(BUILD)/01_32.bin
	@echo "--- RTL Sim: 02_alu_and_stack ---"
	$(BUILD)/mayn_as -32 -o $(BUILD)/02_32.bin examples/02_alu_and_stack.masm
	$(BUILD)/mayn32_rtl -d $(BUILD)/02_32.bin
	@echo "--- RTL Sim: 03_timer ---"
	$(BUILD)/mayn_as -32 -o $(BUILD)/03_32.bin examples/03_timer.masm
	$(BUILD)/mayn32_rtl -d $(BUILD)/03_32.bin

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

test-rtl-mixed: all rtl-mixed
	$(BUILD)/mayn_cc -o $(BUILD)/c01.masm examples/c/01_suite.c
	$(BUILD)/mayn_as -32 -o $(BUILD)/c01_32.bin $(BUILD)/c01.masm
	$(BUILD)/mayn_as -o $(BUILD)/c01_64.bin $(BUILD)/c01.masm
	@echo "--- Compact core: MAYN-CC suite (32b and 64b) ---"
	$(BUILD)/mayn32_mixed_rtl -v -c 0:$(BUILD)/c01_32.bin
	$(BUILD)/mayn64_mixed_rtl -v -c 0:$(BUILD)/c01_64.bin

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

maynix: all
	$(MAKE) -C maynix all

test-maynix: maynix rtl-mp
	$(MAKE) -C maynix test

run-maynix: maynix
	$(MAKE) -C maynix run

clean:
	rm -rf $(BUILD)
