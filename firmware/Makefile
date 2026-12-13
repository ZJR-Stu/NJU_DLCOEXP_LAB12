CROSS ?= riscv64-unknown-elf-
CC = $(CROSS)gcc
OBJCOPY = $(CROSS)objcopy
CFLAGS = -march=rv32i -mabi=ilp32 -Os -ffreestanding -fno-builtin -fno-pic -msmall-data-limit=0 -Wall -Wextra -Werror
LDFLAGS = -nostdlib -nostartfiles -Wl,--no-relax,-T,sections.ld,--build-id=none

.PHONY: all
all: program.mem data.mem

terminal.elf: startup.S main.c terminal.c terminal.h mmio.h sections.ld
	$(CC) $(CFLAGS) $(LDFLAGS) startup.S main.c terminal.c -o $@

.INTERMEDIATE: program.bin data.bin
%.mem: %.bin make_mem.py
	python3 make_mem.py $< $@ sections.ld

program.bin: terminal.elf
	$(OBJCOPY) -O binary --only-section=.text $< $@

data.bin: terminal.elf
	$(OBJCOPY) -O binary --only-section=.rodata --only-section=.data $< $@
