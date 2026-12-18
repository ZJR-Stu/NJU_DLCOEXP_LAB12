# 音频集成：terminal → audio → play / synth

本目录的公共控制层把原 `audio-decoder`（完整多轨乐谱）和 `synth`
（单旋律循环合成器）接入最终 terminal 固件。两套 DSP 仍保持独立副本与
`asy_` 符号隔离；只有本目录的 `audio_app.c` 同时认识它们的公共入口。

## 使用

复位后在原 terminal 输入 `audio` 并回车，进入全屏 audio 界面；界面活动期间
terminal 的 `help/hello/time/fib` 暂不可用，退出后立即重新初始化为普通界面。audio 内根命令：

| 输入 | 行为 |
|---|---|
| `play` | 用 decoder 从头完整播放当前乐谱**一遍**；结束自动返回 audio HOME |
| `synth` | 用 synth 循环播放单旋律，进入四页全参数音色编辑界面 |
| `quit` | 离开 audio，回到正常 terminal 提示符（HOME 与 synth 普通输入行可用） |

### 退出 audio（quit / Ctrl+C）

- **`quit` + Enter**：在 audio HOME 或 synth 的普通命令输入行输入 `quit` 回车，
  丢弃未保存的 synth 修改并直接退出 audio、回到 terminal。`quit` 不再只回 audio
  HOME。
- **Ctrl+C**：在 audio 任意界面——HOME、player、synth 的参数页/BANK 列表页，
  以及 HOME/synth 正在编辑命令输入时——都直接退出 audio、回到 terminal；不再只清
  输入或只回 HOME。
- **`play`**：任意时刻 Ctrl+C 立即退出到 terminal；不按 Ctrl+C 则整曲播完后
  自动回到 audio HOME（不会自动退出），可再 `quit` 或 Ctrl+C 离开。
- player 没有命令输入行，提前退出用 Ctrl+C；BANK 列表页普通字符不进入命令输入，
  退出用 Ctrl+C。其余按键在 player 中忽略。

播放中或 synth 中退出时，不打断已经算出的当前帧样本：Ctrl+C / `quit` 只在
当前样本算完、等待 `AUDIO_READY` 的空档被取到，该样本仍按握手写完。若它恰好是
中点 128，输出已经静音；否则再等下一次 `AUDIO_READY` 写一个 MID(128) 样本，把
PWM 停在静音后 `audio_app_run` 才正常返回，不会为了退出额外计算新的
synth/decoder 样本。返回后不再写样本、UI 或读取键盘，也不会继续推进 synth 引擎。

退出后普通 terminal 立即重建：VGA 字符 RAM 对 CPU 是只写的，读回屏幕地址会
得到 0，所以固件不能用 RAM 快照恢复旧屏幕。`term_audio_end` 调用
`terminal_init()`，重新写入标题 `terminal`、清空 29 行正文并把
`first/row/col/history/back`、`VGA_FIRST_ROW` 和光标归位到新的输入行；旧终端
屏幕与回看历史因此丢弃，不会残留 audio 的彩色界面。同一复位会话可立即继续
`help/time/fib/audio`，此前保存的 synth 音色库和运行秒数仍保留。
板端适配器在重建终端前把键盘 FIFO 中尚未消费的键入逐个读出并 `KEY_POP` 弹出；
这些旧键不会落到 terminal 命令行，也不会被已退出的 audio 继续处理。

`synth` 中命令：

```text
set <参数名> <值>       设置一个参数；osc 用波形名，其余用十进制整数
adjust <参数名> <增量>  调整一个整数参数；osc 不支持 adjust
view <fx|wave|env|lfo|bank>  切换显示页
new                     新建默认方波持续音色（需要当前没有未保存修改）
save                    覆盖当前已命名音色
save <名字>             为新建音色命名；已命名音色传名字会报禁止重命名
quit                    丢弃未保存修改并退出 audio，回正常 terminal
```

`set` / `adjust` 会在识别参数名后自动跳到其所在页；即使值越界也跳到该页、
保留旧值并显示单行原因。synth 普通输入行中的 `quit` 与任意输入状态下的
Ctrl+C 都退出 audio 回 terminal；BANK 列表页的退出键是 Ctrl+C。每次进入 synth
效果参数恢复默认值、工作副本按既有规则重建（未保存修改不保留）；已保存音色库
留在 `.data` 中，跨模式切换保留，复位后恢复初始镜像。

### 页面与全部参数

- `FX`：`delay_ms`、`delay_sounds`、`delay_decay`、`detune_sounds`、`detune_cents`。
- `WAVE`：`osc`（`none/sine/square/triangle/pulse/noise/saw`）和 `vol`，以及固定
  波表的只读说明。没有任意波表样本上传入口。
- `ENV`：`venv_en/a/h/d/s/r`、`penv_en/depth/oct/a/h/d/s/r`。
- `LFO`：`vlfo_en/amt/period`、`plfo_en/amt/period`。
- `BANK`：已保存音色列表。`Up/Down` 只移动高亮（16 行滚动窗口，可循环），
  `Enter` 才切换到高亮音色并回到进入列表前的参数页，`Esc` 取消。`*` 标记
  当前发声音色，`modified/unsaved` 标记未保存状态。有未保存修改时切换到别的
  音色会被 `ERR: save current tone first` 阻止。退出 audio 或重新进入 synth 都
  丢弃未保存修改。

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

### 整曲播放的实时调度

控制层的取键、屏幕刷新和两套 DSP 共用 50 MHz CPU 的每样本约 2268 周期预算。
播放器不在每个空闲样本上重复遍历 30 行的脏标志，也不在出声后整行重排进度：

- `dirty_rows` 记录尚未开始的脏行；没有脏行且当前行已发完时，`ui_put_next`
  O(1) 返回，不再做四次 O(30) 空扫描。
- 进入 player 后先同步备好整屏，此时 PWM 仍保持 HOME 的中点 128；完成之后才
  计算并交付第一个 decoder 样本。因此这段约 3 ms 的静音准备只延迟出声起点，
  不会拖长第一个样本或重播某个样本。
- 出声后的秒/百分比/进度条只在变化时更新对应数字或 `#` 格，不重排、不重发
  整行。整个波形算式、采样率、音序器时间轴和原有 128 静音语义均未改动。

用 decoder 的 RV32IM 周期模型（在临时副本上补 PS/2 键、VGA 写入和 ready 节拍
仿真，不是上板测量）运行整合固件：修复前单样本原始 CPU 周期稳态最高 **2957**，
整曲 2,712,150 个交付样本中有 **1,064,662** 个超过 2268 周期（39.25%）；按硬
件 ready 节拍统计比逐样本交付多耗 **65,562** 个周期，即平均节拍约拉长 2.4%。
同一模型下独立 decoder 整曲最高 1568、0 个样本超预算，说明瓶颈是终端控制层
叠加而非 DSP 本身。修复后稳态原始最高 **2069**（余 199 周期，8.8%），出声后
0 个超预算样本、0 个额外 ready 节拍；启动备屏阶段的 ready 脉冲只发生在 PWM
仍输出中点 128 时。模型是保守指令级估算，不代替上板示波器实测。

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
真实 decoder/synth 输出逐样本比对：HOME `quit`/Ctrl+C、HOME 编辑输入中 Ctrl+C、
player Ctrl+C、synth 编辑输入中 Ctrl+C、synth `quit` 的返回时刻，退出前已交付前缀、
必要时的 MID(128) 停靠样本，退出后不再取键/写样本，重进时 HOME 全覆盖重绘、
未保存音色不恢复，以及整曲完整一遍后自动回 HOME。

`test_terminal_return.c` 在内存显存上直接驱动真实 `firmware/terminal.c`：先滚动
旧终端并填满全部 audio 固定屏，再调用 `term_audio_end`，检查标题 `terminal`
确实重新写入标题行、29 行正文为空白且样式正确、滚动状态和
`VGA_FIRST_ROW`/光标归位；随后验证同一会话继续打印提示符、输入/输出、正常滚动
和 Page Up/Down 回看，以及全新进入和未调用 begin 时防御性重建。它不假设 CPU
能读回板端字符 RAM；旧屏幕/历史按设计清空。

`sim/audio_top_test.v` 在实际 RV32IM + VGA + PS/2 + audio MMIO 上检查：
terminal `audio` → HOME → `synth` → `view bank` → Up（只动高亮）→ Esc →
`set vol 100` 自动跳 WAVE → Ctrl+C 回 terminal → `time` → 再次 `audio` → `quit`
回 terminal → 再次 `audio` → `play` → Ctrl+C 回 terminal，同时确认 MID 静音 128
与 synth 发声。整曲 PCM 输出、进度和自动返回由宿主端到端测试逐样本验证；
RV32IM 每样本周期预算另用扩展的 `rvsim` 模型估算，不把 RTL 冒烟当作整曲耗时实测。

## 当前统一镜像占用（本次重新构建后实测）

RV32IM `-O2 -flto`，256 KiB 指令 ROM，128 KiB 数据 RAM：

| 段 | 字节 | 说明 |
|---|---:|---|
| `.text` | 36,792 | 约 35.93 KiB，占指令 ROM 14.04% |
| `.rodata` | 55,684 | 两套乐谱、音色、查找表、UI 字样、元数据 |
| `.data` | 1,312 | 其中运行时 32 槽 `asy_tonebank` 为 1,280 B |
| `.bss` | 31,740 | 两套引擎状态、回声环、控制层屏幕影子/进度等 |
| 静态 RAM 合计 | 88,736 | 67.70% |
| 再加链接脚本强制预留的 8 KiB 栈 | 96,928 | 73.95%，余 34,144 B ≈ 33.34 KiB |

进度阈值表和控制器屏幕影子都在 `.bss`；退出时重建 terminal 不需要保存显存快照。
音色库初始值和可写全局在 `.data`。
仍远低于 128 KiB，无需压缩或共享两套只读资源。实际片上外设 BRAM 阵列容量固定，
固件增长不会像软件那样按字节动态申请更多 BRAM；是否满足时序以 Vivado 构建报告
为准。当前没有把主机渲染缓冲链接到板端固件。
