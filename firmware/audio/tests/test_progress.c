#include <stdio.h>
#include <stdint.h>
#include "audio-decoder/src/dsp/progress.h"

static int fails;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void check_curve(uint32_t total, uint32_t fs)
{
    SynthProgress p;
    uint32_t i;
    uint32_t total_sec = total / fs;
    progress_init(&p, total, fs);
    CK(p.played == 0u && p.bar == 0u && p.percent == 0u);
    CK(p.seconds == 0u && p.minutes == 0u);
    CK(p.total_minutes == (uint8_t)(total_sec / 60u));
    CK(p.total_seconds == (uint8_t)(total_sec % 60u));
    for (i = 1u; i <= total; i++) {
        uint8_t changed = progress_advance(&p, fs);
        uint32_t sec = i / fs;
        uint32_t bar = (uint32_t)(((uint64_t)i * PROGRESS_BAR_CELLS) / total);
        uint32_t pct = (uint32_t)(((uint64_t)i * PROGRESS_PERCENT_STEPS) / total);
        CK(p.played == i);
        CK(p.bar == bar);
        CK(p.percent == pct);
        CK(p.minutes == (uint8_t)((sec / 60u) % 256u));
        CK(p.seconds == (uint8_t)(sec % 60u));
        if (changed == 0u) {
            CK(i != total);
        }
    }
    if (total) {
        CK(p.bar == PROGRESS_BAR_CELLS && p.percent == 100u);
    }
    CK(progress_advance(&p, fs) == 0u && p.played == total);
}

int main(void)
{
    printf("progress: division-free advancement against per-sample reference\n");
    check_curve(2712150u, 22050u); /* current decoder + synth score: 123.00 s */
    check_curve(3064950u, 22050u); /* another exact-minute-divisible long score */
    check_curve(250u, 100u);       /* nondivisible by seconds, bar and percent */
    check_curve(12500u, 100u);     /* 2:05, exercises minute carry */
    check_curve(1u, 22050u);
    check_curve(0u, 22050u);
    if (fails) { printf("FAILED %d\n", fails); return 1; }
    printf("PASS progress: 0..L boundaries, 123 s current score, nonmultiples and carry\n");
    return 0;
}
