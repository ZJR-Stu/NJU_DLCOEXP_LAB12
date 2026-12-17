/* =============================================================================
 * src/hal/hal.h —— 平台差异只经这三个函数（I8）
 *
 *   hal_init()     上电初始化（host：清空缓冲；board：配 PWM/中断）
 *   hal_publish(s) 把本样本送出。板端实现 = "检查外部变量，为 0 则阻塞，
 *                  写完置 0"（docs/design.md §3.2）；host 实现 = 入数组。
 *   hal_finish()   收尾（host：落盘 txt；board：停 PWM）
 * ========================================================================== */
#ifndef HAL_H
#define HAL_H

#include "../dsp/types.h"

void hal_init(void);
void hal_publish(u8 sample);
void hal_finish(void);

#if HOST_TEST
/* 仅 host：取渲染结果，供测试/落盘使用 */
const u8 *hal_host_buffer(u32 *n_out);
#endif

#endif /* HAL_H */
