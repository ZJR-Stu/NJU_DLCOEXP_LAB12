#include <stdio.h>
#include <string.h>
#include "synth/src/asy.h"
#include "synth/src/dsp/tone.h"

static int fails;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static const char *const names[18] = {
    "lead-sine", "lead-vibrato", "pluck", "square-lead", "square-layer",
    "arp-square", "bass-triangle", "bass-square", "kick", "snare-noise",
    "pulse-wide", "pad-sine", "organ", "noise-hit", "click", "noise-soft",
    "saw-orchestra", "saw-weak"
};

static int32_t val(asy_tone_field id)
{
    int32_t v = -999;
    CK(asy_tone_get(id, &v) == ASY_OK);
    return v;
}

static int ranges_work(void)
{
    static const int lo[ASY_TONE_FIELDS] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, -128, -3, 0, 0, 0, 0, 0, 0, -128, 0, 0, -128, 0
    };
    static const int hi[ASY_TONE_FIELDS] = {
        255, 6, 1, 255, 255, 255, 255, 255, 1, 127, 3, 255, 255, 255, 255, 255,
        1, 127, 255, 1, 127, 255
    };
    unsigned i;
    for (i = 0; i < ASY_TONE_FIELDS; i++) {
        asy_tone_field id = (asy_tone_field)i;
        int32_t before = val(id), after;
        CK(asy_tone_set(id, lo[i] - 1) == ASY_ERR_RANGE);
        CK(val(id) == before);
        CK(asy_tone_set(id, hi[i] + 1) == ASY_ERR_RANGE);
        CK(val(id) == before);
        CK(asy_tone_set(id, lo[i]) == ASY_OK);
        CK(val(id) == lo[i]);
        CK(asy_tone_set(id, hi[i]) == ASY_OK);
        CK(val(id) == hi[i]);
        if (id == ASY_TONE_OSC) {
            CK(asy_tone_adjust(id, 1) == ASY_ERR_TYPE);
            CK(val(id) == hi[i]);
        } else {
            CK(asy_tone_adjust(id, -1) == ASY_OK);
            CK(val(id) == hi[i] - 1);
        }
        after = val(id);
        CK(after == hi[i] - (id == ASY_TONE_OSC ? 0 : 1));
    }
    CK(asy_tone_set((asy_tone_field)22, 0) == ASY_ERR_PARAM);
    CK(asy_tone_get((asy_tone_field)22, (int32_t *)0) == ASY_ERR_NULL);
    CK(asy_tone_adjust(ASY_TONE_VOL, 0) == ASY_OK);
    return 0;
}

int main(void)
{
    unsigned i;
    int32_t v;
    const AsyTimb *t;
    int saved;

    printf("tone: names/default/range/dirty/save/new/switch\n");
    CK(asy_bank_saved_count() == 18u);
    for (i = 0; i < 18u; i++) CK(strcmp(asy_bank_name(i), names[i]) == 0);
    CK(asy_tonebank[18].name[0] == 0);
    CK(sizeof(asy_tonebank) == 32u * 40u);

    CK(asy_init() == ASY_OK);
    CK(asy_tone_current()->osc_idx == 3u); /* legacy standalone default kept */
    asy_bank_enter();
    t = asy_tone_current();
    CK(t->osc_idx == 2u); CK(t->vol == 150u);
    CK(t->venv_en == 1u && t->a == 1u && t->h == 0u && t->d == 0u && t->s == 255u && t->r == 2u);
    CK(t->penv_en == 0u && t->vlfo_en == 0u && t->plfo_en == 0u);
    CK(t->depth == 0 && t->pd == 0u && t->pa == 0u && t->ph == 0u && t->ps == 0u && t->pr == 0u);
    CK(asy_bank_saved_count() == 18u);
    CK(asy_bank_entry_count() == 19u);
    CK(asy_tone_draft() == 1 && asy_tone_dirty() == 1);
    CK(asy_bank_selected_entry() == 18u);
    CK(strcmp(asy_tonebank[0].name, "lead-sine") == 0);
    for (i = 0; i < 5u; i++) {
        CK(asy_get_param((asy_param_id)i, &v) == ASY_OK);
        CK(v == asy_param_desc_of((asy_param_id)i)->def);
    }

    /* A current note keeps its snapshot; edits are pending for the next note. */
    CK(asy_next_sample() != 128u || asy_active_voices() == 1u);
    CK(asy_tone_playing()->osc_idx == 2u);
    CK(asy_tone_set(ASY_TONE_VOL, 200) == ASY_OK);
    CK(asy_tone_current()->vol == 200u);
    CK(asy_tone_playing()->vol == 150u);
    for (i = 0; i < 22050u && asy_tone_playing()->vol == 150u; i++) (void)asy_next_sample();
    CK(asy_tone_playing()->vol == 200u);

    CK(asy_init() == ASY_OK);
    asy_bank_enter();
    CK(asy_bank_new() == ASY_ERR_DIRTY);
    CK(asy_bank_save((const char *)0, 0u) == ASY_ERR_NAME);
    CK(asy_bank_save("", 0u) == ASY_ERR_NAME);
    CK(asy_bank_save("1234567890123456", 16u) == ASY_ERR_NAME);
    CK(asy_bank_save("bad name", 8u) == ASY_ERR_NAME);
    CK(asy_bank_save("lead-sine", 9u) == ASY_ERR_NAME);
    CK(asy_bank_save("MySquare", 8u) == ASY_OK);
    CK(asy_bank_saved_count() == 19u);
    CK(asy_tone_dirty() == 0 && asy_tone_draft() == 0);
    CK(strcmp(asy_bank_name(18), "MySquare") == 0);
    CK(strcmp(asy_tonebank[18].name, "MySquare") == 0);
    CK(asy_bank_save("Other", 5u) == ASY_ERR_RENAME);
    CK(strcmp(asy_bank_name(18), "MySquare") == 0);
    CK(asy_tone_adjust(ASY_TONE_VOL, -10) == ASY_OK);
    CK(asy_tone_current()->vol == 140u && asy_tone_dirty() == 1);
    CK(asy_bank_activate(0u) == ASY_ERR_DIRTY);
    CK(asy_bank_selected_entry() == 18u && asy_tone_current()->vol == 140u);
    CK(asy_bank_save((const char *)0, 0u) == ASY_OK);
    CK(asy_tone_dirty() == 0 && asy_bank_saved_count() == 19u);
    CK(asy_tonebank[18].timb.vol == 140u);

    CK(asy_bank_new() == ASY_OK);
    CK(asy_tone_draft() == 1 && asy_bank_entry_count() == 20u);
    CK(asy_bank_selected_entry() == 19u);
    CK(asy_tone_current()->vol == 150u && asy_tone_current()->osc_idx == 2u);
    CK(asy_tone_get(ASY_TONE_VENV_A, &v) == ASY_OK && v == 1);
    CK(asy_bank_save("Second", 6u) == ASY_OK);
    CK(asy_bank_saved_count() == 20u && asy_bank_selected_entry() == 19u);
    CK(asy_bank_activate(0u) == ASY_OK);
    CK(strcmp(asy_bank_name(asy_bank_slot_of_entry(asy_bank_selected_entry())), "lead-sine") == 0);
    CK(asy_tone_current()->osc_idx == 3u && asy_tone_current()->vol == 150u);
    CK(asy_bank_activate(18u) == ASY_OK && asy_tone_current()->vol == 140u);
    CK(asy_bank_activate(19u) == ASY_OK && asy_tone_current()->vol == 150u);
    CK(asy_bank_activate(99u) == ASY_ERR_RANGE);
    CK(asy_bank_activate(0u) == ASY_OK);
    CK(asy_bank_activate(0u) == ASY_OK);
    CK(ranges_work() == 0);
    CK(asy_tone_dirty() == 1);
    CK(asy_bank_save((const char *)0, 0u) == ASY_OK);
    CK(asy_bank_activate(0u) == ASY_OK); /* reload original 0 after range test save */
    CK(asy_tonebank[0].timb.osc_idx == 6u && asy_tonebank[0].timb.vol == 254u);
    /* The bank is RAM: above edits changed slot 0; reset in a real board reloads image. */

    saved = (int)asy_bank_saved_count();
    for (i = 0u; i < 12u; i++) {
        char name[8];
        name[0] = 'u'; name[1] = (char)('0' + i / 10u); name[2] = (char)('0' + i % 10u); name[3] = 0;
        CK(asy_bank_new() == ASY_OK);
        CK(asy_bank_save(name, 3u) == ASY_OK);
    }
    CK(saved + 12 == 32);
    CK(asy_bank_saved_count() == 32u && asy_bank_entry_count() == 32u);
    CK(asy_bank_new() == ASY_ERR_FULL);
    CK(asy_tone_dirty() == 0);
    {
        char full[16];
        memcpy(full, "ABCDEFGHIJKLMNO", 16);
        CK(full[14] == 'O' && full[15] == 0);
    }

    if (fails) { printf("FAILED %d\n", fails); return 1; }
    printf("PASS tone bank: 32 slots, 18 imported names, all 22 field ranges\n");
    return 0;
}
