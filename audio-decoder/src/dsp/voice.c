/* =============================================================================
 * src/dsp/voice.c —— 声部合成
 *
 * 每样本：相位加 → 振荡 → 音量(vel/env/lfo) → 乘 → 输出 ±126。
 * 使能位短路：osc=0 / venv=0 / vlfo=0 / penv=0 / plfo=0 时对应步骤完全跳过。
 * ========================================================================== */
#include "voice.h"
#include "osc.h"
#include "tables.h"
#include "../config/timbres.h"

/* TMB1: 16 B 容器头 + 4 B payload 头，之后每 24 B 一条 */
#define TIMBRES_BASE_OFF  20u

static const Timb *timbre_get(u8 idx)
{
    if (idx >= TIMBRES_N)
        idx = 0;
    return (const Timb *)((const u8 *)timbres_blob
                          + TIMBRES_BASE_OFF + (u32)idx * TIMBRES_REC_BYTES);
}

void voice_reset(Voice *v)
{
    v->active = 0;
    v->phase = 0;
    v->phase_inc = 0;
    v->end = 0;
    v->note = v->vel = v->timbre = 0;
    v->venv.state = ENV_OFF;
    v->penv.state = ENV_OFF;
}

void voice_start(Voice *v, const u8 *ev)
{
    const Timb *t = timbre_get(EV_TIMBRE(ev));

    if (t->osc_idx == 0) {          /* 静音音色：整声部短路 */
        v->active = 0;
        return;
    }
    v->active    = 1;
    v->note      = EV_NOTE(ev);
    v->vel       = EV_VEL(ev);
    v->timbre    = EV_TIMBRE(ev);
    v->phase_inc = EV_INC(ev);
    v->phase     = 0;
    v->end       = EV_T(ev) + (u32)EV_DUR(ev) * FS / 1000u;

    if (t->venv_en) env_start(&v->venv, t->a,  t->h,  t->d,  t->s,  t->r);
    if (t->penv_en) env_start(&v->penv, t->pa, t->ph, t->pd, t->ps, t->pr);
    if (t->vlfo_en) lfo_start(&v->lv, t->vper);
    if (t->plfo_en) lfo_start(&v->lp, t->pper);
}

i32 voice_render(Voice *v, u32 now)
{
    const Timb *t;
    i32 pm = 0, s, vol, e;
    u32 inc;

    if (!v->active)
        return 0;
    t = timbre_get(v->timbre);

    if (now >= v->end) {
        env_release(&v->venv);
        env_release(&v->penv);
    }

    /* ---- 音高调制：LFO + 音高包络，单位 1/16 半音（包络另带八度倍率） ---- */
    if (t->plfo_en)
        pm += ((i32)t->pamt * ((i32)lfo_next(&v->lp) - 128)) >> 7;
    if (t->penv_en) {
        /* 深度（1/16 半音）= depth + 192×oct，再按包络电平缩放：电平 0 → 无偏移 */
        i32 d = (i32)t->depth + (i32)t->penv_oct * 192;
        pm += (d * (i32)env_tick(&v->penv)) >> 8;
    }

    inc = v->phase_inc;
    if (pm)
        inc = pitch_apply(inc, pm);
    v->phase += inc;

    /* ---- 振荡 ---- */
    s = (i32)osc_render(t->osc_idx, (u8)(v->phase >> 24)) - OUT_MID;

    /* ---- 音量：基础 × 力度，再叠加 LFO ---- */
    vol = ((i32)t->vol * (i32)v->vel) >> 7;
    if (t->vlfo_en) {
        vol += ((i32)t->vamt * ((i32)lfo_next(&v->lv) - 128)) >> 7;
        if (vol < 0)        vol = 0;
        else if (vol > 255) vol = 255;
    }

    /* ---- 音量包络 ---- */
    if (t->venv_en) {
        e = (i32)env_tick(&v->venv);
        /* s=0 的音色衰减到底就收工（省掉后续采样里白跑的振荡/LFO） */
        if (env_done(&v->venv) || (e == 0 && v->venv.state == ENV_S))
            v->active = 0;
    } else {
        e = 255;
        if (now >= v->end)
            v->active = 0;          /* 无包络 → 到点硬停 */
    }

    return (s * vol * e) >> 16;     /* ±126 */
}

