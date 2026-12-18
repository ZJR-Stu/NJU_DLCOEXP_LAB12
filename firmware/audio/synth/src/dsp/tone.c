/* 运行时音色工作副本 + 命名 .data 音色库。热路径只读指针/24 B 快照。 */
#include "tone.h"

typedef struct { int16_t min, max; } ToneRange;
static const ToneRange g_range[ASY_TONE_FIELDS] = {
    { 0, 255 },     /* vol */
    { 0, 6 },       /* osc */
    { 0, 1 }, { 0, 255 }, { 0, 255 }, { 0, 255 }, { 0, 255 }, { 0, 255 },
    { 0, 1 }, { -128, 127 }, { -3, 3 },
    { 0, 255 }, { 0, 255 }, { 0, 255 }, { 0, 255 }, { 0, 255 },
    { 0, 1 }, { -128, 127 }, { 0, 255 },
    { 0, 1 }, { -128, 127 }, { 0, 255 }
};

/* 独立渲染入口仍从这个未命名前保持原 decoder 的默认音色；界面在 asy_init
 * 后调用 asy_bank_enter()，首次进入装入新建方波持续音色。 */
static AsyTimb g_work = {
    .vol = 150, .osc_idx = 3, .penv_oct = 0, .rsv2 = 0, .shift = 0,
    .venv_en = 1, .a = 3, .h = 0, .d = 250, .s = 0, .r = 3,
    .penv_en = 0, .depth = 0, .pa = 0, .ph = 0, .pd = 128, .ps = 0, .pr = 0,
    .vlfo_en = 0, .vamt = 0, .vper = 0, .plfo_en = 0, .pamt = 0, .pper = 0
};
static AsyTimb g_playing;
static char g_work_name[ASY_TONE_NAME_BYTES];
/* 以下状态显式初始化，位于可写 .data。0xFF = 还没有保存过的当前音色。 */
static u8 g_selected = ASY_TONE_DRAFT;
static u8 g_target = 18u;
static u8 g_draft;
static u8 g_dirty;

const AsyTimb *asy_tone_current(void) { return &g_work; }
const AsyTimb *asy_tone_playing(void) { return &g_playing; }
void asy_tone_latch(void) { g_playing = g_work; }

static void default_new(AsyTimb *t)
{
    *t = (AsyTimb){ 0 };
    t->vol = 150;
    t->osc_idx = 2u;                 /* square */
    t->venv_en = 1u;
    t->a = 1u;                       /* 4 ms */
    t->h = 0u;
    t->d = 0u;
    t->s = 255u;                     /* sustain 满电平，方波持续 */
    t->r = 2u;                       /* 8 ms */
    /* pitch ENV、两个 LFO 均关闭；音高 ENV 的存储字段清零。 */
}

void asy_tone_legacy_reset(void)
{
    static const AsyTimb legacy = {
        .vol = 150, .osc_idx = 3, .penv_oct = 0, .rsv2 = 0, .shift = 0,
        .venv_en = 1, .a = 3, .h = 0, .d = 250, .s = 0, .r = 3,
        .penv_en = 0, .depth = 0, .pa = 0, .ph = 0, .pd = 128, .ps = 0, .pr = 0,
        .vlfo_en = 0, .vamt = 0, .vper = 0, .plfo_en = 0, .pamt = 0, .pper = 0
    };
    g_work = legacy;
    g_work_name[0] = 0;
    g_draft = 0u;
    g_dirty = 0u;
}

static int32_t field_read(const AsyTimb *t, asy_tone_field id)
{
    switch (id) {
    case ASY_TONE_VOL: return t->vol;
    case ASY_TONE_OSC: return t->osc_idx;
    case ASY_TONE_VENV_EN: return t->venv_en;
    case ASY_TONE_VENV_A: return t->a;
    case ASY_TONE_VENV_H: return t->h;
    case ASY_TONE_VENV_D: return t->d;
    case ASY_TONE_VENV_S: return t->s;
    case ASY_TONE_VENV_R: return t->r;
    case ASY_TONE_PENV_EN: return t->penv_en;
    case ASY_TONE_PENV_DEPTH: return t->depth;
    case ASY_TONE_PENV_OCT: return t->penv_oct;
    case ASY_TONE_PENV_A: return t->pa;
    case ASY_TONE_PENV_H: return t->ph;
    case ASY_TONE_PENV_D: return t->pd;
    case ASY_TONE_PENV_S: return t->ps;
    case ASY_TONE_PENV_R: return t->pr;
    case ASY_TONE_VLFO_EN: return t->vlfo_en;
    case ASY_TONE_VLFO_AMT: return t->vamt;
    case ASY_TONE_VLFO_PERIOD: return t->vper;
    case ASY_TONE_PLFO_EN: return t->plfo_en;
    case ASY_TONE_PLFO_AMT: return t->pamt;
    case ASY_TONE_PLFO_PERIOD: return t->pper;
    default: return 0;
    }
}

static void field_write(AsyTimb *t, asy_tone_field id, int32_t v)
{
    switch (id) {
    case ASY_TONE_VOL: t->vol = (u8)v; break;
    case ASY_TONE_OSC: t->osc_idx = (u8)v; break;
    case ASY_TONE_VENV_EN: t->venv_en = (u8)v; break;
    case ASY_TONE_VENV_A: t->a = (u8)v; break;
    case ASY_TONE_VENV_H: t->h = (u8)v; break;
    case ASY_TONE_VENV_D: t->d = (u8)v; break;
    case ASY_TONE_VENV_S: t->s = (u8)v; break;
    case ASY_TONE_VENV_R: t->r = (u8)v; break;
    case ASY_TONE_PENV_EN: t->penv_en = (u8)v; break;
    case ASY_TONE_PENV_DEPTH: t->depth = (i8)v; break;
    case ASY_TONE_PENV_OCT: t->penv_oct = (i8)v; break;
    case ASY_TONE_PENV_A: t->pa = (u8)v; break;
    case ASY_TONE_PENV_H: t->ph = (u8)v; break;
    case ASY_TONE_PENV_D: t->pd = (u8)v; break;
    case ASY_TONE_PENV_S: t->ps = (u8)v; break;
    case ASY_TONE_PENV_R: t->pr = (u8)v; break;
    case ASY_TONE_VLFO_EN: t->vlfo_en = (u8)v; break;
    case ASY_TONE_VLFO_AMT: t->vamt = (i8)v; break;
    case ASY_TONE_VLFO_PERIOD: t->vper = (u8)v; break;
    case ASY_TONE_PLFO_EN: t->plfo_en = (u8)v; break;
    case ASY_TONE_PLFO_AMT: t->pamt = (i8)v; break;
    case ASY_TONE_PLFO_PERIOD: t->pper = (u8)v; break;
    default: break;
    }
}

asy_status asy_tone_get(asy_tone_field id, int32_t *out)
{
    if (!out) return ASY_ERR_NULL;
    if ((unsigned)id >= ASY_TONE_FIELDS) return ASY_ERR_PARAM;
    *out = field_read(&g_work, id);
    return ASY_OK;
}

asy_status asy_tone_set(asy_tone_field id, int32_t value)
{
    if ((unsigned)id >= ASY_TONE_FIELDS) return ASY_ERR_PARAM;
    if (value < g_range[id].min || value > g_range[id].max) return ASY_ERR_RANGE;
    if (field_read(&g_work, id) == value) return ASY_OK;
    field_write(&g_work, id, value);
    g_dirty = 1u;
    return ASY_OK;
}

asy_status asy_tone_adjust(asy_tone_field id, int32_t delta)
{
    int32_t cur;
    if ((unsigned)id >= ASY_TONE_FIELDS) return ASY_ERR_PARAM;
    if (id == ASY_TONE_OSC) return ASY_ERR_TYPE;
    cur = field_read(&g_work, id);
    if (delta > 0) {
        if (delta > g_range[id].max - cur) return ASY_ERR_RANGE;
    } else if (delta < 0) {
        if (delta < g_range[id].min - cur) return ASY_ERR_RANGE;
    }
    return asy_tone_set(id, cur + delta);
}

unsigned asy_bank_saved_count(void)
{
    unsigned n = 0u;
    while (n < ASY_TONE_SLOTS && asy_tonebank[n].name[0]) n++;
    return n;
}

unsigned asy_bank_entry_count(void)
{
    return asy_bank_saved_count() + (g_draft ? 1u : 0u);
}

unsigned asy_bank_selected_entry(void)
{
    if (g_draft) return asy_bank_saved_count();
    return g_selected;
}

unsigned asy_bank_slot_of_entry(unsigned entry)
{
    unsigned saved = asy_bank_saved_count();
    if (g_draft && entry == saved) return ASY_TONE_DRAFT;
    return entry;
}

const char *asy_bank_name(unsigned slot)
{
    if (slot == ASY_TONE_DRAFT || (g_draft && slot == g_target))
        return g_work_name;
    if (slot >= ASY_TONE_SLOTS) return "";
    return asy_tonebank[slot].name;
}

int asy_tone_dirty(void) { return g_dirty ? 1 : 0; }
int asy_tone_draft(void) { return g_draft ? 1 : 0; }

static void copy_name(char *dst, const char *src, unsigned len)
{
    unsigned i;
    for (i = 0u; i < len && i < ASY_TONE_NAME_BYTES - 1u; i++) dst[i] = src[i];
    dst[i] = 0;
}

void asy_bank_enter(void)
{
    if (!g_draft && g_selected < ASY_TONE_SLOTS && asy_tonebank[g_selected].name[0]) {
        g_work = asy_tonebank[g_selected].timb;
        copy_name(g_work_name, asy_tonebank[g_selected].name, ASY_TONE_NAME_BYTES - 1u);
        g_target = g_selected;
        g_dirty = 0u;
    } else {
        unsigned i;
        default_new(&g_work);
        for (i = 0u; i < ASY_TONE_SLOTS; i++)
            if (!asy_tonebank[i].name[0]) break;
        g_target = (u8)i;
        g_work_name[0] = 0;
        g_draft = 1u;
        g_dirty = 1u;
    }
}

asy_status asy_bank_new(void)
{
    unsigned i, saved = asy_bank_saved_count();
    if (g_dirty) return ASY_ERR_DIRTY;
    if (saved >= ASY_TONE_SLOTS) return ASY_ERR_FULL;
    for (i = 0u; i < ASY_TONE_SLOTS; i++)
        if (!asy_tonebank[i].name[0]) break;
    if (i == ASY_TONE_SLOTS) return ASY_ERR_FULL;
    default_new(&g_work);
    g_target = (u8)i;
    g_work_name[0] = 0;
    g_draft = 1u;
    g_dirty = 1u;
    return ASY_OK;
}

asy_status asy_bank_save(const char *name, unsigned len)
{
    unsigned i, saved = asy_bank_saved_count();

    if (!g_draft && g_selected < ASY_TONE_SLOTS && asy_tonebank[g_selected].name[0]) {
        if (len != 0u) return ASY_ERR_RENAME;
        asy_tonebank[g_selected].timb = g_work;
        g_dirty = 0u;
        return ASY_OK;
    }
    if (!name || len == 0u) return ASY_ERR_NAME;
    if (len >= ASY_TONE_NAME_BYTES) return ASY_ERR_NAME;
    for (i = 0u; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c <= 32u || c > 126u) return ASY_ERR_NAME;
    }
    for (i = 0u; i < saved; i++) {
        const char *old = asy_tonebank[i].name;
        unsigned k = 0u;
        while (k < len && old[k] && old[k] == name[k]) k++;
        if (k == len && old[k] == 0) return ASY_ERR_NAME;
    }
    if (g_target >= ASY_TONE_SLOTS || asy_tonebank[g_target].name[0]) return ASY_ERR_FULL;
    asy_tonebank[g_target].timb = g_work;
    copy_name(asy_tonebank[g_target].name, name, len);
    copy_name(g_work_name, name, len);
    g_selected = g_target;
    g_draft = 0u;
    g_dirty = 0u;
    return ASY_OK;
}

asy_status asy_bank_activate(unsigned entry)
{
    unsigned saved = asy_bank_saved_count();

    if (g_draft && entry == saved) return ASY_OK; /* Enter on the current draft */
    if (!g_draft && entry == g_selected) return ASY_OK;
    if (entry >= saved) return ASY_ERR_RANGE;
    if (g_dirty) return ASY_ERR_DIRTY;
    g_selected = (u8)entry;
    g_target = (u8)entry;
    g_work = asy_tonebank[entry].timb;
    copy_name(g_work_name, asy_tonebank[entry].name, ASY_TONE_NAME_BYTES - 1u);
    g_draft = 0u;
    g_dirty = 0u;
    return ASY_OK;
}
