/* =============================================================================
 * tests/test_dsp.c —— DSP 单元测试（不依赖资源文件内容，纯函数级）
 * 构建：gcc -std=c99 -O2 -Wall -Wextra -DHOST_TEST=1 -Isrc -Isrc/dsp \
 *            -Isrc/config tests/test_dsp.c src/dsp/osc.c src/dsp/env.c \
 *            src/dsp/lfo.c src/dsp/wavetable.c src/dsp/pitchtab.c -o build/test_dsp
 * ========================================================================== */
#include <stdio.h>
#include "dsp/types.h"
#include "dsp/osc.h"
#include "dsp/env.h"
#include "dsp/lfo.h"
#include "dsp/tables.h"

static int g_fail;

#define CHECK(cond, fmt, ...) do {                                   \
    if (!(cond)) {                                                   \
        g_fail++;                                                    \
        printf("  FAIL  " fmt "\n", ##__VA_ARGS__);                  \
    } else {                                                         \
        printf("  ok  " fmt "\n", ##__VA_ARGS__);                    \
    }                                                                \
} while (0)

int main(void)
{
    int i;
    Env e;
    Lfo l;

    printf("[1] 振荡函数集合\n");
    for (i = 0; i < 256; i++)
        if (osc_render(1, (u8)i) != g_sine[i])
            break;
    CHECK(i == 256, "sine 与 LFO 共用 g_sine[]（%d 个相位）", 256);
    CHECK(osc_render(0, 77) == OUT_MID, "none → 中点");
    CHECK(osc_render(9, 77) == OUT_MID, "越界 idx → 中点（无 UB）");
    CHECK(osc_render(3, 0) == 0 && osc_render(3, 127) == 254 && osc_render(3, 255) == 0,
          "triangle 端点 0/254/0");

    /* 方波：边沿平滑 ⇒ 0 与 255 之间经过中间值，且平台为 255 */
    CHECK(osc_render(2, 0) < 40, "square 起点接近 0（得到 %u）", osc_render(2, 0));
    CHECK(osc_render(2, 100) == 255, "square 高电平平台 = 255");
    {
        int mids = 0;
        for (i = 1; i < 128; i++)
            if (osc_render(2, (u8)i) > 8 && osc_render(2, (u8)i) < 247)
                mids++;
        CHECK(mids > 0 && mids < 40, "square 边沿是平滑过渡（%d 个中间值）", mids);
    }
    /* 偏方波：高电平占 1/3 周期 ⇒ 在 1/3 边界后回落 */
    CHECK(osc_render(4, 50) == 255 && osc_render(4, 130) == 0, "pulse 占空比 ≈ 1/3（高电平只占前 1/3）");

    /* 锯齿：线性上升段单调，跳变处由两段对称二次函数平滑。
     * 边沿宽度取自 OSC_SAW_EDGE_SHIFT（与方波解耦）；两段抛物线的最大斜率是
     * 线性回落的 2 倍，所以最大相邻跳变 ≈ 2·255/W（W = 256>>SHIFT），据此校验。 */
    {
        const int w = 256 >> OSC_SAW_EDGE_SHIFT;
        const int e = 256 - w;
        const int bound = 2 * 255 / w + 6;   /* 抛物线斜率 2×255/W + 取整余量 */
        int mono = 1, maxstep = 0;
        for (i = 1; i < e; i++)
            if (osc_render(6, (u8)(i - 1)) > osc_render(6, (u8)i))
                mono = 0;
        for (i = 1; i < 256; i++) {
            int d = (int)osc_render(6, (u8)i) - (int)osc_render(6, (u8)(i - 1));
            if (d < 0) d = -d;
            if (d > maxstep) maxstep = d;
        }
        CHECK(osc_render(6, 0) == 0 && osc_render(6, (u8)(e - 1)) == 255,
              "saw 线性段端点 0 → 255（终点相位 %d）", e - 1);
        CHECK(mono, "saw 线性段单调上升");
        CHECK(maxstep <= bound,
              "saw 最大相邻跳变 = %d（1/%d 周期边沿，上限 %d）",
              maxstep, 256 / w, bound);
        CHECK(osc_render(6, 255) == 0, "saw 周期末端回到 0（与下一周期连续）");
    }
    /* 噪声：4096 次调用应有大量不同取值（不是常量） */
    {
        unsigned char seen[256] = {0};
        int distinct = 0;
        for (i = 0; i < 4096; i++)
            seen[osc_render(5, (u8)i)] = 1;
        for (i = 0; i < 256; i++)
            distinct += seen[i];
        CHECK(distinct > 200, "noise 取值分散（%d/256 个不同值）", distinct);
    }

    printf("[2] 音高倍率表\n");
    CHECK(g_pitch_ratio[128] == 8192, "0 偏移 = Q13 的 1.0（得到 %u）", g_pitch_ratio[128]);
    CHECK(g_pitch_ratio[192] > 10200 && g_pitch_ratio[192] < 10450, "4 半音 ≈ 1.26（得到 %u）", g_pitch_ratio[192]);
    CHECK(g_pitch_ratio[64] > 6400 && g_pitch_ratio[64] < 6600, "−4 半音 ≈ 0.79（得到 %u）", g_pitch_ratio[64]);
    CHECK(pitch_apply(123456789u, 0) == 123456789u, "m=0 时不改变相位步进");
    CHECK(pitch_apply(1000000u, 16) > 1000000u, "升 1/16 半音 → 步进变大");
    CHECK(pitch_apply(1000000u, 192) > 1900000u && pitch_apply(1000000u, 192) < 2100000u,
          "m=192（整八度）→ 步进翻倍");
    CHECK(pitch_apply(1000000u, -192) > 490000u && pitch_apply(1000000u, -192) < 510000u,
          "m=-192 → 步进减半");
    CHECK(pitch_apply(1000000u, 511) > 2000000u, "m=511（+31.9 半音）不溢出");
    CHECK(pitch_apply(2000000000u, 511) <= 2440000000u, "极端值夹到 PITCH_INC_MAX（两次 mul 不溢出）");

    printf("[3] AHDSR 包络\n");
    env_start(&e, 2, 0, 2, 100, 2);          /* A=8ms, D=8ms, S=100, R=8ms */
    for (i = 0; i < 176; i++) env_tick(&e);
    CHECK(env_tick(&e) >= 250, "attack 结束到满幅（得到 %u）", env_tick(&e));
    for (i = 0; i < 200; i++) env_tick(&e);
    CHECK(env_tick(&e) == 100, "decay 落到 sustain=100");
    env_release(&e);
    for (i = 0; i < 200; i++) env_tick(&e);
    CHECK(env_tick(&e) == 0 && env_done(&e), "release 归零");

    env_start(&e, 0, 0, 0, 42, 0);
    CHECK(env_tick(&e) == 42, "全零时间 ⇒ 立即 sustain");

    /* 回归：步长除不尽时不得让 u32 下溢（65280/352 除不尽曾导致声音永不结束） */
    env_start(&e, 0, 0, 7, 0, 0);            /* 28 ms 衰减到 0 */
    for (i = 0; i < 7 * 88; i++)
        env_tick(&e);
    CHECK(env_tick(&e) == 0 && e.state == ENV_S, "非整除衰减按时落到 0");
    for (i = 0; i < 5000; i++)
        env_tick(&e);
    CHECK(env_tick(&e) == 0, "静音后继续跑 5000 样本仍是 0（无回绕）");

    /* release 也必须是"r_end 内归零" */
    env_start(&e, 1, 0, 0, 200, 3);
    for (i = 0; i < 3 * 88; i++)
        env_tick(&e);
    env_release(&e);
    for (i = 0; i < 3 * 88; i++)
        env_tick(&e);
    CHECK(env_tick(&e) == 0 && env_done(&e), "release 在 r_end 内归零");

    printf("[4] LFO\n");
    lfo_start(&l, 16);                        /* 16*16ms = 256 ms → 3.9 Hz */
    {
        u32 n, quarter = (u32)16u * LFO_UNIT_MS * FS / 1000u / 4u;
        u8 first = lfo_next(&l), peak = 0;
        CHECK(first >= 125 && first <= 131, "LFO 起点接近中点（%u）", first);
        for (n = 1; n < quarter; n++) peak = lfo_next(&l);
        CHECK(peak > 200, "1/4 周期到峰值附近（%u）", peak);
    }

    printf("\n%s（失败 %d 项）\n", g_fail ? "未通过" : "全部通过", g_fail);
    return g_fail ? 1 : 0;
}





