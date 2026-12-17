/* =============================================================================
 * src/dsp/voice.h —— 单声部（synth 独立副本，新增可按需同步的失谐副本）
 *
 * 每轨一个发声槽。原始相量/包络/LFO 路径保留；detune 真正启用时每槽最多
 * 同时维护 3 个相位，副本步进只在 note-start 或参数版本变化时重算。
 * ========================================================================== */
#ifndef ASY_DSP_VOICE_H
#define ASY_DSP_VOICE_H

#include "types.h"
#include "env.h"
#include "lfo.h"

typedef struct {
    u8  active;
    u8  note;
    u8  vel;
    u8  timbre;
    u8  copies;                       /* 当前实际振荡器副本数 1..3 */
    u32 phase[ASY_DETUNE_MAX_SOUNDS]; /* 各副本 32 位相位，满量程 = 一周期 */
    u32 inc[ASY_DETUNE_MAX_SOUNDS];   /* 各副本失谐后的基础步进 */
    u32 base_inc;                     /* 事件原始未失谐步进，供参数改变时重算 */
    u32 end;                          /* 绝对释放样本号 */
    u32 detune_epoch;                 /* 上次同步时的参数版本 */
    AsyEnv venv, penv;
    AsyLfo lv, lp;
} AsyVoice;

void asy_voice_reset(AsyVoice *v);
void asy_voice_start(AsyVoice *v, const u8 *ev); /* ev 为 16 B SCR1 事件 */
i32  asy_voice_render(AsyVoice *v, u32 now);      /* 返回 ±126 量级贡献 */

#endif /* ASY_DSP_VOICE_H */
