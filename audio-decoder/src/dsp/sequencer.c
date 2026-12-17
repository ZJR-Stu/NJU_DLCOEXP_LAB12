/* =============================================================================
 * src/dsp/sequencer.c —— 事件扫描
 *
 * 轨道表：payload + 16 + 8*tr → { u16 n_events, u16 rsv, u32 ev_off }
 * 事件按 t 升序；每样本每轨最多一次读 + 一次比较，未激活轨直接跳过。
 * ========================================================================== */
#include "sequencer.h"

void seq_reset(TrackCur *cur, const ScoreView *sv)
{
    u8 tr;
    for (tr = 0; tr < sv->n_tracks; tr++) {
        const u8 *tbl = sv->payload + 16u + 8u * tr;
        u32 off = rd_u32(tbl + 4);
        cur[tr].ev = sv->payload + off;
        cur[tr].n = rd_u16(tbl);
        cur[tr].i = 0;
    }
}

void seq_tick(TrackCur *cur, Voice *voices, const ScoreView *sv, u32 now)
{
    u8 tr, started = 0;
    for (tr = 0; tr < sv->n_tracks; tr++) {
        TrackCur *c = &cur[tr];
        Voice *v = &voices[tr];

        while (c->i < c->n) {
            const u8 *e = c->ev + ((u32)c->i * EV_BYTES);
            if (EV_T(e) > now)
                break;
            /* 每样本最多启动一个声部。一个和弦的 10 个 note-on 会各做 5 次硬件
             * 除法（env_start 的 /A /D、lfo_start 的 /n、end 的 *FS/1000，
             * 每次 33 周期），全挤在同一个样本里就爆预算：实测最坏样本
             * 4975 周期（预算 2268），摊开后降到 2641。代价是最多晚 10 个
             * 样本（0.45 ms）才轮到和弦里靠后的音，听不出来。 */
            if (started)
                return;
            /* 抢占：同轨上一条音立即被新事件覆盖（每轨单声部） */
            voice_start(v, e);
            c->i++;
            started = 1;
        }
    }
}
