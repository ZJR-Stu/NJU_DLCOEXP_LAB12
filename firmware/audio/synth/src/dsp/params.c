/* =============================================================================
 * src/dsp/params.c —— 单参数边界、范围元数据、派生回声增益
 *
 * 所有入口共用一张描述表；非法输入绝不修改状态。每样本路径不经过这里。
 * ========================================================================== */
#include "params.h"
#include "echo.h"

static const asy_param_desc g_desc[ASY_PARAM_COUNT] = {
    { 0,   (int32_t)ASY_DELAY_MAX_MS,     (int32_t)ASY_DEFAULT_DELAY_MS,     "ms"    },
    { 1,   (int32_t)ASY_DELAY_MAX_SOUNDS, (int32_t)ASY_DEFAULT_DELAY_SOUNDS, "sounds" },
    { 0,   (int32_t)ASY_DELAY_MAX_DECAY,  (int32_t)ASY_DEFAULT_DELAY_DECAY,  "%"     },
    { 1,   (int32_t)ASY_DETUNE_MAX_SOUNDS,(int32_t)ASY_DEFAULT_DETUNE_SOUNDS,"sounds" },
    { 0,   (int32_t)ASY_DETUNE_MAX_CENTS, (int32_t)ASY_DEFAULT_DETUNE_CENTS, "cents" }
};

static AsyParams g_p;
static u8 g_params_ready;

static int32_t param_read(const AsyParams *p, asy_param_id id)
{
    switch (id) {
    case ASY_PARAM_DELAY_MS:      return (int32_t)p->delay_ms;
    case ASY_PARAM_DELAY_SOUNDS:  return (int32_t)p->delay_sounds;
    case ASY_PARAM_DELAY_DECAY:   return (int32_t)p->delay_decay_pct;
    case ASY_PARAM_DETUNE_SOUNDS: return (int32_t)p->detune_sounds;
    case ASY_PARAM_DETUNE_CENTS:  return (int32_t)p->detune_cents;
    default:                      return 0;
    }
}

/* 只做加法/移位，除以常量只在参数被修改时运行，不在每样本路径。 */
static void params_derive(AsyParams *p)
{
    u32 e = (u32)p->delay_sounds - 1u;    /* 0..3 个额外回声 */
    u32 k;

    p->delay_samples = (u16)(((u32)p->delay_ms * FS + 500u) / 1000u);
    for (k = 0u; k < ASY_DELAY_MAX_ECHOES; k++) {
        if (k >= e || p->delay_decay_pct == 0u) {
            p->delay_gains[k] = 0u;
        } else {
            /* 第 k 次（k=0 是第一层）增益 Q15：
             * decay/100 * (e-k)/e。e=3, decay=75 → 75%, 50%, 25%。 */
            u32 den = 100u * e;
            u32 num = (u32)p->delay_decay_pct * (e - k) * 32768u;
            p->delay_gains[k] = (u16)((num + den / 2u) / den);
        }
    }
}

void asy_params_init(void)
{
    g_p.delay_ms        = (u16)ASY_DEFAULT_DELAY_MS;
    g_p.delay_sounds    = (u8)ASY_DEFAULT_DELAY_SOUNDS;
    g_p.delay_decay_pct = (u8)ASY_DEFAULT_DELAY_DECAY;
    g_p.detune_sounds   = (u8)ASY_DEFAULT_DETUNE_SOUNDS;
    g_p.detune_cents    = (u8)ASY_DEFAULT_DETUNE_CENTS;
    g_p.detune_epoch++;
    if (g_p.detune_epoch == 0u)
        g_p.detune_epoch = 1u;
    params_derive(&g_p);
    g_params_ready = 1u;
}

const AsyParams *asy_params_current(void)
{
    if (!g_params_ready)
        asy_params_init();
    return &g_p;
}

u8 asy_params_echo_on(const AsyParams *p)
{
    return (u8)(p->delay_ms > 0u && p->delay_sounds >= 2u &&
                p->delay_decay_pct > 0u && p->delay_samples > 0u);
}

const asy_param_desc *asy_param_desc_of(asy_param_id id)
{
    if ((int32_t)id < 0 || (int32_t)id >= (int32_t)ASY_PARAM_COUNT)
        return (const asy_param_desc *)0;
    return &g_desc[(int32_t)id];
}

asy_status asy_get_param(asy_param_id id, int32_t *out)
{
    if (!out)
        return ASY_ERR_NULL;
    if ((int32_t)id < 0 || (int32_t)id >= (int32_t)ASY_PARAM_COUNT)
        return ASY_ERR_PARAM;
    *out = param_read(asy_params_current(), id);
    return ASY_OK;
}

asy_status asy_set_param(asy_param_id id, int32_t value)
{
    const asy_param_desc *d = asy_param_desc_of(id);
    const AsyParams *cur;
    u8 was_echo, now_echo, structural = 0u;

    if (!d)
        return ASY_ERR_PARAM;
    if (value < d->min || value > d->max)
        return ASY_ERR_RANGE;             /* 不 clamp，不触碰旧值 */

    cur = asy_params_current();
    if (param_read(cur, id) == value)
        return ASY_OK;                    /* 幂等，不导致回声重启 */

    was_echo = asy_params_echo_on(cur);
    switch (id) {
    case ASY_PARAM_DELAY_MS:
        g_p.delay_ms = (u16)value;
        structural = 1u;
        break;
    case ASY_PARAM_DELAY_SOUNDS:
        g_p.delay_sounds = (u8)value;
        structural = 1u;
        break;
    case ASY_PARAM_DELAY_DECAY:
        g_p.delay_decay_pct = (u8)value;
        break;
    case ASY_PARAM_DETUNE_SOUNDS:
        g_p.detune_sounds = (u8)value;
        g_p.detune_epoch++;
        if (g_p.detune_epoch == 0u) g_p.detune_epoch = 1u;
        break;
    case ASY_PARAM_DETUNE_CENTS:
        g_p.detune_cents = (u8)value;
        g_p.detune_epoch++;
        if (g_p.detune_epoch == 0u) g_p.detune_epoch = 1u;
        break;
    default:
        return ASY_ERR_PARAM;
    }
    params_derive(&g_p);
    now_echo = asy_params_echo_on(&g_p);
    /* 间隔/层数改变不能沿用旧历史；从关闭切入开启或反向也清历史。
     * 仅调 decay 且回声仍开启时保留环形线，下一层的增益立刻用新值。 */
    if (structural || was_echo != now_echo)
        asy_echo_reset();
    return ASY_OK;
}

asy_status asy_adjust_param(asy_param_id id, int32_t delta)
{
    const asy_param_desc *d = asy_param_desc_of(id);
    int32_t cur;

    if (!d)
        return ASY_ERR_PARAM;
    cur = param_read(asy_params_current(), id);
    /* 所有中间量均在 int32_t 内：desc 只含 0..200，先对 delta 检查，
     * 不计算 cur+delta 直到确认绝不溢出。 */
    if (delta > 0) {
        if (delta > d->max - cur)
            return ASY_ERR_RANGE;
    } else if (delta < 0) {
        if (delta < d->min - cur)
            return ASY_ERR_RANGE;
    }
    return asy_set_param(id, cur + delta);
}

asy_status asy_params_reset(void)
{
    asy_params_init();
    asy_echo_reset();
    return ASY_OK;
}
