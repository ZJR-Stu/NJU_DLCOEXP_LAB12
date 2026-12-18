/* audio 公共控制层：主页 / 整曲播放器 / 全参数单旋律 synth / 音色库。
 *
 * 一帧先让当前引擎算出一个样本，随后只在 AUDIO_READY 的空档里非阻塞取键并
 * 刷新至多 UI_CELLS_PER_STEP 个显示格。没有脏行时 UI 不做 O(SCREEN_ROWS)
 * 的扫描；播放器整屏只在出声前绘一次，此后进度只补发真正变化的格子。
 * Ctrl+C / quit 只置退出请求：当前帧
 * 已算出的样本照常按握手交付，若它不是 MID 再送一个 MID 让 PWM 停在静音，
 * 然后 audio_app_run 正常返回 terminal，之后不再触碰音频/UI/键盘。
 * 进度推进只做递增/比较；秒和百分比显示才更新，除以 10 取数字是编译期常量。 */
#include <stdint.h>
#include "audio_app.h"
#include "audio-decoder/src/config/song_info.h"
#include "audio-decoder/src/dsp/progress.h"
#include "synth/src/asy.h"
#include "synth/src/dsp/tone.h"

/* decoder 的 synth.h 带它私有的 u8/u16 类型，与 synth 的独立类型同名。
 * 控制层只需要下面四个 C ABI 入口；不在同一翻译单元包含两套私有头。 */
extern void synth_init(void);
extern uint8_t synth_error(void);
extern uint32_t synth_length_samples(void);
extern uint8_t synth_sample(uint32_t n);

#define AUDIO_FS 22050u
#define AUDIO_MID 128u

enum { S_NORMAL = 0, S_PROMPT = 1, S_RESULT = 2, S_ERROR = 3, S_TITLE = 4 };
enum { M_HOME = 0, M_PLAYER, M_SYNTH };
enum { P_FX = 0, P_WAVE, P_ENV, P_LFO, P_BANK };

#define SCREEN_ROWS 30u
#define SCREEN_COLS 70u
#define MAX_INPUT   60u
#define OUT_SIZE    64u
#define BANK_WINDOW 16u
#define UI_CELLS_PER_STEP 4u
#define KEY_CTRL_C  3
#define KEY_ESC     27
#define KEY_UP      0x82
#define KEY_DOWN    0x83

typedef struct {
    const char *name;
    int16_t min, max;
    const char *unit;
    uint8_t page;
    uint8_t integer_only;
} ToneUi;

static const ToneUi g_tone_ui[ASY_TONE_FIELDS] = {
    [ASY_TONE_VOL] = { "vol", 0, 255, "level", P_WAVE, 1 },
    [ASY_TONE_OSC] = { "osc", 0, 6, "shape", P_WAVE, 0 },
    [ASY_TONE_VENV_EN] = { "venv_en", 0, 1, "bool", P_ENV, 1 },
    [ASY_TONE_VENV_A] = { "venv_a", 0, 255, "4ms", P_ENV, 1 },
    [ASY_TONE_VENV_H] = { "venv_h", 0, 255, "4ms", P_ENV, 1 },
    [ASY_TONE_VENV_D] = { "venv_d", 0, 255, "4ms", P_ENV, 1 },
    [ASY_TONE_VENV_S] = { "venv_s", 0, 255, "level", P_ENV, 1 },
    [ASY_TONE_VENV_R] = { "venv_r", 0, 255, "4ms", P_ENV, 1 },
    [ASY_TONE_PENV_EN] = { "penv_en", 0, 1, "bool", P_ENV, 1 },
    [ASY_TONE_PENV_DEPTH] = { "penv_depth", -128, 127, "1/16st", P_ENV, 1 },
    [ASY_TONE_PENV_OCT] = { "penv_oct", -3, 3, "octaves", P_ENV, 1 },
    [ASY_TONE_PENV_A] = { "penv_a", 0, 255, "4ms", P_ENV, 1 },
    [ASY_TONE_PENV_H] = { "penv_h", 0, 255, "4ms", P_ENV, 1 },
    [ASY_TONE_PENV_D] = { "penv_d", 0, 255, "4ms", P_ENV, 1 },
    [ASY_TONE_PENV_S] = { "penv_s", 0, 255, "level", P_ENV, 1 },
    [ASY_TONE_PENV_R] = { "penv_r", 0, 255, "4ms", P_ENV, 1 },
    [ASY_TONE_VLFO_EN] = { "vlfo_en", 0, 1, "bool", P_LFO, 1 },
    [ASY_TONE_VLFO_AMT] = { "vlfo_amt", -128, 127, "1/128FS", P_LFO, 1 },
    [ASY_TONE_VLFO_PERIOD] = { "vlfo_period", 0, 255, "16ms", P_LFO, 1 },
    [ASY_TONE_PLFO_EN] = { "plfo_en", 0, 1, "bool", P_LFO, 1 },
    [ASY_TONE_PLFO_AMT] = { "plfo_amt", -128, 127, "1/16st", P_LFO, 1 },
    [ASY_TONE_PLFO_PERIOD] = { "plfo_period", 0, 255, "16ms", P_LFO, 1 }
};

typedef struct {
    const char *name;
    uint8_t is_tone;
    uint8_t id;
} ParamRef;

static const ParamRef g_params[] = {
    { "delay_ms", 0, ASY_PARAM_DELAY_MS },
    { "delay_sounds", 0, ASY_PARAM_DELAY_SOUNDS },
    { "delay_decay", 0, ASY_PARAM_DELAY_DECAY },
    { "detune_sounds", 0, ASY_PARAM_DETUNE_SOUNDS },
    { "detune_cents", 0, ASY_PARAM_DETUNE_CENTS },
    { "vol", 1, ASY_TONE_VOL }, { "osc", 1, ASY_TONE_OSC },
    { "venv_en", 1, ASY_TONE_VENV_EN }, { "venv_a", 1, ASY_TONE_VENV_A },
    { "venv_h", 1, ASY_TONE_VENV_H }, { "venv_d", 1, ASY_TONE_VENV_D },
    { "venv_s", 1, ASY_TONE_VENV_S }, { "venv_r", 1, ASY_TONE_VENV_R },
    { "penv_en", 1, ASY_TONE_PENV_EN }, { "penv_depth", 1, ASY_TONE_PENV_DEPTH },
    { "penv_oct", 1, ASY_TONE_PENV_OCT }, { "penv_a", 1, ASY_TONE_PENV_A },
    { "penv_h", 1, ASY_TONE_PENV_H }, { "penv_d", 1, ASY_TONE_PENV_D },
    { "penv_s", 1, ASY_TONE_PENV_S }, { "penv_r", 1, ASY_TONE_PENV_R },
    { "vlfo_en", 1, ASY_TONE_VLFO_EN }, { "vlfo_amt", 1, ASY_TONE_VLFO_AMT },
    { "vlfo_period", 1, ASY_TONE_VLFO_PERIOD }, { "plfo_en", 1, ASY_TONE_PLFO_EN },
    { "plfo_amt", 1, ASY_TONE_PLFO_AMT }, { "plfo_period", 1, ASY_TONE_PLFO_PERIOD }
};

typedef struct {
    uint8_t mode;
    uint8_t page;
    uint8_t return_page;
    uint8_t exit_req;
    uint32_t play_n;
    SynthProgress progress;
    unsigned input_len;
    unsigned input_overflow;
    char input[MAX_INPUT + 1u];
    char output[OUT_SIZE];
    uint8_t output_style;
    unsigned bank_sel;
    unsigned bank_scroll;
    uint8_t screen[SCREEN_ROWS][SCREEN_COLS];
    uint8_t style[SCREEN_ROWS];
    uint8_t dirty[SCREEN_ROWS];
    unsigned dirty_rows;
    uint8_t player_paint;
    int active_row;
    unsigned active_col;
    unsigned cursor_row, cursor_col, cursor_visible;
    uint8_t cursor_set;
} AudioApp;

static AudioApp g_app;

static const char *const g_osc_names[7] = {
    "none", "sine", "square", "triangle", "pulse", "noise", "saw"
};

static const char g_home_art[7][64] = {
    "   ###     #     #   ######    #######     ###   ",
    "  #   #    #     #   #     #      #       #   #  ",
    " #     #   #     #   #     #      #      #     # ",
    " #     #   #     #   #     #      #      #     # ",
    " #######   #     #   #     #      #      #     # ",
    " #     #   #     #   #     #      #       #   #  ",
    " #     #     ###     ######    #######     ###   "
};

static const char g_play_art[7][48] = {
    " ######    #           ###     #     #  ",
    " #     #   #          #   #    #     #  ",
    " #     #   #         #     #    #   #   ",
    " ######    #         #     #     # #    ",
    " #         #         #######      #     ",
    " #         #         #     #      #     ",
    " #         #######   #     #      #     "
};

static const char *const g_cmd_line =
    "  CMDS: set/adjust <p> <v> | view <page> | new | save [name] | quit";
static const char *const g_exit_hint =
    "  quit or Ctrl+C: leave audio for terminal; unsaved edits lost";
static const char *const g_pages[5] = { "FX", "WAVE", "ENV", "LFO", "BANK" };
static const char *const g_page_cmd[5] = { "fx", "wave", "env", "lfo", "bank" };

static unsigned str_len(const char *s)
{
    unsigned n = 0u;
    while (s[n]) n++;
    return n;
}

static int str_eq_n(const char *a, const char *b, unsigned n)
{
    unsigned i;
    for (i = 0u; i < n; i++) if (a[i] != b[i]) return 0;
    return b[n] == 0;
}

static void msg_add(char *dst, unsigned *len, const char *s)
{
    while (*s && *len + 1u < OUT_SIZE) dst[(*len)++] = *s++;
    dst[*len] = 0;
}

static void msg_uint(char *dst, unsigned *len, unsigned v)
{
    char tmp[12];
    unsigned n = 0u;
    do { tmp[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < sizeof tmp);
    while (n && *len + 1u < OUT_SIZE) dst[(*len)++] = tmp[--n];
    dst[*len] = 0;
}

static void msg_int(char *dst, unsigned *len, int v)
{
    unsigned mag;
    if (v < 0) {
        if (*len + 1u < OUT_SIZE) dst[(*len)++] = '-';
        mag = (unsigned)(-(v + 1)) + 1u;
    } else mag = (unsigned)v;
    msg_uint(dst, len, mag);
}

static void mark_row(AudioApp *a, unsigned row)
{
    if (row < SCREEN_ROWS && !a->dirty[row]) {
        a->dirty[row] = 1u;
        a->dirty_rows++;
    }
}

static void mark_all(AudioApp *a)
{
    unsigned r;
    for (r = 0u; r < SCREEN_ROWS; r++) a->dirty[r] = 1u;
    a->dirty_rows = SCREEN_ROWS;
}

static void set_output(AudioApp *a, unsigned style, const char *text)
{
    unsigned i = 0u;
    while (text[i] && i + 1u < OUT_SIZE) { a->output[i] = text[i]; i++; }
    a->output[i] = 0;
    a->output_style = (uint8_t)style;
    mark_row(a, 28u);
}

static void row_init(char *b)
{
    unsigned i;
    for (i = 0u; i < SCREEN_COLS; i++) b[i] = ' ';
    b[0] = '|';
    b[SCREEN_COLS - 1u] = '|';
    b[SCREEN_COLS] = 0;
}

static void row_hborder(char *b)
{
    unsigned i;
    for (i = 0u; i < SCREEN_COLS; i++) b[i] = '-';
    b[0] = '+';
    b[SCREEN_COLS - 1u] = '+';
    b[SCREEN_COLS] = 0;
}

static void row_text(char *b, unsigned col, const char *s)
{
    while (*s && col < SCREEN_COLS - 1u) b[col++] = *s++;
}

static void row_center(char *b, const char *s)
{
    unsigned n = str_len(s);
    if (n > SCREEN_COLS) n = SCREEN_COLS;
    row_text(b, (SCREEN_COLS - n) / 2u, s);
}

static void put_uint_width(char *b, unsigned col, unsigned width, unsigned v, int zero)
{
    unsigned i;
    for (i = 0u; i < width; i++) b[col + i] = zero ? '0' : ' ';
    i = width;
    do {
        if (i) i--;
        b[col + i] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v && i);
}

static void put_int_width(char *b, unsigned col, unsigned width, int v, int zero)
{
    unsigned mag = v < 0 ? (unsigned)(-(v + 1)) + 1u : (unsigned)v;
    unsigned n = 0u, x = mag;
    do { n++; x /= 10u; } while (x);
    if (v < 0) n++;
    if (n < width) {
        unsigned i;
        for (i = 0u; i < width - n; i++) b[col + i] = ' ';
        col += width - n;
        width = n;
    }
    if (v < 0) {
        b[col++] = '-';
        width--;
    }
    put_uint_width(b, col, width, mag, zero);
}

static void fmt_u2(char *b, unsigned col, unsigned v)
{
    put_uint_width(b, col, 2u, v, 1);
}

static void format_param_row(char *b, const char *name, int value,
                             int rmin, int rmax, const char *unit)
{
    unsigned p;
    char range[16];
    row_init(b);
    row_text(b, 2u, name);
    put_int_width(b, 20u, 8u, value, 0);
    p = 0u;
    msg_int(range, &p, rmin);
    /* range uses a larger local buffer than OUT_SIZE conventions; format here */
    {
        unsigned q = 0u, x;
        /* overwrite with plain decimal + ".." + plain decimal */
        if (rmin < 0) { range[p = 0u] = '-'; p++; x = (unsigned)(-(rmin + 1)) + 1u; }
        else { p = 0u; x = (unsigned)rmin; }
        {
            char t[12]; unsigned n = 0u;
            do { t[n++] = (char)('0' + x % 10u); x /= 10u; } while (x);
            while (n) range[p++] = t[--n];
        }
        range[p++] = '.'; range[p++] = '.';
        x = rmax < 0 ? (unsigned)(-(rmax + 1)) + 1u : (unsigned)rmax;
        if (rmax < 0) range[p++] = '-';
        { char t[12]; unsigned n = 0u; do { t[n++] = (char)('0' + x % 10u); x /= 10u; } while (x); while (n) range[p++] = t[--n]; }
        range[p] = 0;
        (void)q;
    }
    row_text(b, 32u, range);
    row_text(b, 44u, unit);
}

static const char *osc_name(int idx)
{
    return (idx >= 0 && idx <= 6) ? g_osc_names[idx] : "?";
}

static void format_osc_row(char *b, int idx)
{
    unsigned n = str_len(osc_name(idx));
    row_init(b);
    row_text(b, 2u, "osc");
    row_text(b, 28u - n, osc_name(idx));
    row_text(b, 32u, "names");
    row_text(b, 44u, "shape");
}

static void format_table_header(char *b)
{
    row_text(b, 2u, "Parameter");
    row_text(b, 23u, "Value");
    row_text(b, 32u, "Allowed");
    row_text(b, 44u, "Unit");
}

static void format_header_row(AudioApp *a, char *b)
{
    unsigned right, n;
    row_init(b);
    row_text(b, 2u, "SYNTH / ");
    row_text(b, 10u, g_pages[a->page]);
    if (a->page == P_BANK) {
        unsigned used = asy_bank_saved_count();
        char tail[32];
        const char *pre = "LOOP ON   BANK ";
        while (*pre) tail[n++] = *pre++;
        if (used >= 10u) tail[n++] = (char)('0' + used / 10u);
        tail[n++] = (char)('0' + used % 10u);
        tail[n++] = '/'; tail[n++] = '3'; tail[n++] = '2'; tail[n] = 0;
        right = str_len(tail);
        row_text(b, 67u - right, tail);
    } else {
        char status[OUT_SIZE];
        unsigned long total = (unsigned long)asy_length_samples();
        unsigned whole = (unsigned)(total / AUDIO_FS);
        unsigned frac = (unsigned)(((total % AUDIO_FS) * 100u + AUDIO_FS / 2u) / AUDIO_FS);
        if (frac >= 100u) { whole++; frac = 0u; }
        n = 0u;
        msg_add(status, &n, "LOOP ON   1 TRACK   ");
        msg_uint(status, &n, whole);
        msg_add(status, &n, ".");
        if (frac < 10u) msg_add(status, &n, "0");
        msg_uint(status, &n, frac);
        msg_add(status, &n, " s");
        right = str_len(status);
        row_text(b, 67u - right, status);
    }
}

static void format_tabs_active(AudioApp *a, char *b)
{
    unsigned i, pos = 10u;
    row_text(b, 2u, "PAGES   ");
    for (i = 0u; i < 5u; i++) {
        char tok[8];
        unsigned n = 0u;
        if (i == a->page) {
            tok[n++] = '['; { const char *s = g_pages[i]; while (*s) tok[n++] = *s++; }
            tok[n++] = ']';
        } else {
            tok[n++] = ' '; { const char *s = g_pages[i]; while (*s) tok[n++] = *s++; }
            tok[n++] = ' ';
        }
        tok[n] = 0;
        row_text(b, pos, tok);
        pos += 9u;
    }
}

static const char *effect_unit(asy_param_id id)
{
    switch (id) {
    case ASY_PARAM_DELAY_MS: return "ms";
    case ASY_PARAM_DELAY_DECAY: return "%";
    case ASY_PARAM_DETUNE_CENTS: return "cents";
    default: return "sounds";
    }
}

static const char *effect_range(asy_param_id id)
{
    switch (id) {
    case ASY_PARAM_DELAY_MS: return "0..200";
    case ASY_PARAM_DELAY_SOUNDS: return "1..4";
    case ASY_PARAM_DELAY_DECAY: return "0..75";
    case ASY_PARAM_DETUNE_SOUNDS: return "1..3";
    default: return "0..50";
    }
}

static void format_effect_row(char *b, asy_param_id id, const char *name)
{
    const asy_param_desc *d = asy_param_desc_of(id);
    int32_t v = 0;
    (void)asy_get_param(id, &v);
    format_param_row(b, name, (int)v, (int)d->min, (int)d->max, effect_unit(id));
    /* effect_range kept as documentation/help; numeric range is canonical. */
    (void)effect_range;
}

static void format_tone_row(char *b, asy_tone_field id, const char *name)
{
    int32_t v = 0;
    (void)asy_tone_get(id, &v);
    format_param_row(b, name, (int)v, g_tone_ui[id].min, g_tone_ui[id].max, g_tone_ui[id].unit);
}

static void put_rule(char *b)
{
    unsigned i;
    for (i = 2u; i < 66u; i++) b[i] = '-';
}

static void format_home_row(AudioApp *a, unsigned row, char *b)
{
    switch (row) {
    case 0u: break;
    case 2u: row_center(b, "R E A L - T I M E   A U D I O"); break;
    case 4u: case 5u: case 6u: case 7u: case 8u: case 9u: case 10u:
        row_center(b, g_home_art[row - 4u]); break;
    case 12u: row_center(b, "A U D I O   W O R K B E N C H"); break;
    case 15u: row_text(b, 2u, "C O M M A N D S"); break;
    case 16u: put_rule(b); break;
    case 18u: row_text(b, 2u, "play     Play the full song once, then return here."); break;
    case 20u: row_text(b, 2u, "synth    Loop one melody and reshape its sound without stopping."); break;
    case 22u: row_text(b, 2u, "quit     Leave audio and return to the terminal prompt."); break;
    case 24u: row_text(b, 2u, "CMDS: play | synth | quit    Ctrl+C: exit audio"); break;
    case 26u: case 29u: break;
    case 27u:
        row_text(b, 1u, " audio> ");
        { unsigned i; for (i = 0u; i < a->input_len && 9u + i < 69u; i++) b[9u + i] = a->input[i]; }
        break;
    case 28u:
        if (a->output[0]) row_text(b, 2u, a->output);
        break;
    default: break;
    }
}

static void format_player_row(AudioApp *a, unsigned row, char *b)
{
    const SynthProgress *p = &a->progress;
    switch (row) {
    case 0u: break;
    case 2u: row_text(b, 2u, "AUDIO / PLAYER"); row_text(b, 55u, "ONE FULL PASS"); break;
    case 3u: put_rule(b); break;
    case 5u: row_center(b, "N O W   P L A Y I N G"); break;
    case 7u: case 8u: case 9u: case 10u: case 11u: case 12u: case 13u:
        row_center(b, g_play_art[row - 7u]); break;
    case 15u: row_text(b, 2u, "Song       "); row_text(b, 13u, AUDIO_SONG_TITLE); break;
    case 16u: row_text(b, 2u, "Source     full score, all tracks"); break;
    case 17u: row_text(b, 2u, "Output     22,050 Hz / 8-bit PWM"); break;
    case 19u:
        row_text(b, 2u, "Elapsed    "); fmt_u2(b, 13u, p->minutes); b[15u] = ':';
        fmt_u2(b, 16u, p->seconds); b[18u] = ' '; b[19u] = '/'; b[20u] = ' ';
        fmt_u2(b, 21u, p->total_minutes);
        b[23u] = ':'; fmt_u2(b, 24u, p->total_seconds);
        put_uint_width(b, 54u, 3u, p->percent, 0); b[57u] = '%';
        break;
    case 21u: {
        unsigned i;
        b[2u] = '['; b[35u] = ']';
        for (i = 0u; i < PROGRESS_BAR_CELLS; i++) b[3u + i] = i < p->bar ? '#' : '-';
        break;
    }
    case 23u: put_rule(b); break;
    case 24u: row_text(b, 2u, "Ctrl+C     Leave audio now and return to the terminal"); break;
    case 25u: row_text(b, 2u, "Auto       return to audio HOME after the final sample"); break;
    case 27u: row_center(b, "P L A Y I N G"); break;
    default: break;
    }
}

static void format_bank_row(AudioApp *a, unsigned row, char *b)
{
    unsigned total = asy_bank_entry_count();
    unsigned cur = asy_bank_selected_entry();
    unsigned j;

    if (row == 5u) {
        row_text(b, 2u, "SEL # CUR NAME            OSC       VOL  STATE");
        return;
    }
    if (row < 6u || row >= 6u + BANK_WINDOW) return;
    j = row - 6u;
    {
        unsigned entry = a->bank_scroll + j;
        unsigned slot;
        const char *name;
        const AsyTimb *t;
        if (entry >= total) return;
        slot = asy_bank_slot_of_entry(entry);
        b[2] = entry == a->bank_sel ? '>' : ' ';
        put_uint_width(b, 4u, 2u, entry, 1);
        b[7] = entry == cur ? '*' : ' ';
        if (slot == ASY_TONE_DRAFT) {
            t = asy_tone_current();
            name = "(unnamed)";
        } else {
            t = &asy_tonebank[slot].timb;
            name = asy_tonebank[slot].name;
        }
        row_text(b, 9u, name);
        row_text(b, 26u, osc_name(t->osc_idx));
        row_text(b, 36u, "vol");
        put_uint_width(b, 40u, 3u, t->vol, 0);
        if (entry == cur && slot == ASY_TONE_DRAFT) row_text(b, 45u, "unsaved");
        else if (entry == cur && asy_tone_dirty()) row_text(b, 45u, "modified");
        else if (entry == cur) row_text(b, 45u, "current");
        else row_text(b, 45u, "saved");
    }
}

static void format_synth_row(AudioApp *a, unsigned row, char *b)
{
    if (row == 0u || row == 29u) return;
    if (row == 26u) { row_hborder(b); return; }
    if (row == 1u) { format_header_row(a, b); return; }
    if (row == 2u) { row_text(b, 1u, g_exit_hint); return; }
    if (row == 3u) { format_tabs_active(a, b); return; }
    if (row == 4u) { put_rule(b); return; }
    if (row == 25u) { row_text(b, 1u, g_cmd_line); return; }
    if (row == 27u) {
        if (a->page == P_BANK) {
            row_text(b, 2u, "bank> UP/DOWN select   ENTER use   ESC back");
        } else {
            unsigned i;
            row_text(b, 1u, " cmd> ");
            for (i = 0u; i < a->input_len && 7u + i < 69u; i++) b[7u + i] = a->input[i];
        }
        return;
    }
    if (row == 28u) {
        if (a->output[0]) { row_text(b, 2u, "OUT> "); row_text(b, 7u, a->output); }
        return;
    }
    if (a->page == P_BANK) { format_bank_row(a, row, b); return; }
    switch (a->page) {
    case P_FX:
        if (row == 5u) row_text(b, 2u, "DELAY: finite feed-forward echo                         live");
        else if (row == 6u) format_table_header(b);
        else if (row == 7u) format_effect_row(b, ASY_PARAM_DELAY_MS, "delay_ms");
        else if (row == 8u) format_effect_row(b, ASY_PARAM_DELAY_SOUNDS, "delay_sounds");
        else if (row == 9u) format_effect_row(b, ASY_PARAM_DELAY_DECAY, "delay_decay");
        else if (row == 11u) row_text(b, 2u, "DETUNE: averaged oscillator copies                      live");
        else if (row == 12u) format_table_header(b);
        else if (row == 13u) format_effect_row(b, ASY_PARAM_DETUNE_SOUNDS, "detune_sounds");
        else if (row == 14u) format_effect_row(b, ASY_PARAM_DETUNE_CENTS, "detune_cents");
        else if (row == 23u) row_text(b, 2u, "delay_ms/sounds edits clear echo history; loop continues.");
        else if (row == 24u) row_text(b, 2u, "detune acts next sample; effects are separate from timbre.");
        break;
    case P_WAVE:
        if (row == 5u) row_text(b, 2u, "OSCILLATOR AND LEVEL                              apply next note");
        else if (row == 6u) format_table_header(b);
        else if (row == 7u) { int32_t v = 0; (void)asy_tone_get(ASY_TONE_OSC, &v); format_osc_row(b, (int)v); }
        else if (row == 8u) format_tone_row(b, ASY_TONE_VOL, "vol");
        else if (row == 10u) row_text(b, 2u, "VALID osc NAMES");
        else if (row == 11u) row_text(b, 4u, "none  sine  square  triangle  pulse  noise  saw");
        else if (row == 13u) row_text(b, 2u, "WAVETABLE FACTS / READ-ONLY");
        else if (row == 14u) row_text(b, 2u, "sine shares one fixed 256-entry table with both LFOs.");
        else if (row == 15u) row_text(b, 2u, "Other shapes are generated arithmetic; no sample upload.");
        else if (row == 16u) row_text(b, 2u, "Edge 1/16, pulse duty 1/3, noise seed: fixed at compile.");
        else if (row == 23u) row_text(b, 2u, "Only osc and vol are editable here; wavetable is fixed.");
        else if (row == 24u) row_text(b, 2u, "Accepted osc/vol edits latch at note-on: hear next note.");
        break;
    case P_ENV:
        if (row == 5u) row_text(b, 2u, "VOLUME ENVELOPE (venv)                            apply next note");
        else if (row == 6u) format_table_header(b);
        else if (row == 7u) format_tone_row(b, ASY_TONE_VENV_EN, "venv_en");
        else if (row == 8u) format_tone_row(b, ASY_TONE_VENV_A, "venv_a");
        else if (row == 9u) format_tone_row(b, ASY_TONE_VENV_H, "venv_h");
        else if (row == 10u) format_tone_row(b, ASY_TONE_VENV_D, "venv_d");
        else if (row == 11u) format_tone_row(b, ASY_TONE_VENV_S, "venv_s");
        else if (row == 12u) format_tone_row(b, ASY_TONE_VENV_R, "venv_r");
        else if (row == 13u) row_text(b, 2u, "PITCH ENVELOPE (penv)                             apply next note");
        else if (row == 14u) format_table_header(b);
        else if (row == 15u) format_tone_row(b, ASY_TONE_PENV_EN, "penv_en");
        else if (row == 16u) format_tone_row(b, ASY_TONE_PENV_DEPTH, "penv_depth");
        else if (row == 17u) format_tone_row(b, ASY_TONE_PENV_OCT, "penv_oct");
        else if (row == 18u) format_tone_row(b, ASY_TONE_PENV_A, "penv_a");
        else if (row == 19u) format_tone_row(b, ASY_TONE_PENV_H, "penv_h");
        else if (row == 20u) format_tone_row(b, ASY_TONE_PENV_D, "penv_d");
        else if (row == 21u) format_tone_row(b, ASY_TONE_PENV_S, "penv_s");
        else if (row == 22u) format_tone_row(b, ASY_TONE_PENV_R, "penv_r");
        else if (row == 23u) row_text(b, 2u, "4 ms per time unit; s is level. Values show stored fields.");
        else if (row == 24u) row_text(b, 2u, "Enable is 0/1. Edits apply at the next note-on.");
        break;
    case P_LFO:
        if (row == 5u) row_text(b, 2u, "VOLUME LFO (vlfo)                                 apply next note");
        else if (row == 6u) format_table_header(b);
        else if (row == 7u) format_tone_row(b, ASY_TONE_VLFO_EN, "vlfo_en");
        else if (row == 8u) format_tone_row(b, ASY_TONE_VLFO_AMT, "vlfo_amt");
        else if (row == 9u) format_tone_row(b, ASY_TONE_VLFO_PERIOD, "vlfo_period");
        else if (row == 10u) row_text(b, 2u, "PITCH LFO (plfo)                                  apply next note");
        else if (row == 11u) format_table_header(b);
        else if (row == 12u) format_tone_row(b, ASY_TONE_PLFO_EN, "plfo_en");
        else if (row == 13u) format_tone_row(b, ASY_TONE_PLFO_AMT, "plfo_amt");
        else if (row == 14u) format_tone_row(b, ASY_TONE_PLFO_PERIOD, "plfo_period");
        else if (row == 23u) row_text(b, 2u, "Both LFOs have fixed sine shape; amount is bipolar.");
        else if (row == 24u) row_text(b, 2u, "Period unit is 16 ms. Edits apply at the next note-on.");
        break;
    default: break;
    }
}

static uint8_t format_row(AudioApp *a, unsigned row, char *b)
{
    unsigned style = S_NORMAL;
    row_init(b);
    if (row == 0u || row == 29u) row_hborder(b);
    if (a->mode == M_HOME) {
        format_home_row(a, row, b);
        if (row == 0u || row == 29u) style = S_TITLE;
        else if (row == 15u || row == 24u) style = S_PROMPT;
        else if (row == 27u) style = S_PROMPT;
        else if (row == 28u && a->output[0]) style = a->output_style;
    } else if (a->mode == M_PLAYER) {
        format_player_row(a, row, b);
        if (row == 0u || row == 29u || row == 2u) style = S_TITLE;
        else if (row == 5u || row == 15u || row == 27u) style = S_PROMPT;
        else if (row == 19u || row == 21u) style = S_RESULT;
    } else {
        if (row == 1u) style = S_TITLE;
        else if (row == 2u || row == 3u) style = S_PROMPT;
        else if (row == 23u || row == 24u) style = S_PROMPT;
        else if (row == 25u) style = S_PROMPT;
        else if (row == 27u) style = S_PROMPT;
        else if (row == 28u && a->output[0]) style = a->output_style;
        format_synth_row(a, row, b);
        if (a->page == P_BANK && row >= 6u && row < 6u + BANK_WINDOW) {
            unsigned entry = a->bank_scroll + row - 6u;
            if (entry < asy_bank_entry_count() && entry == a->bank_sel) style = S_TITLE;
        }
    }
    return (uint8_t)style;
}

static void ui_put_next(AudioApp *a, const AudioPlatform *p)
{
    unsigned r;
    /* 绝大多数音频帧没有新画面。不要为四次空刷新各扫描 30 个脏标志：
     * 50 MHz 上每样本只有约 2268 周期，这段空转足以让整曲播放欠载。 */
    if (a->active_row < 0 && !a->dirty_rows) return;
    if (a->active_row < 0) {
        int picked = -1;
        char line[SCREEN_COLS + 1u];
        for (r = 0u; r < SCREEN_ROWS; r++) if (a->dirty[r]) { picked = (int)r; break; }
        if (picked < 0) return;
        r = (unsigned)picked;
        a->dirty[r] = 0u;
        a->dirty_rows--;
        a->style[r] = format_row(a, r, line);
        { unsigned c; for (c = 0u; c < SCREEN_COLS; c++) a->screen[r][c] = (uint8_t)line[c]; }
        a->active_row = (int)r;
        a->active_col = 0u;
    }
    r = (unsigned)a->active_row;
    p->put_cell(r, a->active_col, (char)a->screen[r][a->active_col], a->style[r]);
    a->active_col++;
    if (a->active_col >= SCREEN_COLS) a->active_row = -1;
}

/* 播放器动态字段只改变化的格子。整行重排/重发会与 decoder 最重样本叠加
 * 超过 2268 周期预算，所以首次整屏在出声前完成，之后只发这些增量。 */
static void set_player_cell(AudioApp *a, const AudioPlatform *p,
                            unsigned row, unsigned col, char ch)
{
    uint8_t cell = (uint8_t)ch;
    if (a->screen[row][col] == cell) return;
    a->screen[row][col] = cell;
    p->put_cell(row, col, ch, S_RESULT);
}

static void paint_player_now(AudioApp *a, const AudioPlatform *p)
{
    unsigned r, c;
    char line[SCREEN_COLS + 1u];
    for (r = 0u; r < SCREEN_ROWS; r++) {
        uint8_t style = format_row(a, r, line);
        a->style[r] = style;
        a->dirty[r] = 0u;
        for (c = 0u; c < SCREEN_COLS; c++) {
            a->screen[r][c] = (uint8_t)line[c];
            p->put_cell(r, c, line[c], style);
        }
    }
    a->dirty_rows = 0u;
    a->active_row = -1;
    a->player_paint = 0u;
}

static void sync_cursor(AudioApp *a, const AudioPlatform *p)
{
    unsigned row = 0u, col = 0u, vis = 0u;
    if (a->mode == M_HOME) { row = 27u; col = 9u + a->input_len; vis = 1u; }
    else if (a->mode == M_SYNTH && a->page != P_BANK) { row = 27u; col = 7u + a->input_len; vis = 1u; }
    if (!a->cursor_set || row != a->cursor_row || col != a->cursor_col || vis != a->cursor_visible) {
        a->cursor_row = row; a->cursor_col = col; a->cursor_visible = vis; a->cursor_set = 1u;
        p->set_cursor(row, col, vis);
    }
}

typedef struct { const char *s; unsigned n; } Slice;

static int slice_is(Slice t, const char *s)
{
    unsigned n = str_len(s);
    return t.n == n && str_eq_n(t.s, s, n);
}

static int next_token(const char *s, unsigned len, unsigned *pos, Slice *out)
{
    unsigned i = *pos;
    while (i < len && s[i] == ' ') i++;
    if (i >= len) { *pos = i; return 0; }
    out->s = s + i;
    while (i < len && s[i] != ' ') i++;
    out->n = i - (unsigned)(out->s - s);
    *pos = i;
    return 1;
}

static int parse_i32(Slice t, int32_t *out)
{
    unsigned i = 0u, mag = 0u, limit;
    int neg = 0;
    if (i < t.n && (t.s[i] == '+' || t.s[i] == '-')) { neg = t.s[i] == '-'; i++; }
    if (i == t.n) return 0;
    limit = neg ? 2147483648u : 2147483647u;
    for (; i < t.n; i++) {
        unsigned d;
        if (t.s[i] < '0' || t.s[i] > '9') return 0;
        d = (unsigned)(t.s[i] - '0');
        if (mag > (limit - d) / 10u) return 0;
        mag = mag * 10u + d;
    }
    if (neg) *out = mag == 2147483648u ? (-2147483647 - 1) : -(int32_t)mag;
    else *out = (int32_t)mag;
    return 1;
}

static int find_param(Slice t, const ParamRef **out)
{
    unsigned i;
    for (i = 0u; i < sizeof g_params / sizeof g_params[0]; i++)
        if (slice_is(t, g_params[i].name)) { *out = &g_params[i]; return 1; }
    return 0;
}

static int parse_osc(Slice t, int32_t *out)
{
    unsigned i;
    for (i = 0u; i < 7u; i++)
        if (slice_is(t, g_osc_names[i])) { *out = (int32_t)i; return 1; }
    return 0;
}

static unsigned page_of_param(const ParamRef *r)
{
    if (!r->is_tone) return P_FX;
    return g_tone_ui[r->id].page;
}

static void output_status_error(AudioApp *a, const char *name, asy_status st)
{
    char m[OUT_SIZE];
    unsigned n = 0u;
    if (st == ASY_ERR_TYPE) { set_output(a, S_ERROR, "ERR: adjust needs an integer parameter"); return; }
    msg_add(m, &n, "ERR: ");
    msg_add(m, &n, name);
    if (st == ASY_ERR_RANGE) msg_add(m, &n, " out of range");
    else if (st == ASY_ERR_RENAME) msg_add(m, &n, ": rename not allowed");
    else if (st == ASY_ERR_DIRTY) msg_add(m, &n, ": save current tone first");
    else if (st == ASY_ERR_FULL) msg_add(m, &n, ": tone bank full");
    else if (st == ASY_ERR_NAME) msg_add(m, &n, ": invalid or duplicate name");
    else msg_add(m, &n, " rejected");
    set_output(a, S_ERROR, m);
}

static void execute_set_adjust(AudioApp *a, const char *cmd, unsigned len, int adjust)
{
    unsigned pos = 0u;
    Slice dummy, name, val;
    const ParamRef *pr = 0;
    int32_t value = 0, oldv = 0, newv = 0;
    asy_status st;
    char m[OUT_SIZE];
    unsigned n = 0u;
    (void)next_token(cmd, len, &pos, &dummy); /* set / adjust */
    if (!next_token(cmd, len, &pos, &name) || !find_param(name, &pr)) {
        set_output(a, S_ERROR, "ERR: unknown parameter");
        return;
    }
    if (a->page != page_of_param(pr)) {
        a->page = (uint8_t)page_of_param(pr);
        mark_all(a);
    }
    if (!next_token(cmd, len, &pos, &val)) {
        set_output(a, S_ERROR, adjust ? "ERR: usage: adjust <param> <delta>" : "ERR: usage: set <param> <value>");
        return;
    }
    if (next_token(cmd, len, &pos, &dummy)) {
        set_output(a, S_ERROR, "ERR: too many arguments");
        return;
    }
    if (pr->is_tone) {
        asy_tone_field id = (asy_tone_field)pr->id;
        if (!adjust && id == ASY_TONE_OSC) {
            if (!parse_osc(val, &value)) { set_output(a, S_ERROR, "ERR: osc must be none/sine/square/triangle/pulse/noise/saw"); return; }
        } else if (!parse_i32(val, &value)) {
            set_output(a, S_ERROR, "ERR: integer out of range or not an integer");
            return;
        }
        if (id == ASY_TONE_OSC && adjust) { set_output(a, S_ERROR, "ERR: adjust needs an integer parameter"); return; }
        (void)asy_tone_get(id, &oldv);
        st = adjust ? asy_tone_adjust(id, value) : asy_tone_set(id, value);
        if (st != ASY_OK) { output_status_error(a, pr->name, st); mark_all(a); return; }
        (void)asy_tone_get(id, &newv);
        msg_add(m, &n, "OK: "); msg_add(m, &n, pr->name);
        if (oldv == newv) {
            msg_add(m, &n, "=");
            if (id == ASY_TONE_OSC) msg_add(m, &n, osc_name((int)newv)); else msg_int(m, &n, (int)newv);
            msg_add(m, &n, " (unchanged)");
        } else {
            msg_add(m, &n, " ");
            if (id == ASY_TONE_OSC) msg_add(m, &n, osc_name((int)oldv)); else msg_int(m, &n, (int)oldv);
            msg_add(m, &n, " -> ");
            if (id == ASY_TONE_OSC) msg_add(m, &n, osc_name((int)newv)); else msg_int(m, &n, (int)newv);
            msg_add(m, &n, " (next note)");
        }
        set_output(a, S_RESULT, m);
    } else {
        asy_param_id id = (asy_param_id)pr->id;
        if (!parse_i32(val, &value)) { set_output(a, S_ERROR, "ERR: integer out of range or not an integer"); return; }
        (void)asy_get_param(id, &oldv);
        st = adjust ? asy_adjust_param(id, value) : asy_set_param(id, value);
        if (st != ASY_OK) { output_status_error(a, pr->name, st); mark_all(a); return; }
        (void)asy_get_param(id, &newv);
        msg_add(m, &n, "OK: "); msg_add(m, &n, pr->name);
        if (oldv == newv) { msg_add(m, &n, "="); msg_int(m, &n, (int)newv); msg_add(m, &n, " (unchanged)"); }
        else { msg_add(m, &n, " "); msg_int(m, &n, (int)oldv); msg_add(m, &n, " -> "); msg_int(m, &n, (int)newv); msg_add(m, &n, " (live)"); }
        set_output(a, S_RESULT, m);
    }
    mark_all(a);
}

static void execute_synth_line(AudioApp *a)
{
    const char *s = a->input;
    unsigned len = a->input_len, start = 0u, end = len, pos = 0u;
    Slice first, second, third;
    while (start < len && s[start] == ' ') start++;
    while (end > start && s[end - 1u] == ' ') end--;
    if (start == end) return;
    /* next_token counts from s; leading spaces already trimmed by skipping. */
    pos = start;
    if (!next_token(s, end, &pos, &first)) return;
    if (slice_is(first, "set")) { execute_set_adjust(a, s + start, end - start, 0); return; }
    if (slice_is(first, "adjust")) { execute_set_adjust(a, s + start, end - start, 1); return; }
    if (slice_is(first, "view")) {
        if (!next_token(s, end, &pos, &second) || next_token(s, end, &pos, &third)) {
            set_output(a, S_ERROR, "ERR: usage: view <fx|wave|env|lfo|bank>"); return;
        }
        {
            int i, hit = -1;
            for (i = 0; i < 5; i++) if (slice_is(second, g_page_cmd[i])) hit = i;
            if (hit < 0) { set_output(a, S_ERROR, "ERR: page must be fx, wave, env, lfo or bank"); return; }
            if (hit == P_BANK && a->page != P_BANK) a->return_page = a->page;
            a->page = (uint8_t)hit;
            if (hit == P_BANK) {
                unsigned total;
                a->bank_sel = asy_bank_selected_entry();
                total = asy_bank_entry_count();
                a->bank_scroll = a->bank_sel >= BANK_WINDOW ? a->bank_sel + 1u - BANK_WINDOW : 0u;
                if (a->bank_scroll + BANK_WINDOW > total && total > BANK_WINDOW)
                    a->bank_scroll = total - BANK_WINDOW;
                set_output(a, S_RESULT, "OK: view bank");
            } else set_output(a, S_RESULT, "OK: view page");
            mark_all(a);
        }
        return;
    }
    if (slice_is(first, "new")) {
        asy_status st;
        if (next_token(s, end, &pos, &second)) { set_output(a, S_ERROR, "ERR: usage: new"); return; }
        st = asy_bank_new();
        if (st == ASY_OK) set_output(a, S_RESULT, "OK: new tone; save <name>");
        else if (st == ASY_ERR_DIRTY) set_output(a, S_ERROR, "ERR: save current tone first");
        else if (st == ASY_ERR_FULL) set_output(a, S_ERROR, "ERR: tone bank full (32)");
        else set_output(a, S_ERROR, "ERR: cannot create tone");
        mark_all(a);
        return;
    }
    if (slice_is(first, "save")) {
        int has_name = next_token(s, end, &pos, &second);
        asy_status st;
        int was_draft = asy_tone_draft();
        if (has_name && next_token(s, end, &pos, &third)) { set_output(a, S_ERROR, "ERR: usage: save [name]"); return; }
        if (!has_name && was_draft) { set_output(a, S_ERROR, "ERR: usage: save <name>"); return; }
        st = asy_bank_save(has_name ? second.s : (const char *)0, has_name ? second.n : 0u);
        if (st == ASY_OK) {
            char m[OUT_SIZE];
            unsigned n = 0u;
            if (was_draft && has_name) {
                msg_add(m, &n, "OK: saved as ");
                { unsigned i; for (i = 0u; i < second.n && n + 1u < OUT_SIZE; i++) m[n++] = second.s[i]; m[n] = 0; }
            } else {
                msg_add(m, &n, "OK: saved");
            }
            set_output(a, S_RESULT, m);
        } else if (st == ASY_ERR_RENAME) set_output(a, S_ERROR, "ERR: rename not allowed");
        else if (st == ASY_ERR_NAME) set_output(a, S_ERROR, "ERR: name must be unique ASCII, 1..15 chars");
        else if (st == ASY_ERR_FULL) set_output(a, S_ERROR, "ERR: tone bank full (32)");
        else set_output(a, S_ERROR, "ERR: save failed");
        mark_all(a);
        return;
    }
    if (slice_is(first, "quit")) {
        if (next_token(s, end, &pos, &second)) { set_output(a, S_ERROR, "ERR: unknown command"); return; }
        a->exit_req = 1u;
        return;
    }
    set_output(a, S_ERROR, "ERR: unknown command");
}

static void finish_to_home(AudioApp *a)
{
    a->mode = M_HOME;
    a->player_paint = 0u;
    a->exit_req = 0u;
    a->active_row = -1;
    a->input_len = 0u;
    a->input_overflow = 0u;
    a->input[0] = 0;
    a->output[0] = 0;
    a->output_style = S_NORMAL;
    mark_all(a);
}

static void start_player(AudioApp *a)
{
    uint32_t len;
    synth_init();
    len = synth_length_samples();
    if (synth_error() || len == 0u) {
        a->output_style = S_ERROR;
        set_output(a, S_ERROR, "ERR: decoder resource error");
        return;
    }
    progress_init(&a->progress, len, AUDIO_FS);
    a->play_n = 0u;
    a->mode = M_PLAYER;
    a->player_paint = 1u;
    a->exit_req = 0u;
    a->active_row = -1;
    a->input_len = 0u; a->input[0] = 0;
    a->output[0] = 0;
    mark_all(a);
}

static void start_synth(AudioApp *a)
{
    if (asy_init() != ASY_OK) {
        set_output(a, S_ERROR, "ERR: synth resource error");
        return;
    }
    asy_bank_enter();
    a->mode = M_SYNTH;
    a->page = P_FX;
    a->return_page = P_FX;
    a->exit_req = 0u;
    a->active_row = -1;
    a->input_len = 0u; a->input_overflow = 0u; a->input[0] = 0;
    a->output[0] = 0;
    a->output_style = S_NORMAL;
    a->bank_sel = asy_bank_selected_entry();
    a->bank_scroll = 0u;
    mark_all(a);
}

static void execute_home(AudioApp *a)
{
    unsigned start = 0u, len = a->input_len;
    while (start < len && a->input[start] == ' ') start++;
    while (len > start && a->input[len - 1u] == ' ') len--;
    if (start == len) return;
    if (len - start == 4u && str_eq_n(a->input + start, "play", 4u)) start_player(a);
    else if (len - start == 5u && str_eq_n(a->input + start, "synth", 5u)) start_synth(a);
    else if (len - start == 4u && str_eq_n(a->input + start, "quit", 4u)) a->exit_req = 1u;
    else set_output(a, S_ERROR, "ERR: unknown command (use play, synth or quit)");
}

static void bank_move(AudioApp *a, int delta)
{
    unsigned total = asy_bank_entry_count();
    if (!total) return;
    if (delta > 0) a->bank_sel = a->bank_sel + 1u < total ? a->bank_sel + 1u : 0u;
    else a->bank_sel = a->bank_sel ? a->bank_sel - 1u : total - 1u;
    if (a->bank_sel < a->bank_scroll) a->bank_scroll = a->bank_sel;
    else if (a->bank_sel >= a->bank_scroll + BANK_WINDOW) a->bank_scroll = a->bank_sel + 1u - BANK_WINDOW;
    mark_all(a);
}

static void bank_enter_key(AudioApp *a)
{
    unsigned mine = asy_bank_selected_entry();
    asy_status st;
    if (a->bank_sel == mine) {
        a->page = a->return_page;
        set_output(a, S_RESULT, "OK: keep current tone");
        mark_all(a);
        return;
    }
    {
        unsigned target = a->bank_sel;
        char chosen_buf[ASY_TONE_NAME_BYTES];
        st = asy_bank_activate(target);
        if (st == ASY_OK) {
            const char *nm = asy_bank_name(asy_bank_slot_of_entry(target));
            unsigned i;
            for (i = 0u; i < ASY_TONE_NAME_BYTES - 1u && nm[i]; i++) chosen_buf[i] = nm[i];
            chosen_buf[i] = 0;
        }
        if (st == ASY_ERR_DIRTY) { set_output(a, S_ERROR, "ERR: save current tone first"); return; }
        if (st != ASY_OK) { set_output(a, S_ERROR, "ERR: cannot switch tone"); return; }
        {
            char m[OUT_SIZE];
            unsigned n = 0u, i;
            msg_add(m, &n, "OK: switched to ");
            for (i = 0u; chosen_buf[i] && n + 1u < OUT_SIZE; i++) m[n++] = chosen_buf[i];
            msg_add(m, &n, " (next note)");
            set_output(a, S_RESULT, m);
        }
        a->page = a->return_page;
        mark_all(a);
    }
}

static void synth_key(AudioApp *a, int key)
{
    if (a->page == P_BANK) {
        if (key == KEY_UP) bank_move(a, -1);
        else if (key == KEY_DOWN) bank_move(a, 1);
        else if (key == '\r') bank_enter_key(a);
        else if (key == KEY_ESC) { a->page = a->return_page; mark_all(a); }
        else if (key == KEY_CTRL_C) a->exit_req = 1u;
        return;
    }
    if (key == KEY_CTRL_C) { a->exit_req = 1u; return; }
    if (key == '\r') {
        a->input[a->input_len] = 0;
        if (a->input_overflow) set_output(a, S_ERROR, "ERR: command too long");
        else execute_synth_line(a);
        a->input_len = 0u; a->input_overflow = 0u; a->input[0] = 0;
        mark_row(a, 27u);
    } else if (key == '\b' || key == 127) {
        if (a->input_len) {
            a->input_len--;
            a->input[a->input_len] = 0;
            if (a->input_overflow) a->input_overflow = 0u;
            mark_row(a, 27u);
        }
    } else if (key >= 32 && key <= 126) {
        if (a->input_len < MAX_INPUT) {
            a->input[a->input_len++] = (char)key;
            a->input[a->input_len] = 0;
            mark_row(a, 27u);
        } else if (!a->input_overflow) {
            a->input_overflow = 1u;
            set_output(a, S_ERROR, "ERR: command too long");
        }
    }
}

static void home_key(AudioApp *a, int key)
{
    if (key == KEY_CTRL_C) {
        a->exit_req = 1u;
    } else if (key == '\r') {
        a->input[a->input_len] = 0;
        if (a->input_overflow) set_output(a, S_ERROR, "ERR: command too long");
        else execute_home(a);
        if (a->mode == M_HOME) {
            a->input_len = 0u; a->input_overflow = 0u; a->input[0] = 0;
            mark_row(a, 27u);
        }
    } else if (key == '\b' || key == 127) {
        if (a->input_len) { a->input_len--; a->input[a->input_len] = 0; if (a->input_overflow) a->input_overflow = 0u; mark_row(a, 27u); }
    } else if (key >= 32 && key <= 126) {
        if (a->input_len < MAX_INPUT) { a->input[a->input_len++] = (char)key; a->input[a->input_len] = 0; mark_row(a, 27u); }
        else if (!a->input_overflow) { a->input_overflow = 1u; set_output(a, S_ERROR, "ERR: command too long"); }
    }
}

static void handle_key(AudioApp *a, int key)
{
    if (a->mode == M_HOME) home_key(a, key);
    else if (a->mode == M_PLAYER) {
        if (key == KEY_CTRL_C) a->exit_req = 1u;
    } else synth_key(a, key);
}

typedef struct { uint8_t sample; uint8_t mode; } Frame;

static Frame produce(AudioApp *a)
{
    Frame f;
    f.mode = a->mode;
    if (a->mode == M_PLAYER) f.sample = synth_sample(a->play_n);
    else if (a->mode == M_SYNTH) f.sample = asy_next_sample();
    else f.sample = (uint8_t)AUDIO_MID;
    return f;
}

static void after_publish(AudioApp *a, Frame f, const AudioPlatform *p)
{
    if (f.mode == M_PLAYER && a->mode == M_PLAYER) {
        uint8_t old_bar = a->progress.bar;
        uint8_t changed = progress_advance(&a->progress, AUDIO_FS);
        a->play_n++;
        if (a->progress.played >= a->progress.total) finish_to_home(a);
        else {
            if (changed & (1u | 4u)) {
                const SynthProgress *q = &a->progress;
                set_player_cell(a, p, 19u, 13u, (char)('0' + q->minutes / 10u));
                set_player_cell(a, p, 19u, 14u, (char)('0' + q->minutes % 10u));
                set_player_cell(a, p, 19u, 16u, (char)('0' + q->seconds / 10u));
                set_player_cell(a, p, 19u, 17u, (char)('0' + q->seconds % 10u));
                set_player_cell(a, p, 19u, 54u, q->percent >= 100u ? '1' : ' ');
                set_player_cell(a, p, 19u, 55u, (char)('0' + (q->percent / 10u) % 10u));
                set_player_cell(a, p, 19u, 56u, (char)('0' + q->percent % 10u));
            }
            if (changed & 2u) {
                unsigned i;
                for (i = old_bar; i < a->progress.bar; i++)
                    set_player_cell(a, p, 21u, 3u + i, '#');
            }
        }
    }
}

/* 退出请求已生效：已算出的样本写完以后，如果它不是中点，就等下一次 ready
 * 写一个 MID 样本，把 PWM 停在静音电平后再交还控制权。 */
static void park_audio_output(const AudioPlatform *platform, uint8_t delivered)
{
    if (delivered == (uint8_t)AUDIO_MID) return;
    while (!platform->ready()) { }
    platform->write_sample((uint8_t)AUDIO_MID);
}

void audio_app_run(const AudioPlatform *platform)
{
    AudioApp *a = &g_app;
    unsigned i;
    a->mode = M_HOME; a->page = P_FX; a->return_page = P_FX; a->exit_req = 0u;
    a->play_n = 0u; a->input_len = 0u; a->input_overflow = 0u; a->input[0] = 0;
    a->output[0] = 0; a->output_style = S_NORMAL;
    a->bank_sel = 0u; a->bank_scroll = 0u; a->active_row = -1; a->active_col = 0u;
    a->player_paint = 0u;
    a->cursor_set = 0u; a->cursor_row = a->cursor_col = a->cursor_visible = 0u;
    for (i = 0u; i < SCREEN_ROWS; i++) { a->dirty[i] = 1u; a->screen[i][0] = 0u; }
    a->dirty_rows = SCREEN_ROWS;
    for (;;) {
        Frame f;
        unsigned k;
        int key;
        /* 进入播放器时先备好整屏：此时 PWM 仍保持 HOME 的中点静音，不丢样本。 */
        if (a->mode == M_PLAYER && a->player_paint) paint_player_now(a, platform);
        f = produce(a);
        /* 只在已算出本帧样本后取键；一个空档最多一个键、少量显存写入。 */
        key = platform->poll_key();
        if (key >= 0) handle_key(a, key);
        if (!a->exit_req) {
            for (k = 0u; k < UI_CELLS_PER_STEP; k++) ui_put_next(a, platform);
            sync_cursor(a, platform);
            while (!platform->ready()) {
                key = platform->poll_key();
                if (key >= 0) handle_key(a, key);
                if (!a->exit_req) {
                    for (k = 0u; k < UI_CELLS_PER_STEP; k++) ui_put_next(a, platform);
                    sync_cursor(a, platform);
                }
            }
        } else {
            /* 退出请求优先：不再取键、不再刷屏，只等本帧样本的发送空档。 */
            while (!platform->ready()) { }
        }
        platform->write_sample(f.sample);
        if (a->exit_req) {
            park_audio_output(platform, f.sample);
            finish_to_home(a);      /* 清 UI/输入状态并清 exit_req；不保存音色 */
            return;
        }
        after_publish(a, f, platform);
    }
}
