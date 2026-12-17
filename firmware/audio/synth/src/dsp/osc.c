/* =============================================================================
 * src/dsp/osc.c —— 固定振荡集合：none/sine/square/triangle/pulse/noise/saw
 *
 * 复用 decoder 的波形数学，仅加符号前缀并显式提供噪声复位；detune 启用时
 * 同一套函数会按副本各自相位多调用几次，不引入新波形或浮点。
 * ========================================================================== */
#include "types.h"
#include "tables.h"
#include "osc.h"

#define OSC_W   (256u >> OSC_SQ_EDGE_SHIFT)
#define OSC_SW  (256u >> OSC_SAW_EDGE_SHIFT)
#define OSC_SE  (256u - OSC_SW)
#define OSC_B   ((256u * OSC_PULSE_DUTY_NUM) / OSC_PULSE_DUTY_DEN)
#define OSC_SAW_RECIP  (((255u << 8) / (OSC_SE - 1u)) + 1u)
#define OSC_SAW_EDGE_RECIP (((255u << 8) / (OSC_SW - 1u)) + 1u)

#if (OSC_SW < 2u) || (OSC_SW > 128u)
#  error "OSC_SAW_EDGE_SHIFT 必须在 1..7 之间（边沿宽度 2..128 相位单位）"
#endif

static inline u8 asy_osc_ease(u8 t)
{
    if (t < 128u) {
        u16 v = (u16)t * t;
        return (u8)(v >> 7);
    } else {
        u16 m = (u16)(255u - t);
        u16 v = m * m;
        return (u8)(255u - (v >> 7));
    }
}

/* 噪声状态为全局一份；asy_osc_reset 在 init/restart 显式恢复种子。 */
static u16 g_osc_lfsr = OSC_NOISE_SEED;

void asy_osc_reset(void)
{
    g_osc_lfsr = OSC_NOISE_SEED;
}

u8 asy_osc_render(u8 idx, u8 x)
{
    switch (idx) {
    case 1:
        return asy_sine[x];

    case 2:
        if (x < OSC_W)
            return asy_osc_ease((u8)(x << OSC_SQ_EDGE_SHIFT));
        if (x < 128u)
            return 255u;
        if (x < 128u + OSC_W)
            return (u8)(255u - asy_osc_ease((u8)((x - 128u) << OSC_SQ_EDGE_SHIFT)));
        return 0u;

    case 3:
        return (x < 128u) ? (u8)(x << 1) : (u8)((255u - x) << 1);

    case 4:
        if (x < OSC_W)
            return asy_osc_ease((u8)(x << OSC_SQ_EDGE_SHIFT));
        if (x < OSC_B)
            return 255u;
        if (x < OSC_B + OSC_W)
            return (u8)(255u - asy_osc_ease((u8)((x - OSC_B) << OSC_SQ_EDGE_SHIFT)));
        return 0u;

    case 5:
        g_osc_lfsr ^= (u16)(g_osc_lfsr << 7);
        g_osc_lfsr ^= (u16)(g_osc_lfsr >> 9);
        g_osc_lfsr ^= (u16)(g_osc_lfsr << 8);
        return (u8)(g_osc_lfsr >> 8);

    case 6:
        if (x < OSC_SE)
            return (u8)(((u32)x * OSC_SAW_RECIP) >> 8);
        {
            u32 t = ((u32)(x - OSC_SE) * OSC_SAW_EDGE_RECIP) >> 8;
            if (t > 255u)
                t = 255u;
            return (u8)(255u - asy_osc_ease((u8)t));
        }

    default:
        return OUT_MID;
    }
}
