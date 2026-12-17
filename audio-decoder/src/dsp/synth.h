/* =============================================================================
 * src/dsp/synth.h —— 顶层入口（I8：host 与板端共用这一份）
 * ========================================================================== */
#ifndef DSP_SYNTH_H
#define DSP_SYNTH_H

#include "types.h"

void synth_init(void);            /* 解析资源 + 复位全部状态，可重复调用 */
u8   synth_error(void);           /* 0 = OK；非 0 = 资源校验失败         */
u8   synth_tracks(void);          /* 当前曲目的轨数                      */
u8   synth_active_voices(void);   /* 正在发声的声部数（调试/统计）       */
u32  synth_length_samples(void);  /* 全曲长度（样本）= 最后一个事件的结束点 */

u8   synth_sample(u32 n);         /* 渲染第 n 个样本（调用必须按 n 递增） */

#endif /* DSP_SYNTH_H */
