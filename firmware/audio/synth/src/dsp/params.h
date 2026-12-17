/* =============================================================================
 * src/dsp/params.h —— 运行时可调效果参数与派生量（synth 内部）
 * ========================================================================== */
#ifndef ASY_DSP_PARAMS_H
#define ASY_DSP_PARAMS_H

#include "types.h"
#include "../asy.h"

typedef struct {
    u16 delay_ms;
    u8  delay_sounds;
    u8  delay_decay_pct;
    u8  detune_sounds;
    u8  detune_cents;
    u16 delay_samples;                   /* ms → 样本，由 setter 换算并缓存 */
    u16 delay_gains[ASY_DELAY_MAX_ECHOES]; /* Q15，按回声序号等差递减 */
    u32 detune_epoch;                    /* 值改变才 ++，声部按需同步副本 */
} AsyParams;

/* 取值前保证默认值已就绪；返回只读内部状态。 */
const AsyParams *asy_params_current(void);
/* 内部复位：写默认值、重算派生量、递增 detune_epoch；不直接清回声。 */
void asy_params_init(void);
/* 当前是否真正启用回声（三要素齐备）。 */
u8 asy_params_echo_on(const AsyParams *p);

#endif /* ASY_DSP_PARAMS_H */
