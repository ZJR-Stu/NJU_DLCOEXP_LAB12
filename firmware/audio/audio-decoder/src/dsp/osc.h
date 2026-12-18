#ifndef DSP_OSC_H
#define DSP_OSC_H

#include "types.h"

/* 8 位相位进，8 位波形出（128 = 中点）；idx 见 osc.c 顶部注释。 */
u8 osc_render(u8 idx, u8 x);
/* 把噪声 LFSR 恢复到固定种子；只在整曲重新开始时调用，不进入逐样本热路径。 */
void osc_reset(void);

#endif /* DSP_OSC_H */
