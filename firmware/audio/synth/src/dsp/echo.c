/* =============================================================================
 * src/dsp/echo.c —— 有限、无滤波、无反馈的回声（synth 新增）
 *
 * y[n] = x[n] + Σ_{k=1..E} g_k * x[n-kD]
 *   E   = delay_sounds - 1，最多 3（原声之外的回声副本）
 *   D   = round(delay_ms * FS / 1000)，最大 4410 样本
 *   g_k = decay/100 * (E-k+1)/E，严格等差降低的线性幅度（不是 dB/低通）
 *
 * 一个固定 13230×i16 环形线保存干声。每样本最多 3 次查表读、3 次整数乘、
 * 3 次加和 1 次 int16 写；无除法、无反馈，不存在无限尾音/增益失控。
 * ========================================================================== */
#include "echo.h"
#include "params.h"

/* i16 存有符号干声（混音右移后约 ±693，最坏 11 声部也远小于 32767）。 */
static i16 g_ring[ASY_DELAY_RING_SAMPLES];
static u16 g_pos;       /* 下一个写入位置 */
static u32 g_fill;      /* 本次清空后已经写入的有效样本数，最多 RING */

void asy_echo_reset(void)
{
    g_pos = 0u;
    g_fill = 0u;
}

i32 asy_echo_process(i32 dry)
{
    const AsyParams *p = asy_params_current();
    i32 out = dry;
    u32 e, k;

    if (!asy_params_echo_on(p))
        return dry;

    e = (u32)p->delay_sounds - 1u;
    for (k = 1u; k <= e; k++) {
        u32 back = k * (u32)p->delay_samples;
        u32 idx;
        i32 gate_out;

        /* 清空后尚未写入足够历史时，该 tap 必须当 0；不能读上一轮旧数据。 */
        if (back > g_fill)
            continue;
        idx = (u32)g_pos + (u32)ASY_DELAY_RING_SAMPLES - back;
        if (idx >= ASY_DELAY_RING_SAMPLES)
            idx -= ASY_DELAY_RING_SAMPLES;
        gate_out = ((i32)g_ring[idx] * (i32)p->delay_gains[k - 1u]) >> 15;
        out += gate_out;
    }

    /* 环里只写干声：每层回声都直接取自干声，不把回声递归送回自身。 */
    g_ring[g_pos] = (i16)dry;
    g_pos++;
    if (g_pos >= ASY_DELAY_RING_SAMPLES)
        g_pos = 0u;
    if (g_fill < ASY_DELAY_RING_SAMPLES)
        g_fill++;
    return out;
}
