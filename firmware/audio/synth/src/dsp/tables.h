/* =============================================================================
 * src/dsp/tables.h —— 生成表的声明与定点音高换算
 *
 * asy_pitch_ratio : Q13，1/16 半音精度，供原 AHDSR 音高包络/LFO 使用。
 * asy_detune_*     : Q15，1 音分精度，供 detune 在音符开始/参数改变时使用。
 * DSP 内无浮点；表由 tools/mk_wavetable.py 生成。
 * ========================================================================== */
#ifndef ASY_DSP_TABLES_H
#define ASY_DSP_TABLES_H

#include "types.h"

extern const unsigned char  asy_sine[OSC_SINE_TABLE_SIZE];
extern const unsigned short asy_pitch_ratio[256];
extern const unsigned short asy_detune_up[ASY_DETUNE_MAX_CENTS + 1u];
extern const unsigned short asy_detune_down[ASY_DETUNE_MAX_CENTS + 1u];

/* 相位步进上限：避免音高包络 LFO 与 detune 的整数乘法溢出 u32。 */
#define ASY_PITCH_INC_MAX 2440000000u

/* inc 为 Q32 相位步进；m 为 1/16 半音偏移，范围 ±511（±32 半音）。 */
static inline u32 asy_pitch_apply(u32 inc, i32 m)
{
    i32 q, rem;
    u32 r;

    if (m == 0)
        return inc;

    q = (m >= 0) ? (m + 96) / 192 : -((-m + 95) / 192);
    rem = m - q * 192;
    if (q > 4) q = 4;
    if (q < -4) q = -4;

    if (q > 0) {
        u32 cap = ASY_PITCH_INC_MAX >> (u32)q;
        inc = (inc > cap) ? cap : (inc << (u32)q);
    } else if (q < 0) {
        inc >>= (u32)(-q);
    }

    r = asy_pitch_ratio[(u32)(rem + 128)];
    return (inc >> 13) * r + (((inc & 0x1FFFu) * r) >> 13);
}

/* inc * ratio(Q15) / 32768，拆成高低半字，防止 32 位乘法溢出。 */
static inline u32 asy_scale_q15(u32 inc, u16 ratio)
{
    return (inc >> 15) * (u32)ratio
         + (((inc & 0x7FFFu) * (u32)ratio) >> 15);
}

/* cents 为正 = 升调，为负 = 降调；输入范围 -50..+50。 */
static inline u32 asy_detune_pitch(u32 inc, i32 cents)
{
    u32 out;

    if (cents == 0)
        return inc;
    if (cents > 0) {
        u32 c = (u32)cents;
        if (c > ASY_DETUNE_MAX_CENTS) c = ASY_DETUNE_MAX_CENTS;
        out = asy_scale_q15(inc, asy_detune_up[c]);
    } else {
        u32 c = (u32)(-cents);
        if (c > ASY_DETUNE_MAX_CENTS) c = ASY_DETUNE_MAX_CENTS;
        out = asy_scale_q15(inc, asy_detune_down[c]);
    }
    return (out > ASY_PITCH_INC_MAX) ? ASY_PITCH_INC_MAX : out;
}

#endif /* ASY_DSP_TABLES_H */
