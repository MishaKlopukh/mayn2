CC ?= cc
CFLAGS ?= -O3 -Wall -Wextra -Werror
BUILD = build

EMU_SRCS = emu/mayn_emu.c emu/mayn_core.c emu/mod_alu.c emu/mod_muxer.c emu/mod_timer.c emu/mod_uart.c
SOC_SRCS = emu/mayn_soc_emu.c emu/mayn_core.c emu/mod_alu.c emu/mod_muxer.c emu/mod_timer.c emu/mod_uart.c emu/mod_mailbox.c emu/mod_sram.c emu/mod_blk.c

BINS = $(BUILD)/mayn_emu $(BUILD)/mayn32_emu $(BUILD)/mayn_soc_emu $(BUILD)/mayn32_soc_emu $(BUILD)/mayn_asm $(BUILD)/mayn_as

.PHONY: all clean test forth os-image test-forth test-forth-soc test-asm test-nc test-os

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
	@echo "--- 05_provision_muxer (64b & 32b) ---"
	$(BUILD)/mayn_as -o $(BUILD)/05.bin examples/05_provision_muxer.masm
	$(BUILD)/mayn_soc_emu -n 1 $(BUILD)/05.bin -d
	$(BUILD)/mayn_as -32 -o $(BUILD)/05_32.bin examples/05_provision_muxer.masm
	$(BUILD)/mayn32_soc_emu -n 1 $(BUILD)/05_32.bin -d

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
	$(BUILD)/mayn_as -o $(BUILD)/worker64.bin os/worker.masm
	$(BUILD)/mayn_as -32 -o $(BUILD)/worker32.bin os/worker.masm
	@printf 'SAVE-IMAGE BYE\n' | cat $(FORTH64_SRCS) forth/soc.fth os/maynos.fth - | $(BUILD)/mayn_soc_emu -n 1 -I $(BUILD)/maynos64.img $(BUILD)/forth64.bin
	@printf 'SAVE-IMAGE BYE\n' | cat $(FORTH32_SRCS) forth/soc.fth os/maynos.fth - | $(BUILD)/mayn32_soc_emu -n 1 -I $(BUILD)/maynos32.img $(BUILD)/forth32.bin

test-nc: all forth
	@echo "--- MAYN-Forth Native Compiler (64b) ---"
	@cat $(FORTH64_SRCS) forth/soc.fth forth/nc.fth forth/test_nc.fth | $(BUILD)/mayn_emu $(BUILD)/forth64.bin
	@echo "--- MAYN-Forth Native Compiler (32b) ---"
	@cat $(FORTH32_SRCS) forth/soc.fth forth/nc.fth forth/test_nc.fth | $(BUILD)/mayn32_emu $(BUILD)/forth32.bin

test-os: os-image
	@rm -f $(BUILD)/disk64.img $(BUILD)/disk32.img
	@echo "--- MAYN-OS Instant-Boot Multi-Core + Persistent Disk (64b, 4 cores) ---"
	@cat os/test_os.fth | $(BUILD)/mayn_soc_emu -n 4 -s 65535 -B $(BUILD)/disk64.img -c 0:$(BUILD)/maynos64.img -c 1:$(BUILD)/worker64.bin -c 2:$(BUILD)/worker64.bin -c 3:$(BUILD)/worker64.bin
	@printf 'OS-BOOT ." Persisted: " 0 DISK-READ-STR TYPE CR SMP-SHUTDOWN BYE\n' | $(BUILD)/mayn_soc_emu -n 4 -s 65535 -B $(BUILD)/disk64.img -c 0:$(BUILD)/maynos64.img -c 1:$(BUILD)/worker64.bin -c 2:$(BUILD)/worker64.bin -c 3:$(BUILD)/worker64.bin
	@echo "--- MAYN-OS Instant-Boot Multi-Core + Persistent Disk (32b, 4 cores) ---"
	@cat os/test_os.fth | $(BUILD)/mayn32_soc_emu -n 4 -s 65535 -B $(BUILD)/disk32.img -c 0:$(BUILD)/maynos32.img -c 1:$(BUILD)/worker32.bin -c 2:$(BUILD)/worker32.bin -c 3:$(BUILD)/worker32.bin
	@printf 'OS-BOOT ." Persisted: " 0 DISK-READ-STR TYPE CR SMP-SHUTDOWN BYE\n' | $(BUILD)/mayn32_soc_emu -n 4 -s 65535 -B $(BUILD)/disk32.img -c 0:$(BUILD)/maynos32.img -c 1:$(BUILD)/worker32.bin -c 2:$(BUILD)/worker32.bin -c 3:$(BUILD)/worker32.bin

test-asm: all forth
	@echo "--- MAYN-Forth Native CODE Word (64b) ---"
	@printf 'CODE INC1\n  0 rSP >REL 1 rRA 0 SWI1,\n  0 rRA >REL 0 rRA 1 SWI1,\n  rSP >REL 0 1 0 rRA SWI1,\nEND-CODE\n41 INC1 . CR BYE\n' | cat $(FORTH64_SRCS) - | $(BUILD)/mayn_emu $(BUILD)/forth64.bin
	@echo "--- MAYN-Forth Native CODE Word (32b) ---"
	@printf 'CODE INC1\n  0 rSP >REL 1 rRA 0 SWI1,\n  0 rRA >REL 0 rRA 1 SWI1,\n  rSP >REL 0 1 0 rRA SWI1,\nEND-CODE\n41 INC1 . CR BYE\n' | cat $(FORTH32_SRCS) - | $(BUILD)/mayn32_emu $(BUILD)/forth32.bin

clean:
	rm -rf $(BUILD)
