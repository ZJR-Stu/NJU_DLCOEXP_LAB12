/* 主机端到端脚本：真实 decoder/synth DSP + 内存 VGA/键盘/音频握手模型。
 * audio_app_run 现在正常返回：检查 quit/Ctrl+C 从 HOME/player/synth/编辑输入
 * 退回平台的时刻、安全交付样本与 MID 静音停靠；退出后不再取键/写样本。 */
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
static unsigned frame_count, ready_wait;
static unsigned script_t;
static Cell screen[30][70];
static Cell snaps[MAX_SNAPS][30][70];
static unsigned cap_frame[MAX_SNAPS];
static int captured[MAX_SNAPS];
static unsigned snap_cr[MAX_SNAPS], snap_cc[MAX_SNAPS], snap_cv[MAX_SNAPS];
static unsigned char samples[TEST_MAX_SAMPLES];
static unsigned sample_count;
static unsigned char hw_pending = 128u; /* 模拟 RTL audio_mmio 最后写入的样本 */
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

static void type_text(const char *s)
{
    while (*s) add_event(script_t++, (unsigned char)*s++);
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
    hw_pending = sample;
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

static const AudioPlatform platform = {
    fake_ready, fake_write, fake_poll, fake_put, fake_cursor
};

/* 每个阶段模拟一次新的宿主复位；keep_screen=1 可保留上一界面，用来检查
 * 重新进入 audio 时 HOME 是否把旧 synth 画面全部覆盖。 */
static void reset_host(int keep_screen)
{
    unsigned i;
    if (!keep_screen) memset(screen, ' ', sizeof screen);
    memset(samples, 0, sizeof samples);
    memset(captured, 0, sizeof captured);
    for (i = 0u; i < MAX_SNAPS; i++) cap_frame[i] = 0xffffffffu;
    event_count = next_event = frame_count = sample_count = 0u;
    ready_wait = 0u;
    ui_calls = 0u;
    cursor_row = cursor_col = cursor_visible = 0u;
    hw_pending = 128u;
    script_t = 50u;
}

/* 让 synth 从槽 0 的已保存音色确定性开始；与 start_synth 的 asy_init +
 * asy_bank_enter 一致，便于退出后重放同一条参考样本流。 */
static void synth_prepare_slot0(void)
{
    CK(asy_init() == ASY_OK);
    if (asy_bank_selected_entry() != 0u) CK(asy_bank_activate(0u) == ASY_OK);
    asy_bank_enter();
}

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
    unsigned k, i;

    memset(screen, ' ', sizeof screen);
    for (i = 0; i < MAX_SNAPS; i++) cap_frame[i] = 0xffffffffu;
    cap_frame[0] = 190u;      /* fully painted initial HOME */

    printf("audio app: scripted TUI, bank, playback, safe-point Ctrl+C\n");
    script_t = 200u;
    (void)type_cmd("synth");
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
        unsigned quit_enter, residual_idx, delivered;
        key_at(script_t, 0x1b);
        script_t += 20u;
        (void)type_cmd("save"); /* overwrite already-named MyLead */
        wait_capture(31, 260);
        /* New UX: synth `quit` leaves audio altogether and returns to the terminal. */
        quit_enter = type_cmd("quit");
        residual_idx = event_count;
        key_at(script_t++, 'x'); /* typed after Enter; audio must not consume it */
        audio_app_run(&platform);
        freeze_snaps();
        delivered = samples[quit_enter];
        CK(frame_count == quit_enter + 1u + (delivered != 128u ? 1u : 0u));
        CK(sample_count == frame_count);
        CK(hw_pending == 128u);
        CK(samples[frame_count - 1u] == 128u);
        CK(next_event == residual_idx);
        next_event = event_count; /* 模拟板端退出时排空残留键盘 FIFO */
        printf("synth quit at frame %u: delivered current sample %u, returned at frame %u\n",
               quit_enter, delivered, frame_count);
    }

    CK(captured[0]); HAS(0, "A U D I O   W O R K B E N C H"); HAS(0, "CMDS: play | synth"); HAS(0, "play"); HAS(0, "synth");
    HAS(0, "quit     Leave audio and return to the terminal prompt.");
    HAS(0, "CMDS: play | synth | quit    Ctrl+C: exit audio");
    CK(!has_snap(0, "BRAINIAC")); CK(!has_snap(0, "NOTES")); CK(!has_snap(0, "Notes"));
    ROW(0, 0, "+-----"); ROW(0, 29, "+-----");
    CK(snap_cr[0] == 27u && snap_cc[0] == 9u && snap_cv[0] == 1u);
    CK(snap_cr[1] == 27u && snap_cc[1] == 7u && snap_cv[1] == 1u);

    HAS(1, "SYNTH / FX"); HAS(1, "12.00 s"); HAS(1, "CMDS: set/adjust"); FIELD(1, 7, 20, 8, "160"); FIELD(1, 8, 20, 8, "1");
    ROW(1, 2, "quit or Ctrl+C: leave audio for terminal; unsaved edits lost");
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

    printf("-- exit semantics: quit/Ctrl+C return to platform, safe samples and stop --\n");

    /* HOME: `quit` + Enter returns to the caller; HOME already emits MID each frame. */
    {
        unsigned quit_enter, residual_idx;
        reset_host(1);
        quit_enter = type_cmd("quit");
        residual_idx = event_count;
        key_at(script_t++, 'x'); /* typed after Enter; must stay for the terminal */
        audio_app_run(&platform);
        CK(frame_count == quit_enter + 1u);
        CK(sample_count == frame_count);
        CK(hw_pending == 128u);
        for (k = 0u; k < sample_count; k++) CK(samples[k] == 128u);
        CK(next_event == residual_idx); /* no poll after the exit request */
        next_event = event_count;       /* host stands in for board_drain_keys() */
        printf("HOME quit: Enter frame %u, returned frame %u, writes=%u, last=%u\n",
               quit_enter, frame_count, sample_count, hw_pending);
    }

    /* HOME Ctrl+C while the input line has text: leave immediately, not clear-and-stay. */
    {
        unsigned ctrl_frame, residual_idx;
        reset_host(1);
        script_t = 250u; /* let the initial HOME finish painting before typing */
        type_text("qui");
        ctrl_frame = script_t + 5u;
        key_at(ctrl_frame, 0x03);
        script_t = ctrl_frame + 1u;
        residual_idx = event_count;
        key_at(script_t++, 'x');
        cap_frame[0] = ctrl_frame;
        audio_app_run(&platform);
        freeze_snaps();
        CK(captured[0]);
        CK(frame_count == ctrl_frame + 1u);
        CK(sample_count == frame_count);
        CK(hw_pending == 128u);
        for (k = 0u; k < sample_count; k++) CK(samples[k] == 128u);
        CK(next_event == residual_idx);
        next_event = event_count;
        HAS(0, "A U D I O   W O R K B E N C H"); HAS(0, "CMDS: play | synth | quit");
        ROW(0, 27, "audio> qui"); /* input was being edited, not an entered command */
        CK(snap_cr[0] == 27u && snap_cc[0] == 12u && snap_cv[0] == 1u);
        printf("HOME Ctrl+C during input: frame %u -> returned frame %u, writes=%u\n",
               ctrl_frame, frame_count, sample_count);
    }

    /* Player Ctrl+C: deliver exactly the current decoder sample, then park at MID. */
    {
        unsigned mid_k, te, ctrl_frame, residual_idx;
        uint8_t ref = 128u;
        synth_init();
        CK(synth_error() == 0u);
        for (mid_k = 0u; ; mid_k++) {
            ref = synth_sample(mid_k);
            if (mid_k >= 100000u && ref != 128u) break;
            if (mid_k > 200000u) { CK(0); break; }
        }
        reset_host(1);
        te = type_cmd("play");
        ctrl_frame = te + 1u + mid_k;
        key_at(ctrl_frame, 0x03);
        script_t = ctrl_frame + 1u;
        residual_idx = event_count;
        for (i = 0u; i < 4u; i++) key_at(script_t++, (int)(unsigned char)"tail"[i]);
        cap_frame[0] = te + 99000u; /* mid-pass HUD after 4 seconds / 1 bar cell */
        audio_app_run(&platform);
        freeze_snaps();
        CK(captured[0]);
        CK(frame_count == ctrl_frame + 2u);
        CK(sample_count == frame_count);
        CK(hw_pending == 128u);
        CK(ref != 128u && samples[ctrl_frame] == ref);
        CK(samples[ctrl_frame + 1u] == 128u); /* one MID write parks PWM at silence */
        CK(next_event == residual_idx);
        next_event = event_count;
        ROW(0, 2, "AUDIO / PLAYER"); ROW(0, 15, "Brainiac Maniac");
        ROW(0, 19, "00:04 / 02:03"); ROW(0, 19, "3%"); ROW(0, 21, "[#");
        CK(snap_cv[0] == 0u);
        for (i = 0u; i <= te; i++) CK(samples[i] == 128u);
        synth_init();
        for (k = 0u; k <= mid_k; k++) {
            uint8_t want = synth_sample(k);
            if (samples[te + 1u + k] != want) {
                printf("FAIL short play sample %u got %u want %u\n", k, samples[te + 1u + k], want);
                failed++; break;
            }
        }
        printf("player Ctrl+C: delivered decoder index %u=%u at frame %u, parked MID at %u, returned %u\n",
               mid_k, (unsigned)ref, ctrl_frame, ctrl_frame + 1u, frame_count);
    }

    /* Synth Ctrl+C while typing a command: stream is a true synth prefix, then MID. */
    {
        unsigned te_synth, ctrl_frame, residual_idx, sample_idx, start_input, input_last;
        uint8_t ref_val = 128u;
        synth_prepare_slot0();
        for (sample_idx = 0u; ; sample_idx++) {
            ref_val = asy_next_sample();
            if (sample_idx >= 3000u && ref_val != 128u) break;
            if (sample_idx > 20000u) { CK(0); break; }
        }
        reset_host(1);
        te_synth = type_cmd("synth");
        ctrl_frame = te_synth + 1u + sample_idx;
        start_input = te_synth + 1000u;
        script_t = start_input;
        type_text("set vol 12"); /* typed but NOT entered */
        input_last = script_t - 1u;
        script_t = ctrl_frame;
        key_at(script_t++, 0x03);
        residual_idx = event_count;
        for (i = 0u; i < 4u; i++) key_at(script_t++, (int)(unsigned char)"tail"[i]);
        cap_frame[0] = input_last + 100u; /* editing state before Ctrl+C */
        audio_app_run(&platform);
        freeze_snaps();
        CK(captured[0]);
        CK(frame_count == ctrl_frame + 2u);
        CK(sample_count == frame_count);
        CK(hw_pending == 128u);
        CK(ref_val != 128u && samples[ctrl_frame] == ref_val);
        CK(samples[ctrl_frame + 1u] == 128u);
        CK(next_event == residual_idx);
        next_event = event_count;
        HAS(0, "SYNTH / FX");
        ROW(0, 2, "quit or Ctrl+C: leave audio for terminal; unsaved edits lost");
        ROW(0, 27, "cmd> set vol 12");
        CK(!has_snap(0, "OK: vol")); /* command never executed */
        CK(snap_cr[0] == 27u && snap_cc[0] == 17u && snap_cv[0] == 1u);
        synth_prepare_slot0();
        for (k = 0u; k <= sample_idx; k++) {
            uint8_t want = asy_next_sample();
            if (samples[te_synth + 1u + k] != want) {
                printf("FAIL synth edit-exit sample %u got %u want %u\n",
                       k, samples[te_synth + 1u + k], (unsigned)want);
                failed++; break;
            }
        }
        printf("synth Ctrl+C while editing: delivered synth index %u=%u at frame %u, parked MID at %u, returned %u\n",
               sample_idx, (unsigned)ref_val, ctrl_frame, ctrl_frame + 1u, frame_count);
    }

    /* Synth `quit` (Enter) after an unsaved edit exits; the next entry reloads .data. */
    {
        int32_t orig_vol = 0, seen_vol = 0;
        unsigned new_vol, set_enter, quit_enter, residual_idx, delivered;
        unsigned te_re, ctrl_re, residual_re;
        char setcmd[32], origbuf[16];
        synth_prepare_slot0();
        CK(asy_tone_get(ASY_TONE_VOL, &orig_vol) == ASY_OK);
        new_vol = orig_vol == 77 ? 78u : 77u;
        snprintf(setcmd, sizeof setcmd, "set vol %u", new_vol);

        reset_host(1);
        script_t = 50u;
        (void)type_cmd("synth");
        script_t = 155u; /* after synth entry */
        set_enter = type_cmd(setcmd);
        script_t = set_enter + 300u; /* full repaint (mark_all) incl. output row */
        cap_frame[0] = script_t;
        script_t += 20u;
        quit_enter = type_cmd("quit");
        residual_idx = event_count;
        key_at(script_t++, 'x');
        audio_app_run(&platform);
        freeze_snaps();
        CK(captured[0]);
        delivered = samples[quit_enter];
        CK(frame_count == quit_enter + 1u + (delivered != 128u ? 1u : 0u));
        CK(sample_count == frame_count);
        CK(hw_pending == 128u);
        CK(samples[frame_count - 1u] == 128u);
        CK(next_event == residual_idx);
        next_event = event_count;
        ROW(0, 1, "SYNTH / WAVE"); HAS(0, "OK: vol ");
        snprintf(origbuf, sizeof origbuf, "%u", new_vol);
        FIELD(0, 8, 20, 8, origbuf);
        ROW(0, 2, "quit or Ctrl+C: leave audio for terminal; unsaved edits lost");
        CK(asy_tone_get(ASY_TONE_VOL, &seen_vol) == ASY_OK && (unsigned)seen_vol == new_vol);
        CK(asy_tone_dirty() != 0); /* work copy only; quit never saves it */
        printf("synth quit: unsaved vol %d -> %u, Enter frame %u, delivered=%u, returned frame %u\n",
               (int)orig_vol, new_vol, quit_enter, (unsigned)delivered, frame_count);

        /* Re-enter immediately. Keep old synth screen in host memory to prove the
         * new HOME repaint covers every cell; tone comes back from saved slot 0. */
        reset_host(0);
        script_t = 400u;
        cap_frame[0] = 350u; /* HOME repaint, before any new key arrives */
        te_re = type_cmd("synth");
        (void)te_re;
        wait_capture(1, 260);
        (void)type_cmd("view wave");
        wait_capture(2, 260);
        ctrl_re = script_t + 20u;
        key_at(ctrl_re, 0x03);
        script_t = ctrl_re + 1u;
        residual_re = event_count;
        for (i = 0u; i < 4u; i++) key_at(script_t++, (int)(unsigned char)"tail"[i]);
        audio_app_run(&platform);
        freeze_snaps();
        CK(captured[0] && captured[1] && captured[2]);
        HAS(0, "A U D I O   W O R K B E N C H"); HAS(0, "CMDS: play | synth | quit");
        CK(!has_snap(0, "SYNTH /")); CK(!has_snap(0, "OK: vol")); CK(!has_snap(0, "cmd>"));
        CK(snap_cv[0] == 1u && snap_cr[0] == 27u && snap_cc[0] == 9u);
        ROW(1, 1, "SYNTH / FX"); ROW(1, 2, "quit or Ctrl+C: leave audio for terminal; unsaved edits lost");
        ROW(2, 1, "SYNTH / WAVE"); HAS(2, "OK: view page");
        snprintf(origbuf, sizeof origbuf, "%d", (int)orig_vol);
        FIELD(2, 8, 20, 8, origbuf);
        CK(asy_tone_get(ASY_TONE_VOL, &seen_vol) == ASY_OK && seen_vol == orig_vol);
        CK(asy_tone_dirty() == 0);
        delivered = samples[ctrl_re];
        CK(frame_count == ctrl_re + 1u + (delivered != 128u ? 1u : 0u));
        CK(samples[frame_count - 1u] == 128u);
        CK(hw_pending == 128u);
        CK(next_event == residual_re);
        next_event = event_count;
        printf("re-enter after synth quit: HOME redrawn, saved vol=%d restored (unsaved %u discarded), Ctrl+C exit frame %u\n",
               (int)orig_vol, new_vol, frame_count);
    }

    /* A complete `play` pass still auto-returns to audio HOME; HOME Ctrl+C exits. */
    {
        unsigned te2, home_first, home_ctrl, residual_idx;
        uint32_t len;
        synth_init();
        CK(synth_error() == 0u);
        len = synth_length_samples();
        CK(len == 2712150u); /* decoder full score remains unchanged: 123.00 s */
        reset_host(1);
        te2 = type_cmd("play");
        home_first = te2 + 1u + len; /* first HOME frame after the final player sample */
        cap_frame[0] = home_first + 220u; /* enough frames to paint HOME */
        home_ctrl = home_first + 500u;
        key_at(home_ctrl, 0x03);
        script_t = home_ctrl + 1u;
        residual_idx = event_count;
        for (i = 0u; i < 4u; i++) key_at(script_t++, (int)(unsigned char)"tail"[i]);
        audio_app_run(&platform);
        freeze_snaps();
        CK(captured[0]);
        CK(frame_count == home_ctrl + 1u);
        CK(sample_count == frame_count);
        CK(hw_pending == 128u);
        CK(next_event == residual_idx);
        next_event = event_count;
        HAS(0, "A U D I O   W O R K B E N C H"); HAS(0, "CMDS: play | synth | quit");
        CK(!has_snap(0, "AUDIO / PLAYER"));
        CK(snap_cv[0] == 1u && snap_cr[0] == 27u && snap_cc[0] == 9u);
        CK(samples[home_first] == 128u);
        for (k = home_first; k < frame_count; k++)
            if (samples[k] != 128u) { CK(0); break; }
        synth_init();
        for (k = 0u; k < len; k++) {
            uint8_t want = synth_sample(k);
            if (samples[te2 + 1u + k] != want) {
                printf("FAIL full play sample %u got %u want %u\n", k, samples[te2 + 1u + k], want);
                failed++; break;
            }
        }
        printf("full pass: %u samples, entered frame %u, auto HOME frame %u, HOME Ctrl+C returned frame %u\n",
               len, te2, home_first, frame_count);
    }

    if (failed) {
        unsigned id;
        for (id = 0u; id < 3u; id++) if (captured[id]) dump_snap(id);
        printf("FAILED %d total checks\n", failed); return 1;
    }
    printf("PASS audio app: HOME quit/Ctrl+C, synth edit Ctrl+C, synth quit, safe MID parking, re-entry, full-pass auto HOME\n");
    return 0;
}
