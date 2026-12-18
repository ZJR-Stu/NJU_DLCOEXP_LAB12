/* 主机端到端脚本：真实 decoder/synth DSP + 内存 VGA/键盘/音频握手模型。 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio_app.h"
#include "audio-decoder/src/dsp/progress.h"
#include "synth/src/asy.h"
#include "synth/src/dsp/tone.h"

extern void synth_init(void);
extern uint8_t synth_error(void);
extern uint32_t synth_length_samples(void);
extern uint8_t synth_sample(uint32_t n);

enum { S_NORMAL = 0, S_PROMPT = 1, S_RESULT = 2, S_ERROR = 3, S_TITLE = 4 };
#define MAX_EVENTS 4096u
#define MAX_SNAPS 32u
#define TEST_MAX_SAMPLES 5000000u

typedef struct { unsigned at; int key; } Event;
typedef struct { char ch; unsigned style; } Cell;
static Event events[MAX_EVENTS];
static unsigned event_count, next_event;
static unsigned frame_count, stop_at, ready_wait;
static unsigned script_t;
static Cell screen[30][70];
static Cell snaps[MAX_SNAPS][30][70];
static unsigned cap_frame[MAX_SNAPS];
static int captured[MAX_SNAPS];
static unsigned snap_cr[MAX_SNAPS], snap_cc[MAX_SNAPS], snap_cv[MAX_SNAPS];
static unsigned char samples[TEST_MAX_SAMPLES];
static unsigned sample_count;
static unsigned cursor_row, cursor_col, cursor_visible;
static unsigned long ui_calls;
static int failed;

#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while (0)

static void add_event(unsigned at, int key)
{
    if (event_count >= MAX_EVENTS) { printf("event overflow\n"); exit(2); }
    events[event_count].at = at;
    events[event_count].key = key;
    event_count++;
}

static unsigned type_cmd(const char *s)
{
    unsigned enter;
    while (*s) add_event(script_t++, (unsigned char)*s++);
    enter = script_t++;
    add_event(enter, '\r');
    return enter;
}

static void wait_capture(unsigned id, unsigned frames)
{
    script_t += frames;
    if (id < MAX_SNAPS) cap_frame[id] = script_t;
    script_t += 10u;
}

static void key_at(unsigned at, int key) { add_event(at, key); }

static void snapshot_take(unsigned id)
{
    unsigned r, c;
    captured[id] = 1;
    for (r = 0; r < 30u; r++) for (c = 0; c < 70u; c++) snaps[id][r][c] = screen[r][c];
    snap_cr[id] = cursor_row; snap_cc[id] = cursor_col; snap_cv[id] = cursor_visible;
}

static uint8_t fake_ready(void)
{
    if (ready_wait) { ready_wait--; return 0u; }
    return 1u;
}

static void fake_write(uint8_t sample)
{
    unsigned i;
    if (sample_count >= TEST_MAX_SAMPLES) { printf("sample overflow\n"); exit(2); }
    samples[sample_count++] = sample;
    frame_count++;
    ready_wait = 2u;
    for (i = 0; i < MAX_SNAPS; i++)
        if (cap_frame[i] == frame_count && !captured[i]) snapshot_take(i);
}

static int fake_poll(void)
{
    if (next_event < event_count && events[next_event].at <= frame_count) {
        return events[next_event++].key;
    }
    return -1;
}

static void fake_put(unsigned row, unsigned col, char ch, unsigned style)
{
    if (row >= 30u || col >= 70u) { printf("bad put %u,%u\n", row, col); exit(2); }
    screen[row][col].ch = ch;
    screen[row][col].style = style;
    ui_calls++;
}

static void fake_cursor(unsigned row, unsigned col, unsigned visible)
{
    cursor_row = row; cursor_col = col; cursor_visible = visible;
}

static int fake_stop(void) { return frame_count >= stop_at; }

static const AudioPlatform platform = {
    fake_ready, fake_write, fake_poll, fake_put, fake_cursor, fake_stop
};

static char snap_text[MAX_SNAPS][30][71];
static void freeze_snaps(void)
{
    unsigned id, r, c;
    for (id = 0; id < MAX_SNAPS; id++) for (r = 0; r < 30u; r++) {
        for (c = 0; c < 70u; c++) snap_text[id][r][c] = snaps[id][r][c].ch;
        snap_text[id][r][70] = 0;
    }
}

static int has_snap(unsigned id, const char *s)
{
    unsigned r;
    for (r = 0; r < 30u; r++) if (strstr(snap_text[id][r], s)) return 1;
    return 0;
}

static int row_has(unsigned id, unsigned row, const char *s)
{
    return strstr(snap_text[id][row], s) != 0;
}

static void trim_field(unsigned id, unsigned row, unsigned col, unsigned width, char *out)
{
    unsigned a = col, b = col + width, n = 0;
    while (a < b && snap_text[id][row][a] == ' ') a++;
    while (b > a && snap_text[id][row][b - 1u] == ' ') b--;
    while (a < b) out[n++] = snap_text[id][row][a++];
    out[n] = 0;
}

static void expect_field(unsigned id, unsigned row, unsigned col, unsigned width, const char *want, int line)
{
    char got[32];
    trim_field(id, row, col, width, got);
    if (strcmp(got, want) != 0) { printf("FAIL line %d snap %u row %u value='%s' want='%s'\n", line, id, row, got, want); failed++; }
}
#define FIELD(id,row,col,width,want) expect_field(id,row,col,width,want,__LINE__)
#define HAS(id,s) do { if (!has_snap(id,s)) { printf("FAIL line %d snap %u missing '%s'\n", __LINE__, id, s); failed++; } } while (0)
#define ROW(id,row,s) do { if (!row_has(id,row,s)) { printf("FAIL line %d snap %u row %u missing '%s'\n", __LINE__, id,row,s); failed++; } } while (0)

static void dump_snap(unsigned id)
{
    unsigned r;
    printf("--- snapshot %u (captured=%d frame=%u) ---\n", id, captured[id], cap_frame[id]);
    for (r = 0; r < 30u; r++) printf("%02u %s\n", r, snap_text[id][r]);
}

int main(void)
{
    unsigned te, te2, ctrl_frame, start2, k, i;
    uint32_t len;
    unsigned char *expect;
    const unsigned mid_k = 100000u;
    unsigned saved_frames;

    memset(screen, ' ', sizeof screen);
    for (i = 0; i < MAX_SNAPS; i++) cap_frame[i] = 0xffffffffu;
    cap_frame[0] = 190u;      /* fully painted initial HOME */

    printf("audio app: scripted TUI, bank, playback, safe-point Ctrl+C\n");
    script_t = 200u;
    te = type_cmd("synth");
    (void)te;
    wait_capture(1, 260);

    type_cmd("set delay_sounds 10"); /* stays fx, rejected, old value */
    wait_capture(2, 260);
    type_cmd("set delay_sounds 4");
    wait_capture(3, 260);
    type_cmd("view wave");
    wait_capture(4, 260);
    type_cmd("set osc saw");
    wait_capture(5, 260);
    type_cmd("view env");
    wait_capture(6, 260);
    type_cmd("adjust venv_a 5");
    wait_capture(7, 260);
    type_cmd("set venv_a 300");
    wait_capture(8, 260);
    type_cmd("view lfo");
    wait_capture(9, 260);
    type_cmd("adjust vlfo_amt 16");
    wait_capture(10, 260);
    type_cmd("set plfo_en 2");
    wait_capture(11, 260);
    type_cmd("view bank");
    wait_capture(12, 260);

    /* Up only moves the highlight; Enter on another dirty target is rejected. */
    {
        unsigned upframe = script_t;
        key_at(upframe, 0x82);
        wait_capture(13, 260);
        key_at(script_t, '\r');
        wait_capture(14, 260);
        key_at(script_t, 0x1b); /* Esc back to LFO */
        wait_capture(15, 260);
    }
    type_cmd("save MyLead");
    wait_capture(16, 260);
    type_cmd("save Renamed");
    wait_capture(17, 260);
    type_cmd("adjust vlfo_amt 0"); /* allowed integer, unchanged */
    wait_capture(18, 260);
    type_cmd("new");
    wait_capture(19, 260);
    type_cmd("view wave");
    wait_capture(20, 260);
    type_cmd("new");
    wait_capture(21, 260);
    type_cmd("save MyLead"); /* duplicate name */
    wait_capture(22, 260);
    type_cmd("save Square2");
    wait_capture(23, 260);
    type_cmd("view bank");
    wait_capture(24, 260);
    /* Highlight MyLead, without Enter -> still Square2. */
    key_at(script_t, 0x82);
    wait_capture(25, 260);
    key_at(script_t, '\r'); /* Enter: switch to MyLead, back to LFO */
    wait_capture(26, 260);
    type_cmd("set vol 100");
    wait_capture(27, 260);
    type_cmd("view bank");
    wait_capture(28, 260);
    key_at(script_t, 0x83); /* Square2 */
    wait_capture(29, 260);
    key_at(script_t, '\r'); /* dirty switch rejected, still in bank */
    wait_capture(30, 260);
    if (script_t >= TEST_MAX_SAMPLES) return 2;

    /* Continue the same run with quit / play. Reuse screen snapshots separately below. */
    {
        unsigned quit_enter;
        key_at(script_t, 0x1b);
        script_t += 20u;
        quit_enter = type_cmd("save"); /* overwrite already-named MyLead */
        wait_capture(31, 260);
        (void)quit_enter;
    }
    /* Capture space exhausted: stop this first run here; the scripted UI assertions run first. */
    stop_at = script_t;
    audio_app_run(&platform);
    freeze_snaps();

    CK(captured[0]); HAS(0, "A U D I O   W O R K B E N C H"); HAS(0, "CMDS: play | synth"); HAS(0, "play"); HAS(0, "synth");
    CK(!has_snap(0, "BRAINIAC")); CK(!has_snap(0, "NOTES")); CK(!has_snap(0, "Notes"));
    ROW(0, 0, "+-----"); ROW(0, 29, "+-----");
    CK(snap_cr[0] == 27u && snap_cc[0] == 9u && snap_cv[0] == 1u);
    CK(snap_cr[1] == 27u && snap_cc[1] == 7u && snap_cv[1] == 1u);

    HAS(1, "SYNTH / FX"); HAS(1, "12.00 s"); HAS(1, "CMDS: set/adjust"); FIELD(1, 7, 20, 8, "160"); FIELD(1, 8, 20, 8, "1");
    FIELD(1, 9, 20, 8, "50"); FIELD(1, 13, 20, 8, "1"); FIELD(1, 14, 20, 8, "12");
    CK(captured[2]); FIELD(2, 8, 20, 8, "1"); HAS(2, "ERR: delay_sounds out of range");
    CK(captured[3]); FIELD(3, 8, 20, 8, "4"); HAS(3, "OK: delay_sounds 1 -> 4 (live)");

    HAS(4, "SYNTH / WAVE"); FIELD(4, 7, 20, 8, "square"); FIELD(4, 8, 20, 8, "150"); HAS(4, "OK: view page");
    CK(captured[5]); FIELD(5, 7, 20, 8, "saw"); HAS(5, "OK: osc square -> saw (next note)");
    FIELD(5, 8, 20, 8, "150");
    HAS(6, "SYNTH / ENV"); FIELD(6, 8, 20, 8, "1"); FIELD(6, 20, 20, 8, "0"); HAS(6, "OK: view page");
    HAS(6, "apply next note"); CK(captured[7]); FIELD(7, 8, 20, 8, "6"); HAS(7, "OK: venv_a 1 -> 6 (next note)");
    CK(captured[8]); FIELD(8, 8, 20, 8, "6"); HAS(8, "ERR: venv_a out of range");

    HAS(9, "SYNTH / LFO"); FIELD(9, 8, 20, 8, "0"); FIELD(9, 9, 20, 8, "0");
    CK(captured[10]); FIELD(10, 8, 20, 8, "16"); HAS(10, "OK: vlfo_amt 0 -> 16 (next note)");
    CK(captured[11]); FIELD(11, 12, 20, 8, "0"); HAS(11, "ERR: plfo_en out of range");
    CK(captured[12]); HAS(12, "SYNTH / BANK"); HAS(12, "OK: view bank");
    HAS(12, "square-lead"); /* window shows entries after scrolling to draft 18 */
    HAS(12, "(unnamed)"); ROW(12, 27, "bank> UP/DOWN");

    CK(captured[13]); ROW(13, 6 + 14, ">");
    CK(captured[14]); HAS(14, "ERR: save current tone first");
    CK(captured[15]); HAS(15, "SYNTH / LFO");
    CK(captured[16]); HAS(16, "OK: saved as MyLead"); CK(asy_tone_draft() == 0);
    CK(captured[17]); HAS(17, "ERR: rename not allowed"); CK(strcmp(asy_bank_name(18), "MyLead") == 0);
    CK(captured[18]); HAS(18, "OK: vlfo_amt=16 (unchanged)");

    CK(captured[19]); HAS(19, "SYNTH / LFO"); HAS(19, "OK: new tone; save <name>");
    CK(captured[20]); HAS(20, "SYNTH / WAVE"); FIELD(20, 7, 20, 8, "square"); FIELD(20, 8, 20, 8, "150");
    CK(captured[21]); HAS(21, "ERR: save current tone first");
    CK(captured[22]); HAS(22, "ERR: name must be unique ASCII, 1..15 chars");
    CK(captured[23]); HAS(23, "OK: saved as Square2"); CK(asy_bank_saved_count() == 20u);

    CK(captured[24]); HAS(24, "SYNTH / BANK"); HAS(24, "Square2"); HAS(24, "MyLead");
    CK(captured[25]); HAS(25, "Square2"); HAS(25, "MyLead");
    /* The * stays on Square2 until Enter: after ENTER the current tone is MyLead. */
    CK(captured[26]); HAS(26, "SYNTH / WAVE"); HAS(26, "OK: switched to MyLead (next note)");
    CK(strcmp(asy_bank_name(18), "MyLead") == 0);
    CK(captured[27]); FIELD(27, 8, 20, 8, "100"); HAS(27, "OK: vol 150 -> 100 (next note)");
    CK(captured[28]); HAS(28, "SYNTH / BANK");
    CK(captured[29]); HAS(29, "Square2");
    CK(captured[30]); HAS(30, "ERR: save current tone first");
    CK(captured[31]); HAS(31, "SYNTH / WAVE"); HAS(31, "OK: saved");
    /* Save without a name overwrites the named tone. */
    CK(strcmp(asy_bank_name(18), "MyLead") == 0);
    {
        int32_t v = 0;
        CK(asy_tone_get(ASY_TONE_VOL, &v) == ASY_OK && v == 100);
        CK(asy_tone_dirty() == 0);
    }
    printf("UI frames=%u writes=%u cells=%lu\n", frame_count, sample_count, ui_calls);

    if (failed) {
        unsigned id;
        for (id = 0; id <= 31u; id++) if (captured[id]) dump_snap(id);
        printf("FAILED %d UI checks\n", failed);
        return 1;
    }
    printf("PASS audio app: home, all parameter pages, bank editing and switching\n");

    /* ---- Phase 2: same controller, fresh reset/session, real playback samples ---- */
    memset(screen, ' ', sizeof screen);
    memset(samples, 0, sizeof samples);
    memset(captured, 0, sizeof captured);
    for (i = 0; i < MAX_SNAPS; i++) cap_frame[i] = 0xffffffffu;
    event_count = next_event = frame_count = sample_count = 0u;
    ready_wait = 0u; ui_calls = 0u;
    cursor_row = cursor_col = cursor_visible = 0u;
    script_t = 50u;
    te = type_cmd("play");
    ctrl_frame = te + 1u + mid_k;
    key_at(ctrl_frame, 0x03);
    cap_frame[0] = te + 99000u;       /* mid-pass HUD after 4 seconds / 1 bar cell */
    cap_frame[1] = ctrl_frame + 250u; /* HOME repainted after Ctrl+C */
    start2 = ctrl_frame + 300u;
    for (i = 0u; i < 5u; i++) add_event(start2 + i, (int)(unsigned char)"play\r"[i]);
    te2 = start2 + 4u;
    synth_init();
    CK(synth_error() == 0u);
    len = synth_length_samples();
    CK(len == 2712150u);               /* decoder full score remains unchanged: 123.00 s */
    stop_at = te2 + len + 1u + 220u;  /* one full pass, then enough frames to paint HOME */
    cap_frame[2] = stop_at;
    audio_app_run(&platform);
    freeze_snaps();
    CK(captured[0] && captured[1] && captured[2]);
    ROW(0, 2, "AUDIO / PLAYER"); ROW(0, 15, "Brainiac Maniac");
    ROW(0, 19, "00:04 / 02:03"); ROW(0, 19, "3%"); ROW(0, 21, "[#");
    CK(snap_cv[0] == 0u);
    HAS(1, "A U D I O   W O R K B E N C H"); CK(!has_snap(1, "AUDIO / PLAYER"));
    CK(snap_cv[1] == 1u && snap_cr[1] == 27u && snap_cc[1] == 9u);
    HAS(2, "A U D I O   W O R K B E N C H"); CK(snap_cv[2] == 1u);

    /* Exactly mid_k+1 decoder samples were delivered before Ctrl+C took effect. */
    synth_init();
    for (k = 0u; k <= mid_k; k++) {
        uint8_t want = synth_sample(k);
        if (samples[te + 1u + k] != want) {
            printf("FAIL short play sample %u got %u want %u\n", k, samples[te + 1u + k], want);
            failed++; break;
        }
    }
    CK(ctrl_frame == te + 1u + mid_k);
    CK(samples[ctrl_frame + 1u] == 128u); /* first idle HOME sample after delivery */
    CK(sample_count >= stop_at);

    /* A whole second entry produces the complete one-pass decoder reference, in order. */
    synth_init();
    for (k = 0u; k < len; k++) {
        uint8_t want = synth_sample(k);
        if (samples[te2 + 1u + k] != want) {
            printf("FAIL full play sample %u got %u want %u\n", k, samples[te2 + 1u + k], want);
            failed++; break;
        }
    }
    CK(samples[te2 + len + 1u] == 128u);
    CK(samples[te2 + len + 2u] == 128u);
    printf("full pass: %u samples, entered frame %u, returned frame %u\n", len, te2, te2 + len);
    (void)expect; (void)saved_frames;
    if (failed) {
        unsigned id;
        for (id = 0u; id < 3u; id++) if (captured[id]) dump_snap(id);
        printf("FAILED %d total checks\n", failed); return 1;
    }
    printf("PASS audio app: Ctrl+C delay and automatic full-song return\n");
    return 0;
}
