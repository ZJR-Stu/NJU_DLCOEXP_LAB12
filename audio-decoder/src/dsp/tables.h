/* =============================================================================
 * src/dsp/tables.h —— 生成表的声明 + 音高倍率应用（唯一允许"查表"处）
 * 正弦表：正弦振荡器与 LFO 共用（I5 授权例外）
 * 音高表：Q13 倍率，只做定点换算，不是波形
 * ========================================================================== */
#ifndef DSP_TABLES_H
#define DSP_TABLES_H

#include "types.h"

extern const unsigned char  g_sine[OSC_SINE_TABLE_SIZE];
extern const unsigned short g_pitch_ratio[256];

/* inc 为 Q32 相位步进；m 为 1/16 半音偏移，范围 ±511（±32 半音）。
 * 把 m 拆成"整八度 + [-96,96] 的余数"：八度用移位、余数查 512 B 比例表，
 * 于是既能做小颤音（±8 半音）也能做大幅下扫（±32 半音），而表仍然很小。
 * 移位后夹到 PITCH_INC_MAX，否则两次 mul 会溢出 u32。 */
#define PITCH_INC_MAX 2440000000u          /* ≈ note 127 的相位步进 */

static inline u32 pitch_apply(u32 inc, i32 m)
{
    i32 q, rem;
    u32 r;

    if (m == 0) return inc;

    /* 向下取整除法，保证 rem ∈ [-96,96]（含负数） */
    q = (m >= 0) ? (m + 96) / 192 : -((-m + 95) / 192);
    rem = m - q * 192;
    if (q >  4) q =  4;
    if (q < -4) q = -4;

    if (q > 0) {
        u32 cap = PITCH_INC_MAX >> q;
        inc = (inc > cap) ? cap : (inc << q);
    } else if (q < 0) {
        inc >>= (u32)(-q);
    }

    r = g_pitch_ratio[(u32)(rem + 128)];
    return (inc >> 13) * r + (((inc & 0x1FFFu) * r) >> 13);
}

#endif /* DSP_TABLES_H */
