/* =============================================================================
 * src/main_host.c —— synth x86 渲染入口（循环旋律，默认连续渲染两遍）
 *
 *   build/render            渲染 2 × 单旋律长度（默认，可试听跨遍循环衔接）
 *   build/render 30         渲染前 30 秒
 *   build/render 12 160 4 75 1 0
 *                           [秒数 [delay_ms delay_sounds delay_decay
 *                                   detune_sounds detune_cents]]
 *                           后五个参数逐个经 asy_set_param，越界即报错退出
 * 输出 build/out.txt，再由 tools/txt2wav.py 转 8-bit 无符号 PCM WAV。
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

#include "asy.h"
#include "hal/hal.h"
#include "config/config.h"
#include "config/active_score.h"

static int parse_int32(const char *s, int32_t *out)
{
    char *end = NULL;
    long v;

    errno = 0;
    v = strtol(s, &end, 10);
    if (errno == ERANGE || end == s || *end != '\0')
        return 0;
    *out = (int32_t)v;
    return ((long)*out == v);
}

int main(int argc, char **argv)
{
    u32 seconds = 0u, n, len, i;
    asy_status st;
    const u8 *pcm;
    static const asy_param_id effect_ids[5] = {
        ASY_PARAM_DELAY_MS, ASY_PARAM_DELAY_SOUNDS, ASY_PARAM_DELAY_DECAY,
        ASY_PARAM_DETUNE_SOUNDS, ASY_PARAM_DETUNE_CENTS
    };

    if (argc > 1) {
        int32_t v;
        if (!parse_int32(argv[1], &v) || v <= 0) {
            fprintf(stderr, "用法：render [正整数秒数 [delay_ms delay_sounds "
                            "delay_decay detune_sounds detune_cents]]\n");
            return 2;
        }
        seconds = (v > (int32_t)MAX_SECONDS) ? MAX_SECONDS : (u32)v;
    }
    if (argc != 1 && argc != 2 && argc != 7) {
        fprintf(stderr, "用法：render [正整数秒数 [delay_ms delay_sounds "
                        "delay_decay detune_sounds detune_cents]]\n");
        return 2;
    }

    asy_hal_init();
    st = asy_init();
    if (st != ASY_OK) {
        fprintf(stderr, "synth 资源校验失败：err=0x%02X\n", (unsigned)asy_error());
        return 2;
    }
    if (argc == 7) {
        for (i = 0u; i < 5u; i++) {
            int32_t v;
            if (!parse_int32(argv[i + 2u], &v)) {
                fprintf(stderr, "参数 %u 不是 int32 整数：%s\n",
                        (unsigned)effect_ids[i], argv[i + 2u]);
                return 3;
            }
            st = asy_set_param(effect_ids[i], v);
            if (st != ASY_OK) {
                fprintf(stderr, "参数 %u=%d 被拒绝（status=%d）\n",
                        (unsigned)effect_ids[i], (int)v, (int)st);
                return 3;
            }
        }
    }

    len = asy_length_samples();
    n = seconds ? seconds * FS : 2u * len;   /* 默认两整遍，验证持续循环 */
    if (n == 0u)
        n = FS;
    if (n > MAX_SAMPLES)
        n = MAX_SAMPLES;

    for (i = 0u; i < n; i++)
        asy_hal_publish(asy_next_sample());

    pcm = asy_hal_host_buffer(NULL);
    asy_hal_finish();
    {
        int32_t dms = 0, ds = 0, dd = 0, uts = 0, utc = 0;
        (void)asy_get_param(ASY_PARAM_DELAY_MS, &dms);
        (void)asy_get_param(ASY_PARAM_DELAY_SOUNDS, &ds);
        (void)asy_get_param(ASY_PARAM_DELAY_DECAY, &dd);
        (void)asy_get_param(ASY_PARAM_DETUNE_SOUNDS, &uts);
        (void)asy_get_param(ASY_PARAM_DETUNE_CENTS, &utc);
        printf("渲染完成：%u 样本（%u ms），单旋律 %u 轨 / %u 事件 / %u 样本，"
               "播放位置 %u，循环遍数 %u\n"
               "参数：delay=%d ms × %d sounds，decay=%d%%；"
               "detune=%d sounds × ±%d cents\n",
               (unsigned)n, (unsigned)(n / FS * 1000u),
               (unsigned)asy_tracks(), (unsigned)ASY_SCORE_N_EVENTS, (unsigned)len,
               (unsigned)asy_position_samples(), (unsigned)asy_passes(),
               (int)dms, (int)ds, (int)dd, (int)uts, (int)utc);
    }
    if (pcm == NULL)
        return 1;
    return 0;
}
