/* =============================================================================
 * src/dsp/echo.h —— 有限前馈回声（synth 新增）
 * ========================================================================== */
#ifndef ASY_DSP_ECHO_H
#define ASY_DSP_ECHO_H

#include "types.h"

/* 逻辑清空：O(1)，pos=fill=0；旧存储靠 fill 抑制，不需要每样本/每次设参 memset。 */
void asy_echo_reset(void);

/* 处理一个混音后的有符号干声，返回加回声后的有符号值（未加中点/未 clamp）。
 * 关闭时原样返回 dry，且不读写环。 */
i32 asy_echo_process(i32 dry);

#endif /* ASY_DSP_ECHO_H */
