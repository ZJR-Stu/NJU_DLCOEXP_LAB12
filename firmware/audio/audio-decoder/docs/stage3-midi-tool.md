# 阶段 3 交付：MIDI 转换工具

> 对应 `docs/design.md` §3.1.1 与 §6 阶段 3：完成 MIDI 转换工具的编写与测试。
> 格式依据：`docs/stage2-score-format.md`（已冻结）。

## 1. 交付物

| 文件 | 说明 |
| --- | --- |
| [`tools/midi2score.py`](../tools/midi2score.py) | MIDI → `SCR1` 乐谱资源，纯标准库，无第三方依赖 |
| [`tests/test_midi2score.py`](../tests/test_midi2score.py) | 27 项断言的自动测试（合成边界用例 + 真实素材回归 + 编译检查） |
| [`src/config/score_song.c`](../src/config/score_song.c) | 生成物：57760 B，10 轨 3603 事件 |
| [`src/config/score_song.h`](../src/config/score_song.h) | 生成物：常量 + 数组声明 |
| [`src/config/active_score.h`](../src/config/active_score.h) | 生成物：当前曲目转发头 |

## 2. 用法

```bash
# 生成乐谱（轨道顺序 = 命令行顺序；每个 MIDI 文件成为一条轨）
python tools/midi2score.py --song song --out src/config --title "ten-track 132bpm" \
    data/midi/*.mid                    # PowerShell：先 Sort-Object Name

# 跑测试
python tests/test_midi2score.py
```

本轮实际输出（`data/midi/` 全部 10 条轨）：

```
轨 0: 0-lead-main.mid    684 音符  首音 0       样本
轨 1: 1-lead-delay.mid   684 音符  首音 7517    样本   ← delay 340.9 ms
轨 2: 2-pluck-main.mid   144 音符  首音 481090  样本
轨 3: 3-square-main.mid  226 音符  首音 796806  样本
轨 4: 4-square-layer.mid 258 音符  首音 801817  样本
轨 5: 5-arp.mid          864 音符  首音 160363  样本
轨 6: 6-bass-main.mid    252 音符  首音 466056  样本
轨 7: 7-bass-weak.mid     42 音符  首音 160363  样本
轨 8: 8-drum-kick.mid    348 音符  首音 466056  样本
轨 9: 9-drum-clap.mid    101 音符  首音 471068  样本
反解校验：通过（57760 B，CRC=0x9229AB6B）
输出：src/config/score_song.c (57760 B, 3603 事件, 138.64 s)
```

`7517` 样本 = 340.9 ms，正是你两段 lead 的 delay 量 → **时间原点不补偿**的设计按预期工作。
（只给这两条轨时为 21936 B / 1368 事件。）

## 3. 工具做了什么（与格式文档的对应）

| 步骤 | 实现 | 文档 |
| --- | --- | --- |
| 解析 MIDI | 支持 format 0/1/2、VLQ、tempo map（多段变速）、跳过 meta/控制器/鼓通道 | §1 术语 |
| 合并音符轨 | 一个文件内所有非鼓音符轨合并、按 onset 稳定排序 | §4.3 |
| tick → 采样点 | 用 tempo map 做**精确整数积分**（分数形式，最后一次性四舍五入），不用浮点 | §4.4 |
| tick → 毫秒 | **从 onset 积分到 onset+dur**（变速处不能用 tick 0 的 tempo，这是测试 [1] 抓到的点） | §4.4 |
| 音高 → 相位步进 | `phase_inc = round(f·2³²/FS)`，`f = 440·2^((n−69)/12)`，工具侧算完 | §4.4 |
| 打包 | 16 B 容器头 + payload；4 B 对齐；CRC32 由 `zlib` 计算 | §3/§4 |
| 自检 | `--verify`（默认开）把生成的字节反解回结构，逐事件比对 | — |

## 4. 测试覆盖

```
[1] 中途变速：onset 采样点、dur 毫秒都必须从 onset 积分
[2] 未配对 note-on / 鼓通道
[3] 同轨重叠：告警但保留（DSP 侧抢占）
[4] 真实素材回归 + 确定性（同输入两次逐字节一致）
[5] 生成物可编译（gcc -std=c99 -Wall -Wextra）
```

全部通过（27 项断言）。其中：

- **变速用例**：tick 192 在 500000→250000 µs/qn 的变速点之后，期望 16538 样本、250 ms，实测一致；
- **确定性用例**：两次生成 `.c/.h` 三件产物逐字节相同（I9）；
- **编译用例**：`score_song.c` 在 `-Wall -Wextra` 下零警告。

## 5. 已知限制（工具侧 fail-fast，不静默）

| 情形 | 行为 |
| --- | --- |
| 多文件 PPQ 不一致 | 报错退出（时间轴无法共用） |
| SMPTE 时间码 | 报错退出（本轮只支持 PPQ 节拍） |
| `dur_ms > 65535` | 饱和并告警 |
| 轨数 > 255 | 报错退出 |
| 鼓通道（ch 9） | 静默丢弃 |
| `timbre` | 一律写 0（按你的答复，后续手改） |

## 6. 下一步（阶段 4）

按 `docs/stage2-score-format.md` §7 实现 `src/dsp/`（osc/wavetable/env/lfo/voice/mixer/sequencer）+ `src/hal/`，
用这份 `score_song.c` 真正渲染 138 s 音频，并打印每样本周期估计。
`tools/mk_timbres.py`、`tools/mk_wavetable.py` 与 `src/config/timbres.tmb` 在阶段 4 一起交付（它们是 DSP 的输入）。

