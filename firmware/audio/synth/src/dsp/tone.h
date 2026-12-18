/* 运行时音色库：18 条原库音色 + 最多 32 槽，全部驻留可写 RAM。
 *
 * 生成的 TMB1 仍作只读校验/兼容资源；真正的发声音色来自本模块。
 * 编辑只改变工作副本；save 才写音色库。当前音符使用 note-on 时的快照，
 * 因此在一个音符中途改参数不会改写它已经预计算的 ENV/LFO。 */
#ifndef ASY_DSP_TONE_H
#define ASY_DSP_TONE_H

#include "types.h"
#include "../asy.h"

#define ASY_TONE_SLOTS      32u
#define ASY_TONE_NAME_BYTES 16u
#define ASY_TONE_FIELDS     22u
#define ASY_TONE_DRAFT      255u

typedef enum {
    ASY_TONE_VOL = 0,
    ASY_TONE_OSC,
    ASY_TONE_VENV_EN, ASY_TONE_VENV_A, ASY_TONE_VENV_H,
    ASY_TONE_VENV_D,  ASY_TONE_VENV_S, ASY_TONE_VENV_R,
    ASY_TONE_PENV_EN, ASY_TONE_PENV_DEPTH, ASY_TONE_PENV_OCT,
    ASY_TONE_PENV_A,  ASY_TONE_PENV_H, ASY_TONE_PENV_D,
    ASY_TONE_PENV_S,  ASY_TONE_PENV_R,
    ASY_TONE_VLFO_EN, ASY_TONE_VLFO_AMT, ASY_TONE_VLFO_PERIOD,
    ASY_TONE_PLFO_EN, ASY_TONE_PLFO_AMT, ASY_TONE_PLFO_PERIOD
} asy_tone_field;

typedef struct {
    AsyTimb timb;                       /* 24 B，沿用 TMB1 字段布局 */
    char name[ASY_TONE_NAME_BYTES];     /* 最长 15 个可见 ASCII + NUL */
} AsyToneSlot;

typedef char asy_tone_slot_size_check[(sizeof(AsyToneSlot) ==
                                      sizeof(AsyTimb) + ASY_TONE_NAME_BYTES) ? 1 : -1];

/* 生成的 .data 初始库：前 18 槽是原库，余下 14 槽全零。 */
extern AsyToneSlot asy_tonebank[ASY_TONE_SLOTS];

const AsyTimb *asy_tone_current(void);   /* 可编辑的工作副本 */
const AsyTimb *asy_tone_playing(void);   /* 最近一个 note-on 的快照 */
void asy_tone_latch(void);               /* 仅由 voice_start 调用 */
void asy_tone_legacy_reset(void);        /* asy_init 的兼容默认，不碰已保存库 */

asy_status asy_tone_get(asy_tone_field id, int32_t *out);
asy_status asy_tone_set(asy_tone_field id, int32_t value);
asy_status asy_tone_adjust(asy_tone_field id, int32_t delta);

/* UI 生命周期。enter 在 asy_init 后调用：首次进入新建方波持续音色，
 * 有已选定的保存音色则从 .data 取回它；退出时未保存的工作副本自动丢弃。 */
void asy_bank_enter(void);
asy_status asy_bank_new(void);
asy_status asy_bank_save(const char *name, unsigned len);
asy_status asy_bank_activate(unsigned entry);
unsigned asy_bank_saved_count(void);
unsigned asy_bank_entry_count(void);
unsigned asy_bank_selected_entry(void);
unsigned asy_bank_slot_of_entry(unsigned entry);
const char *asy_bank_name(unsigned slot);
int asy_tone_dirty(void);
int asy_tone_draft(void);

#endif /* ASY_DSP_TONE_H */
