# 音频集成：terminal → audio → play / synth

本目录的公共控制层把原 `audio-decoder`（完整多轨乐谱）和 `synth`
（单旋律循环合成器）接入最终 terminal 固件。两套 DSP 仍保持独立副本与
`asy_` 符号隔离；只有本目录的 `audio_app.c` 同时认识它们的公共入口。

## 使用

复位后在原 terminal 输入 `audio` 并回车。此后 terminal 的 `help/hello/time/fib`
不再可用，直到再次复位。audio 内只有两个根命令：

| 输入 | 行为 |
|---|---|
| `play` | 用 decoder 从头完整播放当前乐谱**一遍**；结束自动返回 audio HOME |
| `synth` | 用 synth 循环播放单旋律，进入四页全参数音色编辑界面 |

`play` 中只有 Ctrl+C 能提前退出；其余按键忽略。Ctrl+C 不打断正在计算的样本：
它只在该样本算完、等待 `AUDIO_READY` 的空档被取到，当前已算出的样本仍写完，
下一帧才回 HOME 输出中点静音。

`synth` 中命令：

```text
set <参数名> <值>       设置一个参数；osc 用波形名，其余用十进制整数
adjust <参数名> <增量>  调整一个整数参数；osc 不支持 adjust
view <fx|wave|env|lfo|bank>  切换显示页
new                     新建默认方波持续音色（需要当前没有未保存修改）
save                    覆盖当前已命名音色
save <名字>             为新建音色命名；已命名音色传名字会报禁止重命名
quit                    丢弃未保存修改并停止 synth，回 audio HOME
```

`set` / `adjust` 会在识别参数名后自动跳到其所在页；即使值越界也跳到该页、
保留旧值并显示单行原因。`quit` 和任意输入状态下的 Ctrl+C 都只回 audio HOME，
不会退出到 terminal。每次进入 synth 效果参数恢复默认值；已保存音色库留在
`.data` 中，跨模式切换保留，复位后恢复初始镜像。

### 页面与全部参数

- `FX`：`delay_ms`、`delay_sounds`、`delay_decay`、`detune_sounds`、`detune_cents`。
- `WAVE`：`osc`（`none/sine/square/triangle/pulse/noise/saw`）和 `vol`，以及固定
  波表的只读说明。没有任意波表样本上传入口。
- `ENV`：`venv_en/a/h/d/s/r`、`penv_en/depth/oct/a/h/d/s/r`。
- `LFO`：`vlfo_en/amt/period`、`plfo_en/amt/period`。
- `BANK`：已保存音色列表。`Up/Down` 只移动高亮（16 行滚动窗口，可循环），
  `Enter` 才切换到高亮音色并回到进入列表前的参数页，`Esc` 取消。`*` 标记
  当前发声音色，`modified/unsaved` 标记未保存状态。有未保存修改时切换到别的
  音色会被 `ERR: save current tone first` 阻止。`quit`/离开 synth 丢弃未保存修改。

每个参数页底部常驻一行命令提示，`NOTES` 最多两行。ENV 的时间量单位 4 ms，
LFO 周期单位 16 ms，都是已批准的音色记录整数档位；`s` 是电平。

进入 synth 首次启动的默认音色是：`osc=square, vol=150`，音量包络为
`en=1, A=1, H=0, D=0, S=255, R=2`，其余 ENV/LFO 不启用；效果保持默认旁路
（`delay_sounds=1, detune_sounds=1`）。这给出 4 ms 起音、满电平持续、8 ms 释放
的方波。以后每次 `new` 用同一模板。

### 修改何时生效

- effects 遵循原 synth 接口：幅度等改在下一采样起算；改变 delay 间隔/层数会
  O(1) 清回声历史但不清旋律位置；detune 立即同步活跃声部且保留原有瞬态特性。
  任何成功编辑都不调用 `asy_init/asy_restart`，循环不重启。
- 音色字段只在 note-on 生效。可写工作副本被编辑；当前音符保持其在 note-on
  取得的 24 B 快照，下一音符开始才采用新 `osc/vol/ENV/LFO`。成功输出带
  `(next note)`，effects 带 `(live)`。`osc none` 让后续音符静音但音序继续走。

### 音色库与 .data

`synth/tools/mk_tonebank.py` 从同一份 `timbres.tmb` 生成
`synth/src/config/tonebank.c`：32 个 `{ AsyTimb(24 B), name[16] }` 槽全部在
可写 `.data`，前 18 槽为 decoder 原库音色及原名，其余 14 槽为空。启动时第一次
进入 synth 在 RAM 新建一个未命名方波持续音色（占一个用户槽的待保存位置）。
`save <name>` 把工作副本和名字写入该槽；名字为 1..15 个可见非空格 ASCII，
区分大小写且不可重复，一旦命名不可更改。第 32 槽用满后 `new` 报 bank full。
复位会重新装载 `.data` 初值，因此这些保存是 RAM 内保存，不掉电持久化。

## 构建与测试

```powershell
# 最终固件与镜像（工程根目录）
mingw32-make -C firmware sizes all

# 公共控制层主机端到端测试：真实两套 DSP + 内存 VGA/键盘/音频握手
mingw32-make -C firmware/audio test

# 两个原子项目原有回归
mingw32-make -C firmware/audio/audio-decoder test
mingw32-make -C firmware/audio/synth verify

# Vivado RTL：原 terminal 回归 + 实际 PS/2/VGA/音频 MMIO 集成冒烟
vivado -mode batch -source run_simulation.tcl
vivado -mode batch -source run_audio_sim.tcl

# 上板位流（需 Vivado，耗时较长）
vivado -mode batch -source build_board.tcl
```

主机音频测试位于 [tests](tests)：`test_tone.c` 覆盖 32 槽、18 个原名、22 个音色
字段范围、新建/保存/重命名拒绝/脏切换/满槽；`test_progress.c` 对照逐样本参考
检查 32 格和 100 个百分比边界；`test_audio_app.c` 用脚本注入真实键盘控制字节，
检查全部页、常驻提示、自动跳页、五种无效/合法编辑、`new/save/模式切换`，再用
真实 decoder 输出逐样本比对 Ctrl+C 已交付前缀和完整一遍后自动回 HOME。

`sim/audio_top_test.v` 在实际 RV32IM + VGA + PS/2 + audio MMIO 上检查：
terminal `audio` → HOME → `synth` → `view bank` → Up（只动高亮）→ Esc →
`set vol 100` 自动跳 WAVE → Ctrl+C 回 HOME → `play` → Ctrl+C 回 HOME，同时
确认 HOME 静音 128 与 synth 发声。整曲数亿时钟的完整时长由 x86 模型逐样本验证。

## 当前统一镜像占用（本次重新构建后实测）

RV32IM `-O2 -flto`，256 KiB 指令 ROM，128 KiB 数据 RAM：

| 段 | 字节 | 说明 |
|---|---:|---|
| `.text` | 35,236 | 约 34.41 KiB，占指令 ROM 13.44% |
| `.rodata` | 65,276 | 两套乐谱、音色、查找表、UI 字样、元数据 |
| `.data` | 1,312 | 其中运行时 32 槽 `asy_tonebank` 为 1,280 B |
| `.bss` | 31,728 | 两套引擎状态、回声环、控制层屏幕影子/进度等 |
| 静态 RAM 合计 | 98,316 | 75.01% |
| 再加链接脚本强制预留的 8 KiB 栈 | 106,508 | 81.26%，余 24,564 B ≈ 23.99 KiB |

新的进度阈值表和控制器屏幕影子都在 `.bss`；音色库初始值和可写全局在 `.data`。
仍远低于 128 KiB，无需压缩或共享两套只读资源。实际片上外设 BRAM 阵列容量固定，
固件增长不会像软件那样按字节动态申请更多 BRAM；是否满足时序以 Vivado 构建报告
为准。当前没有把主机渲染缓冲链接到板端固件。
