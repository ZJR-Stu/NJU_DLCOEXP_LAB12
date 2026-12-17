# 阶段 2 交付：轨道/乐谱与音色资源格式设计

> 对应 `docs/design.md` §6 阶段 2：完成轨道/乐谱格式的设计并说明原因。
> 本文是**冻结稿**：阶段 3 的 Python 工具与阶段 4 的 C 解析器都必须严格按此布局实现。
> 每个决策都给出"备选方案 → 为什么淘汰"的理由，便于你逐条质疑。

## 0. 一句话

乐谱 = **"何时（采样点）、哪个音（预计算的相位步进）、多长（ms）、多响（vel）、用哪条音色（索引）"** 的定长 16 B 记录数组；
音色 = **24 B 定长记录**，全部 8 位；时间量在工具侧一次性换算成采样点/毫秒，DSP 每样本只剩加法与比较。

## 1. 从你的素材反推出的硬需求

我对 `data/midi/0-lead-main.mid`、`1-lead-delay.mid` 做了结构分析（工具即阶段 3 的雏形）：

| 事实 | 对格式的影响 |
| --- | --- |
| format 1，2 轨：track0 只有 meta、track1 全是音符 | 必须能容忍"纯 meta 轨"，不能按轨数盲目建槽 |
| PPQ 96，单一 tempo 454 545 µs/四分音符 = 132 BPM，4/4 | 必须支持 tempo map（哪怕只有一段），换算不能写死 |
| 684 个 note-on/off **全部配对**，`重叠音符 = 0` | **每轨单声部**成立 → 一轨一槽，不需要复音分配器 |
| 90 处 `gap = 0`（前一音的 off 正好是后一音的 on） | 必须能表达"连奏"，即 dur 与下一个 onset 紧贴；不能用"off 事件"表达 |
| 力度恒为 100，单通道 0 | vel 保留 8 位（便宜），通道号只用于剔除鼓轨 |
| 音长 16..96 tick = 75..454 ms；曲长 138 s | dur 用 u16 毫秒足够（65 s 上限） |
| 两文件 684/684 音符在平移 72 tick 后**逐字段相同**（音长/音高/vel 全等）；差异仅是起始点偏移 72 tick = 340.9 ms，用于模拟 delay | **两个文件 = 两条轨**，各轨时间原点都取自己的 tick 0，**不做对齐补偿** → delay 被原样保留 |

> **术语澄清（这是 MIDI 的概念，不是我们的格式）**
>
> MIDI 文件由若干 `MTrk` 块组成，每个块是一条"轨"，内容是 `(Δtick, 事件)` 序列。事件只有两类：
> 1. **通道事件**：0x90 note-on / 0x80 note-off / 0xB0 控制器 / 0xC0 音色切换……这些才真正发声；
> 2. **meta 事件**：以 `0xFF` 开头、**不发声**的元信息——`0x51` 速度、`0x58` 拍号、`0x03` 轨名、`0x2F` 结束标记。
>
> format 1 的标准做法是把速度/拍号这些"全曲共享的元信息"单独放进 0 号轨，这条轨通常叫 conductor track（指挥轨），我文中简写成"meta 轨"。
>
> 以你的 `1-lead-delay.mid` 为例：0 号轨只有 3 个事件（`SetTempo 132.0 BPM`、`TimeSignature 4/4`、`EndOfTrack`），**一个音符都没有**；1 号轨才是 684 个音符。
>
> 所以 `SCR1` 里**没有**"meta 轨"这个概念：0 号轨只贡献 tempo/拍号，用于 tick → 采样点的换算，**不占 `VOICES`、不生成轨道**。§8 里"纯 meta 轨"一句只是在要求工具遇到这种不含音符的 MIDI 轨时，不能按 MIDI 轨数盲目建槽。

## 2. 三层结构

```
资源容器（I4 头）  →  乐谱 SCR1：轨道表 + 每轨事件数组
                  →  音色库 TMB1：定长 24 B 记录数组
全局配置 config.h →  编译期常量（VOICES / FS / 输出中点），不是资源
```
理由：容器头让"上电校验一次"（I4）和"资源与代码同链接"同时成立；把乐谱/音色拆成两个资源是 I6 的直接要求（音色库独立、多轨共用）；配置是编译期常量，为它造资源只会增加一次解析开销。

## 3. 容器头（16 B，小端，4 B 对齐）

| 偏移 | 类型 | 字段 | 值 |
| --- | --- | --- | --- |
| 0 | u32 | `magic` | `'SCR1'` = `0x31524353`（乐谱）/ `'TMB1'` = `0x31424D54`（音色） |
| 4 | u16 | `version` | 1 |
| 6 | u16 | `flags` | 0（保留） |
| 8 | u32 | `len` | payload 字节数，必须是 4 的倍数 |
| 12 | u32 | `crc32` | `zlib.crc32(payload) & 0xFFFFFFFF` |

- **本轮不上电校验**（你的答复）；工具生成时把 CRC 写进头里并打印，C 端提供 `score_verify()` 但不放进启动路径。
- `len` 与 `crc32` 现在就写满，是为了板端接上时零改动 —— 这是 I4 的"格式统一"，不是"必须现在跑校验"。

## 4. 乐谱资源 `SCR1`

### 4.1 payload 布局

```
偏移 0   u8   n_tracks        1..VOICES
偏移 1   u8   flags           保留 0
偏移 2   u16  rsv             0
偏移 4   u32  fs              = 22050（工具写入；DSP 侧可与 FS 比对自检）
偏移 8   u32  n_events_total  便于工具/断言用
偏移 12  u32  rsv             0
偏移 16  轨道表：n_tracks × 8 B
              u16 n_events
              u16 rsv
              u32 ev_off     ← payload 内偏移，指向该轨事件数组，4 B 对齐
偏移 16+8n  事件区：各轨事件数组首尾相连，每事件 16 B
```

### 4.2 事件记录（16 B = 4 字）

| 偏移 | 类型 | 字段 | 语义 |
| --- | --- | --- | --- |
| 0 | u32 | `t` | onset，**采样点**，相对全曲 tick 0 |
| 4 | u32 | `phase_inc` | 相位步进/样本（相位满量程 = 2³² = 一个周期），工具按音高预计算 |
| 8 | u16 | `dur_ms` | 音长，毫秒，0..65535（饱和） |
| 10 | u8 | `note` | MIDI 音符号 0..127（音高包络的基准，也便于调试） |
| 11 | u8 | `vel` | 1..127 |
| 12 | u8 | `timbre` | 音色库索引（**本轮占位填 0**，你后续手改） |
| 13 | u8 | `flags` | 保留 0 |
| 14 | u16 | `rsv` | 0 |

字段落在字边界上（w0=t, w1=phase_inc, w2=dur|note|vel, w3=timbre|flags|rsv），RV32I 可整字取，不需要跨字拼接。

### 4.3 语义

- **时间原点统一为 tick 0**：每个 MIDI 文件各自从 tick 0 映射到采样点，不做对齐补偿。于是 0 号与 1 号 lead 之间 72 tick（340 ms）的延迟天然保留 —— 这正是两条轨应当听起来的样子。需要额外微调时用工具参数 `--offset-ms`。
- **一个 MIDI 文件 → 一条轨**：该文件内所有非鼓音符轨合并、按 onset 稳定排序。鼓通道（ch 9）整条丢弃并告警。
- **每轨单声部，重叠即抢占**：若某轨新事件到来时该槽仍有余音，直接抢占（重触发）。素材本身零重叠，所以这只是一条防御规则。
- **事件必须按 `t` 升序**，工具保证。同 `t` 多事件允许（三全音等），按数组顺序触发。
- **`dur_ms` 与连奏**：`gap = 0` 的情形由"前一音 `t + dur_ms` == 后一音 `t`"精确表达；DSP 侧用"比释放时刻"判定，不需要 off 事件。

### 4.4 为什么这样

| 决策 | 备选 | 理由 |
| --- | --- | --- |
| 存**采样点**而非 tick/BPM | 存 tick + tempo map，DSP 每样本累加 tick | tick 方案要在每样本判 tempo 段、做 tick→样本换算（乘+移位），并且变速时引入分支；存采样点后音序器是纯比较。BPM 从 DSP 路径彻底消失，符合"高性能最高原则" |
| 存 `phase_inc` 预计算值 | 存音符号，DSP 现场算 f = 440·2^((n−69)/12) | 现场算 2^x 需要指数近似表或多项式，且每音符一次也要几百周期；预计算后 DSP 只需 u32 加法。`note` 仍保留（1 B）供音高包络基准与调试 |
| 定长 16 B 而非变长 | 变长/差分编码节省 ~30% 空间 | 定长 = 一次索引乘加寻址，无解码分支；11 轨 × 每轨几百事件对 607 KB BRAM / 128 MB DDR 都无压力。变长会让每样本多一层分支，违背性能优先 |
| 事件数组按轨分离（SoA-ish） | 所有事件交错（AoS） | 每样本每轨只推进自己的游标；按轨分离后热数据紧凑、且静音轨可整体跳过 |
| 磁盘上存 ms 音长 | 存采样点 u32 | u16 毫秒省 2 B，1 ms 量化在 4 ms 包络分辨率面前无意义 |
| 每轨单声部 | 复音分配器 | 素材 684 音符零重叠；复音需要"找空闲槽"分支，与 §5"充分利用使能端"背道而驰。需要复音时用 VOICES 内多条轨即可 |

## 5. 音色资源 `TMB1`

### 5.1 payload

```
偏移 0  u8  n_timbres     1..255
偏移 1  u8  rsv
偏移 2  u16 rsv
偏移 4  记录区：n_timbres × 24 B
```

### 5.2 记录（24 B = 6 字）

| 偏移 | 类型 | 字段 | 单位/含义 |
| --- | --- | --- | --- |
| 0 | u8 | `vol` | 0..255 基础音量 |
| 1 | u8 | `osc_idx` | 固定集合：0=静音 1=正弦 2=方波 3=三角波 4=偏方波 5=噪声 6=锯齿（见 §10） |
| 2 | i8 | `osc_k1` | 保留 0（固定集合不需要多项式系数） |
| 3 | i8 | `osc_k2` | 保留 0 |
| 4 | u8 | `osc_shift` | 保留 0 |
| 5 | u8 | `venv_en` | 音量 AHDSR 使能 |
| 6 | u8 | `venv_a` | attack，**4 ms/级** |
| 7 | u8 | `venv_d` | decay，4 ms/级 |
| 8 | u8 | `venv_s` | sustain 电平 0..255 |
| 9 | u8 | `venv_h` | hold，4 ms/级 |
| 10 | u8 | `venv_r` | release，4 ms/级 |
| 11 | u8 | `penv_en` | 音高 AHDSR 使能 |
| 12 | i8 | `penv_depth` | 音高包络量，**1/16 半音**（−8..+8 半音） |
| 13 | u8 | `penv_a` | 4 ms/级 |
| 14 | u8 | `penv_d` | 4 ms/级 |
| 15 | u8 | `penv_s` | 电平 0..255 |
| 16 | u8 | `penv_h` | 4 ms/级 |
| 17 | u8 | `penv_r` | 4 ms/级 |
| 18 | u8 | `vlfo_en` | 音量 LFO 使能 |
| 19 | i8 | `vlfo_amt` | 深度，1/128 满量程（≈ ±1.0） |
| 20 | u8 | `vlfo_period` | 周期，**16 ms/级**（0..4080 ms） |
| 21 | u8 | `plfo_en` | 音高 LFO 使能 |
| 22 | i8 | `plfo_amt` | 深度，1/16 半音 |
| 23 | u8 | `plfo_period` | 周期，16 ms/级 |

### 5.3 振荡函数与调制

- **主振荡器（固定集合，§10 详述）**：`x = phase >> 24`（8 位相位，正是"接收 8 位相位"），
  `osc_idx` 决定波形：0 静音（声部整体短路）、1 正弦（与 LFO 共用正弦表）、2 方波（1/8 周期二次平滑）、
  3 三角波（允许跳变）、4 偏方波（占空比 1/3，同样平滑）、5 噪声（LFSR）、6 锯齿（线性上升 + 跳变处平滑）。
  全部是直连分支，无函数指针、无间接调用。
- **音高调制比例表（唯一例外声明）**：`1/16 半音` 的调制量无法用线性运算得到，需要 `2^(k/192)`。
  我在 DSP 内放一张 **256 × u16（512 B）Q16 比例表**，下标 `k ∈ [−128,127]`。
  这不违反 I5：I5 禁止的是**波形**波表（用查表代替音色合成），而 LFO 正弦表文档 §2.2 已明确许可；音高比例表同理只做定点换算。
  每样本的调制乘法用"高低半字拆分"两次 `mul` 实现，避免 u64：`(inc·r)>>16 = (inc>>16)·r + (((inc & 0xFFFF)·r) >> 16)`。
- **ENV 时间单位 4 ms**：8 位 → 0..1020 ms。包络步进是"每样本增量"，单位不影响周期数，所以按**可覆盖范围**选：1 ms（255 ms 上限）装不下 454 ms 的音，10 ms（2.55 s）又太粗。文档说"周期数差不多时优先时间(ms)"，正是此情形。
- **LFO 周期单位 16 ms**：8 位 → 0..4080 ms，即 0.245..62 Hz，覆盖震音/颤音常规区间；同样按范围选。
- **为什么音高量用 1/16 半音而不用分数比**：I3 规定移调必须 8 位。若存"比例"就得 Q8 定点（0.5..2.0 只需 4 位精度太差），存"半音偏移"则 8 位可给 1/16 半音精度 ±8 半音，是最合理的 8 位编码。

## 6. 位宽审计（对照 I3）

| 量 | 位宽 | 是否合规 |
| --- | --- | --- |
| 音色全部字段（vol/osc/env/lfo） | 8 | ✅ 参数 |
| `dur_ms`、t | 16 / 32 | ✅ 时间轴 |
| `phase_inc`、相位累加器 | 32 | ✅ 相位 |
| 事件索引、偏移 | 16 / 32 | ✅ 索引 |
| `note`、`vel`、`timbre`、`flags` | 8 / 8 / 8 / 8 | ✅ |

## 7. 生成物与 C 接口

### 7.1 生成物

```
src/config/score_<name>.c   /* uint32_t 字数组，4 B 对齐，内含容器头 */
src/config/score_<name>.h   /* N_TRACKS / N_EVENTS / FS / 数组声明 */
src/config/active_score.h   /* 工具写出，一行 #include 选中当前曲目 */
src/config/timbres.c/.h     /* 同上，magic 'TMB1' */
src/config/config.h         /* 手写：VOICES / FS / 振荡器旋钮 */
src/dsp/wavetable.c         /* 生成物：256 B 正弦表，正弦波与 LFO 共用（§10.3） */
```

`score_<name>.h` 形态：
```c
#define SCORE_SONG_N_TRACKS   2u
#define SCORE_SONG_N_EVENTS   1368u
#define SCORE_SONG_FS         22050u
#define SCORE_SONG_BLOB_WORDS 2204u
extern const uint32_t score_song_blob[SCORE_SONG_BLOB_WORDS];
```
用 `uint32_t[]` 而不是 `uint8_t[]` 或 packed struct：保证基址 4 B 对齐（I4），且不依赖编译器 packed 属性（可移植性）。所有记录偏移都是 4 的倍数，因此 `(const uint32_t*)` / 字段字节访问都不会产生非对齐访问。

### 7.2 视图结构（DSP 侧唯一入口）

```c
typedef struct {
    uint32_t fs;          /* 自检用 */
    uint8_t  n_tracks;
    const uint8_t *payload; /* 容器头之后 */
} ScoreView;

static inline void score_events(const ScoreView *v, uint8_t tr,
                                 const uint8_t **ev, uint16_t *n);
```
`score_load()` 做一次边界检查（不 UB）后把 `payload` 指针填好；之后每样本只读轨游标。

### 7.3 音序器读取骨架（摊还 O(1)）

```c
static inline void seq_tick(TrackCursor *c, uint32_t now)
{
    while (c->i < c->n) {
        const uint8_t *e = c->ev + (c->i << 4);         /* ×16 */
        uint32_t t0 = load_u32(e);
        if (t0 > now) break;                            /* 未到点，停 */
        voice_start(c->slot, e);                         /* 抢占并启动 */
        c->i++;
    }
}
```
每样本每轨 = 一次 `load_u32` + 一次比较，未激活轨连循环都不进（`i == n` 即返回）。

## 8. 边界与错误处理（工具侧，全部 fail-fast）

| 情形 | 处理 |
| --- | --- |
| 轨数 > `VOICES` | 报错退出（避免静默丢轨） |
| 单轨事件数 > 65535 | 报错退出 |
| `dur_ms` > 65535 | 饱和并告警（138 s 素材里最长 454 ms） |
| note-on 无配对 off | 持续到该轨下一次 onset 或曲尾，并告警 |
| 鼓通道 9 | 丢弃并告警 |
| 音符数 0 | 生成空轨（n_events = 0），不报错 |
| tempo map 多段 | 分段积分换算为采样点，全支持 |

## 9. 阶段 3 的 CLI 约定（现在定，免得返工）

```bash
python tools/midi2score.py --song song --out src/config \
    data/midi/0-lead-main.mid data/midi/1-lead-delay.mid
# → src/config/score_song.{c,h} + active_score.h
# 轨道顺序 = 命令行顺序，timbre 一律占位 0

python tools/mk_timbres.py src/config/timbres.tmb --out src/config
# → src/config/timbres.{c,h}，从可读文本表生成 24 B 记录 + CRC
# osc 字段写名字（sine/square/triangle/pulse/noise），映射见 §10.0

python tools/mk_wavetable.py --out src/dsp
# → src/dsp/wavetable.c，256 B 正弦表，与 LFO 共用（§10.3）
```

## 10. 振荡函数：DSP 内写死的 6 种，形状在 `config.h` 可调

> 你的决定：函数由我实现并写死，你只在配置文件里调。本节就是"你要改哪里"的地图。
> 方案变动记录：原"分段多项式 + 函数指针表"作废（`osc_registry.h` 不再需要），改为固定集合。

### 10.0 集合

| `osc_idx` | 名称 | 定义 | 每样本成本（估） |
| --- | --- | --- | --- |
| 0 | 静音 | 恒 128 | 0（声部整体短路） |
| 1 | sine | 查 256 B 正弦表（与 LFO 共用） | ~4（1 次字节加载） |
| 2 | square | 跳变处 1/8 周期二次平滑 | ~20（2 次乘 + 4 比较） |
| 3 | triangle | 线性折返，**允许跳变** | ~5 |
| 4 | pulse | 占空比 **1/3** 的方波，同样平滑 | ~20 |
| 5 | noise | 16 位 LFSR（xorshift） | ~8 |
| 6 | saw | 线性上升到 255，跳变处用与 square 相同的两段对称二次函数回落 | ~15 |

无锯齿波（按你的要求）。

### 10.1 平滑函数（方波 / 偏方波共用）

"跳变在 1/8 周期内用两段对称的二次函数拼接"，即下面这个 `osc_ease`：`t < 128` 走上升抛物线，`t >= 128` 走它的镜像。

```c
/* t ∈ [0,255] → [0,255]；两段对称抛物线，中点导数相同 → C¹ 连续、无台阶 */
static inline u8 osc_ease(u8 t)
{
    if (t < 128) { u16 v = (u16)t * t;            return (u8)(v >> 7); }        /* 0 → 128 */
    u16 m = (u16)(255 - t); u16 v = m * m;        return (u8)(255 - (v >> 7)); /* 128 → 255 */
}
```

### 10.2 各波形（`x = phase >> 24`，x ∈ [0,255]）

```c
/* 1 正弦：与 LFO 共用同一张表（你授权的 I5 例外） */
y = g_sine[x];

/* 2 方波：高 [0,128)，低 [128,256)；边沿宽 W = 256 >> OSC_SQ_EDGE_SHIFT = 32 = 1/8 周期 */
if      (x < W)            y = osc_ease((u8)(x << OSC_SQ_EDGE_SHIFT));
else if (x < 128)          y = 255;
else if (x < 128 + W)      y = 255 - osc_ease((u8)((x - 128) << OSC_SQ_EDGE_SHIFT));
else                       y = 0;

/* 3 三角波：线性上升/下降，峰值处允许跳变（不做平滑） */
y = (x < 128) ? (u8)(x << 1) : (u8)((255 - x) << 1);

/* 4 偏方波：高 [0,B)，B = (256*OSC_PULSE_DUTY_NUM)/OSC_PULSE_DUTY_DEN = 85（1/3 占空比） */
if      (x < W)            y = osc_ease((u8)(x << OSC_SQ_EDGE_SHIFT));
else if (x < B)            y = 255;
else if (x < B + W)        y = 255 - osc_ease((u8)((x - B) << OSC_SQ_EDGE_SHIFT));
else                       y = 0;

/* 5 噪声：xorshift16，种子 OSC_NOISE_SEED，全局一份状态 */
g_lfsr ^= (u16)(g_lfsr << 7); g_lfsr ^= (u16)(g_lfsr >> 9); g_lfsr ^= (u16)(g_lfsr << 8);
y = (u8)(g_lfsr >> 8);

/* 6 锯齿：SW = 256 >> OSC_SAW_EDGE_SHIFT（默认 1/8 = 32），SE = 256 - SW */
if (x < SE) y = (u8)(((u32)x * RECIP) >> 8);                    /* 0 → 255 线性 */
else        y = 255 - osc_ease((u8)((((u32)(x - SE) * ERECIP) >> 8)));  /* 255 → 0 */
/* RECIP 把 0..SE-1 映射到 0..255；ERECIP 把 0..SW-1 映射到 0..255，
   保证边沿末相恰好撞 255（否则 1/16 时回不到 0，周期起点留 LSB 台阶）。
   两者都是编译期常数，无运行时除法。 */
```

左移均在 `u8` 安全范围（`x < W ≤ 32` → `x << SHIFT` 最大 248），偏移量不会被截断。

### 10.3 正弦表

- 单一来源：`src/dsp/wavetable.c`（**生成物**，256 × u8，值为 `round(127.5 + 127.5·sin(2πx/256))`）。
- 与 LFO 共用：LFO 不再自带表，直接读 `g_sine[]`，净增仅 256 B 而不是两份。
- 生成：`python tools/mk_wavetable.py`；要改表值请改**生成脚本**或直接改本文件（它是纯常量数组，无逻辑）。

### 10.4 `config.h` 里可调的旋钮（全部带注释指向源码）

```c
/* ===== 振荡器形状（数学在 src/dsp/osc.c，这里只放旋钮） ===== */
#define OSC_SQ_EDGE_SHIFT   3        /* 方波/偏方波边沿宽度 = 256 >> 3 = 32 = 1/8 周期 */
#define OSC_SAW_EDGE_SHIFT  3        /* 锯齿单独可调：1/8（默认，17 LSB）；1/16 → 35 LSB 台阶 */
#define OSC_PULSE_DUTY_NUM  1        /* 偏方波占空比 = NUM/DEN，默认 1/3 */
#define OSC_PULSE_DUTY_DEN  3
#define OSC_NOISE_SEED      0xACE1u  /* 噪声种子；固定不变 → 满足 I9 确定性 */
```

> 想改波形**数学** → `src/dsp/osc.c`；想改正弦**表值** → `tools/mk_wavetable.py`。
> `config.h` 只放旋钮、不放公式，避免头文件里出现"能读不能编"的伪代码。

### 10.5 约束与兜底

- 全整数、无浮点、无 malloc；三角波与噪声不用表；正弦表是你授权的 I5 例外（与 LFO 共用）。
- 噪声虽叫"随机算法"，实为**确定性 LFSR**：同一输入两次渲染逐字节一致，I9 不破。所有噪声声部共享一份状态，结果与声部顺位绑定但可复现。
- `osc_idx > 5`：工具侧报错；DSP 侧 `default` 返回 128（静音）兜底，不产生 UB。
- 音量包络/LFO 的调制再乘到 `y` 上，见 §5.3。





