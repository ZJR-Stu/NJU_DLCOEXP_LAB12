/* =============================================================================
 * src/main_board.c —— lab12 SoC 板端入口（RV32IM @ 50 MHz，无退出路径）
 *
 * 与 src/main_host.c 是同一条流水线：每样本调一次 synth_sample(n)，
 * 结果经 hal_publish 送 MMIO。区别只有三点：
 *   1. 没有文件系统 / printf，资源校验失败时输出静音而不是报错退出；
 *   2. main 不返回（startup.S 的 call main 之后是死循环，但这里本来也不返回）；
 *   3. 放完一遍从头再来（synth_init 可重复调用），而不是 hal_finish。
 * ========================================================================== */
#include "dsp/synth.h"
#include "hal/hal.h"
#include "config/config.h"

int main(void)
{
    u32 n = 0u, len;

    hal_init();
    synth_init();

    if (synth_error()) {
        /* 资源坏了：保持中点静音，别让 PWM 停在随机占空比上 */
        for (;;)
            hal_publish(OUT_MID);
    }

    len = synth_length_samples();
    if (len == 0u)
        len = 10u * FS;

    for (;;) {
        if (n >= len) {           /* 一轮放完：复位音序器与全部声部，从头再放 */
            synth_init();
            n = 0u;
        }
        hal_publish(synth_sample(n));
        n++;
    }
}
