/* =============================================================================
 * src/dsp/osc.c —— 振荡函数固定集合（docs/stage2-score-format.md §10）
 *
 *  0 none 静音 | 1 sine（与 LFO 共用表）| 2 square（1/8 周期二次平滑）
 *  3 triangle（允许跳变）| 4 pulse（占空比 1/3，同样平滑）| 5 noise（LFSR）
 *  6 saw（线性上升，跳变处用与 square 相同的两段对称二次函数平滑）
 *
 * 输入 8 位相位，输出 8 位波形（128 = 中点）。全整数、无分支表、无浮点。
 * 形状旋钮在 src/config/config.h。
 * ========================================================================== */
#include "types.h"
#include "tables.h"

#define OSC_W   (256u >> OSC_SQ_EDGE_SHIFT)   /* 方波/偏方波边沿宽度（相位单位） */
#define OSC_SW  (256u >> OSC_SAW_EDGE_SHIFT)  /* 锯齿边沿宽度（单独可调）       */
#define OSC_SE  (256u - OSC_SW)               /* 锯齿：线性段终点（跳变起点）   */
#define OSC_B   ((256u * OSC_PULSE_DUTY_NUM) / OSC_PULSE_DUTY_DEN)  /* 偏方波边界 */
/* 锯齿线性段的斜率：把 0..OSC_SE-1 映射到 0..255（编译期常数，无运行时除法） */
#define OSC_SAW_RECIP  (((255u << 8) / (OSC_SE - 1)) + 1u)
/* 锯齿边沿的相位缩放：把 0..OSC_SW-1 映射到 0..255，
 * 保证最后一个相位恰好撞到 255（否则边沿回不到 0，周期末端留 1 LSB 台阶）*/
#define OSC_SAW_EDGE_RECIP (((255u << 8) / (OSC_SW - 1u)) + 1u)

#if (OSC_SW < 2u) || (OSC_SW > 128u)
#  error "OSC_SAW_EDGE_SHIFT 必须在 1..7 之间（边沿宽度 2..128 相位单位）"
#endif

/* 两段对称抛物线：t<128 上升，t>=128 为镜像。中点导数一致 → C¹ 连续。 */
static inline u8 osc_ease(u8 t)
{
    if (t < 128) {
        u16 v = (u16)t * t;
        return (u8)(v >> 7);
    } else {
        u16 m = (u16)(255 - t);
        u16 v = m * m;
        return (u8)(255 - (v >> 7));
    }
}

/* 噪声状态：全局一份，种子来自 config（固定 ⇒ 满足 I9 确定性） */
static u16 g_lfsr = OSC_NOISE_SEED;

void osc_reset(void)
{
    g_lfsr = OSC_NOISE_SEED;
}

u8 osc_render(u8 idx, u8 x)
{
    switch (idx) {
    case 1:                                    /* 正弦：表查 */
        return g_sine[x];

    case 2:                                    /* 方波：高 [0,128)，低 [128,256) */
        if (x < OSC_W)
            return osc_ease((u8)(x << OSC_SQ_EDGE_SHIFT));
        if (x < 128)
            return 255;
        if (x < 128 + OSC_W)
            return (u8)(255 - osc_ease((u8)((x - 128) << OSC_SQ_EDGE_SHIFT)));
        return 0;

    case 3:                                    /* 三角：线性折返，峰值跳变 */
        return (x < 128) ? (u8)(x << 1) : (u8)((255 - x) << 1);

    case 4:                                    /* 偏方波：高 [0,B)，B = 1/3 周期 */
        if (x < OSC_W)
            return osc_ease((u8)(x << OSC_SQ_EDGE_SHIFT));
        if (x < OSC_B)
            return 255;
        if (x < OSC_B + OSC_W)
            return (u8)(255 - osc_ease((u8)((x - OSC_B) << OSC_SQ_EDGE_SHIFT)));
        return 0;

    case 5:                                    /* 噪声：xorshift16，取高字节 */
        g_lfsr ^= (u16)(g_lfsr << 7);
        g_lfsr ^= (u16)(g_lfsr >> 9);
        g_lfsr ^= (u16)(g_lfsr << 8);
        return (u8)(g_lfsr >> 8);

    case 6:                                    /* 锯齿：线性上升 → 跳变处平滑回落 */
        if (x < OSC_SE)
            return (u8)(((u32)x * OSC_SAW_RECIP) >> 8);   /* 0 → 255 线性 */
        {
            /* 边沿相位缩放到 0..255，末端正好 255 → osc_ease 回到 0，无 LSB 台阶 */
            u32 t = ((u32)(x - OSC_SE) * OSC_SAW_EDGE_RECIP) >> 8;
            if (t > 255u)
                t = 255u;
            return (u8)(255u - osc_ease((u8)t));
        }

    default:                                   /* 0 = 静音，以及越界兜底 */
        return OUT_MID;
    }
}
