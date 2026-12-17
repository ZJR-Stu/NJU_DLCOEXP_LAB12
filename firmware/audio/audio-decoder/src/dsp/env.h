/* =============================================================================
 * src/dsp/env.h —— AHDSR 直线包络（音量 / 音高各一份实例）
 *
 * 全部 8 位参数，单位 ENV_UNIT_MS(4 ms)。内部用"level<<8"累加器，
 * 每样本只做一次加法/比较（零除法，除法只在 note-start 做一次）。
 * ========================================================================== */
#ifndef DSP_ENV_H
#define DSP_ENV_H

#include "types.h"

enum { ENV_A = 0, ENV_H, ENV_D, ENV_S, ENV_R, ENV_OFF };

typedef struct {
    u32 acc;       /* 当前电平 << 8                                  */
    u32 h_end;     /* hold 段样本数                                   */
    u32 hold_n;    /* hold 段计数器                                   */
    u32 r_end;     /* release 段样本数                                */
    u16 inc_a;     /* attack 每样本增量（level<<8）                   */
    u16 inc_d;     /* decay  每样本增量（level<<8）                   */
    u16 inc_r;     /* release 每样本增量（level<<8）                  */
    u8  state;
    u8  s_lvl;     /* sustain 电平 0..255                             */
} Env;

void env_start(Env *e, u8 a, u8 h, u8 d, u8 s, u8 r);
void env_release(Env *e);            /* 幂等 */
u8   env_tick(Env *e);               /* 推进一个样本，返回 0..255 电平 */
u8   env_done(const Env *e);         /* 已归零且不会再起来 */

#endif /* DSP_ENV_H */
