# 集成音频控制层的主机测试（不依赖 FPGA、不写板端构建产物）
#   mingw32-make -C firmware/audio test
ifeq ($(origin CC),default)
CC := gcc
endif
CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Wshadow -Wstrict-prototypes -Werror
CPPFLAGS := -DASY_HOST=1 -DHOST_TEST=1
DEC := audio-decoder/src
ASY := synth/src
DEC_DSP := $(wildcard $(DEC)/dsp/*.c)
ASY_DSP := $(wildcard $(ASY)/dsp/*.c)
ASY_CFG := $(ASY)/config/timbres.c $(ASY)/config/score_melody.c $(ASY)/config/tonebank.c
BUILD := tests/build

.PHONY: test clean
test: $(BUILD)/test_tone.exe $(BUILD)/test_progress.exe $(BUILD)/test_audio_app.exe \
      $(BUILD)/test_terminal_return.exe
	$(BUILD)/test_tone.exe
	$(BUILD)/test_progress.exe
	$(BUILD)/test_audio_app.exe
	$(BUILD)/test_terminal_return.exe

$(BUILD):
	python -c "import pathlib; pathlib.Path(r'$(BUILD)').mkdir(parents=True, exist_ok=True)"

$(BUILD)/test_tone.exe: tests/test_tone.c $(ASY_DSP) $(ASY_CFG) $(wildcard $(ASY)/dsp/*.h) $(ASY)/asy.h | $(BUILD)
	$(CC) $(CFLAGS) $(CPPFLAGS) -I. -o $@ tests/test_tone.c $(ASY_DSP) $(ASY_CFG)

$(BUILD)/test_progress.exe: tests/test_progress.c $(DEC)/dsp/progress.c $(DEC)/dsp/progress.h | $(BUILD)
	$(CC) $(CFLAGS) $(CPPFLAGS) -I. -o $@ tests/test_progress.c $(DEC)/dsp/progress.c

$(BUILD)/test_audio_app.exe: tests/test_audio_app.c audio_app.c audio_app.h $(ASY_DSP) $(ASY_CFG) $(DEC_DSP) $(DEC)/config/timbres.c $(DEC)/config/score_brainiac.c | $(BUILD)
	$(CC) $(CFLAGS) $(CPPFLAGS) -I. -o $@ tests/test_audio_app.c audio_app.c $(ASY_DSP) $(ASY_CFG) $(DEC_DSP) $(DEC)/config/timbres.c $(DEC)/config/score_brainiac.c

# 真实 terminal.c 的 audio 固定屏保存/恢复；在内存显存上直接包含该翻译单元。
$(BUILD)/test_terminal_return.exe: tests/test_terminal_return.c ../terminal.c ../terminal.h | $(BUILD)
	$(CC) $(CFLAGS) $(CPPFLAGS) -I. -o $@ tests/test_terminal_return.c

clean:
	python -c "import shutil; shutil.rmtree(r'$(BUILD)', ignore_errors=True)"
