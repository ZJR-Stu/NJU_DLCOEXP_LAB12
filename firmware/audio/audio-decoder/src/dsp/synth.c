/* =============================================================================
 * src/dsp/synth.c —— 每样本流水线：音序 → 声部 → 混音 → 硬限幅
 *
 * 资源校验（本轮按你的答复不做 CRC 上电校验）：只查 magic/version/长度/
 * 采样率/轨数，任何一项不符即置错误码，synth_sample 输出中点静音。
 * ========================================================================== */
#include "synth.h"
#include "osc.h"
#include "sequencer.h"
#include "voice.h"
#include "../config/active_score.h"
#include "../config/timbres.h"

#define SCORE_MAGIC  0x31524353u
#define TMB_MAGIC    0x31424D54u

static ScoreView g_sv;
static TrackCur  g_cur[VOICES];
static Voice     g_voice[VOICES];
static u8        g_err;
static u8        g_tracks;
static u32       g_len;      /* 全曲长度（样本）= max(t + dur)，synth_init 时算一次 */

static u8 score_load(ScoreView *sv, const u32 *blob, u32 blob_bytes, u8 *n_tracks)
{
    const u8 *p = (const u8 *)blob;
    u32 len, magic = rd_u32(p);

    if (magic != SCORE_MAGIC)              return 1;
    if (rd_u16(p + 4) != 1u)               return 2;   /* version */
    len = rd_u32(p + 8);
    if (16u + len != blob_bytes)           return 3;   /* 总长一致 */

    sv->payload = p + 16u;
    sv->fs      = rd_u32(sv->payload + 4);
    if (sv->fs != FS)                      return 4;   /* 采样率一致 */
    sv->n_tracks = sv->payload[0];
    if (sv->n_tracks == 0 || sv->n_tracks > VOICES) return 5;
    if (sv->n_tracks != *n_tracks)         return 6;   /* 头文件与资源一致 */

    /* 每条轨的事件数组必须落在 payload 内 */
    {
        u8 tr;
        for (tr = 0; tr < sv->n_tracks; tr++) {
            const u8 *tbl = sv->payload + 16u + 8u * tr;
            u32 off = rd_u32(tbl + 4);
            u32 n   = rd_u16(tbl);
            if (off + n * EV_BYTES > len)
                return 7;
        }
    }
    return 0;
}

static u8 timbres_check(void)
{
    const u8 *p = (const u8 *)timbres_blob;
    if (rd_u32(p) != TMB_MAGIC)                 return 1;
    if (rd_u16(p + 4) != 1u)                    return 2;
    if (16u + rd_u32(p + 8) != TIMBRES_BLOB_BYTES) return 3;
    if (p[16] != TIMBRES_N || p[16] == 0)       return 4;
    return 0;
}

void synth_init(void)
{
    u8 tr;
    osc_reset();                        /* 重播从同一确定性状态开始（含噪声） */
    g_tracks = SCORE_N_TRACKS;
    g_err = score_load(&g_sv, SCORE_BLOB,
                        (u32)SCORE_BLOB_WORDS * 4u, &g_tracks);
    if (!g_err)
        g_err = timbres_check() ? 0x10 : 0;

    for (tr = 0; tr < VOICES; tr++)
        voice_reset(&g_voice[tr]);
    if (!g_err)
        seq_reset(g_cur, &g_sv);

    /* 全曲长度 = 最后一个事件的结束点；渲染/导出按它来，换曲不用改 Makefile */
    g_len = 0;
    if (!g_err) {
        for (tr = 0; tr < g_sv.n_tracks; tr++) {
            u16 i, n = g_cur[tr].n;
            const u8 *ev = g_cur[tr].ev;
            for (i = 0; i < n; i++) {
                const u8 *e = ev + (u32)i * EV_BYTES;
                u32 end = EV_T(e) + (u32)EV_DUR(e) * FS / 1000u;
                if (end > g_len)
                    g_len = end;
            }
        }
    }
}

u8 synth_error(void)   { return g_err; }
u8 synth_tracks(void)  { return g_tracks; }
u32 synth_length_samples(void) { return g_len; }

u8 synth_active_voices(void)
{
    u8 i, n = 0;
    for (i = 0; i < VOICES; i++)
        n = (u8)(n + g_voice[i].active);
    return n;
}

u8 synth_sample(u32 n)
{
    i32 acc = 0;
    u8 i;

    if (g_err)
        return OUT_MID;

    seq_tick(g_cur, g_voice, &g_sv, n);

    for (i = 0; i < g_tracks; i++)
        acc += voice_render(&g_voice[i], n);

    acc >>= MIX_SHIFT;
    acc += OUT_MID;
    return (u8)OUT_CLAMP(acc);
}
