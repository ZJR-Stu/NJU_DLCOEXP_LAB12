# 阶段 4 / 5 交付：DSP + HAL + 渲染 + WAV

> 对应 `docs/design.md` §3.2 实时解析类、§3.1.2 WAV 转换工具。
> 本轮验收目标已达成：**x86 端 139 s 全曲渲染、8 bit 无符号 WAV 可播放**。

## 1. 交付物

| 文件 | 说明 |
| --- | --- |
| [`src/dsp/`](../src/dsp/) | `osc`（6 种波形）/ `env` / `lfo` / `voice` / `sequencer` / `synth`，纯 C，零平台头（I8） |
| [`src/hal/hal.h`](../src/hal/hal.h) | 三个函数：`hal_init` / `hal_publish` / `hal_finish` |
| [`src/hal/hal_host.c`](../src/hal/hal_host.c) | x86：把样本推进数组、落盘 `build/out.txt` |
| [`src/hal/hal_board.c`](../src/hal/hal_board.c) | 板端桩：`while(!g_ready); 写PWM; g_ready=0`（§3.2 的语义） |
| [`src/dsp/wavetable.c`](../src/dsp/wavetable.c) | 生成物：256 B 正弦表，正弦振荡器与 LFO 共用 |
| [`src/dsp/pitchtab.c`](../src/dsp/pitchtab.c) | 生成物：256×u16 Q13 音高倍率（1/16 半音精度） |
| [`tools/mk_timbres.py`](../tools/mk_timbres.py) | 音色文本表 → `TMB1` 资源 |
| [`tools/mk_wavetable.py`](../tools/mk_wavetable.py) | 生成正弦表与音高倍率表 |
| [`tools/txt2wav.py`](../tools/txt2wav.py) | txt → 8 bit 无符号单声道 WAV |
| [`src/main_host.c`](../src/main_host.c) | 渲染入口：`build/render <秒数>` |
| [`Makefile`](../Makefile) | `make` / `make run` / `make test` |

## 2. 你要填的两处（重点）

### 2.1 音色本体：`src/config/timbres.tmb`

每段 = 一条 24 B 音色记录，**段顺序即音色索引**。字段与单位：

| 键 | 格式 | 含义 |
| --- | --- | --- |
| `vol` | `0..255` | 基础音量（建议 120~220） |
| `osc` | `none/sine/square/triangle/pulse/noise` | 振荡函数（§10 固定集合） |
| `vol_env` | `enable, a, h, d, s, r` | **AHDSR**：起音/保持/衰减/延音/释放；a/h/d/r 单位 **4 ms**（0→1020 ms），s 为电平 0..255 |
| `pitch_env` | `enable, depth, a, h, d, s, r` | `depth` 单位 **1/16 半音**（-128..127 ≈ ±8 半音） |
| `vol_lfo` | `enable, amt, period` | `amt` 1/128 满量程（±127）；`period` 单位 **16 ms**（0→4.08 s） |
| `pitch_lfo` | `enable, amt, period` | `amt` 单位 1/16 半音（颤音深度） |

改完必须重新生成（否则 DSP 仍用旧表）：

```bash
python tools/mk_timbres.py src/config/timbres.tmb --out src/config
python tools/mk_wavetable.py --out src/dsp      # 仅在你要改正弦表时
```

### 2.2 哪条轨用哪条音色：`src/config/track_timbres.txt`

```
轨号 = 音色索引        # 轨号 = midi2score 命令行顺序
0 = 0                  # 0-lead-main → lead-sine
```

改完重新生成乐谱（会把 `timbre` 字节写进每个事件）：

```bash
python tools/midi2score.py --song song --out src/config --title "..." \
    data/midi/0-lead-main.mid data/midi/1-lead-delay.mid ...   # 顺序决定轨号
```

> 已内置一套默认映射（lead / vibrato / pluck / square / pulse / arp / bass / kick / noise-hit），
> 你可以直接照它改数字试听。`timbre` 字段也可逐事件手改，但**改文本表更安全**——`score_song.c` 是生成物。

## 3. 渲染与试听

```bash
gcc -std=c99 -O2 -Wall -Wextra -DHOST_TEST=1 -Isrc -Isrc/config -Isrc/dsp -Isrc/hal \
    src/main_host.c src/dsp/*.c src/hal/hal_host.c src/config/*.c -o build/render.exe
./build/render.exe 139
python tools/txt2wav.py build/out.txt build/out.wav
```

当前实测：**139.0 s，3 064 950 样本，WAV 3 064 994 B，渲染耗时 0.79 s**（≈ 176× 实时，与板端 4535 周期预算无关，只是 host 验证流水线正确）。

## 4. 测试结果

| 测试 | 内容 | 结果 |
| --- | --- | --- |
| `tests/test_dsp.c` | 振荡集合端点/平滑/占空比、音高表、AHDSR 四段、LFO 相位 | 21 项全过 |
| `tests/test_midi2score.py` | 变速、未配对、鼓通道、重叠、确定性、映射、编译 | 31 项全过 |
| 确定性（I9） | 同参数两次渲染逐字节一致 | ✅ |
| 输出范围（I7） | 全 3.06M 样本在 0..255，限幅生效 | ✅ |

## 5. 每样本周期估算（RV32IM @100 MHz，预算 4535）

按指令计数法估算（非实测，板端后置）：

| 环节 | 周期/样本 |
| --- | --- |
| 音序器（10 轨：1 次 load + 1 次比较/轨） | ~40 |
| 活跃声部 × 1（相位加、振荡、环境、乘、混入） | 30–40 |
| 11 声部全开上限 | ~450 |
| 混音 + 限幅 + HAL | ~15 |
| **合计（典型 <4 声部）** | **~200** |

即使 11 声部全开也只用预算的 ~10%，与设计文档 §5 "性能优先" 的目标一致；后续可再加打击乐/复音。

## 6. 已知限制

1. **每轨单声部**：同轨重叠事件抢占（你的素材零重叠，故无影响）。
2. **力度恒定 100**：素材如此；改变 vel 会直接改变响度（`vol = vol×vel>>7`）。
3. **WAV 是 8 bit 无符号**（I7 硬约束），量化噪声约 -48 dBFS，属预期。
4. **板端 HAL 未接**：`hal_board.c` 里 PWM 地址是占位；本轮验收不需要。
5. 默认映射下全曲峰值 0.6% 样本被硬限幅（I7 允许）；若听感偏冲，把 `config.h` 的 `MIX_SHIFT` 调到 2。

