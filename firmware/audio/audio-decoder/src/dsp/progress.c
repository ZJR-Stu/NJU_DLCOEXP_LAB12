#include "progress.h"

#define CHANGED_SECOND 1u
#define CHANGED_BAR    2u
#define CHANGED_PCT    4u

void progress_init(SynthProgress *p, uint32_t total, uint32_t fs)
{
    uint32_t k;

    p->total = total;
    p->played = 0u;
    p->bar = 0u;
    p->percent = 0u;
    p->seconds = 0u;
    p->minutes = 0u;
    if (!fs) fs = 22050u;
    p->total_seconds = (uint8_t)(total / fs);
    p->total_minutes = (uint8_t)(p->total_seconds / 60u);
    p->total_seconds = (uint8_t)(p->total_seconds % 60u);
    p->next_second = fs;
    for (k = 1u; k <= PROGRESS_BAR_CELLS; k++)
        p->bar_edge[k - 1u] = (k * total + PROGRESS_BAR_CELLS - 1u) / PROGRESS_BAR_CELLS;
    for (k = 1u; k <= PROGRESS_PERCENT_STEPS; k++)
        p->pct_edge[k - 1u] = (k * total + PROGRESS_PERCENT_STEPS - 1u) / PROGRESS_PERCENT_STEPS;
}

uint8_t progress_advance(SynthProgress *p, uint32_t fs)
{
    uint8_t changed = 0u;

    if (p->played < p->total) {
        p->played++;
        if (p->played >= p->next_second) {
            p->seconds++;
            if (p->seconds >= 60u) {
                p->seconds = 0u;
                p->minutes++;
            }
            p->next_second += fs;
            changed |= CHANGED_SECOND;
        }
        while (p->bar < PROGRESS_BAR_CELLS && p->played >= p->bar_edge[p->bar]) {
            p->bar++;
            changed |= CHANGED_BAR;
        }
        while (p->percent < PROGRESS_PERCENT_STEPS && p->played >= p->pct_edge[p->percent]) {
            p->percent++;
            changed |= CHANGED_PCT;
        }
    }
    return changed;
}
