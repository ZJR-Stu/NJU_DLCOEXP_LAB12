# lab12 最终终端 + 集成音频固件（RV32IM @ 50 MHz）
#
#   mingw32-make -C firmware            → terminal.elf / program.mem / data.mem
#   mingw32-make -C firmware sizes      → 指令与数据占用
#   mingw32-make -C firmware clean      → 只删本目录由源码生成的文件
#
# 在 Windows 上本机工具前缀为 riscv-none-elf-；其他环境可用 CROSS= 覆盖。
CROSS ?= riscv-none-elf-
CC = $(CROSS)gcc
OBJCOPY = $(CROSS)objcopy
SIZE = $(CROSS)size
CFLAGS = -march=rv32im -mabi=ilp32 -O2 -flto -ffreestanding -fno-builtin -fno-pic \
         -msmall-data-limit=0 -Wall -Wextra -Wshadow -Werror
LDFLAGS = -nostdlib -nostartfiles -Wl,--no-relax,-T,sections.ld,--build-id=none

DEC = audio/audio-decoder/src
ASY = audio/synth/src
DEC_SRC = $(wildcard $(DEC)/dsp/*.c) $(DEC)/config/timbres.c $(DEC)/config/score_brainiac.c
ASY_SRC = $(wildcard $(ASY)/dsp/*.c) $(ASY)/config/timbres.c $(ASY)/config/score_melody.c \
          $(ASY)/config/tonebank.c
# 只链接两套引擎的纯计算/资源与一个平台 libc；各项目的 main/hal/board_libc
# 不进入最终固件。控制层只通过 decoder 的 synth_* 与 synth 的 asy_* 访问它们。
SRC = startup.S main.c terminal.c audio/audio_app.c audio/audio_board.c \
      $(DEC)/board_libc.c $(DEC_SRC) $(ASY_SRC)
HDR = terminal.h mmio.h audio/audio_app.h $(wildcard $(DEC)/dsp/*.h) \
      $(wildcard $(DEC)/config/*.h) $(ASY)/asy.h $(wildcard $(ASY)/dsp/*.h) \
      $(wildcard $(ASY)/config/*.h)

.PHONY: all sizes clean
all: program.mem data.mem

terminal.elf: $(SRC) $(HDR) sections.ld
	$(CC) $(CFLAGS) $(LDFLAGS) $(SRC) -o $@

.INTERMEDIATE: program.bin data.bin
%.mem: %.bin make_mem.py sections.ld
	python make_mem.py $< $@ sections.ld

program.bin: terminal.elf
	$(OBJCOPY) -O binary --only-section=.text $< $@

data.bin: terminal.elf
	$(OBJCOPY) -O binary --only-section=.rodata --only-section=.data $< $@

sizes: terminal.elf
	$(SIZE) -A $<

clean:
	python -c "import os; [os.remove(p) for p in ('terminal.elf','program.bin','data.bin') if os.path.exists(p)]"
