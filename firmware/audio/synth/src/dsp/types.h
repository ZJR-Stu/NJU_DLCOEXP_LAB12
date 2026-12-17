/* =============================================================================
 * src/dsp/types.h —— synth 内部公共类型与 SCR1/TMB1 只读访问器
 *
 * DSP 纯整数，无平台头、无动态分配。所有对外符号带 asy_ 前缀，避免最终和
 * decoder 同时链接时发生符号冲突。
 * ========================================================================== */
#ifndef ASY_DSP_TYPES_H
#define ASY_DSP_TYPES_H

#include <stdint.h>
#include "../config/config.h"
#include "../config/timbres.h"

typedef uint8_t  u8;
typedef int8_t   i8;
typedef uint16_t u16;
typedef int16_t  i16;
typedef uint32_t u32;
typedef int32_t  i32;

/* TMB1 音色记录，24 B，布局与 decoder 兼容。新增效果不修改音色文件。 */
typedef struct {
    u8  vol;
    u8  osc_idx;
    i8  penv_oct;
    i8  rsv2;
    u8  shift;
    u8  venv_en, a, h, d, s, r;
    u8  penv_en;
    i8  depth;
    u8  pa, ph, pd, ps, pr;
    u8  vlfo_en;
    i8  vamt;
    u8  vper;
    u8  plfo_en;
    i8  pamt;
    u8  pper;
} AsyTimb;

typedef char asy_timb_must_be_24_bytes[(sizeof(AsyTimb) == ASY_TIMBRES_REC_BYTES) ? 1 : -1];

typedef struct {
    u32 fs;
    u8  n_tracks;
    const u8 *payload;
} AsyScoreView;

/* SCR1 16 B 事件，与 decoder 的冻结格式相同。 */
#define ASY_EV_BYTES       16u
#define ASY_EV_T(e)        rd_u32((e) + 0)
#define ASY_EV_INC(e)      rd_u32((e) + 4)
#define ASY_EV_DUR(e)      rd_u16((e) + 8)
#define ASY_EV_NOTE(e)     ((e)[10])
#define ASY_EV_VEL(e)      ((e)[11])
#define ASY_EV_TIMBRE(e)   ((e)[12])
#define ASY_EV_FLAGS(e)    ((e)[13])

static inline u16 rd_u16(const u8 *p)
{
    return (u16)(p[0] | (p[1] << 8));
}

static inline u32 rd_u32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

#endif /* ASY_DSP_TYPES_H */
