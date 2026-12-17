/* =============================================================================
 * src/dsp/voice.h —— 单声部：相位累加 + 振荡 + 包络 + LFO + 幅度
 * 固定 VOICES 个槽，槽号 == 轨号（每轨单声部，重叠即抢占）。
 * ========================================================================== */
#ifndef DSP_VOICE_H
#define DSP_VOICE_H

#include "types.h"
#include "env.h"
#include "lfo.h"

typedef struct {
    u8  active;
    u8  note;          /* MIDI 音符号，调试用                         */
    u8  vel;           /* 1..127                                     */
    u8  timbre;        /* 音色库索引                                  */
    u32 phase;         /* 32 位相位累加器（满量程 = 一个周期）        */
    u32 phase_inc;     /* 基础相位步进（工具预计算）                  */
    u32 end;           /* 绝对释放样本号                              */
    Env venv, penv;    /* 音量 / 音高包络                             */
    Lfo lv, lp;        /* 音量 / 音高 LFO                             */
} Voice;

void voice_reset(Voice *v);
void voice_start(Voice *v, const u8 *ev);      /* ev 为 16 B 事件记录 */
i32  voice_render(Voice *v, u32 now);          /* 返回 ±126 量级的贡献 */

#endif /* DSP_VOICE_H */
