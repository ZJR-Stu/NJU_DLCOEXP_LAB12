/* =============================================================================
 * src/dsp/env.h —— AHDSR 直线包络（synth 中带 asy_ 前缀的复用副本）
 *
 * 全部 8 位参数，单位 ENV_UNIT_MS(4 ms)。内部 level<<8，每样本加法/比较。
 * ========================================================================== */
#ifndef ASY_DSP_ENV_H
#define ASY_DSP_ENV_H

#include "types.h"

enum { ASY_ENV_A = 0, ASY_ENV_H, ASY_ENV_D, ASY_ENV_S, ASY_ENV_R, ASY_ENV_OFF };

typedef struct {
    u32 acc;
    u32 h_end;
    u32 hold_n;
    u32 r_end;
    u16 inc_a;
    u16 inc_d;
    u16 inc_r;
    u8  state;
    u8  s_lvl;
} AsyEnv;

void asy_env_start(AsyEnv *e, u8 a, u8 h, u8 d, u8 s, u8 r);
void asy_env_release(AsyEnv *e);
u8   asy_env_tick(AsyEnv *e);
u8   asy_env_done(const AsyEnv *e);

#endif /* ASY_DSP_ENV_H */
