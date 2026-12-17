/* =============================================================================
 * src/dsp/sequencer.h —— 每轨一个事件游标，摊还 O(1)
 * ========================================================================== */
#ifndef DSP_SEQ_H
#define DSP_SEQ_H

#include "types.h"
#include "voice.h"

typedef struct {
    const u8 *ev;   /* 本轨事件数组基址（4 B 对齐） */
    u16 n;          /* 事件数 */
    u16 i;          /* 下一个待触发事件 */
} TrackCur;

void seq_reset(TrackCur *cur, const ScoreView *sv);
void seq_tick(TrackCur *cur, Voice *voices, const ScoreView *sv, u32 now);

#endif /* DSP_SEQ_H */
