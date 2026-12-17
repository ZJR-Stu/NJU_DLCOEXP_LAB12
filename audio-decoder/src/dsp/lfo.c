/* =============================================================================
 * src/dsp/lfo.c —— 正弦 LFO
 * ========================================================================== */
#include "lfo.h"
#include "tables.h"

#define LFO_SAMP(u)  ((u32)(u) * LFO_UNIT_MS * FS / 1000u)

void lfo_start(Lfo *l, u8 period_units)
{
    u32 n = LFO_SAMP(period_units);
    l->phase = 0;
    /* 2^32 / n，纯 32 位实现（n 最大 4080*22.05 ≈ 90k → 增量 ≥ 47k）。
     * 不能写 (u32)(4294967296ull / n)：那是 64 位除法，RV32IM 没有 64 位
     * 除法指令，-nostdlib 下又会缺 __udivdi3，板端直接链接失败。
     * 恒等式：2^32 = (2^32-1) + 1，先取 (2^32-1)/n 与余数，余数 +1 若够了再进一位。 */
    if (n) {
        u32 q = 0xFFFFFFFFu / n;
        u32 r = 0xFFFFFFFFu % n + 1u;   /* 0..n，恰好等于 2^32 相对 q*n 的剩余 */
        l->inc = (r >= n) ? q + 1u : q;
    } else {
        l->inc = 0;
    }
}

u8 lfo_next(Lfo *l)
{
    l->phase += l->inc;
    return g_sine[(u8)(l->phase >> 24)];
}
