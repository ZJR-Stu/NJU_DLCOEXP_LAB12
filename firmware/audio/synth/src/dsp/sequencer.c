/* =============================================================================
 * src/dsp/sequencer.c —— 事件扫描（synth 复用副本；仍为每样本最多启动一个声部）
 * ========================================================================== */
#include "sequencer.h"

void asy_seq_reset(AsyTrackCur *cur, const AsyScoreView *sv)
{
    u8 tr;
    for (tr = 0u; tr < sv->n_tracks; tr++) {
        const u8 *tbl = sv->payload + 16u + 8u * (u32)tr;
        u32 off = rd_u32(tbl + 4);
        cur[tr].ev = sv->payload + off;
        cur[tr].n = rd_u16(tbl);
        cur[tr].i = 0u;
    }
}

void asy_seq_tick(AsyTrackCur *cur, AsyVoice *voices, const AsyScoreView *sv, u32 now)
{
    u8 tr, started = 0u;

    for (tr = 0u; tr < sv->n_tracks; tr++) {
        AsyTrackCur *c = &cur[tr];
        AsyVoice *v = &voices[tr];

        while (c->i < c->n) {
            const u8 *e = c->ev + (u32)c->i * ASY_EV_BYTES;
            if (ASY_EV_T(e) > now)
                break;
            /* 每个样本最多启动一个声部：避免多个 chord note-on 的除法集中在
             * 单采样预算内。当前单旋律资源每样本至多一个事件；此约束仍保留。 */
            if (started)
                return;
            asy_voice_start(v, e);
            c->i++;
            started = 1u;
        }
    }
}
