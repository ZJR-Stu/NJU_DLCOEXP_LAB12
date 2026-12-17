/* =============================================================================
 * src/dsp/env.c —— AHDSR 包络实现（A→H→D→S→R，全部直线）
 * ========================================================================== */
#include "env.h"

#define ENV_SAMP(u)  ((u32)(u) * ENV_UNIT_MS * FS / 1000u)
#define LVL(x)       ((u32)(x) << 8)

void env_start(Env *e, u8 a, u8 h, u8 d, u8 s, u8 r)
{
    u32 A = ENV_SAMP(a), D = ENV_SAMP(d), T;

    e->acc = 0;
    e->hold_n = 0;
    e->h_end = ENV_SAMP(h);
    e->r_end = ENV_SAMP(r);
    e->s_lvl = s;
    e->inc_r = 0;
    /* 步长必须向上取整：向下取整会让 65280/352=185 这类除不尽的段
     * 永远落不到目标电平（曾经因此下溢成 42 亿，声音无法结束）。 */
    e->inc_a = A ? (u16)((LVL(255) + A - 1) / A) : 0;
    T = LVL(255 - s);
    e->inc_d = D ? (u16)((T + D - 1) / D) : 0;

    /* 零长度段直接跳过：a=0 → H；h=0 → D；d=0 → S */
    if (a == 0) {
        e->acc = LVL(255);
        e->state = (h == 0) ? (d == 0 ? ENV_S : ENV_D) : ENV_H;
    } else {
        e->state = ENV_A;
    }
}

void env_release(Env *e)
{
    if (e->state == ENV_R || e->state == ENV_OFF)
        return;
    if (e->r_end == 0) {
        e->acc = 0;
        e->state = ENV_OFF;
        return;
    }
    /* 同样向上取整，保证 R 段在 r_end 个样本内归零 */
    e->inc_r = (u16)((e->acc + e->r_end - 1) / e->r_end);
    if (e->inc_r == 0)
        e->inc_r = 1;
    e->state = ENV_R;
}

u8 env_tick(Env *e)
{
    u32 target;

    switch (e->state) {
    case ENV_A:
        e->acc += e->inc_a;
        if (e->acc >= LVL(255)) {
            e->acc = LVL(255);
            e->hold_n = 0;
            e->state = e->h_end ? ENV_H : (e->inc_d ? ENV_D : ENV_S);
        }
        break;

    case ENV_H:
        if (e->hold_n >= e->h_end) {
            e->hold_n = 0;
            e->state = e->inc_d ? ENV_D : ENV_S;
        } else {
            e->hold_n++;
        }
        break;

    case ENV_D:
        target = LVL(e->s_lvl);
        /* 先比较再减，且给 inc_d 留出余量 —— 绝不让 u32 走到 0 以下 */
        if (e->inc_d == 0 || e->acc <= target + e->inc_d) {
            e->acc = target;
            e->state = ENV_S;
        } else {
            e->acc -= e->inc_d;
        }
        break;

    case ENV_S:
        e->acc = LVL(e->s_lvl);
        break;

    case ENV_R:
        if (e->acc <= (u32)e->inc_r) {
            e->acc = 0;
            e->state = ENV_OFF;
        } else {
            e->acc -= e->inc_r;
        }
        break;

    default:                       /* ENV_OFF */
        e->acc = 0;
        break;
    }
    return (u8)(e->acc >> 8);
}

u8 env_done(const Env *e)
{
    return (u8)(e->state == ENV_OFF && e->acc == 0);
}
