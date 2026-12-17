/* =============================================================================
 * src/hal/hal_board.c —— synth 独立板端演示的 MMIO 适配（RV32IM @ 50 MHz）
 *
 * 0x00500000 写样本低 8 位；0x00500004 的 bit0 为音频就绪，写 0 清 ready。
 * 与 decoder 的差异只是前缀；本文件不在最终 audio 进程里与其同时链接。
 * ========================================================================== */
#include "hal.h"

#if !defined(ASY_HOST)

#define ASY_AUDIO_SAMPLE  (*(volatile u32 *)0x00500000u)
#define ASY_AUDIO_READY   (*(volatile u32 *)0x00500004u)

void asy_hal_init(void)
{
}

void asy_hal_publish(u8 sample)
{
    while (!(ASY_AUDIO_READY & 1u))
        ;                              /* 等上一个样本被 PWM 取走 */
    ASY_AUDIO_SAMPLE = (u32)sample;
    ASY_AUDIO_READY = 0u;
}

void asy_hal_finish(void)
{
}

#endif /* !ASY_HOST */
