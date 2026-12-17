/* =============================================================================
 * src/hal/hal.h —— synth 自己的平台薄适配（只用于独立 host/板端演示）
 *
 * 核心 DSP 与 asy_next_sample 不调用这些函数。最终接入 terminal/audio 进程时，
 * 由音频进程按 AUDIO_READY 拉样本并写 MMIO；这里保留独立板端演示的适配器。
 * ========================================================================== */
#ifndef ASY_HAL_H
#define ASY_HAL_H

#include "../dsp/types.h"

void asy_hal_init(void);
void asy_hal_publish(u8 sample);
void asy_hal_finish(void);

#if defined(ASY_HOST)
/* 仅 host 测试/渲染：取累计输出，供 WAV/字节回归使用。 */
const u8 *asy_hal_host_buffer(u32 *n_out);
#endif

#endif /* ASY_HAL_H */
