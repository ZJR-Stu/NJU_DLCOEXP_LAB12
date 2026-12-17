/* =============================================================================
 * src/dsp/sequencer.h —— 每轨事件游标（synth 独立副本，摊还 O(1)）
 * ========================================================================== */
#ifndef ASY_DSP_SEQUENCER_H
#define ASY_DSP_SEQUENCER_H

#include "types.h"
#include "voice.h"

typedef struct {
    const u8 *ev;
    u16 n;
    u16 i;
} AsyTrackCur;

void asy_seq_reset(AsyTrackCur *cur, const AsyScoreView *sv);
void asy_seq_tick(AsyTrackCur *cur, AsyVoice *voices, const AsyScoreView *sv, u32 now);

#endif /* ASY_DSP_SEQUENCER_H */
