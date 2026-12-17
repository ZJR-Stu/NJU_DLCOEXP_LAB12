/* =============================================================================
 * src/config/config.h —— synth 独立项目的编译期配置（任何生成器都不覆盖）
 *
 * 目标仍是 lab12：22 050 Hz、8 位无符号 PWM、128 为静音中点、全整数 DSP。
 * 当前 SoC 为 50 MHz，每样本预算 50 000 000 / 22 050 = 2267.6 → 2268 周期。
 * ========================================================================== */
#ifndef ASY_CONFIG_H
#define ASY_CONFIG_H

#define FS                  22050u
#define CYCLES_PER_SAMPLE   2268u
#define PWM_CARRIER         256u

#define VOICES              11u

#define OUT_MID             128
#define OUT_MAX             255
#define OUT_CLAMP(v)        ((v) < 0 ? 0 : ((v) > OUT_MAX ? OUT_MAX : (v)))

/* 振荡器形状旋钮：与原解码器音色定义保持一致。 */
#define OSC_SQ_EDGE_SHIFT   4
#define OSC_SAW_EDGE_SHIFT  4
#define OSC_PULSE_DUTY_NUM  1
#define OSC_PULSE_DUTY_DEN  3
#define OSC_NOISE_SEED      0xACE1u
#define OSC_SINE_TABLE_SIZE 256

#define ENV_UNIT_MS         4
#define LFO_UNIT_MS         16
#define MIX_SHIFT           1

/* ----------------------------- delay（回声）参数 ---------------------------
 * delay_ms       : 0..ASY_DELAY_MAX_MS，整数毫秒；0 = 原声旁路
 * delay_sounds   : 1..ASY_DELAY_MAX_SOUNDS，总声音数（原声 + 有限回声）
 * delay_decay_pct: 0..ASY_DELAY_MAX_DECAY，第一层回声幅度百分比；0 = 旁路
 *
 * 最大 3 个额外回声。环形线只保存干声（int16），长度 3*4410 = 13230 样本，
 * 即 26460 B 静态 BSS，无动态分配。每个回声只是干声的线性增益，不滤波、
 * 不反馈；所以次数有限，幅度严格等差递减，不会无限累积。 */
#define ASY_DELAY_MAX_MS         200u
#define ASY_DELAY_MAX_SOUNDS     4u
#define ASY_DELAY_MAX_ECHOES     (ASY_DELAY_MAX_SOUNDS - 1u)
#define ASY_DELAY_MAX_DECAY      75u
#define ASY_DELAY_MAX_SAMPLES    ((ASY_DELAY_MAX_MS * FS + 500u) / 1000u)
#define ASY_DELAY_RING_SAMPLES   (ASY_DELAY_MAX_ECHOES * ASY_DELAY_MAX_SAMPLES)

/* ------------------------- detune（失谐齐奏）参数 --------------------------
 * detune_sounds : 1..ASY_DETUNE_MAX_SOUNDS，每个发声轨的振荡器副本数
 * detune_cents  : 0..ASY_DETUNE_MAX_CENTS，最外侧副本相对基频的单侧偏移
 *
 * 2 个副本 → -D / +D；3 个副本 → -D / 0 / +D。单声道输出，不做声像扩散，
 * 各副本平均后进入音量包络，因此不是简单把整体变响。 */
#define ASY_DETUNE_MAX_SOUNDS     3u
#define ASY_DETUNE_MAX_CENTS      50u

/* 默认值：两个效果都关闭（sounds=1），但相关旋钮已经取音乐上合理的初值；
 * 后续命令层只需把 sounds / cents 调大即可启用。默认渲染逐字节等于旧算法。 */
#define ASY_DEFAULT_DELAY_MS       160u
#define ASY_DEFAULT_DELAY_SOUNDS   1u
#define ASY_DEFAULT_DELAY_DECAY    50u
#define ASY_DEFAULT_DETUNE_SOUNDS  1u
#define ASY_DEFAULT_DETUNE_CENTS   12u

/* host 渲染缓冲，仅 HOST 使用；板端不分配该数组。246 s（两遍）可容纳。 */
#define MAX_SECONDS         300u
#define MAX_SAMPLES         (FS * MAX_SECONDS)

typedef char asy_config_fs_positive[(FS > 0u) ? 1 : -1];
typedef char asy_config_voices_positive[(VOICES > 0u && VOICES <= 255u) ? 1 : -1];
typedef char asy_config_echo_limit[(ASY_DELAY_MAX_SOUNDS >= 1u &&
                                    ASY_DELAY_MAX_ECHOES == 3u) ? 1 : -1];
typedef char asy_config_ring_positive[(ASY_DELAY_RING_SAMPLES > 0u) ? 1 : -1];

#endif /* ASY_CONFIG_H */
