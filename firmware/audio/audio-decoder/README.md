# 实时音频合成器（RV32I FPGA）· x86 参考实现

> **集成更新**：最终 terminal 固件通过上一级 `firmware/audio/audio_app.c` 链接本目录 DSP。新增 `src/config/song_info.h`（`AUDIO_SONG_TITLE`，`config.h` 转发）供播放器显示；新增 `src/dsp/progress.{c,h}`，在进入播放器时预计算秒数、32 格和 100 个百分比边界，逐样本热路径仅递增/比较，无除法、浮点或计时器 MMIO。`synth_init()` 现在也调用 `osc_reset()`，使中途 Ctrl+C 后重新 `play` 能从相同固定噪声种子开始，整曲重播逐字节确定。本目录原有独立 host/板端入口和测试保留；`progress.c` 会被通配源文件编入，但不改变 DSP 样本结果。完整音频界面、命令和最终镜像资源见 [`../README.md`](../README.md)。

Nexys A7-100T / RV32IM @ 100 MHz · 22 050 Hz · 8 bit PWM。
**本轮验收已完成**：x86 端 139 s 全曲渲染，输出可播放的 8 bit 无符号 WAV。
板端只约束"单样本 < 4535 周期"，实现与验收后置；DSP 源码 host 与板端共用（不变量 I8）。

详细设计见 [`docs/`](docs/)：

| 文档 | 内容 |
| --- | --- |
| [design.md](docs/design.md) | 原始需求与 9 条不变量 |
| [stage1-review.md](docs/stage1-review.md) | 需求审查、决策与不变量对照 |
| [stage2-score-format.md](docs/stage2-score-format.md) | **SCR1 乐谱 / TMB1 音色 二进制格式（冻结稿）** |
| [stage3-midi-tool.md](docs/stage3-midi-tool.md) | MIDI → 乐谱 工具 |
| [stage4-dsp.md](docs/stage4-dsp.md) | DSP / HAL / 渲染 / WAV |
| [loop-compression-assessment.md](docs/loop-compression-assessment.md) | 压缩方案评估（结论：本轮不改格式） |

---

## 1. 环境要求

| 依赖 | 版本 | 用途 |
| --- | --- | --- |
| gcc（MinGW-w64 即可） | 8.1+ | 编译 DSP / 渲染器 |
| Python | 3.8+ | 工具链（**仅标准库**，无第三方包） |
| `make` / Windows 用 `mingw32-make` | 任意 | 一键构建（可选，也可手动 gcc） |

> 本仓库在 Windows + MinGW-W64 gcc 8.1 + Python 3.11 下验证；Linux/macOS 把 `mingw32-make` 换成 `make` 即可。

## 2. 一键完成（推荐）

```bash
mingw32-make clean wav test      # Windows
make clean wav test              # POSIX
```

它依次完成：**清空 build → 全量编译 → 按乐谱全长渲染 → 导出 WAV → 跑两套测试**，约 2–4 秒。
产物：

```
build/out.wav     8 bit 无符号 / 单声道 / 22 050 Hz / 当前曲目全长
build/out.txt     每行一个 0..255 的样本（WAV 工具的输入）
build/render.exe  渲染器
build/test_dsp.exe DSP 单测
```

播放 `build/out.wav` 即可。

> `txt2wav.py` 带防占用回退：若目标 WAV 正在播放器/预览里打开（Windows 独占锁），
> 会自动改写到 `build/out-2.wav` 并打印提示，不会让构建失败。

## 3. 分步指令序列（手动，等价于上面）

### 3.1 Windows PowerShell

```powershell
# 0) 清空产物
Remove-Item -Recurse -Force build -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force build | Out-Null

# 1) 重新生成正弦表 + 音高倍率表（通常不用，文件已随仓库提交）
python tools/mk_wavetable.py --out src/dsp

# 2) 音色库 timbres.tmb → TMB1 资源
python tools/mk_timbres.py src/config/timbres.tmb --out src/config

# 3) MIDI（按文件名排序 = 轨号 0..9）→ SCR1 乐谱资源
$midis = Get-ChildItem data/midi/*.mid | Sort-Object Name | ForEach-Object FullName
python tools/midi2score.py --song song --out src/config --title "ten-track 132bpm" $midis

# 4) 编译（PowerShell 不会为原生程序展开通配符，所以先收集源文件）
$src = @("src/main_host.c") `
     + (Get-ChildItem src/dsp/*.c).FullName `
     + @("src/hal/hal_host.c") `
     + (Get-ChildItem src/config/*.c).FullName
gcc -std=c99 -O2 -Wall -Wextra -Wshadow -DHOST_TEST=1 -Isrc -Isrc/config -Isrc/dsp -Isrc/hal @src -o build/render.exe

# 5) 渲染 + 导出（不带参数 = 当前曲目全长）
.\build\render.exe
python tools/txt2wav.py build/out.txt build/out.wav
```

### 3.2 POSIX（bash / Git Bash）

```bash
mkdir -p build

python tools/mk_wavetable.py --out src/dsp
python tools/mk_timbres.py src/config/timbres.tmb --out src/config
python tools/midi2score.py --song song --out src/config --title "ten-track 132bpm" data/midi/*.mid

gcc -std=c99 -O2 -Wall -Wextra -Wshadow -DHOST_TEST=1 \
    -Isrc -Isrc/config -Isrc/dsp -Isrc/hal \
    src/main_host.c src/dsp/*.c src/hal/hal_host.c src/config/*.c \
    -o build/render

./build/render              # 当前曲目全长；./build/render 15 只渲染 15 s
python tools/txt2wav.py build/out.txt build/out.wav
```

> 只想要短片段：`./build/render 15`（渲染 15 s）；不带参数就是整首。

## 4. 改内容后怎么重新生效

| 想改什么 | 改哪个文件 | 生效命令 |
| --- | --- | --- |
| 音色（音量/波形/AHDSR/LFO） | [`src/config/timbres.tmb`](src/config/timbres.tmb) | `make wav`（生成物已与输入建立 mtime 依赖，会自动重生成 `timbres.c`） |
| 哪条轨用哪条音色、移调 | [`src/config/track_timbres.txt`](src/config/track_timbres.txt) | `make wav`（会自动重生成 `score_song.c`） |
| 采样率/轨数/混音增益/振荡器形状 | [`src/config/config.h`](src/config/config.h) | `make wav`（头文件变化会触发重编译） |
| 换曲子 | [`src/config/active_score.h`](src/config/active_score.h) 的 `#include` 一行 | `make wav`（自动重编；渲染长度按新曲自动算） |

> 只有 `make clean` 后首次构建、或想强制重生成时才需要 `make resources`。

> `src/config/score_*.c`、`src/config/timbres.c`、`src/dsp/wavetable.c`、`src/dsp/pitchtab.c`
> 都是**生成物**，手改会在下次生成时被覆盖。

音色字段单位速查见 [stage4-dsp.md §2](docs/stage4-dsp.md)：
`vol_env = enable, a, h, d, s, r`（**AHDSR**，时间单位 4 ms，`s` 是电平不是时间）；
`pitch_env = enable, depth, a, h, d, s, r`（`depth` 单位 1/16 半音，8 位上限 ±7.9 半音）；
`vol_lfo = enable, amt, period`（`amt` 1/128 满量程，`period` 单位 16 ms）。

## 5. 测试

```bash
mingw32-make test                  # 两套一起跑
python tests/test_midi2score.py    # 34 项：变速、未配对、鼓通道、重叠、确定性、映射、编译
gcc -std=c99 -O2 -DHOST_TEST=1 -Isrc -Isrc/config -Isrc/dsp \
    tests/test_dsp.c src/dsp/osc.c src/dsp/env.c src/dsp/lfo.c \
    src/dsp/wavetable.c src/dsp/pitchtab.c -o build/test_dsp.exe
.\build\test_dsp.exe               # 23 项：振荡集合、音高表、AHDSR 四段、LFO
```

覆盖的关键约束：**I9 确定性**（同参数两次渲染逐字节一致）、**I7 输出范围**（全部样本 0..255、硬限幅生效）、
**I4 容器**（`magic + version + len + CRC32` 反解校验）、AHDSR 非整除步长回归。

## 6. 目录结构

```
.
├── data/midi/                原始素材（10 条轨道，每文件 = 一条轨）
├── docs/                     设计文档（见上表）
├── src/
│   ├── config/               手写配置 + 生成物
│   │   ├── config.h          FS / VOICES / PWM / 振荡器旋钮 / 混音增益
│   │   ├── timbres.tmb       16 条音色的可读文本表
│   │   ├── track_timbres.txt 轨号 → (音色索引, 移调半音)
│   │   ├── score_song.c/.h   生成物：SCR1 乐谱（57 760 B，3603 事件）
│   │   ├── timbres.c/.h      生成物：TMB1 音色库
│   │   └── active_score.h    生成物：当前曲目转发头
│   ├── dsp/                  纯 C，无平台依赖（I8）
│   │   ├── osc.c             6 种振荡：正弦/方波/三角/偏方波/噪声/锯齿
│   │   ├── wavetable.c      生成物：256 B 正弦表（与 LFO 共用）
│   │   ├── pitchtab.c       生成物：256×u16 Q13 音高倍率
│   │   ├── env.c/.h          AHDSR 直线包络
│   │   ├── lfo.c/.h          正弦 LFO
│   │   ├── voice.c/.h        单声部：相位 + 振荡 + 包络 + LFO + 幅度
│   │   ├── sequencer.c/.h    每轨事件游标（摊还 O(1)）
│   │   └── synth.c/.h        顶层：音序 → 声部 → 混音 → 硬限幅
│   ├── hal/
│   │   ├── hal.h             平台唯一接口：hal_init / hal_publish / hal_finish
│   │   ├── hal_host.c        x86：样本入数组 + 落盘 txt
│   │   └── hal_board.c       板端桩：while(!ready); 写 PWM; ready=0
│   └── main_host.c           渲染入口：build/render <秒数>
├── tools/
│   ├── midi2score.py         MIDI → SCR1（讨价：tempo map、鼓通道、映射/移调）
│   ├── mk_timbres.py         音色文本 → TMB1
│   ├── mk_wavetable.py       生成正弦表与音高倍率表
│   └── txt2wav.py            txt → 8 bit 无符号 WAV
├── tests/                    C 单测 + Python 工具测试
└── Makefile                  一键构建
```

## 7. 实测数据（2026-12，本机）

| 项 | 值 |
| --- | --- |
| 编译 | 全量 12 个 .c，`-Wall -Wextra` 零警告，约 1.5 s |
| 渲染 | 139.0 s 音频用 0.5–0.8 s（≈ 200× 实时，仅代表 host 流水线正确） |
| 测试 | C 单测 23 项 + 工具测试 34 项，全绿 |
| 乐谱资源 | 57 760 B（10 轨 / 3603 事件 / CRC `0x378D7AFE`） |
| 音色资源 | 404 B（16 条 × 24 B） |
| 输出电平 | rms ≈ 42 / 255，削波 ≈ 0.5%，两次渲染逐字节一致 |

## 8. 板端说明（后置）

- 每样本预算 **4535 周期**（100 MHz / 22 050 Hz）。按指令计数估算，典型 4 声部约 200 周期、11 声部全开约 450 周期，余量充足。
- `hal_board.c` 里的 PWM 占位地址是 `0x80000000`，上板前替换；**DSP 侧一行不用改**。
- `src/config/score_*.c` 用 `uint32_t[]` 承载 4 B 对齐的资源，RV32I 上无非对齐访问。
- 本轮按约定**不做上电 CRC 校验**（头部字段与 CRC 已生成，`synth.c` 只校验 magic/version/长度/采样率/轨数）。




