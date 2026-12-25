CC ?= cc
CFLAGS ?= -O3 -Wall -Wextra -Werror

EMU_SRCS = emu/mayn_emu.c emu/mayn_core.c emu/mod_alu.c emu/mod_muxer.c emu/mod_timer.c emu/mod_uart.c
SOC_SRCS = emu/mayn_soc_emu.c emu/mayn_core.c emu/mod_alu.c emu/mod_muxer.c emu/mod_timer.c emu/mod_uart.c emu/mod_mailbox.c emu/mod_sram.c

.PHONY: all clean

all: emu/mayn_emu emu/mayn32_emu emu/mayn_soc_emu emu/mayn32_soc_emu tools/mayn_asm tools/mayn_as

emu/mayn_emu: $(EMU_SRCS)
	$(CC) $(CFLAGS) -DMAYN_BITS=64 $(EMU_SRCS) -o $@

emu/mayn32_emu: $(EMU_SRCS)
	$(CC) $(CFLAGS) -DMAYN_BITS=32 $(EMU_SRCS) -o $@

emu/mayn_soc_emu: $(SOC_SRCS)
	$(CC) $(CFLAGS) -DMAYN_BITS=64 $(SOC_SRCS) -o $@

emu/mayn32_soc_emu: $(SOC_SRCS)
	$(CC) $(CFLAGS) -DMAYN_BITS=32 $(SOC_SRCS) -o $@

tools/mayn_asm: tools/mayn_asm.c
	$(CC) $(CFLAGS) $< -o $@

tools/mayn_as: tools/mayn_as.c
	$(CC) $(CFLAGS) $< -o $@

clean:
	rm -f emu/mayn_emu emu/mayn32_emu emu/mayn_soc_emu emu/mayn32_soc_emu tools/mayn_asm tools/mayn_as
