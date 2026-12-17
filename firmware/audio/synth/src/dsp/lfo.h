/* =============================================================================
 * src/dsp/lfo.h —— 正弦 LFO（与正弦振荡器共用 asy_sine；复用副本）
 * ========================================================================== */
#ifndef ASY_DSP_LFO_H
#define ASY_DSP_LFO_H

#include "types.h"

typedef struct {
    u32 phase;
    u32 inc;
} AsyLfo;

void asy_lfo_start(AsyLfo *l, u8 period_units);
u8   asy_lfo_next(AsyLfo *l);

#endif /* ASY_DSP_LFO_H */
