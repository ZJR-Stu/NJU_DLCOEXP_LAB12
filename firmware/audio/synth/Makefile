# =============================================================================
# synth/Makefile —— 独立 x86 构建、渲染、WAV 与测试（不读取 decoder 目录）
#
#   mingw32-make            构建 build/render.exe（遍历两遍单旋律）
#   mingw32-make wav        默认旁路渲染 → build/out.txt → build/out.wav
#   mingw32-make test       参数/回声/detune/循环 C 单测 + Python 工具测试
#   mingw32-make verify     wav + test + 两遍逐字节/WAV 检查
#   mingw32-make previews   生成 12 s 的 echo/detune/combined 试听 WAV
#   mingw32-make resources  只用本目录的副本素材/工具重生成所有 C 资源
#   mingw32-make clean      只删本目录 build/
# =============================================================================
ifeq ($(origin CC),default)
CC := gcc
endif
PYTHON ?= python
export PYTHONUTF8 := 1
CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Wshadow -Wstrict-prototypes -Werror
CPPFLAGS := -DASY_HOST=1 -Isrc -Isrc/dsp -Isrc/config -Isrc/hal

ifeq ($(OS),Windows_NT)
EXE := .exe
endif

DSP_SRC    := $(wildcard src/dsp/*.c)
CONFIG_SRC := src/config/timbres.c src/config/score_melody.c src/config/tonebank.c
RENDER_SRC := src/main_host.c $(DSP_SRC) src/hal/hal_host.c $(CONFIG_SRC)
TEST_SRC   := tests/test_asy.c $(DSP_SRC) $(CONFIG_SRC)
TARGET      := build/render$(EXE)
TEST_TARGET := build/test_asy$(EXE)
HEADERS     := src/asy.h $(wildcard src/dsp/*.h) $(wildcard src/hal/*.h) \
               $(wildcard src/config/*.h)

MK_BUILD := @python -c "import pathlib; pathlib.Path('build').mkdir(exist_ok=True)"

.PHONY: all run wav test verify previews resources clean
all: $(TARGET)

# 手写输入 → 生成物。生成器都是 synth/tools 内的独立副本。
src/dsp/wavetable.c: tools/mk_wavetable.py
	python tools/mk_wavetable.py --out src/dsp

src/dsp/pitchtab.c src/dsp/detunetab.c: src/dsp/wavetable.c
	@: # 与 wavetable.c 同一次生成

src/config/timbres.c: src/config/timbres.tmb tools/mk_timbres.py
	python tools/mk_timbres.py src/config/timbres.tmb --out src/config

src/config/tonebank.c: src/config/timbres.tmb tools/mk_tonebank.py tools/mk_timbres.py
	python tools/mk_tonebank.py

src/config/score_melody.c: data/melody/0-triangle-pluck-main.mid \
                           src/config/track_timbres_melody.txt tools/midi2score.py
	python tools/midi2score.py --song melody --out src/config \
	    --title "BrainiacManiac first melody loop" \
	    --timbres-map src/config/track_timbres_melody.txt \
	    data/melody/0-triangle-pluck-main.mid

$(TARGET): $(RENDER_SRC) $(HEADERS)
	$(MK_BUILD)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(RENDER_SRC)

$(TEST_TARGET): $(TEST_SRC) $(HEADERS)
	$(MK_BUILD)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(TEST_SRC)

resources:
	python tools/mk_wavetable.py --out src/dsp
	python tools/mk_timbres.py src/config/timbres.tmb --out src/config
	python tools/mk_tonebank.py
	python tools/midi2score.py --song melody --out src/config \
	    --title "BrainiacManiac first melody loop" \
	    --timbres-map src/config/track_timbres_melody.txt \
	    data/melody/0-triangle-pluck-main.mid

run: $(TARGET)
	$(TARGET)

wav: run
	python tools/txt2wav.py build/out.txt build/out.wav

test: $(TEST_TARGET)
	$(TEST_TARGET)
	python tests/test_synth_tools.py

verify: wav test
	python tests/check_render.py

previews: $(TARGET)
	$(TARGET) 12 160 4 75 1 0
	python tools/txt2wav.py build/out.txt build/preview-echo.wav
	$(TARGET) 12 0 1 0 3 12
	python tools/txt2wav.py build/out.txt build/preview-detune.wav
	$(TARGET) 12 160 4 75 3 12
	python tools/txt2wav.py build/out.txt build/preview-combined.wav

clean:
	@python -c "import shutil; shutil.rmtree('build', ignore_errors=True)"
