/* =============================================================================
 * src/main_board.c —— synth 独立板端演示（不进入最终 terminal 构建）
 *
 * asy_init 后 loop 默认开启；一直拉样本写入原有 PWM MMIO，不自行复位/停播。
 * 可选编译宏 ASY_BENCH：bit0=最大回声，bit1=最大 detune，用于 rvsim 周期验收。
 * 最终 audio 进程的调度与键盘响应不在此文件中实现。
 * ========================================================================== */
#include "asy.h"
#include "hal/hal.h"
#include "config/config.h"

int main(void)
{
    asy_status st;

    asy_hal_init();
    st = asy_init();
    if (st != ASY_OK) {
        for (;;)
            asy_hal_publish((u8)OUT_MID);   /* 坏资源：保持中点静音 */
    }

#if defined(ASY_BENCH) && ((ASY_BENCH & 1) != 0)
    (void)asy_set_param(ASY_PARAM_DELAY_MS, 200);
    (void)asy_set_param(ASY_PARAM_DELAY_DECAY, 75);
    (void)asy_set_param(ASY_PARAM_DELAY_SOUNDS, 4);
#endif
#if defined(ASY_BENCH) && ((ASY_BENCH & 2) != 0)
    (void)asy_set_param(ASY_PARAM_DETUNE_SOUNDS, 3);
    (void)asy_set_param(ASY_PARAM_DETUNE_CENTS, 50);
#endif
    (void)asy_set_loop(1);

    for (;;) {
        u8 sample = asy_next_sample();
        asy_hal_publish(sample);
    }
}
