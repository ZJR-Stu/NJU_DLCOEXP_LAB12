/* =============================================================================
 * src/dsp/synth.c —— synth 顶层引擎：音序 → 声部(失谐齐奏) → 混音 → 回声 → 限幅
 *
 * 对外接口在 ../asy.h。本文件是纯计算、拉取式播放；不含 MMIO、键盘或 HAL。
 * 默认效果关闭时，信号算式保持 decoder 的原路径：
 *     acc = Σ voice_render; dry = acc >> MIX_SHIFT; out = clamp(dry + 128)
 * 回声启用时只在 dry 后叠加有限线性负余弦，detune 启用时才增加振荡器副本。
 * ========================================================================== */
#include "../asy.h"
#include "types.h"
#include "sequencer.h"
#include "voice.h"
#include "params.h"
#include "tone.h"
#include "echo.h"
#include "osc.h"
#include "../config/active_score.h"
#include "../config/timbres.h"

#define ASY_SCORE_MAGIC  0x31524353u    /* 'SCR1' */
#define ASY_TMB_MAGIC    0x31424D54u    /* 'TMB1' */

static AsyScoreView g_sv;
static AsyTrackCur  g_cur[VOICES];
static AsyVoice     g_voice[VOICES];
static u8  g_err = 0xFFu;
static u8  g_tracks;
static u8  g_inited;
static u8  g_loop = 1u;
static u32 g_len;
static u32 g_pos;
static u32 g_passes;

static u8 score_load(AsyScoreView *sv, const u32 *blob, u32 blob_bytes, u8 *n_tracks)
{
    const u8 *p = (const u8 *)blob;
    u32 len, magic = rd_u32(p);

    if (magic != ASY_SCORE_MAGIC)              return 1u;
    if (rd_u16(p + 4) != 1u)                   return 2u;
    len = rd_u32(p + 8);
    if (16u + len != blob_bytes)               return 3u;
    if ((len & 3u) != 0u)                      return 3u; /* 4 B 对齐 */

    sv->payload = p + 16u;
    sv->fs      = rd_u32(sv->payload + 4u);
    if (sv->fs != FS)                          return 4u;
    sv->n_tracks = sv->payload[0];
    if (sv->n_tracks == 0u || sv->n_tracks > VOICES) return 5u;
    if (sv->n_tracks != *n_tracks)             return 6u;

    {
        u8 tr;
        for (tr = 0u; tr < sv->n_tracks; tr++) {
            const u8 *tbl = sv->payload + 16u + 8u * (u32)tr;
            u32 off = rd_u32(tbl + 4u);
            u32 n = rd_u16(tbl);
            if (off > len || n > (len - off) / ASY_EV_BYTES)
                return 7u;
        }
    }
    return 0u;
}

static u8 timbres_check(void)
{
    const u8 *p = (const u8 *)asy_timbres_blob;

    if (rd_u32(p) != ASY_TMB_MAGIC)                          return 1u;
    if (rd_u16(p + 4u) != 1u)                               return 2u;
    if (16u + rd_u32(p + 8u) != ASY_TIMBRES_BLOB_BYTES)      return 3u;
    if (p[16] != ASY_TIMBRES_N || p[16] == 0u)              return 4u;
    return 0u;
}

static void runtime_reset(void)
{
    u8 tr;

    asy_echo_reset();
    asy_osc_reset();
    for (tr = 0u; tr < VOICES; tr++)
        asy_voice_reset(&g_voice[tr]);
    if (!g_err)
        asy_seq_reset(g_cur, &g_sv);
    g_pos = 0u;
    g_passes = 0u;
}

asy_status asy_init(void)
{
    u8 tr;
    u32 len = 0u;

    g_inited = 1u;
    g_loop = 1u;                         /* init 的默认：持续循环 */
    g_tracks = ASY_SCORE_N_TRACKS;
    g_err = score_load(&g_sv, asy_score_blob,
                        (u32)ASY_SCORE_BLOB_BYTES, &g_tracks);
    if (!g_err)
        g_err = timbres_check() ? 0x10u : 0u;

    asy_params_init();                   /* 恢复全部效果参数默认并提升版本 */
    asy_tone_legacy_reset();             /* 独立渲染默认；界面随后 asy_bank_enter */
    runtime_reset();

    if (!g_err) {
        for (tr = 0u; tr < g_sv.n_tracks; tr++) {
            u16 i, n = g_cur[tr].n;
            const u8 *ev = g_cur[tr].ev;
            for (i = 0u; i < n; i++) {
                const u8 *e = ev + (u32)i * ASY_EV_BYTES;
                u32 end = ASY_EV_T(e) + (u32)ASY_EV_DUR(e) * FS / 1000u;
                if (end > len)
                    len = end;
            }
        }
    }
    g_len = len;
    return g_err ? ASY_ERR_RESOURCE : ASY_OK;
}

asy_status asy_restart(void)
{
    if (!g_inited)
        return ASY_ERR_STATE;
    runtime_reset();                     /* 参数保留，只清运行时状态 */
    return g_err ? ASY_ERR_RESOURCE : ASY_OK;
}

asy_status asy_set_loop(int32_t enabled)
{
    if (enabled != 0 && enabled != 1)
        return ASY_ERR_RANGE;
    g_loop = (u8)enabled;
    return ASY_OK;
}

u8 asy_looping(void)
{
    return g_loop;
}

u8 asy_error(void)
{
    return g_err;
}

u8 asy_tracks(void)
{
    return g_tracks;
}

u32 asy_length_samples(void)
{
    return g_len;
}

u32 asy_position_samples(void)
{
    return g_pos;
}

u32 asy_passes(void)
{
    return g_passes;
}

u8 asy_active_voices(void)
{
    u8 i, n = 0u;

    if (!g_inited || g_err)
        return 0u;
    for (i = 0u; i < g_tracks; i++)
        n = (u8)(n + g_voice[i].active);
    return n;
}

uint8_t asy_next_sample(void)
{
    i32 acc = 0, dry, with_echo;
    u8 i;

    if (!g_inited || g_err || g_len == 0u)
        return (uint8_t)OUT_MID;

    if (g_pos >= g_len) {
        if (!g_loop)                     /* 非循环模式：曲尾后保持中点静音 */
            return (uint8_t)OUT_MID;
        /* 无缝进入下一遍：声部与音序器回到开头，回声历史刻意保留，
         * 让上一遍末音的有限回声尾音可以叠在下一遍开头（不截断）。
         * 噪声 LFSR 也连续推进，不因循环而重置成每遍一样。 */
        for (i = 0u; i < g_tracks; i++)
            asy_voice_reset(&g_voice[i]);
        asy_seq_reset(g_cur, &g_sv);
        g_pos = 0u;
        g_passes++;
    }

    asy_seq_tick(g_cur, g_voice, &g_sv, g_pos);
    for (i = 0u; i < g_tracks; i++)
        acc += asy_voice_render(&g_voice[i], g_pos);

    dry = acc >> MIX_SHIFT;
    with_echo = asy_echo_process(dry);
    g_pos++;
    return (uint8_t)OUT_CLAMP(with_echo + OUT_MID);
}
