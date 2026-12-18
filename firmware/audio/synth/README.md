# synth —— 单旋律循环合成器（独立子项目）

本目录是 `firmware/audio/synth` 的独立 DSP 项目：源码、工具、MIDI、生成表、链接脚本、测试都在本目录内。**不编译、不 `include`、不链接、不读取旁边的 `audio-decoder`**；所有复用都先复制到本目录并改成本项目命名。最终 terminal/audio 集成由上一级 `firmware/audio/audio_app.c` 同时调用本目录公共 API 与 decoder，本目录的独立演示入口不参与最终链接。集成后的命令、键位、运行时 `.data` 音色库与测试见 [`../README.md`](../README.md)。

> **集成更新（最终固件）**：新增 `src/dsp/tone.{c,h}`（22 个运行时音色字段、当前音符快照、32 槽工作/保存逻辑）和生成物 `src/config/tonebank.c`（18 个原库名字及 24 B 记录，32×40 B 全在可写 `.data`）。首次进入 synth 由 `asy_bank_enter()` 选择新建的方波持续音色；`new/save/切换/禁止重命名` 都在 `tone.c`。原独立 host 渲染入口仍由 `asy_init()` 的兼容默认（原 `lead-sine`）驱动，所以下面第 1～8 节的历史默认/渲染结果仍可用于回归；整曲渲染会因链接 `tonebank.c` 的实现变化而保持原 PCM（15942 项单测与两遍校验继续通过）。`make test` 还链接 `tonebank.c`；新边界测试位于上一级 `firmware/audio/tests`。

设计目标仍是 lab12：RV32IM、22 050 Hz、8 位无符号 PWM、中点 128、纯整数 DSP、无浮点、无 `malloc`。

## 1. 本轮交付

| 项目 | 结果 |
| --- | --- |
| 循环素材 | 仅一份 `data/melody/0-triangle-pluck-main.mid`（BrainiacManiac 的首旋律，从 decoder 素材复制后原样保存） |
| 素材校验 | 5 842 B，SHA-256 `d102843afbde5bad6d3e52e4e8883c4cf5fd9a00aef5000cf2a14f7d37a68e5e` |
| 乐谱 | 由本目录 `tools/midi2score.py` 从这份副本生成；**1 条轨、721 个音符事件、123.00 s = 2 712 150 样本** |
| 轨映射 | `src/config/track_timbres_melody.txt`：`0 = 0, +12`，即 `lead-sine`（triangle）升 12 半音 |
| SCR1 数据 | `asy_score_blob`，11 576 B，CRC32 `0xD82E28A9`，4 B 对齐 |
| 新增函数参数 | 有限线性回声 `delay`；失谐齐奏 `detune`；统一单参数 get/set/adjust |
| 播放 | 拉取式 `asy_next_sample()`；默认 `loop=1`，自动持续循环这一支旋律 |
| 主机产物 | `build/out.wav`（默认两整遍 246 s）、`build/preview-{echo,detune,combined}.wav`（各 12 s） |
| 板端产物 | 独立演示镜像 `build/board/{program,data}.mem`；不是最终 terminal 固件 |

顶层 `README.md`、`firmware/audio/audio-decoder` 均未由本实现改动。构建产生的中间文件在 `build/`，被 `.gitignore` 忽略，但可直接播放的 WAV 已保留。

## 2. 快速构建与试听

在 `firmware/audio/synth` 目录：

```powershell
# Windows（本机使用 MinGW gcc 8.1 + GNU make，RISC-V 工具链为 riscv-none-elf-）
mingw32-make verify       # 两遍默认渲染 → WAV → C 单测 → Python 资源检查 → 渲染检查
mingw32-make previews     # 重生成三个效果试听 WAV
mingw32-make clean        # 只清 synth/build

# 独立 RV32IM 镜像与周期模型
mingw32-make -f Makefile.board clean all
mingw32-make -f Makefile.board bench
mingw32-make -f Makefile.board ASY_BENCH=3 all bench   # 最大 echo + 最大 detune
mingw32-make -f Makefile.board clean all               # 恢复默认旁路镜像
```

Linux/macOS 可用 `make clean wav test`，工具链前缀可用 `CROSS=` 覆盖。`ASY_BENCH` 是独立板端演示的编译期位掩码：bit0=最大回声，bit1=最大 detune，不影响 DSP 默认值。

`build/render.exe` 的 host CLI 直接调用单参数接口：

```text
build/render.exe [正整数秒数 [delay_ms delay_sounds delay_decay detune_sounds detune_cents]]
```

- 不带参数：渲染 **2 × 2 712 150 = 5 424 300 样本（246 s）**，第二遍由曲尾自动切入，不是手动调用两次 `init`。
- `build/render.exe 123`：渲染一整遍默认旁路。
- `build/render.exe 12 160 4 75 1 0`：12 s，延迟 160 ms、总 4 声（原声+3 回声）、第一层 75%、detune 关。
- `build/render.exe 12 0 1 0 3 12`：12 s，仅三副本失谐，±12 cents。
- 后五参数逐个经 `asy_set_param`；如 `sounds=10`、`detune_cents=51` 会打印 `status=2` 并以退出码 3 结束，不会渲染。
- 每次渲染写 `build/out.txt`，再运行 `python tools/txt2wav.py build/out.txt <目标.wav>` 得 8 bit 无符号单声道 22 050 Hz WAV。`make previews` 已自动化三种组合。

## 3. 新增参数

所有参数都存为运行时的整数档位，API 使用 `int32_t` 以便相对调整。范围与默认值只在 `src/dsp/params.c` 的描述表中维护一次；`asy_param_desc_of()` 可供以后的终端帮助/用法提示读取。默认 `sounds=1` 表示两个效果都旁路，保留其他旋钮的合理初值，之后只需调大副本数即可开启。

| `asy_param_id` | 含义 | 合法范围（闭区间） | 默认 |
| --- | --- | --- | --- |
| `ASY_PARAM_DELAY_MS` | 回声间隔，ms；0 关闭 | 0..200 | 160 |
| `ASY_PARAM_DELAY_SOUNDS` | delay 总声音数，**包含原声** | 1..4 | 1 |
| `ASY_PARAM_DELAY_DECAY` | 第一层回声相对原声的幅度，%；0 关闭 | 0..75 | 50 |
| `ASY_PARAM_DETUNE_SOUNDS` | 每个发声轨的振荡器副本数，**包含基音** | 1..3 | 1 |
| `ASY_PARAM_DETUNE_CENTS` | 最外侧副本相对基频的单侧偏移，cents；0 关闭 | 0..50 | 12 |

因此一次请求里的 `sounds=10`（无论 delay 还是 detune）都会在入口被拒绝。`delay_ms=10000`、`delay_decay=100`、`detune_sounds=10`、`detune_cents=51` 同样被拒绝。

### 3.1 delay：有限、前馈、线性幅度的回声

设 `E = delay_sounds - 1` 为额外回声数（0..3），`D = round(delay_ms * 22050 / 1000)` 为间隔样本：

```text
out[n] = dry[n] + Σ(k=1..E) g_k * dry[n - k*D]
g_k    = (delay_decay/100) * (E - k + 1) / E        （Q15 定点，参数改变时算好）
```

- **无低通、无反馈、无混响**：每个回声都取自已保存的干声，不再送回延迟线。衰减只是整数线性幅度乘加。
- **逐层等差降低**，不是对 dB 或感知响度做曲线。例：`sounds=4, decay=75%` 时三层增益恰为 **75%、50%、25%**；`sounds=2, decay=50%` 只有一次 50% 回声；`decay=75%` 且三层同时叠加的最大湿和不超过原声的 1.5 倍。
- **有限次数**：最多原声 + 3 次回声，第四次延迟处已无副本，不会无限累积。最大设置仍经过原来的硬限幅（`clamp(dry+echo+128, 0, 255)`）。
- **布局与存储**：固定 `3 × 4410 × int16 = 26 460 B` 的环只存有符号干声；`D` 最大恰为 4410 样本。`10 ms → 221 样本`是四舍五入结果；`200 ms → 4410`。换算只在参数改变时运行，每样本最多 3 次查环、3 次整数乘加，无除法。
- **运行时语义**：改变 `delay_ms` 或 `delay_sounds`，或回声从关→开/开→关，逻辑清空历史；新样本先只有干声，D 个样本后才出现新回声。仅改变 `delay_decay` 且回声保持开启时不清历史，后续乘加立刻用新增益。关闭任一要素时 `asy_echo_process` 原样返回干声，不读写环。
- 清历史是 O(1) 的 `pos=fill=0` + 有效历史计数，不扫描/清空 26 KiB 数组；`asy_restart`/`asy_init` 同样不阻塞在 memset 上。

### 3.2 detune：有界的失谐齐奏

设 `D = detune_cents`，`L = detune_sounds`：

| `detune_sounds` | 各副本相对原音高的偏移 |
| --- | --- |
| 1 | 单振荡器，原样旁路 |
| 2 | `-D`, `+D` cents（最外侧总分离 2D） |
| 3 | `-D`, `0`, `+D` cents；中心副本保持原音高 |

- 单声道 PWM，**没有立体声/左右声像**；“分离”只指频率失谐。最外侧最多相差 100 cents（一个半音）。
- Q15 音分倍率表 `asy_detune_up[0..50]`、`asy_detune_down[0..50]` 由 `tools/mk_wavetable.py` 在本目录内生成；Q15 乘法拆高低半字、结果夹到相位步进上限。DSP 无浮点，不用原有 1/16 半音 Q13 表来凑 cents。
- 每个副本各自维护相位并调用原有振荡函数（同一音色波形）。音高包络/LFO 的公共调制叠加到各副本，保留失谐差；音量包络、音量 LFO 与基础音量每声部只算一次，**副本平均后**再乘音量（2 副本 1/2；3 副本 Q16 `21845/65536 ≈ 1/3`）。因此不是简单叠加让整体变响；三副本随机相位下听感可能比单副本轻，这是平均策略的直接结果。
- `detune_sounds=1` 或 `detune_cents=0` 不增加振荡器调用、不经过平均乘法，恢复原算式。
- **运行时语义**：两种 detune 参数在下一拉取样本对活跃声部生效；已有副本保留相位，新增副本从主副本当前相位启动，被移除的副本直接停用。不做平滑/渐变，所以运行中改参数可能有短暂的相位/平均幅度跳变（可能 clicked）；追求无爆音对比时可在改参数后重启/等下一音符。默认关闭时无影响。

## 4. 对外接口与边界

公共头文件是 [`src/asy.h`](src/asy.h)；全部外部符号统一 `asy_` 前缀，避免最终与未改的 decoder（`synth_*`/`g_sine`/`timbres_blob` 等）同时链接时重名。DSP 内部也不暴露声部数组。

```c
typedef enum {
    ASY_PARAM_DELAY_MS = 0, ASY_PARAM_DELAY_SOUNDS, ASY_PARAM_DELAY_DECAY,
    ASY_PARAM_DETUNE_SOUNDS, ASY_PARAM_DETUNE_CENTS, ASY_PARAM_COUNT
} asy_param_id;

const asy_param_desc *asy_param_desc_of(asy_param_id id);  // min/max/def/unit；未知 id → NULL
asy_status asy_set_param(asy_param_id id, int32_t value);    // 设单参
asy_status asy_get_param(asy_param_id id, int32_t *out);     // 查单参
asy_status asy_adjust_param(asy_param_id id, int32_t delta); // 单参相对调整
asy_status asy_params_reset(void);                           // 五参默认 + 清回声历史，不改位置

asy_status asy_init(void);        // 绑定内嵌资源、复位参数和全部运行时；默认 loop=1
asy_status asy_restart(void);     // 保留参数，只复位位置/声部/音序/回声/噪声
asy_status asy_set_loop(int32_t enabled); // 仅 0/1
uint8_t    asy_next_sample(void); // 纯拉取一个样本，不阻塞、不等待、不写 MMIO
```

查询辅助：`asy_error()`（资源细分码）、`asy_tracks()`、`asy_active_voices()`、`asy_length_samples()`、`asy_position_samples()`、`asy_passes()`、`asy_looping()`。

### 4.1 状态码与原子性

| 状态 | 触发 |
| --- | --- |
| `ASY_OK` | 成功；重复设置当前相同值也是 OK，且不重启回声/提升版本 |
| `ASY_ERR_PARAM` | 未知/负数/`COUNT` 参数 id；状态不变 |
| `ASY_ERR_RANGE` | 绝对值越界、调整 delta 导致越界或中间溢出、loop 不是 0/1；**拒绝且旧值不变**，不静默 clamp |
| `ASY_ERR_NULL` | `asy_get_param` 的输出指针为空 |
| `ASY_ERR_RESOURCE` | 内嵌 SCR1/TMB1 magic/version/长度/采样率/轨数/事件边界不符；`asy_error()` 返回细分码，输出中点静音 |
| `ASY_ERR_STATE` | 尚未 `asy_init` 就 `asy_restart` |

`asy_adjust_param` 先用描述的 min/max 检查 `delta` 再形成 `cur+delta`，不先计算可能溢出的加法；例如在 `delay_sounds=4` 上 `+INT32_MAX`、在 0 上 `-INT32_MIN` 都返回 `ASY_ERR_RANGE` 且保持原值。`get` 输出指针为空优先返回 NULL 错误。`asy_param_desc_of` 对负 id 和 `COUNT` 返回 NULL。

生命周期：建议顺序 `asy_init()` → 可选 `asy_set_param()`/`asy_adjust_param()` → `asy_next_sample()`。`asy_init()` 会把所有参数恢复默认，并复位位置/遍数、声部、音序器、回声、噪声种子；`asy_params_reset()` 仅恢复参数和清回声，不改变当前位置；`asy_restart()` 保留已设置的参数并清运行时状态。参数也可在播放中调整。本层单线程、无锁；以后音频进程应在两次拉样本之间调用控制函数，不能在中断里并发修改。

### 4.2 持续循环的精确语义

- 绑定资源计出 `len = max(t + dur_ms*22050/1000)` = **2 712 150**。`asy_next_sample()` 内部持有当前位置。`pos==len` 表示本遍已渲染完；下一次拉取若 `loop=1` 自动从 0 重排。
- 自动环绕时：声部、音序器游标复位；**保留有限回声历史**，所以上一遍末音的 1–3 层回声尾音可叠在下一遍开头，不会在循环点硬切；噪声 LFSR 连续推进不重置。`asy_passes()` 在第一次自动环绕时由 0 变 1。`asy_restart()` 才显式清回声和噪声并回位置 0。
- `loop=0` 且放满一遍后，后续拉取返回 `OUT_MID=128`，位置保持 `len`，不增 passes；重新设 `loop=1` 后下一次拉取切入下一遍。非循环模式没有额外拖尾渲染，回声尾音不单独 drain。
- 默认 host 两遍渲染：第一遍结束时 `pos==len, passes==0`；恰好 2 遍结束后 `pos==len, passes==1`。默认旁路且当前旋律为无噪声 triangle，两遍逐样本完全相同。带效果跨遍整体确定，单测在真实曲长边界外多拉 512 样本验证。

## 5. 最终 terminal/audio 进程如何接入（本轮只预留）

- **不要链接** `src/main_board.c`、`src/main_host.c` 或 `src/hal/*` 到最终终端；它们只是独立演示/渲染入口。未来音频进程只 `#include "asy.h"` 并链接 `src/dsp/*.c` 与所需资源。
- 音频进程选中 synth 后调用 `asy_init()`；在 `AUDIO_READY` 为 1 时调用一次 `asy_next_sample()`，写 `0x00500000` 并清 ready；在采样间隙轮询键盘/执行 `asy_set_param`/`asy_adjust_param`。这样不会像原 `main_board.c` 那样在 `asy_hal_publish()` 里永久阻塞，能保留 audio 进程自己的命令循环。`asy_next_sample()` 本身不含等待或 MMIO。
- 以后终端只需把 `audio synth set ...`/`audio synth adjust ...` 映射为枚举 + `int32_t`，错误码直接用于 Usage；范围由 `asy_param_desc_of` 提供。**本轮未改 `firmware/main.c`、`terminal.c`、MMIO 映射或音频 RTL。**
- 全部新符号带 `asy_` 前缀，含生成物 `asy_score_blob`、`asy_timbres_blob`、`asy_sine`、`asy_pitch_ratio`、`asy_detune_*`，可与 decoder 同链接而不重名。但两个引擎各自内嵌乐谱都会占用 128 KiB RAM；最终同镜像若内存紧张，应只保留一份源数据并让适配器共享/绑定，不能直接把两份自包含项目都塞进去。本轮 synth 单独 RAM 占用约 40 KiB，回声静态缓冲已包含。

## 6. 目录与独立复用

```text
synth/
├── README.md                 本文件
├── Makefile                  host 构建/渲染/测试（无 decoder 路径）
├── Makefile.board            RV32IM 镜像 + rvsim 周期验收
├── data/melody/0-triangle-pluck-main.mid   唯一 MIDI 副本（5842 B）
├── board/{startup.S,sections.ld,make_mem.py}  独立板端脚手架副本
├── tools/
│   ├── midi2score.py         副本：单轨 SCR1，符号改 asy_score_blob
│   ├── mk_timbres.py         副本：TMB1，符号改 asy_timbres_blob
│   ├── mk_wavetable.py       副本并扩展：asy_sine / asy_pitch_ratio / asy_detune_*
│   ├── txt2wav.py            副本：txt → 8-bit WAV
│   └── rvsim.c               副本：指令级周期模型（仅修编译告警，不改周期规则）
├── src/
│   ├── asy.h                 公共、无平台依赖的接口
│   ├── main_host.c / main_board.c   独立渲染/独立板端演示（不属最终 terminal）
│   ├── board_libc.c          RV32 裸机内存原语副本
│   ├── config/
│   │   ├── config.h          全局常量 + 效果上限/默认值/静态缓冲尺寸
│   │   ├── timbres.tmb/timbres.{c,h}   独立音色库副本/生成物
│   │   ├── track_timbres_melody.txt   唯一轨映射
│   │   ├── score_melody.{c,h}         唯一旋律 SCR1 生成物
│   │   └── active_score.h    指向该唯一旋律
│   ├── dsp/
│   │   ├── types.h, tables.h, env.*, lfo.*, osc.*, voice.*, sequencer.c
│   │   │                     原计算器的 asy_ 前缀独立副本；voice 适配置信副本
│   │   ├── params.{c,h}      参数范围/默认/派生增益、get/set/adjust
│   │   ├── echo.{c,h}        新增有限前馈回声
│   │   ├── synth.c           顶层拉取、循环、混音、集成效果
│   │   ├── wavetable.c, pitchtab.c, detunetab.c  生成表
│   │   └── ...
│   └── hal/                  ASY_HOST 的渲染适配；板端仅演示的 MMIO 薄封装
├── tests/test_asy.c          C 单测（参数/原子性/回声/失谐/真实循环边界）
├── tests/test_synth_tools.py 工具/唯一资源/独立路径检查
└── tests/check_render.py     两遍默认渲染与 WAV 逐字节检查
```

旧计算器中保留 reused 的部分：SCR1/TMB1 解析校验、事件游标与摊还 O(1) 启动、六种原有波形、AHDSR 直线包络、LFO、单轨单声部语义、混音右移和 8 位硬限幅、MMIO 时序概念。生成表由本目录副本生成，不在运行时读取外部文件。

为保持边界可控，复制后做了这些必要重命名/适配：所有外部符号 `asy_` 前缀；`voice` 从单相位扩展为最多三副本并在参数版本改变时才同步；`synth.c` 改成拉取式循环引擎；`osc.c` 增加噪声复位；生成工具只允许单旋律资源并生成 `asy_` 名称。**没有修改原 decoder 的算法或文件。**

## 7. 验证结果（本机实际运行）

| 检查 | 结果 |
| --- | --- |
| `mingw32-make verify` C 单测 | **15 942 项检查全部通过**；含范围/非法值/相对调整溢出、Q15 表、副本增删、回声脉冲/连续激励/最大环边界/更改延迟清历史、真实 2 712 150 样本循环与带效果跨遍 512 样本确定性 |
| `tests/test_synth_tools.py` | **100 项检查通过**：唯一 MIDI 哈希、原样副本、重建 SCR1 与 C 数组逐事件相等、单轨/721事件/123s/CRC、TMB1校验、运行源码无 decoder 路径 |
| `tests/check_render.py` | 默认两整遍 **5 424 300 样本 / 246.00 s**；范围 **98..156**，无满幅样本；第一遍与第二遍逐样本一致；WAV PCM 与 txt 逐字节一致 |
| 原 decoder 参考回归（临时副本） | 用**未修改的 decoder 源码与工具**在系统临时目录对同一支 MIDI 生成单轨参考，默认旁路前 **2 712 150 样本逐字节零差异**；参考多出的是原 host 自带的 441 样本收尾，不属于本引擎 |
| 独立 RV32IM 编译 | `riscv-none-elf-gcc 15.2.0`，`-march=rv32im -O2 -flto`，`-Wall -Wextra -Wshadow -Werror` 零警告，生成 program/data mem 成功 |

### 7.1 周期模型（`tools/rvsim.c`，不是上板示波器实测）

每模型样本预算 2268 周期（50 MHz / 22 050 Hz）。仿真连续运行 2 712 151 个样本，覆盖完整一遍并跨一次循环；样本 0 含 init 不算稳态统计。四个 `ASY_BENCH` 配置：

| 固件效果配置 | 实测最坏模型样本（周期） | 估算平均（周期/样本） | 超过 2268 的样本 |
| --- | ---: | ---: | ---: |
| 默认关闭（旁路） | **540** | 217.2 | 0 |
| ASY_BENCH=1：回声上界 200ms/4 sounds/75% | **632** | 310.3 | 0 |
| ASY_BENCH=2：detune 上界 3 copies/±50c | **702** | 267.4 | 0 |
| ASY_BENCH=3：两效果同时上界 | **798** | 363.6 | 0 |

这是暂态 + 协程的真实整曲范围，最大组合也只有预算约 35%；原模型保守计分支/除法周期。**实际 FPGA 上板、Vivado 全布线时序及接入 terminal 后的含键盘调度不在本轮验收内**，不能把模型数据当成硬件测量。

### 7.2 资源占用（默认独立 RV32IM ELF）

| section | 字节 | 说明 |
| --- | ---: | --- |
| `.text` | 4 492 | 独立演示入口 + DSP/HAL |
| `.rodata` | 13 052 | 单旋律 SCR1 11 576 B、TMB1 452 B、波形/音高/detune 表 |
| `.data` | 4 | 极小运行初值 |
| `.bss` | 27 792 | 其中 echo 环 26 460 B，其余声部/参数/游标/host 无关状态 |
| RAM 合计（rodata+data+bss） | **40 848** | 远小于 sections.ld 的 128 KiB（还含 1 KiB 栈余量断言） |

默认 `sounds=1` 不省掉 echo 静态缓冲（固定上限保证无动态分配、最坏路径确定），但旁路时不读写该环。源码仅整数；DSP 没有 `float`/`double`/`malloc`。

## 8. 已知边界与不做项

- 回声不是反馈延迟/混响，不加低通、混响扩散或立体声声像；`delay_decay` 是有限副本的线性增益，而非持续衰减时间（没有 `decay_ms` 参数）。
- delay 一次最多额外三次回声；detune 每轨最多三个副本。提高上限会线性增加 RAM/周期，当前边界由单测与 2268 预算共同约束，10 等越界值明确拒绝。
- 改 detune 对活跃声部即时生效但无平滑，可能产生瞬态；改 delay 的结构参数会丢回声历史但干声不断。极大 echo/detune 组合仍可能出现 8-bit 硬限幅（与旧输出约束一致），单测确认永不越出 0..255。
- 目前仅做了独立 host/板端演示与周期模型，**还没有**用户键盘驱动的 terminal `audio` 进程、子命令分发、在实际 Nexys A7 上烧录/试听。公共接口、符号隔离、无阻塞拉取方式和资源/周期数据已按最终接入需要预留。
- `build/` 内程序可由源码重建；`data/` 只有唯一必需的旋律 MIDI；没有复制 decoder 的多 MIDI 导出数组或另一首多轨乐谱。
