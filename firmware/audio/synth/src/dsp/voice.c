/* =============================================================================
 * src/dsp/voice.c —— 声部合成（synth 独立适配：原算法 + 失谐齐奏）
 *
 * 关闭 detune 时 increment/phase/包络/返回式与原 decoder 路径相同。
 * 启用后：
 *   - 2 副本：-D / +D cents
 *   - 3 副本：-D / 0 / +D cents
 * 每个副本各自推进相位、调用同一个振荡函数；包络与音量 LFO 只算一次，
 * 音高 LFO/包络的公共调制加到各副本上，从而保留失谐关系。
 * 各副本先取平均（Q16 倒数，L=3 固定 21845/65536），再乘音量与包络。
 * ========================================================================== */
#include "voice.h"
#include "osc.h"
#include "tables.h"
#include "params.h"
#include "../config/timbres.h"

#define ASY_TIMBRES_BASE_OFF  20u       /* TMB1 16 B 容器头 + 4 B payload 头 */

/* 平均增益：L=2 用 32768/65536=0.5；L=3 用 21845/65536≈1/3。
 * L=1 不经平均乘法，保持原式 (s*vol*e)>>16 逐字节一致。 */
#define ASY_COPY_NORM2  32768
#define ASY_COPY_NORM3  21845

static const AsyTimb *timbre_get(u8 idx)
{
    if (idx >= ASY_TIMBRES_N)
        idx = 0u;
    return (const AsyTimb *)((const u8 *)asy_timbres_blob
                           + ASY_TIMBRES_BASE_OFF + (u32)idx * ASY_TIMBRES_REC_BYTES);
}

/* 根据当前参数设置本声部的副本数、各副本基础步进；保留已有副本相位。
 * 新增副本从主副本当前相位启动，避免突兀的随机相位；移除副本只丢状态。 */
static void voice_sync_detune(AsyVoice *v, const AsyParams *p)
{
    u8 want = 1u;
    u8 old, k;

    if (p->detune_sounds > 1u && p->detune_cents > 0u)
        want = p->detune_sounds;
    old = v->copies;

    for (k = 0u; k < want; k++) {
        i32 cents = 0;
        if (want > 1u) {
            /* k=0 → -D；k=want-1 → +D；中间副本位于二者之间。
             * want 只可能 2 或 3：差值恰好是整数，无需运行时除法分支。 */
            if (k == 0u)
                cents = -(i32)p->detune_cents;
            else if (k == want - 1u)
                cents = (i32)p->detune_cents;
            else
                cents = 0;
        }
        v->inc[k] = asy_detune_pitch(v->base_inc, cents);
        if (k >= old)
            v->phase[k] = v->phase[0];
    }
    v->copies = want;
    v->detune_epoch = p->detune_epoch;
}

void asy_voice_reset(AsyVoice *v)
{
    u8 k;

    v->active = 0u;
    v->note = v->vel = v->timbre = 0u;
    v->copies = 0u;
    v->end = 0u;
    v->base_inc = 0u;
    v->detune_epoch = 0u;
    for (k = 0u; k < ASY_DETUNE_MAX_SOUNDS; k++) {
        v->phase[k] = 0u;
        v->inc[k] = 0u;
    }
    v->venv.state = ASY_ENV_OFF;
    v->penv.state = ASY_ENV_OFF;
}

void asy_voice_start(AsyVoice *v, const u8 *ev)
{
    const AsyTimb *t = timbre_get(ASY_EV_TIMBRE(ev));
    const AsyParams *p = asy_params_current();

    if (t->osc_idx == 0u) {              /* 静音音色：整声部短路 */
        v->active = 0u;
        v->copies = 0u;
        return;
    }
    v->active    = 1u;
    v->note      = ASY_EV_NOTE(ev);
    v->vel       = ASY_EV_VEL(ev);
    v->timbre    = ASY_EV_TIMBRE(ev);
    v->base_inc  = ASY_EV_INC(ev);
    v->phase[0]  = 0u;                  /* 标准齐奏：所有副本从零相位起振 */
    v->copies    = 0u;                  /* 让 sync 为全部新副本置零相位 */
    v->end       = ASY_EV_T(ev) + (u32)ASY_EV_DUR(ev) * FS / 1000u;
    voice_sync_detune(v, p);

    if (t->venv_en) asy_env_start(&v->venv, t->a,  t->h,  t->d,  t->s,  t->r);
    if (t->penv_en) asy_env_start(&v->penv, t->pa, t->ph, t->pd, t->ps, t->pr);
    if (t->vlfo_en) asy_lfo_start(&v->lv, t->vper);
    if (t->plfo_en) asy_lfo_start(&v->lp, t->pper);
}

i32 asy_voice_render(AsyVoice *v, u32 now)
{
    const AsyTimb *t;
    const AsyParams *p = asy_params_current();
    i32 pm = 0, sacc = 0, s, vol, e;
    u8 k;

    if (!v->active)
        return 0;
    t = timbre_get(v->timbre);

    /* 运行时调 detune 不必停播：下一采样为所有活跃声部同步副本配置。
     * 无平滑/渐变，可能有短暂相位与平均增益跳变（接口文档已声明）。 */
    if (v->detune_epoch != p->detune_epoch)
        voice_sync_detune(v, p);

    if (now >= v->end) {
        asy_env_release(&v->venv);
        asy_env_release(&v->penv);
    }

    /* 公共音高调制，单位 1/16 半音；所有失谐副本一起接受同一调制。 */
    if (t->plfo_en)
        pm += ((i32)t->pamt * ((i32)asy_lfo_next(&v->lp) - 128)) >> 7;
    if (t->penv_en) {
        i32 d = (i32)t->depth + (i32)t->penv_oct * 192;
        pm += (d * (i32)asy_env_tick(&v->penv)) >> 8;
    }

    for (k = 0u; k < v->copies; k++) {
        u32 inc = v->inc[k];
        if (pm)
            inc = asy_pitch_apply(inc, pm);
        v->phase[k] += inc;
        sacc += (i32)asy_osc_render(t->osc_idx, (u8)(v->phase[k] >> 24)) - OUT_MID;
    }
    if (v->copies == 1u) {
        s = sacc;                       /* 原始单振荡器路径，无平均乘法 */
    } else if (v->copies == 2u) {
        s = (sacc * ASY_COPY_NORM2) >> 16;
    } else {
        s = (sacc * ASY_COPY_NORM3) >> 16;
    }

    /* 音量基础 × 力度，再叠加音量 LFO（每声部共享，不随副本增加而变响）。 */
    vol = ((i32)t->vol * (i32)v->vel) >> 7;
    if (t->vlfo_en) {
        vol += ((i32)t->vamt * ((i32)asy_lfo_next(&v->lv) - 128)) >> 7;
        if (vol < 0)        vol = 0;
        else if (vol > 255) vol = 255;
    }

    if (t->venv_en) {
        e = (i32)asy_env_tick(&v->venv);
        if (asy_env_done(&v->venv) || (e == 0 && v->venv.state == ASY_ENV_S))
            v->active = 0u;
    } else {
        e = 255;
        if (now >= v->end)
            v->active = 0u;
    }

    return (s * vol * e) >> 16;
}
