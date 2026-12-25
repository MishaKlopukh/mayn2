CC ?= cc
CFLAGS ?= -O3 -Wall -Wextra -Werror
BUILD = build

EMU_SRCS = emu/mayn_emu.c emu/mayn_core.c emu/mod_alu.c emu/mod_muxer.c emu/mod_timer.c emu/mod_uart.c
SOC_SRCS = emu/mayn_soc_emu.c emu/mayn_core.c emu/mod_alu.c emu/mod_muxer.c emu/mod_timer.c emu/mod_uart.c emu/mod_mailbox.c emu/mod_sram.c

BINS = $(BUILD)/mayn_emu $(BUILD)/mayn32_emu $(BUILD)/mayn_soc_emu $(BUILD)/mayn32_soc_emu $(BUILD)/mayn_asm $(BUILD)/mayn_as

.PHONY: all clean test

all: $(BINS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/mayn_emu: $(EMU_SRCS) | $(BUILD)
	$(CC) $(CFLAGS) -DMAYN_BITS=64 $(EMU_SRCS) -o $@

$(BUILD)/mayn32_emu: $(EMU_SRCS) | $(BUILD)
	$(CC) $(CFLAGS) -DMAYN_BITS=32 $(EMU_SRCS) -o $@

$(BUILD)/mayn_soc_emu: $(SOC_SRCS) | $(BUILD)
	$(CC) $(CFLAGS) -DMAYN_BITS=64 $(SOC_SRCS) -o $@

$(BUILD)/mayn32_soc_emu: $(SOC_SRCS) | $(BUILD)
	$(CC) $(CFLAGS) -DMAYN_BITS=32 $(SOC_SRCS) -o $@

$(BUILD)/mayn_asm: tools/mayn_asm.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

$(BUILD)/mayn_as: tools/mayn_as.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

test: all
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
	$(BUILD)/mayn_as -o $(BUILD)/04_c0.bin examples/04_multicore_core0.masm
	$(BUILD)/mayn_as -o $(BUILD)/04_c1.bin examples/04_multicore_core1.masm
	$(BUILD)/mayn_soc_emu -n 2 -c 0:$(BUILD)/04_c0.bin -c 1:$(BUILD)/04_c1.bin -d
	$(BUILD)/mayn_as -32 -o $(BUILD)/04_c0_32.bin examples/04_multicore_core0.masm
	$(BUILD)/mayn_as -32 -o $(BUILD)/04_c1_32.bin examples/04_multicore_core1.masm
	$(BUILD)/mayn32_soc_emu -n 2 -c 0:$(BUILD)/04_c0_32.bin -c 1:$(BUILD)/04_c1_32.bin -d

clean:
	rm -rf $(BUILD)
