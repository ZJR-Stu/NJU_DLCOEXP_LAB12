/* =============================================================================
 * src/dsp/lfo.h —— 正弦 LFO（与正弦振荡器共用同一张 256 B 表）
 * period 单位 LFO_UNIT_MS(16 ms)，8 位 → 0..4080 ms。
 * ========================================================================== */
#ifndef DSP_LFO_H
#define DSP_LFO_H

#include "types.h"

typedef struct {
    u32 phase;     /* 32 位相位，满量程 = 一个周期 */
    u32 inc;
} Lfo;

void lfo_start(Lfo *l, u8 period_units);
u8   lfo_next(Lfo *l);          /* 推进一个样本，返回 0..255 */

#endif /* DSP_LFO_H */
