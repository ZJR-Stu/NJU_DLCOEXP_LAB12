/* =============================================================================
 * src/main_host.c —— x86 渲染入口：按样本推进，结果经 HAL 落盘
 *
 *   build/render            → 渲染当前曲目全长（长度由乐谱算出）
 *   build/render 30         → 只渲染 30 s（试听/调试）
 *
 * 每样本调一次 synth_sample()；真实板端由 PWM 载波中断或轮询驱动，同一份 DSP。
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>

#include "dsp/synth.h"
#include "hal/hal.h"
#include "config/config.h"

int main(int argc, char **argv)
{
    u32 seconds = 0u, n, i;

    if (argc > 1) {
        long v = strtol(argv[1], NULL, 10);
        if (v > 0)
            seconds = (u32)v;
    }

    hal_init();
    synth_init();
    if (synth_error()) {
        fprintf(stderr, "资源校验失败：err=0x%02X\n", (unsigned)synth_error());
        return 2;
    }

    /* seconds=0 → 用乐谱算出的全长；否则按秒数截断 */
    n = seconds ? seconds * FS : synth_length_samples() + FS / 50u;   /* +20 ms 收尾 */
    if (n == 0u)
        n = 10u * FS;
    if (n > MAX_SAMPLES)
        n = MAX_SAMPLES;

    for (i = 0; i < n; i++)
        hal_publish(synth_sample(i));

    hal_finish();
    printf("渲染完成：%u 样本（%u ms），轨数 %u，活动声部 %u\n",
           (unsigned)n, (unsigned)(n / FS * 1000u),
           (unsigned)synth_tracks(), (unsigned)synth_active_voices());
    return 0;
}
