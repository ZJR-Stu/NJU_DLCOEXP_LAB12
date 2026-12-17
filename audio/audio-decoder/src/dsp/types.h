/* =============================================================================
 * src/dsp/types.h —— DSP 侧的公共类型（纯 C，无平台依赖，I8）
 * ========================================================================== */
#ifndef DSP_TYPES_H
#define DSP_TYPES_H

#include <stdint.h>
#include "../config/config.h"
#include "../config/timbres.h"     /* TIMBRES_REC_BYTES：音色记录宽度编译期校验 */

typedef uint8_t  u8;
typedef int8_t   i8;
typedef uint16_t u16;
typedef int16_t  i16;
typedef uint32_t u32;
typedef int32_t  i32;

/* ---------------------------------------------------------------------------
 * 音色记录：24 B，与 TMB1 资源逐字段对应（全 1 字节成员 ⇒ 无填充）
 * docs/stage2-score-format.md §5.2
 * ------------------------------------------------------------------------ */
typedef struct {
    u8  vol;        /* 0..255                                        */
    u8  osc_idx;    /* 0 none/1 sine/2 square/3 tri/4 pulse/5 noise/6 saw */
    i8  penv_oct;   /* 音高包络的八度倍率 -3..3：深度 × 2^oct（仅 kick 在用） */
    i8  rsv2;       /* 保留 0                                          */
    u8  shift;      /* 保留 0                                          */
    u8  venv_en, a, h, d, s, r;   /* AHDSR，单位 ENV_UNIT_MS          */
    u8  penv_en;
    i8  depth;                    /* 1/16 半音，× 2^penv_oct          */
    u8  pa, ph, pd, ps, pr;
    u8  vlfo_en;
    i8  vamt;                     /* 1/128 满量程                     */
    u8  vper;
    u8  plfo_en;
    i8  pamt;                     /* 1/16 半音，× 2^plfo_oct          */
    u8  pper;
} Timb;

typedef char timb_must_be_24_bytes[(sizeof(Timb) == TIMBRES_REC_BYTES) ? 1 : -1];

/* ---------------------------------------------------------------------------
 * 乐谱视图：SCR1 容器解出后的只读入口
 * ------------------------------------------------------------------------ */
typedef struct {
    u32 fs;              /* 自检：必须等于 FS                        */
    u8  n_tracks;
    const u8 *payload;   /* 容器头之后，4 B 对齐                       */
} ScoreView;

/* 事件记录 16 B（docs/stage2-score-format.md §4.2） */
#define EV_BYTES      16u
#define EV_T(e)       rd_u32((e) + 0)
#define EV_INC(e)     rd_u32((e) + 4)
#define EV_DUR(e)     rd_u16((e) + 8)
#define EV_NOTE(e)    ((e)[10])
#define EV_VEL(e)     ((e)[11])
#define EV_TIMBRE(e)  ((e)[12])
#define EV_FLAGS(e)   ((e)[13])

/* 小端读取：不依赖对齐/编译器打包，host 与 RV32I 行为一致 */
static inline u16 rd_u16(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }
static inline u32 rd_u32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

#endif /* DSP_TYPES_H */
