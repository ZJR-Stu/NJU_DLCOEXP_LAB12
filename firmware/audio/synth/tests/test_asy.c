/* =============================================================================
 * tests/test_asy.c —— synth 参数/边界/纯 DSP/循环播放的 host 单测
 *
 * 编译由 Makefile 的 build/test_asy.exe 规则完成：host gcc，-DASY_HOST=1，
 * 链接本目录 src/dsp 与 src/config 的全部 .c 文件。
 * 只读/写独立 synth 目录内的资源；不链接原 decoder，不访问其路径。
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include "asy.h"
#include "dsp/types.h"
#include "dsp/tables.h"
#include "dsp/params.h"
#include "dsp/echo.h"
#include "dsp/voice.h"
#include "config/config.h"
#include "config/active_score.h"

static int g_checked, g_failed;

#define CHECK(cond, msg) do {                                           \
    g_checked++;                                                        \
    if (!(cond)) {                                                      \
        g_failed++;                                                     \
        printf("  FAIL line %d: %s\n", __LINE__, msg);                 \
    }                                                                   \
} while (0)

#define EXPECT_STATUS(expr, want, msg) do {                             \
    asy_status got_ = (expr);                                           \
    CHECK(got_ == (want), msg);                                         \
} while (0)

static void wr16(u8 *p, u16 v)
{
    p[0] = (u8)v; p[1] = (u8)(v >> 8);
}

static void wr32(u8 *p, u32 v)
{
    p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24);
}

static void section(const char *name)
{
    printf("[%s]\n", name);
}

static int32_t read_param(asy_param_id id)
{
    int32_t v = -999;
    (void)asy_get_param(id, &v);
    return v;
}

static void test_api(void)
{
    int i;
    static const int32_t mins[ASY_PARAM_COUNT] =
        { 0, 1, 0, 1, 0 };
    static const int32_t maxs[ASY_PARAM_COUNT] =
        { 200, 4, 75, 3, 50 };
    static const int32_t defs[ASY_PARAM_COUNT] =
        { 160, 1, 50, 1, 12 };

    section("API 默认值 / 元数据 / 非法输入");
    CHECK(asy_next_sample() == OUT_MID, "init 前拉取返回中点静音");
    CHECK(asy_restart() == ASY_ERR_STATE, "init 前 restart 拒绝");
    CHECK(asy_init() == ASY_OK, "asy_init 成功");
    CHECK(asy_error() == 0, "资源细分错误码为 0");
    CHECK(asy_tracks() == 1u, "只绑定一条旋律轨");
    CHECK((u32)ASY_SCORE_N_TRACKS == 1u && ASY_SCORE_N_EVENTS == 110u,
          "资源为 demo_midi 单轨旋律（110 事件）");
    CHECK(asy_length_samples() == 264611u, "单遍长度来自这唯一一支旋律");
    CHECK(asy_position_samples() == 0u && asy_passes() == 0u, "初始位置/遍数");
    CHECK(asy_looping() == 1u, "init 默认持续循环");
    CHECK(asy_param_desc_of(ASY_PARAM_COUNT) == NULL, "越界 id 无描述");
    CHECK(asy_param_desc_of((asy_param_id)-1) == NULL, "负 id 无描述");

    for (i = 0; i < (int)ASY_PARAM_COUNT; i++) {
        const asy_param_desc *d = asy_param_desc_of((asy_param_id)i);
        CHECK(d != NULL && d->min == mins[i] && d->max == maxs[i] && d->def == defs[i],
              "范围元数据与约定一致");
        CHECK(read_param((asy_param_id)i) == defs[i], "默认值正确");
        EXPECT_STATUS(asy_set_param((asy_param_id)i, mins[i]), ASY_OK, "可设下界");
        CHECK(read_param((asy_param_id)i) == mins[i], "下界可读回");
        EXPECT_STATUS(asy_set_param((asy_param_id)i, maxs[i]), ASY_OK, "可设上界");
        CHECK(read_param((asy_param_id)i) == maxs[i], "上界可读回");
        EXPECT_STATUS(asy_set_param((asy_param_id)i, mins[i] - 1), ASY_ERR_RANGE, "下界-1 拒绝");
        CHECK(read_param((asy_param_id)i) == maxs[i], "越界后原值不变");
        EXPECT_STATUS(asy_set_param((asy_param_id)i, maxs[i] + 1), ASY_ERR_RANGE, "上界+1 拒绝");
        CHECK(read_param((asy_param_id)i) == maxs[i], "拒绝后仍为原值");
    }

    CHECK(asy_set_param(ASY_PARAM_COUNT, 0) == ASY_ERR_PARAM, "未知参数 id");
    CHECK(asy_set_param((asy_param_id)-1, 0) == ASY_ERR_PARAM, "负参数 id");
    CHECK(asy_get_param(ASY_PARAM_DELAY_MS, NULL) == ASY_ERR_NULL, "get 空指针");
    CHECK(asy_get_param(ASY_PARAM_COUNT, &i) == ASY_ERR_PARAM, "get 未知 id");
    CHECK(asy_adjust_param(ASY_PARAM_COUNT, 1) == ASY_ERR_PARAM, "adjust 未知 id");

    CHECK(asy_params_reset() == ASY_OK, "params_reset");
    EXPECT_STATUS(asy_set_param(ASY_PARAM_DELAY_MS, 123), ASY_OK, "设中间值试保留");
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, -1) == ASY_ERR_RANGE, "delay_ms 负值拒绝");
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, 10000) == ASY_ERR_RANGE, "delay_ms=10000 拒绝");
    CHECK(asy_set_param(ASY_PARAM_DELAY_SOUNDS, 10) == ASY_ERR_RANGE, "sounds=10 拒绝");
    CHECK(asy_set_param(ASY_PARAM_DELAY_DECAY, 100) == ASY_ERR_RANGE, "decay=100 拒绝");
    CHECK(asy_set_param(ASY_PARAM_DETUNE_SOUNDS, 10) == ASY_ERR_RANGE, "detune sounds=10 拒绝");
    CHECK(asy_set_param(ASY_PARAM_DETUNE_CENTS, 51) == ASY_ERR_RANGE, "detune>50c 拒绝");
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, INT32_MAX) == ASY_ERR_RANGE, "INT32_MAX 拒绝");
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, INT32_MIN) == ASY_ERR_RANGE, "INT32_MIN 拒绝");
    CHECK(read_param(ASY_PARAM_DELAY_MS) == 123, "多次非法设置后保留 123");
    CHECK(asy_params_reset() == ASY_OK, "再次复位默认");

    section("单参数相对调整 / 溢出");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DELAY_MS, 40), ASY_OK, "160+40");
    CHECK(read_param(ASY_PARAM_DELAY_MS) == 200, "调整到上界");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DELAY_MS, 1), ASY_ERR_RANGE, "上界+1 原子拒绝");
    CHECK(read_param(ASY_PARAM_DELAY_MS) == 200, "拒绝后仍 200");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DELAY_MS, INT32_MAX), ASY_ERR_RANGE, "正溢出拒绝");
    CHECK(read_param(ASY_PARAM_DELAY_MS) == 200, "正溢出不改值");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DELAY_MS, -200), ASY_OK, "200-200");
    CHECK(read_param(ASY_PARAM_DELAY_MS) == 0, "调整到下界");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DELAY_MS, -1), ASY_ERR_RANGE, "下界-1 原子拒绝");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DELAY_MS, INT32_MIN), ASY_ERR_RANGE, "负溢出拒绝");
    CHECK(read_param(ASY_PARAM_DELAY_MS) == 0, "负溢出不改值");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DELAY_SOUNDS, 3), ASY_OK, "delay_sounds 1→4");
    CHECK(read_param(ASY_PARAM_DELAY_SOUNDS) == 4, "delay_sounds=4");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DETUNE_CENTS, -12), ASY_OK, "detune 12→0");
    CHECK(read_param(ASY_PARAM_DETUNE_CENTS) == 0, "detune=0");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DETUNE_CENTS, 50), ASY_OK, "detune 0→50");
    CHECK(read_param(ASY_PARAM_DETUNE_CENTS) == 50, "detune=50");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DETUNE_CENTS, 1), ASY_ERR_RANGE, "detune 上界拒绝");
    EXPECT_STATUS(asy_adjust_param(ASY_PARAM_DELAY_DECAY, 0), ASY_OK, "delta=0 为合法 no-op");
    CHECK(asy_params_reset() == ASY_OK, "调整后复位");
    for (i = 0; i < (int)ASY_PARAM_COUNT; i++)
        CHECK(read_param((asy_param_id)i) == defs[i], "reset 恢复全部默认");
}

static void test_tables_and_detune_voice(void)
{
    u8 ev[16];
    AsyVoice v;
    const u32 base = 12345678u;
    const AsyParams *p;

    section("定点表 / detune 副本增删");
    CHECK(asy_pitch_ratio[128] == 8192u, "原 Q13 表中心=1.0");
    CHECK(asy_detune_up[0] == 32768u && asy_detune_down[0] == 32768u, "Q15 中心=1.0");
    CHECK(asy_detune_pitch(base, 0) == base, "0 cent 不变步进");
    CHECK(asy_detune_pitch(base, 50) > base, "+50c 升调");
    CHECK(asy_detune_pitch(base, -50) < base, "-50c 降调");
    CHECK(asy_detune_pitch(base, 50) == asy_scale_q15(base, asy_detune_up[50]), "+50c 用 Q15 表");
    CHECK(asy_detune_pitch(base, -50) == asy_scale_q15(base, asy_detune_down[50]), "-50c 用 Q15 表");
    CHECK((u32)asy_pitch_apply(1000000u, 192) > 1900000u, "原音高表仍可升八度");
    CHECK(asy_detune_pitch(ASY_PITCH_INC_MAX, 50) <= ASY_PITCH_INC_MAX, "失谐后仍限幅不溢出");

    CHECK(asy_init() == ASY_OK, "voice 测试前 init");
    asy_params_reset();
    CHECK(asy_set_param(ASY_PARAM_DETUNE_SOUNDS, 3) == ASY_OK, "3 副本");
    CHECK(asy_set_param(ASY_PARAM_DETUNE_CENTS, 50) == ASY_OK, "±50c");
    memset(ev, 0, sizeof ev);
    wr32(ev + 0u, 0u); wr32(ev + 4u, base); wr16(ev + 8u, 100u);
    ev[10] = 69u; ev[11] = 100u; ev[12] = 0u;
    asy_voice_reset(&v);
    asy_voice_start(&v, ev);
    CHECK(v.copies == 3u, "三副本齐奏");
    CHECK(v.phase[0] == 0u && v.phase[1] == 0u && v.phase[2] == 0u, "副本均从零相位起振");
    CHECK(v.inc[0] == asy_detune_pitch(base, -50), "副本0 -50c");
    CHECK(v.inc[1] == base, "三副本中心保持原音高");
    CHECK(v.inc[2] == asy_detune_pitch(base, 50), "副本2 +50c");

    p = asy_params_current();
    CHECK(p->delay_samples == (u16)((160u * FS + 500u) / 1000u),
          "ms→样本用四舍五入（默认 160ms = 3528 样本）");
    CHECK(p->delay_gains[0] == 0u && p->delay_gains[1] == 0u && p->delay_gains[2] == 0u,
          "回声关闭时增益为 0");
    CHECK(asy_params_echo_on(p) == 0u, "默认不启用回声");

    CHECK(asy_set_param(ASY_PARAM_DETUNE_SOUNDS, 2) == ASY_OK, "运行中改为双副本");
    (void)asy_voice_render(&v, 0u);       /* 活跃声部下一样本同步 */
    CHECK(v.copies == 2u, "活跃声部副本数即时同步");
    CHECK(v.inc[0] == asy_detune_pitch(base, -50) &&
          v.inc[1] == asy_detune_pitch(base, 50), "双副本 -D/+D");
    CHECK(asy_set_param(ASY_PARAM_DETUNE_CENTS, 0) == ASY_OK, "运行中 detune 归零");
    (void)asy_voice_render(&v, 1u);
    CHECK(v.copies == 1u, "D=0 退化为单振荡器");
    CHECK(v.inc[0] == base, "关闭后恢复原始步进");
}

static void test_echo_kernel(void)
{
    const AsyParams *p;
    int n;
    u32 D;

    section("回声核：线性幅度 / 有限次数 / 不反馈");
    CHECK(asy_init() == ASY_OK, "echo 测试前 init");
    asy_params_reset();
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, 10) == ASY_OK, "delay=10ms");
    CHECK(asy_set_param(ASY_PARAM_DELAY_DECAY, 75) == ASY_OK, "decay=75%");
    CHECK(asy_set_param(ASY_PARAM_DELAY_SOUNDS, 4) == ASY_OK, "总 4 声 = 原声+3 回声");
    p = asy_params_current();
    D = p->delay_samples;
    CHECK(D == 221u, "10ms*22050 四舍五入 = 221 样本");
    CHECK(p->delay_gains[0] == 24576u && p->delay_gains[1] == 16384u &&
          p->delay_gains[2] == 8192u, "Q15 增益 = 75% / 50% / 25%");
    CHECK(asy_params_echo_on(p) != 0u, "参数齐备时启用");

    /* 脉冲：n=0 干声 100，其后输入 0。只有 n=D/2D/3D 三次回声。 */
    asy_echo_reset();
    for (n = 0; (u32)n <= 4u * D + 2u; n++) {
        i32 out = asy_echo_process(n == 0 ? 100 : 0);
        i32 expect = 0;
        if (n == 0) expect = 100;
        else if ((u32)n == D) expect = 75;
        else if ((u32)n == 2u * D) expect = 50;
        else if ((u32)n == 3u * D) expect = 25;
        CHECK(out == expect, "脉冲回声序列 100 → 75 → 50 → 25 → 0");
    }

    /* 连续干声 100：每层按等差增益相加，不递归放大第三层，不应无限增长。 */
    asy_echo_reset();
    for (n = 0; (u32)n <= 4u * D; n++) {
        i32 out = asy_echo_process(100);
        i32 expect = 100;
        if ((u32)n >= D)  expect += 75;
        if ((u32)n >= 2u * D) expect += 50;
        if ((u32)n >= 3u * D) expect += 25;
        CHECK(out == expect, "连续激励时增益是有界等差和 100/175/225/250");
    }

    /* 最大延迟/最大层数/最大衰减：跨固定环末尾，第三层仍读取正确历史。 */
    asy_params_reset();
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, 200) == ASY_OK, "delay=200ms");
    CHECK(asy_set_param(ASY_PARAM_DELAY_DECAY, 75) == ASY_OK, "decay=75%");
    CHECK(asy_set_param(ASY_PARAM_DELAY_SOUNDS, 4) == ASY_OK, "sounds=4");
    p = asy_params_current();
    D = p->delay_samples;
    CHECK(D == 4410u && D * 3u == ASY_DELAY_RING_SAMPLES, "200ms=4410 样本，三倍恰好环长");
    asy_echo_reset();
    for (n = 0; (u32)n <= 3u * D; n++) {
        i32 out = asy_echo_process(n == 0 ? 100 : 0);
        i32 expect = 0;
        if (n == 0) expect = 100;
        else if ((u32)n == D) expect = 75;
        else if ((u32)n == 2u * D) expect = 50;
        else if ((u32)n == 3u * D) expect = 25;
        CHECK(out == expect, "最大设置跨环边界回声明仍正确");
    }

    /* 间隔改变后清空历史：继续输入应只有干声，不可读到旧 tap。 */
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, 11) == ASY_OK, "运行中改延迟");
    CHECK(asy_echo_process(50) == 50, "结构变更后第一样本仅干声");
    for (n = 1; (u32)n <= 3u * 243u; n++) {
        i32 out = asy_echo_process(0);
        /* 50 在 n=0 写入；新 D=round(11*22.05)=243。
         * 新间隔的 3 层回声都应存在，旧的 221 样本间隔不得再出现。 */
        i32 expect = 0;
        if ((u32)n == 243u)       expect = (50 * (i32)p->delay_gains[0]) >> 15;
        else if ((u32)n == 486u)  expect = (50 * (i32)p->delay_gains[1]) >> 15;
        else if ((u32)n == 729u)  expect = (50 * (i32)p->delay_gains[2]) >> 15;
        CHECK(out == expect, "新间隔只有按 243/486/729 的三个新回声，无旧数据");
    }

    /* 旁路：任一要素关闭，原样返回，不做 PCM 量化/滤波。 */
    asy_params_reset();
    CHECK(asy_echo_process(-321) == -321, "默认关闭逐值原样返回");
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, 0) == ASY_OK, "0ms");
    CHECK(asy_echo_process(123) == 123, "delay=0 旁路");
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, 50) == ASY_OK, "50ms");
    CHECK(asy_set_param(ASY_PARAM_DELAY_DECAY, 0) == ASY_OK, "decay=0");
    CHECK(asy_echo_process(123) == 123, "decay=0 旁路");
    CHECK(asy_set_param(ASY_PARAM_DELAY_DECAY, 50) == ASY_OK, "恢复 decay");
    CHECK(asy_set_param(ASY_PARAM_DELAY_SOUNDS, 1) == ASY_OK, "仅原声");
    CHECK(asy_echo_process(123) == 123, "sounds=1 旁路");
}

static long sum_abs_dev(const u8 *p, u32 n)
{
    long s = 0;
    u32 i;
    for (i = 0u; i < n; i++) {
        int d = (int)p[i] - OUT_MID;
        s += d < 0 ? -d : d;
    }
    return s;
}

static void test_playback_and_effects(void)
{
    u32 len, i, n2 = 2u * FS;
    u8 *base = NULL, *buf = NULL;
    long dev0, dev1;

    section("循环播放 / 纯默认旁路 / 效果集成");
    CHECK(asy_init() == ASY_OK, "播放测试 init");
    len = asy_length_samples();
    base = (u8 *)malloc(len);
    buf = (u8 *)malloc(n2);
    CHECK(base != NULL && buf != NULL, "host 测试缓冲分配");
    if (!base || !buf) { free(base); free(buf); return; }

    for (i = 0u; i < len; i++)
        base[i] = asy_next_sample();
    CHECK(asy_position_samples() == len && asy_passes() == 0u, "第一遍到曲尾、未计新一轮");
    dev0 = sum_abs_dev(base, len);
    CHECK(dev0 > (long)len * 2, "默认渲染不是静音或常量");
    for (i = 0u; i < 512u && base[i] == OUT_MID; i++)
        ;
    CHECK(i < 512u, "起音很快离开中点静音，旋律不是空轨");

    /* 第二次拉取触发环绕，之后应逐样本等于第一遍（默认无噪声音色，效果旁路）。 */
    CHECK(asy_next_sample() == base[0], "环绕后第一样本与第一遍一致");
    CHECK(asy_position_samples() == 1u && asy_passes() == 1u, "环绕计数/pass 正确");
    for (i = 1u; i < len; i++) {
        if (asy_next_sample() != base[i]) {
            CHECK(0, "循环第二遍逐字节等于第一遍");
            break;
        }
    }
    CHECK(i == len, "循环第二遍完整且逐字节一致");
    CHECK(asy_position_samples() == len && asy_passes() == 1u, "第二遍自然到曲尾");

    /* ASY_OK 时重启只清运行时；osc 噪声种子也复位，故必须再现同一输出。 */
    CHECK(asy_restart() == ASY_OK, "restart 保留默认参数");
    for (i = 0u; i < len; i++) {
        if (asy_next_sample() != base[i]) {
            CHECK(0, "restart 后默认渲染逐字节确定");
            break;
        }
    }
    CHECK(i == len, "restart 后默认渲染逐字节确定");
    CHECK(asy_passes() == 0u, "restart 清遍数");

    /* 关闭 loop：放满一遍后返回中点静音且不推进；重新打开能继续循环。 */
    CHECK(asy_set_loop(0) == ASY_OK && asy_looping() == 0u, "关闭 loop");
    CHECK(asy_restart() == ASY_OK, "非循环从头");
    for (i = 0u; i < len; i++)
        (void)asy_next_sample();
    CHECK(asy_position_samples() == len, "非循环到曲尾停下");
    CHECK(asy_next_sample() == OUT_MID && asy_next_sample() == OUT_MID, "非循环曲尾后中点静音");
    CHECK(asy_position_samples() == len && asy_passes() == 0u, "非循环停住不增遍数");
    CHECK(asy_set_loop(1) == ASY_OK, "重新打开 loop");
    CHECK(asy_next_sample() == base[0] && asy_passes() == 1u, "重新开启后从曲尾切入下一遍");
    CHECK(asy_set_loop(2) == ASY_ERR_RANGE && asy_looping() == 1u, "loop 只接受 0/1");

    /* 最大有限回声：默认先录的纯干声不能出现在关闭->开启后的前 D 个样本；
     * 且第一层回声相对干声应有可见影响。 */
    CHECK(asy_params_reset() == ASY_OK, "重置后开最大回声");
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, 200) == ASY_OK, "200ms");
    CHECK(asy_set_param(ASY_PARAM_DELAY_DECAY, 75) == ASY_OK, "75%");
    CHECK(asy_set_param(ASY_PARAM_DELAY_SOUNDS, 4) == ASY_OK, "4 sounds");
    CHECK(asy_restart() == ASY_OK, "回声开启后重置运行时/清历史");
    for (i = 0u; i < n2; i++)
        buf[i] = asy_next_sample();
    for (i = 0u; i < 4410u; i++) {
        if (buf[i] != base[i]) {
            CHECK(0, "开启回声后的第一层延迟到达前仍为干声");
            break;
        }
    }
    CHECK(i == 4410u, "开启回声后前 D 个样本为干净原声");
    {
        int diff = 0;
        for (i = 0u; i < n2; i++) if (buf[i] != base[i]) diff++;
        CHECK(diff > 0, "回声实际改变后续混音");
    }
    CHECK((unsigned)buf[n2 - 1] <= OUT_MAX, "回声输出仍限幅在 u8 范围");

    /* 最大 detune：三副本 ±50c，有变化但平均后不整体放大。 */
    CHECK(asy_params_reset() == ASY_OK, "重置后开最大 detune");
    CHECK(asy_set_param(ASY_PARAM_DETUNE_SOUNDS, 3) == ASY_OK, "3 副本");
    CHECK(asy_set_param(ASY_PARAM_DETUNE_CENTS, 50) == ASY_OK, "±50c");
    CHECK(asy_restart() == ASY_OK, "detune 重启");
    for (i = 0u; i < n2; i++)
        buf[i] = asy_next_sample();
    {
        int diff = 0;
        for (i = 0u; i < n2; i++) if (buf[i] != base[i]) diff++;
        CHECK(diff > 0, "detune 实际改变波形");
    }
    dev0 = sum_abs_dev(base, n2);
    dev1 = sum_abs_dev(buf, n2);
    printf("  info: default dev=%ld, detune3 dev=%ld, ratio=%ld%%\n",
           dev0, dev1, dev0 ? dev1 * 100 / dev0 : 0);
    CHECK(dev1 > dev0 / 4 && dev1 < dev0 * 2 + (long)n2,
          "三副本取平均，不整体变响也没有消失");

    /* 两个效果同时开到各自上界，输出仍只在 0..255，且重启后结果可复现。 */
    CHECK(asy_set_param(ASY_PARAM_DELAY_MS, 200) == ASY_OK, "组合:200ms");
    CHECK(asy_set_param(ASY_PARAM_DELAY_DECAY, 75) == ASY_OK, "组合:75%");
    CHECK(asy_set_param(ASY_PARAM_DELAY_SOUNDS, 4) == ASY_OK, "组合:4 sounds");
    CHECK(asy_restart() == ASY_OK, "组合重启");
    {
        u8 first = 0, again_first = 0;
        int same = 1, clipped = 0;
        for (i = 0u; i < n2; i++) {
            u8 s = asy_next_sample();
            if (i == 0u) first = s;
            if (s == 0u || s == 255u) clipped++;
        }
        CHECK(asy_restart() == ASY_OK, "组合同参再次重启");
        for (i = 0u; i < n2; i++) {
            u8 s = asy_next_sample();
            if (i == 0u) again_first = s;
            (void)s;
        }
        CHECK(again_first == first, "组合同参再次渲染首样本一致");
        CHECK((unsigned)clipped <= n2, "组合输出仍是合法 u8，硬限幅允许发生");
        /* 完整逐字节确定：再跑一遍并与上一轮保存比较。buf 先记录组合第一轮。 */
        CHECK(asy_restart() == ASY_OK, "组合第三轮重启");
        for (i = 0u; i < n2; i++) buf[i] = asy_next_sample();
        CHECK(asy_restart() == ASY_OK, "组合第四轮重启");
        for (i = 0u; i < n2; i++) {
            if (asy_next_sample() != buf[i]) { same = 0; break; }
        }
        CHECK(same, "组合效果两次渲染逐字节相同");
    }

    CHECK(asy_params_reset() == ASY_OK, "关闭效果并恢复默认");
    CHECK(asy_restart() == ASY_OK, "恢复默认重启");
    for (i = 0u; i < n2; i++) {
        if (asy_next_sample() != base[i]) {
            CHECK(0, "关闭效果后重新逐字节等于默认基线");
            break;
        }
    }
    CHECK(i == n2, "关闭效果后重新逐字节等于默认基线");

    /* 带效果跨过真实的 264,611 样本循环边界：第二遍由曲尾触发且保留
     * 有限回声历史；重启后整段（含跨遍尾音）逐字节确定。 */
    {
        const u32 extra = 512u;
        u8 *wet = (u8 *)malloc(len + extra);
        CHECK(wet != NULL, "跨遍效果缓冲分配");
        if (wet) {
            CHECK(asy_params_reset() == ASY_OK, "跨遍测试恢复默认");
            CHECK(asy_set_param(ASY_PARAM_DELAY_SOUNDS, 4) == ASY_OK, "跨遍回声层数");
            CHECK(asy_set_param(ASY_PARAM_DELAY_DECAY, 75) == ASY_OK, "跨遍回声衰减");
            CHECK(asy_set_param(ASY_PARAM_DETUNE_SOUNDS, 2) == ASY_OK, "跨遍双副本");
            CHECK(asy_set_param(ASY_PARAM_DETUNE_CENTS, 10) == ASY_OK, "跨遍±10c");
            CHECK(asy_restart() == ASY_OK, "跨遍测试重启");
            for (i = 0u; i < len + extra; i++)
                wet[i] = asy_next_sample();
            CHECK(asy_position_samples() == extra && asy_passes() == 1u,
                  "带效果真实跨遍后位置/遍数正确");
            CHECK(memcmp(wet, base, 512u) != 0, "带效果输出不同于默认旁路");
            CHECK(asy_restart() == ASY_OK, "带效果再次重启");
            for (i = 0u; i < len + extra; i++) {
                if (asy_next_sample() != wet[i]) {
                    CHECK(0, "带效果跨遍整体可逐字节复现");
                    break;
                }
            }
            CHECK(i == len + extra, "带效果跨遍整体可逐字节复现");
            free(wet);
        }
    }

    CHECK(asy_params_reset() == ASY_OK, "结束前恢复默认参数");
    free(base);
    free(buf);
}

int main(void)
{
    printf("synth 独立单测（不依赖 decoder 路径）\n");
    test_api();
    test_tables_and_detune_voice();
    test_echo_kernel();
    test_playback_and_effects();
    printf("\n%s（%d 项检查，失败 %d）\n", g_failed ? "未通过" : "全部通过",
           g_checked, g_failed);
    return g_failed ? 1 : 0;
}
