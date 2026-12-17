/* =============================================================================
 * src/dsp/lfo.c —— 正弦 LFO（复用原算法，表符号改为 asy_sine）
 * ========================================================================== */
#include "lfo.h"
#include "tables.h"

#define LFO_SAMP(u)  ((u32)(u) * LFO_UNIT_MS * FS / 1000u)

void asy_lfo_start(AsyLfo *l, u8 period_units)
{
    u32 n = LFO_SAMP(period_units);
    l->phase = 0u;
    /* 2^32 / n 的纯 32 位实现，避免 RV32I 链接 __udivdi3。 */
    if (n) {
        u32 q = 0xFFFFFFFFu / n;
        u32 r = 0xFFFFFFFFu % n + 1u;
        l->inc = (r >= n) ? q + 1u : q;
    } else {
        l->inc = 0u;
    }
}

u8 asy_lfo_next(AsyLfo *l)
{
    l->phase += l->inc;
    return asy_sine[(u8)(l->phase >> 24)];
}
