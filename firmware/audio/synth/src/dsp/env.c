/* =============================================================================
 * src/dsp/env.c —— AHDSR 包络实现（A→H→D→S→R，全部直线；复用原算法）
 * ========================================================================== */
#include "env.h"

#define ENV_SAMP(u)  ((u32)(u) * ENV_UNIT_MS * FS / 1000u)
#define LVL(x)       ((u32)(x) << 8)

void asy_env_start(AsyEnv *e, u8 a, u8 h, u8 d, u8 s, u8 r)
{
    u32 A = ENV_SAMP(a), D = ENV_SAMP(d), T;

    e->acc = 0u;
    e->hold_n = 0u;
    e->h_end = ENV_SAMP(h);
    e->r_end = ENV_SAMP(r);
    e->s_lvl = s;
    e->inc_r = 0u;
    /* 步长向上取整，保证非整除时长最终也能落到目标电平（曾导致下溢）。 */
    e->inc_a = A ? (u16)((LVL(255) + A - 1u) / A) : 0u;
    T = LVL(255u - s);
    e->inc_d = D ? (u16)((T + D - 1u) / D) : 0u;

    if (a == 0u) {
        e->acc = LVL(255);
        e->state = (h == 0u) ? (d == 0u ? ASY_ENV_S : ASY_ENV_D) : ASY_ENV_H;
    } else {
        e->state = ASY_ENV_A;
    }
}

void asy_env_release(AsyEnv *e)
{
    if (e->state == ASY_ENV_R || e->state == ASY_ENV_OFF)
        return;
    if (e->r_end == 0u) {
        e->acc = 0u;
        e->state = ASY_ENV_OFF;
        return;
    }
    e->inc_r = (u16)((e->acc + e->r_end - 1u) / e->r_end);
    if (e->inc_r == 0u)
        e->inc_r = 1u;
    e->state = ASY_ENV_R;
}

u8 asy_env_tick(AsyEnv *e)
{
    u32 target;

    switch (e->state) {
    case ASY_ENV_A:
        e->acc += e->inc_a;
        if (e->acc >= LVL(255)) {
            e->acc = LVL(255);
            e->hold_n = 0u;
            e->state = e->h_end ? ASY_ENV_H : (e->inc_d ? ASY_ENV_D : ASY_ENV_S);
        }
        break;

    case ASY_ENV_H:
        if (e->hold_n >= e->h_end) {
            e->hold_n = 0u;
            e->state = e->inc_d ? ASY_ENV_D : ASY_ENV_S;
        } else {
            e->hold_n++;
        }
        break;

    case ASY_ENV_D:
        target = LVL(e->s_lvl);
        if (e->inc_d == 0u || e->acc <= target + e->inc_d) {
            e->acc = target;
            e->state = ASY_ENV_S;
        } else {
            e->acc -= e->inc_d;
        }
        break;

    case ASY_ENV_S:
        e->acc = LVL(e->s_lvl);
        break;

    case ASY_ENV_R:
        if (e->acc <= (u32)e->inc_r) {
            e->acc = 0u;
            e->state = ASY_ENV_OFF;
        } else {
            e->acc -= e->inc_r;
        }
        break;

    default:
        e->acc = 0u;
        break;
    }
    return (u8)(e->acc >> 8);
}

u8 asy_env_done(const AsyEnv *e)
{
    return (u8)(e->state == ASY_ENV_OFF && e->acc == 0u);
}
