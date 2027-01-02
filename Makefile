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
SOC_SRCS = emu/mayn_soc_emu.c emu/mayn_core.c emu/mod_alu.c emu/mod_bitop.c emu/mod_fieldmul.c emu/mod_rng.c emu/mod_muxer.c emu/mod_timer.c emu/mod_uart.c emu/mod_mailbox.c emu/mod_sram.c emu/mod_spi.c emu/mod_dma.c emu/mod_div.c emu/mod_fpu.c emu/mod_input.c emu/mod_fb.c emu/mod_eth.c
EMU_HDRS = $(wildcard emu/*.h)

BINS = $(BUILD)/mayn_emu $(BUILD)/mayn32_emu $(BUILD)/mayn_soc_emu $(BUILD)/mayn32_soc_emu $(BUILD)/mayn_asm $(BUILD)/mayn_as $(BUILD)/mayn_cc $(BUILD)/mayn_cfg $(BUILD)/bin2hex

.PHONY: all clean test test-addressing test-constant-memory rtl rtl-mp rtl-mixed test-rtl test-rtl-mixed test-dma-intc test-div-fpu test-cc test-fieldmul-rtl config maynix test-maynix run-maynix

all: $(BINS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/mayn_emu: $(EMU_SRCS) $(EMU_HDRS) | $(BUILD)
	$(CC) $(CFLAGS) -DMAYN_BITS=64 $(EMU_SRCS) -o $@

$(BUILD)/mayn32_emu: $(EMU_SRCS) $(EMU_HDRS) | $(BUILD)
	$(CC) $(CFLAGS) -DMAYN_BITS=32 $(EMU_SRCS) -o $@

$(BUILD)/mayn_soc_emu: $(SOC_SRCS) $(EMU_HDRS) | $(BUILD)
	$(CC) $(CFLAGS) $(SOC_SDL_FLAGS) -pthread -DMAYN_BITS=64 $(SOC_SRCS) $(SOC_SDL_LIBS) -o $@

$(BUILD)/mayn32_soc_emu: $(SOC_SRCS) $(EMU_HDRS) | $(BUILD)
	$(CC) $(CFLAGS) $(SOC_SDL_FLAGS) -pthread -DMAYN_BITS=32 $(SOC_SRCS) $(SOC_SDL_LIBS) -o $@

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
	$(CC) $(CFLAGS) emu/test_bank_layout.c -o $(BUILD)/test_bank_layout
	$(BUILD)/test_bank_layout
	$(CC) $(CFLAGS) -DMAYN_BITS=64 emu/test_sram_lock.c emu/mod_sram.c -o $(BUILD)/test_sram_lock64
	$(CC) $(CFLAGS) -DMAYN_BITS=32 emu/test_sram_lock.c emu/mod_sram.c -o $(BUILD)/test_sram_lock32
	$(BUILD)/test_sram_lock64
	$(BUILD)/test_sram_lock32
	$(CC) $(CFLAGS) -DMAYN_BITS=64 emu/test_absolute.c emu/mayn_core.c -o $(BUILD)/test_absolute64
	$(CC) $(CFLAGS) -DMAYN_BITS=32 emu/test_absolute.c emu/mayn_core.c -o $(BUILD)/test_absolute32
	$(BUILD)/test_absolute64
	$(BUILD)/test_absolute32
	$(BUILD)/mayn_as -32 -o $(BUILD)/compact_absolute32.bin examples/09_compact_absolute32.masm
	test `wc -c < $(BUILD)/compact_absolute32.bin` -eq 16
	$(BUILD)/mayn_as -o $(BUILD)/compact_absolute64.bin examples/09_compact_absolute64.masm
	test `wc -c < $(BUILD)/compact_absolute64.bin` -eq 32

test-constant-memory: all
	$(MAKE) -C maynix build/maynix_cc build/maynix_as
	cd maynix && build/maynix_cc -O2 --soc include/maynix/soc.masm -o ../$(BUILD)/constant_memory.masm ../examples/c/04_constant_memory.c
	cd maynix && build/maynix_as -o ../$(BUILD)/constant_memory64.bin ../$(BUILD)/constant_memory.masm
	cd maynix && build/maynix_as -32 -o ../$(BUILD)/constant_memory32.bin ../$(BUILD)/constant_memory.masm
	$(BUILD)/mayn_emu $(BUILD)/constant_memory64.bin | grep '^P$$'
	$(BUILD)/mayn32_emu $(BUILD)/constant_memory32.bin | grep '^P$$'
	grep -q '#512' $(BUILD)/constant_memory.masm
	grep -q '~> 512' $(BUILD)/constant_memory.masm
	cd maynix && build/maynix_cc -O0 --soc include/maynix/soc.masm -o ../$(BUILD)/constant_memory_o0.masm ../examples/c/04_constant_memory.c
	cd maynix && build/maynix_as -o ../$(BUILD)/constant_memory_o0_64.bin ../$(BUILD)/constant_memory_o0.masm
	cd maynix && build/maynix_as -32 -o ../$(BUILD)/constant_memory_o0_32.bin ../$(BUILD)/constant_memory_o0.masm
	$(BUILD)/mayn_emu $(BUILD)/constant_memory_o0_64.bin | grep '^P$$'
	$(BUILD)/mayn32_emu $(BUILD)/constant_memory_o0_32.bin | grep '^P$$'
	grep -q '#512' $(BUILD)/constant_memory_o0.masm
	grep -q '~> 512' $(BUILD)/constant_memory_o0.masm
	cd maynix && build/maynix_cc -O2 --soc include/maynix/soc.masm -o ../$(BUILD)/struct_pointers.masm ../examples/c/05_struct_pointers.c
	cd maynix && build/maynix_as -o ../$(BUILD)/struct_pointers64.bin ../$(BUILD)/struct_pointers.masm
	cd maynix && build/maynix_as -32 -o ../$(BUILD)/struct_pointers32.bin ../$(BUILD)/struct_pointers.masm
	$(BUILD)/mayn_emu $(BUILD)/struct_pointers64.bin | grep '^P$$'
	$(BUILD)/mayn32_emu $(BUILD)/struct_pointers32.bin | grep '^P$$'

test: all test-addressing test-constant-memory test-rng test-rtl-rng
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
	$(BUILD)/mayn_as -DWIN_SIZE=0x1000000000000 -o $(BUILD)/04_c0.bin examples/04_multicore_core0.masm
	$(BUILD)/mayn_as -DWIN_SIZE=0x1000000000000 -o $(BUILD)/04_c1.bin examples/04_multicore_core1.masm
	$(BUILD)/mayn_soc_emu -n 2 -c 0:$(BUILD)/04_c0.bin -c 1:$(BUILD)/04_c1.bin | grep '^M$$'
	$(BUILD)/mayn_soc_emu -j 2 -n 2 -c 0:$(BUILD)/04_c0.bin -c 1:$(BUILD)/04_c1.bin | grep '^M$$'
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x100000 -o $(BUILD)/04_c0_32.bin examples/04_multicore_core0.masm
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x100000 -o $(BUILD)/04_c1_32.bin examples/04_multicore_core1.masm
	$(BUILD)/mayn32_soc_emu -n 2 -c 0:$(BUILD)/04_c0_32.bin -c 1:$(BUILD)/04_c1_32.bin | grep '^M$$'
	$(BUILD)/mayn32_soc_emu -j 2 -n 2 -c 0:$(BUILD)/04_c0_32.bin -c 1:$(BUILD)/04_c1_32.bin | grep '^M$$'
	@echo "--- 05_provision_muxer (64b & 32b) ---"
	$(BUILD)/mayn_as -DWIN_SIZE=0x1000000000000 -o $(BUILD)/05.bin examples/05_provision_muxer.masm
	$(BUILD)/mayn_soc_emu -n 1 $(BUILD)/05.bin | grep '^P$$'
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x100000 -o $(BUILD)/05_32.bin examples/05_provision_muxer.masm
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

MP_RTL_SRCS = rtl/mayn_mp_soc.sv rtl/mayn_core.sv rtl/mayn_core_small.sv rtl/mayn_alu.sv rtl/mayn_muxer.sv rtl/mayn_portals.sv rtl/mayn_mbox.sv rtl/mayn_sram.sv rtl/mayn_dma.sv rtl/mayn_div.sv rtl/mayn_fpu.sv rtl/mayn_cdc_tile.sv rtl/mayn_fb.sv rtl/mayn_ps2.sv rtl/mayn_spi_sd.sv rtl/mayn_eth.sv rtl/mayn_rng.sv rtl/mayn_bitop.sv rtl/mayn_fieldmul.sv

MP_DMA ?= 3
test-fieldmul-rtl: | $(BUILD)
	verilator --cc --exe --build -j 0 -Wall -GXLEN=32 --Mdir $(BUILD)/fieldmul32 \
		-CFLAGS "-DMAYN_XLEN=32" --top-module mayn_fieldmul \
		rtl/mayn_fieldmul.sv rtl/tb_fieldmul.cpp -o ../mayn32_fieldmul_rtl
	$(BUILD)/mayn32_fieldmul_rtl
	verilator --cc --exe --build -j 0 -Wall -GXLEN=64 --Mdir $(BUILD)/fieldmul64 \
		-CFLAGS "-DMAYN_XLEN=64" --top-module mayn_fieldmul \
		rtl/mayn_fieldmul.sv rtl/tb_fieldmul.cpp -o ../mayn64_fieldmul_rtl
	$(BUILD)/mayn64_fieldmul_rtl

rtl-mp: | $(BUILD)
	verilator --cc --exe --build -j 0 -Wall -GXLEN=32 -GN_DMA=$(MP_DMA) -GSHRAM_WORDS=2097152 --Mdir $(BUILD)/verilator_mp32 \
		-CFLAGS "-DMAYN_XLEN=32 $(SOC_SDL_FLAGS)" -LDFLAGS "$(SOC_SDL_LIBS)" --top-module mayn_mp_soc \
 		$(MP_RTL_SRCS) rtl/tb_mayn_mp.cpp -o ../mayn32_mp_rtl
	verilator --cc --exe --build -j 0 -Wall -GXLEN=64 -GN_DMA=$(MP_DMA) -GSHRAM_WORDS=2097152 --Mdir $(BUILD)/verilator_mp64 \
		-CFLAGS "-DMAYN_XLEN=64 $(SOC_SDL_FLAGS)" -LDFLAGS "$(SOC_SDL_LIBS)" --top-module mayn_mp_soc \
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

# Three engines copy through AP RAM while the APs are held in reset.
.PHONY: test-dma-local
test-dma-local: rtl-mp $(BUILD)/mayn_as
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x100000 -o $(BUILD)/dma_local32.bin rtl/test_dma_local.masm
	$(BUILD)/mayn_as -DWIN_SIZE=0x1000000000000 -o $(BUILD)/dma_local64.bin rtl/test_dma_local.masm
	@for arch in 32 64; do \
		$(BUILD)/mayn$${arch}_mp_rtl -v --max-cycles 100000 -c 0:$(BUILD)/dma_local$$arch.bin > $(BUILD)/dma_local$$arch.log || exit 1; \
		grep -x X111ABCDEF $(BUILD)/dma_local$$arch.log || exit 1; \
	done

test-dma-intc: all rtl-mp
	iverilog -g2012 -s tb_dma_wide -Ptb_dma_wide.XLEN=32 -o $(BUILD)/dma_wide32 rtl/mayn_dma.sv rtl/tb_dma_wide.sv
	vvp $(BUILD)/dma_wide32
	iverilog -g2012 -s tb_dma_wide -Ptb_dma_wide.XLEN=64 -o $(BUILD)/dma_wide64 rtl/mayn_dma.sv rtl/tb_dma_wide.sv
	vvp $(BUILD)/dma_wide64
	$(BUILD)/mayn_as -DWIN_SIZE=0x1000000000000 -o $(BUILD)/06_64.bin examples/06_dma_and_intc.masm
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x100000 -o $(BUILD)/06_32.bin examples/06_dma_and_intc.masm
	@echo "--- DMA + INTC on C Emulator (64b & 32b) ---"
	$(BUILD)/mayn_soc_emu -n 1 $(BUILD)/06_64.bin | grep '^M4$$'
	$(BUILD)/mayn32_soc_emu -n 1 $(BUILD)/06_32.bin | grep '^M4$$'
	@echo "--- DMA + INTC on Pipelined Verilator RTL (32b & 64b) ---"
	$(BUILD)/mayn32_mp_rtl -v -c 0:$(BUILD)/06_32.bin | grep '^M4$$'
	$(BUILD)/mayn64_mp_rtl -v -c 0:$(BUILD)/06_64.bin | grep '^M4$$'

test-div-fpu: all rtl-mp
	$(BUILD)/mayn_as -DWIN_SIZE=0x1000000000000 -o $(BUILD)/07_64.bin examples/07_div_and_fpu.masm
	$(BUILD)/mayn_as -32 -DWIN_SIZE=0x100000 -o $(BUILD)/07_32.bin examples/07_div_and_fpu.masm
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

.PHONY: test-rng
test-rng: | $(BUILD)
	$(CC) -O2 -Wall -Wextra -Werror -DMAYN_BITS=64 -Iemu emu/test_rng.c emu/mod_rng.c -o $(BUILD)/test_rng64
	$(BUILD)/test_rng64
	$(CC) -O2 -Wall -Wextra -Werror -DMAYN_BITS=32 -Iemu emu/test_rng.c emu/mod_rng.c -o $(BUILD)/test_rng32
	$(BUILD)/test_rng32

rtl-rng: | $(BUILD)
	verilator --cc --exe --build -j 0 -Wall -GXLEN=32 --Mdir $(BUILD)/verilator_rng32 \
		-CFLAGS "-DMAYN_XLEN=32" --top-module mayn_rng \
		rtl/mayn_rng.sv rtl/tb_rng.cpp -o ../mayn32_rng_rtl
	verilator --cc --exe --build -j 0 -Wall -GXLEN=64 --Mdir $(BUILD)/verilator_rng64 \
		-CFLAGS "-DMAYN_XLEN=64" --top-module mayn_rng \
		rtl/mayn_rng.sv rtl/tb_rng.cpp -o ../mayn64_rng_rtl

test-rtl-rng: all rtl-rng
	$(BUILD)/mayn32_rng_rtl
	$(BUILD)/mayn64_rng_rtl
