/* =============================================================================
 * src/dsp/osc.h —— 固定振荡函数集合（synth 复用副本）
 * ========================================================================== */
#ifndef ASY_DSP_OSC_H
#define ASY_DSP_OSC_H

#include "types.h"

u8 asy_osc_render(u8 idx, u8 x);
void asy_osc_reset(void);

#endif /* ASY_DSP_OSC_H */
