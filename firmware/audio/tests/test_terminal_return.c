/* 宿主测试：真实 firmware/terminal.c 的 audio 固定屏交接。
 * VGA 字符 RAM 在板端对 CPU 是只写的，不能在退出时靠 CPU 读取来快照恢复。
 * 因此退出必须真正重新初始化普通终端：标题 "terminal"、29 行清空、
 * VGA_FIRST_ROW/光标归位，然后原 REPL 能在同一复位会话继续输入和滚动。 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define HOST_ROWS 128u
#define HOST_WORDS ((HOST_ROWS * 128u) / 2u)

static uint32_t host_text_words[HOST_WORDS];
static uint32_t host_vga_first_row;
static uint32_t host_vga_cursor;
static uint32_t host_key_ready;
static uint32_t host_key_data;
static uint32_t host_key_pop;

#define TERMINAL_HOST_TEST 1
#define TEXT_WORDS ((volatile uint32_t *)host_text_words)
#define TEXT_CELLS ((volatile uint16_t *)host_text_words)
#define VGA_FIRST_ROW host_vga_first_row
#define VGA_CURSOR host_vga_cursor
#define VGA_ENABLED (1u << 15)
#define VGA_HIDE_CURSOR (1u << 14)
#define KEY_READY host_key_ready
#define KEY_DATA host_key_data
#define KEY_POP host_key_pop
#define KEY_PAGE_UP 0x80u
#define KEY_PAGE_DOWN 0x81u
#include "../../terminal.c"

static int failed;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while (0)

static unsigned char cell_char(unsigned physical, unsigned column)
{
    return (unsigned char)(TEXT_CELLS[physical * STRIDE + column] & 0xffu);
}

static unsigned cell_style(unsigned physical, unsigned column)
{
    return (unsigned)(TEXT_CELLS[physical * STRIDE + column] >> 8);
}

static void expect_row_text(unsigned physical, unsigned column, const char *want, int line)
{
    unsigned i;
    for (i = 0u; want[i]; i++) {
        if (cell_char(physical, column + i) != (unsigned char)want[i]) {
            printf("FAIL line %d: row %u col %u got '%c' want '%c'\n",
                   line, physical, column + i, cell_char(physical, column + i), want[i]);
            failed++;
            return;
        }
    }
}

static void expect_blank(unsigned physical, unsigned style, int line)
{
    unsigned c;
    for (c = 0u; c < COLS; c++) {
        if (cell_char(physical, c) != ' ' || cell_style(physical, c) != style) {
            printf("FAIL line %d: physical row %u col %u not blank/style %u\n",
                   line, physical, c, style);
            failed++;
            return;
        }
    }
}

static void type_keys(const char *s)
{
    while (*s) term_put(*s++, NORMAL);
}

static void fill_audio_screen(void)
{
    unsigned r, c;
    for (r = 0u; r < 30u; r++)
        for (c = 0u; c < 70u; c++)
            term_audio_put(r, c, (char)('a' + (int)((r * 7u + c) % 26u)), (r + c) & 7u);
    term_audio_cursor(27u, 12u, 1u);
}

static void check_clean_terminal(void)
{
    unsigned r;
    CK(first == 0u && row == 0u && col == LEFT && history == 0u && back == 0u);
    CK(host_vga_first_row == 0u);
    CK(host_vga_cursor == (VGA_ENABLED | (0u << 7) | LEFT));
    expect_row_text(RING_ROWS, 1u, "terminal", __LINE__);
    CK(cell_style(RING_ROWS, 0u) == TITLE && cell_style(RING_ROWS, 1u) == TITLE);
    CK(cell_style(RING_ROWS, COLS - 1u) == TITLE);
    for (r = 0u; r < BODY_ROWS; r++) expect_blank(r, NORMAL, __LINE__);
}

int main(void)
{
    unsigned i, physical, before_first;
    printf("terminal return: rebuild real terminal.c with readable title after audio\n");

    memset(host_text_words, 0xa5, sizeof host_text_words);
    memset(&host_key_ready, 0, sizeof host_key_ready);
    terminal_init();
    CK(first == 0u && row == 0u && col == LEFT && history == 0u && back == 0u);
    CK(host_vga_first_row == 0u);
    CK(host_vga_cursor == (VGA_ENABLED | LEFT));
    expect_row_text(RING_ROWS, 1u, "terminal", __LINE__);

    /* ---- Scenario 1: scrolled old terminal overwritten by audio, exit is clean ---- */
    term_print("> ", PROMPT);
    for (i = 0u; i < 45u; i++) {
        char cmd[24];
        snprintf(cmd, sizeof cmd, "echo%02u", i);
        type_keys(cmd);
        term_newline();
        term_print("result-", RESULT);
        term_unsigned(i);
        term_newline();
        term_print("> ", PROMPT);
    }
    CK(first != 0u && row == BODY_ROWS - 1u && col == 3u);
    CK(history >= BODY_ROWS && back == 0u);

    term_audio_begin();
    CK(first == 0u && row == 0u && col == LEFT && history == 0u && back == 0u);
    CK(host_vga_first_row == 0u);
    expect_blank(RING_ROWS, NORMAL, __LINE__); /* audio title starts blank, not "terminal" */
    expect_blank(0u, NORMAL, __LINE__);
    CK(host_vga_cursor == (VGA_ENABLED | LEFT));
    fill_audio_screen();
    CK(host_vga_cursor == (VGA_ENABLED | (26u << 7) | 12u));
    CK(cell_char(RING_ROWS, 0u) == 'a' && cell_style(RING_ROWS, 0u) == 0u);
    CK(cell_char(0u, 0u) == 'h' && cell_style(0u, 0u) == 1u); /* app row 1 -> physical 0 */
    CK(cell_char(28u, 3u) == (unsigned char)('a' + ((29u * 7u + 3u) % 26u)));
    CK(cell_style(28u, 3u) == ((29u + 3u) & 7u));

    term_audio_end();
    check_clean_terminal();

    /* Same reset session: main prints the next prompt at row 0 and REPL keeps working. */
    term_print("> ", PROMPT);
    CK(row == 0u && col == 3u);
    CK(host_vga_cursor == (VGA_ENABLED | 3u));
    expect_row_text(0u, 1u, "> ", __LINE__);
    CK(cell_style(0u, 1u) == PROMPT);
    type_keys("hello");
    CK(row == 0u && col == 8u);
    term_newline();
    CK(row == 1u && col == LEFT);
    term_print("Hello World!", RESULT);
    physical = 1u;
    expect_row_text(physical, 1u, "Hello World!", __LINE__);
    CK(cell_style(physical, 1u) == RESULT);
    term_newline();
    term_print("> ", PROMPT);
    CK(row == 2u && col == 3u);

    /* Normal ring scrolling still works after audio; history restarts from the clean screen. */
    for (i = 0u; i < 35u; i++) {
        term_print("line", NORMAL);
        term_newline();
    }
    CK(first != 0u && history > 0u && row == BODY_ROWS - 1u && col == LEFT);
    before_first = first;
    type_keys("help");
    CK(col == 5u);
    term_newline();
    CK(first == before_first + 1u && row == BODY_ROWS - 1u && col == LEFT);
    term_print("Available commands:", RESULT);
    CK(host_vga_first_row == first);
    physical = (first + row) % RING_ROWS;
    expect_row_text(physical, 1u, "Available commands:", __LINE__);
    CK(cell_style(physical, 1u) == RESULT);
    CK(host_vga_cursor == (VGA_ENABLED | (physical << 7) | col));
    view(BODY_ROWS);
    CK(back == BODY_ROWS);
    CK(host_vga_first_row == (first >= BODY_ROWS ? first - BODY_ROWS
                                                  : first + RING_ROWS - BODY_ROWS));
    CK((host_vga_cursor & VGA_HIDE_CURSOR) != 0u);
    view(0u);
    CK(back == 0u);
    CK(host_vga_first_row == first);
    CK(host_vga_cursor == (VGA_ENABLED | (physical << 7) | col));

    /* ---- Scenario 2: leave audio after a fresh entry; title and prompt come back ---- */
    term_audio_begin();
    fill_audio_screen();
    CK(first == 0u && host_vga_cursor == (VGA_ENABLED | (26u << 7) | 12u));
    term_audio_end();
    check_clean_terminal();
    term_print("> ", PROMPT);
    type_keys("audio");
    CK(row == 0u && col == 8u);
    expect_row_text(0u, 1u, "> audio", __LINE__);

    /* Defensive end without begin still restores a usable ordinary terminal. */
    memset(host_text_words, 0x5a, sizeof host_text_words);
    first = 9u; row = 7u; col = RIGHT; history = 3u; back = 2u;
    host_vga_cursor = 0u; host_vga_first_row = 9u;
    term_audio_end();
    check_clean_terminal();

    if (failed) { printf("FAILED %d terminal checks\n", failed); return 1; }
    printf("PASS terminal return: clean title/screen/cursor/history; REPL and scrolling continue\n");
    return 0;
}
