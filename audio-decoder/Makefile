# =============================================================================
# Makefile —— x86 host 侧一键构建 / 渲染 / 测试
#   make            → build/render
#   make wav        → 渲染全曲并导出 build/out.wav
#   make test       → 跑 C 单测 + Python 工具测试
#   make resources  → 重新生成正弦表/音高表/音色库/乐谱
#   make clean      → 删除 build/
#
# Windows 用 mingw32-make（与 mingw64 的 gcc 配套）；
# 注意资源生成用 $(sort …) 保证 MIDI 顺序为 0..9，与 track_timbres.txt 一致。
# =============================================================================
ifeq ($(origin CC),default)
CC := gcc
endif
CFLAGS   ?= -std=c99 -O2 -Wall -Wextra -Wshadow -Wstrict-prototypes
CPPFLAGS := -DHOST_TEST=1 -Isrc -Isrc/config -Isrc/dsp -Isrc/hal

ifeq ($(OS),Windows_NT)
EXE := .exe
endif

DSP_SRC    := $(wildcard src/dsp/*.c)
CONFIG_SRC := $(wildcard src/config/*.c)
MIDI_SRC   := $(sort $(wildcard data/midi/*.mid))
MIDI_BIZ   := $(sort $(wildcard data/BrainiacManiac/*.mid))
RENDER_SRC := src/main_host.c $(DSP_SRC) src/hal/hal_host.c $(CONFIG_SRC)
DSP_CORE   := src/dsp/osc.c src/dsp/env.c src/dsp/lfo.c src/dsp/wavetable.c src/dsp/pitchtab.c

TARGET      := build/render$(EXE)
TEST_TARGET := build/test_dsp$(EXE)
HEADERS     := $(wildcard src/dsp/*.h) $(wildcard src/hal/*.h) $(wildcard src/config/*.h)

MK_BUILD := @python -c "import pathlib; pathlib.Path('build').mkdir(exist_ok=True)"

all: $(TARGET)

# ---------------------------------------------------------------------------
# 生成物与"输入"的依赖：改 timbres.tmb / track_timbres.txt / MIDI 后，
# 直接 make / make wav 就会自动重新生成，不需要记得先跑 make resources。
# ---------------------------------------------------------------------------
src/dsp/wavetable.c: tools/mk_wavetable.py
	python tools/mk_wavetable.py --out src/dsp

src/dsp/pitchtab.c: src/dsp/wavetable.c
	@: # 与 wavetable.c 由同一脚本一次生成

src/config/timbres.c: src/config/timbres.tmb tools/mk_timbres.py
	python tools/mk_timbres.py src/config/timbres.tmb --out src/config

src/config/score_song.c: $(MIDI_SRC) src/config/track_timbres.txt tools/midi2score.py
	python tools/midi2score.py --song song --out src/config --no-active \
	    --title "ten-track 132bpm" $(MIDI_SRC)

src/config/score_brainiac.c: $(MIDI_BIZ) src/config/track_timbres_brainiac.txt tools/midi2score.py
	python tools/midi2score.py --song brainiac --out src/config --no-active \
	    --timbres-map src/config/track_timbres_brainiac.txt \
	    --title "BrainiacManiac 120bpm" $(MIDI_BIZ)

# 头文件变化也要重编（用显式变量传给 gcc，避免 $^ 把 .h 当源文件）
$(TARGET): $(RENDER_SRC) $(HEADERS)
	$(MK_BUILD)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(RENDER_SRC)

$(TEST_TARGET): tests/test_dsp.c $(DSP_CORE) $(HEADERS)
	$(MK_BUILD)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tests/test_dsp.c $(DSP_CORE)

resources:
	python tools/mk_wavetable.py --out src/dsp
	python tools/mk_timbres.py src/config/timbres.tmb --out src/config
	python tools/midi2score.py --song song --out src/config --no-active \
	    --title "ten-track 132bpm" $(MIDI_SRC)
	python tools/midi2score.py --song brainiac --out src/config --no-active \
	    --timbres-map src/config/track_timbres_brainiac.txt \
	    --title "BrainiacManiac 120bpm" $(MIDI_BIZ)

run: $(TARGET)
	$(TARGET)

wav: run
	python tools/txt2wav.py build/out.txt build/out.wav

test: $(TARGET) $(TEST_TARGET)
	$(TEST_TARGET)
	python tests/test_midi2score.py

clean:
	@python -c "import shutil; shutil.rmtree('build', ignore_errors=True)"

.PHONY: all resources run wav test clean




