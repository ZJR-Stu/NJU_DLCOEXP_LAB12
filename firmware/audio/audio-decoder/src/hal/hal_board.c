/* =============================================================================
 * src/hal/hal_board.c —— lab12 SoC 板端实现（RV32IM @ 50 MHz）
 *
 * 语义与 docs/design.md §3.2 完全一致，只是"外部 ready 变量"变成了 MMIO 寄存器：
 *   0x00500000 写样本低 8 位（无符号，128 = 静音）；写样本的同时硬件清 ready
 *   0x00500004 读位 0：1 = 可以送下一个样本；写任意值清 0
 * ready 由硬件每个样本周期置 1（复位后就是 1），所以不需要 hal_init 做任何事。
 *
 * 因此原实现的 while(!ready); write; ready=0; 三步原样保留：
 *   while (!(AUDIO_READY & 1)) ;  → 写样本（顺带清 ready）→ 再写 0（幂等，明确语义）
 * 多写一次 0 只是让"清 ready"不依赖"写样本顺带清零"这一硬件细节。
 * ========================================================================== */
#include "hal.h"

#if !HOST_TEST

#define AUDIO_SAMPLE  (*(volatile u32 *)0x00500000u)
#define AUDIO_READY   (*(volatile u32 *)0x00500004u)

void hal_init(void)
{
    /* ready 复位后即为 1；这里不碰寄存器，免得误清掉本已就绪的周期 */
}

void hal_publish(u8 sample)
{
    while (!(AUDIO_READY & 1u))
        ;                       /* 上一轮样本还没被 PWM 取走 */
    AUDIO_SAMPLE = (u32)sample; /* 写样本（硬件同时清 ready） */
    AUDIO_READY  = 0u;          /* 显式清 ready，与文档语义一致 */
}

void hal_finish(void)
{
}

#endif /* !HOST_TEST */
