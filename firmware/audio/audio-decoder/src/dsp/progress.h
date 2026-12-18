/* 整曲播放进度：初始化只做一次除法；之后纯整数比较/递增。
 * 进度来自实际交付的 PCM 样本数，不读计时器、不参与 DSP 算式。 */
#ifndef DSP_PROGRESS_H
#define DSP_PROGRESS_H

#include <stdint.h>

#define PROGRESS_BAR_CELLS 32u
#define PROGRESS_PERCENT_STEPS 100u

typedef struct {
    uint32_t total;          /* 一遍样本数 L */
    uint32_t played;         /* 已交付的样本数 0..L */
    uint32_t next_second;    /* 下一个整秒边界（初始化后只 += FS） */
    uint32_t bar_edge[PROGRESS_BAR_CELLS];
    uint32_t pct_edge[PROGRESS_PERCENT_STEPS];
    uint8_t seconds, total_seconds;
    uint8_t minutes, total_minutes;
    uint8_t bar, percent;
} SynthProgress;

/* total 为 synth_length_samples()；所有除法/总时长格式化只在 affine 初始化。 */
void progress_init(SynthProgress *p, uint32_t total, uint32_t fs);
/* 已交付一个样本。返回变化位：bit0=秒，bit1=格，bit2=百分比。 */
uint8_t progress_advance(SynthProgress *p, uint32_t fs);

#endif /* DSP_PROGRESS_H */
