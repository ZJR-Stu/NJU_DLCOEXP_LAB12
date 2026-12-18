#ifdef TERMINAL_HOST_TEST
/* 宿主测试在包含本文件前提供内存版 TEXT、VGA、KEY 寄存器映射。 */
#else
#include "mmio.h"
#endif
#include "terminal.h"

enum { COLS = 70, STRIDE = 128, BODY_ROWS = 29, RING_ROWS = 127, LEFT = 1, RIGHT = 68 };
static unsigned first, row, col, history, back;

static unsigned physical_row(void) {
    unsigned index = first + row;
    return index >= RING_ROWS ? index - RING_ROWS : index;
}

static void cursor(void) {
    VGA_CURSOR = VGA_ENABLED | (back ? VGA_HIDE_CURSOR : 0) | (physical_row() << 7) | col;
}

static void clear_row(unsigned index, enum text_style style) {
    uint32_t cell = (unsigned)style << 8 | ' ';
    uint32_t pair = cell | (cell << 16);
    for (unsigned i = 0; i < COLS / 2; ++i)
        TEXT_WORDS[index * (STRIDE / 2) + i] = pair;
}

static void label(unsigned line, unsigned column, const char *str, enum text_style style) {
    while (*str)
        TEXT_CELLS[line * STRIDE + column++] = ((unsigned)style << 8) | (unsigned char)*str++;
}

void terminal_init(void) {
    VGA_CURSOR = 0;
    first = row = history = back = 0;
    col = LEFT;
    VGA_FIRST_ROW = 0;
    for (unsigned i = 0; i < BODY_ROWS; ++i)
        clear_row(i, NORMAL);
    clear_row(RING_ROWS, TITLE);
    label(RING_ROWS, 1, "terminal", TITLE);
    cursor();
}

void term_newline(void) {
    col = LEFT;
    if (row + 1 < BODY_ROWS) {
        ++row;
    } else {
        if (++first == RING_ROWS) first = 0;
        clear_row(physical_row(), NORMAL);
        if (history < RING_ROWS - BODY_ROWS) ++history;
        VGA_FIRST_ROW = first;
    }
    cursor();
}

void term_put(char ch, enum text_style style) {
    TEXT_CELLS[physical_row() * STRIDE + col] = ((unsigned)style << 8) | (unsigned char)ch;
    if (col == RIGHT) term_newline();
    else { ++col; cursor(); }
}

void term_backspace(void) {
    if (col == LEFT) {
        if (row == 0) return;
        --row;
        col = RIGHT;
    } else {
        --col;
    }
    TEXT_CELLS[physical_row() * STRIDE + col] = ' ';
    cursor();
}

void term_print(const char *text, enum text_style style) {
    while (*text) term_put(*text++, style);
}

void term_unsigned(uint32_t value) {
    static const uint32_t powers[] = {
        1000000000u, 100000000u, 10000000u, 1000000u, 100000u,
        10000u, 1000u, 100u, 10u, 1u
    };
    unsigned started = 0;
    for (unsigned i = 0; i < sizeof powers / sizeof powers[0]; ++i) {
        char digit = '0';
        while (value >= powers[i]) { value -= powers[i]; ++digit; }
        if (started || digit != '0' || powers[i] == 1) {
            term_put(digit, RESULT);
            started = 1;
        }
    }
}

static void view(unsigned distance) {
    back = distance;
    VGA_FIRST_ROW = first >= back ? first - back : first + RING_ROWS - back;
    cursor();
}

char term_read(void) {
    for (;;) {
        while (!KEY_READY) { }
        unsigned key = KEY_DATA;
        KEY_POP = 1;
        if (key == KEY_PAGE_UP) {
            unsigned next = back + BODY_ROWS;
            view(next > history ? history : next);
        } else if (key == KEY_PAGE_DOWN) {
            view(back > BODY_ROWS ? back - BODY_ROWS : 0);
        } else {
            if (back) view(0);
            return (char)key;
        }
    }
}

void term_audio_begin(void)
{
    unsigned i;
    VGA_CURSOR = VGA_HIDE_CURSOR;
    first = row = history = back = 0u;
    col = LEFT;
    VGA_FIRST_ROW = 0u;
    for (i = 0u; i < BODY_ROWS; ++i)
        clear_row(i, NORMAL);
    clear_row(RING_ROWS, NORMAL);
    cursor();
}

void term_audio_end(void)
{
    /* 显存对 CPU 没有可读回路径（读屏幕地址得到 0），不能用 RAM 快照恢复。
     * 退出时重建普通终端：恢复标题 "terminal"、清屏、首行/光标归位，
     * 回到空白的新输入行供原 REPL 继续打印提示符。旧屏幕与回看历史丢弃。 */
    terminal_init();
}

void term_audio_put(unsigned app_row, unsigned column, char ch, enum text_style style)
{
    unsigned physical;
    if (column >= COLS) return;
    physical = app_row == 0u ? RING_ROWS : app_row - 1u;
    if (physical > RING_ROWS) return;
    TEXT_CELLS[physical * STRIDE + column] = ((unsigned)style << 8) | (unsigned char)ch;
}

void term_audio_cursor(unsigned app_row, unsigned column, unsigned visible)
{
    unsigned physical;
    if (app_row == 0u || app_row > BODY_ROWS || column >= COLS) {
        VGA_CURSOR = VGA_ENABLED | VGA_HIDE_CURSOR | (RING_ROWS << 7);
        return;
    }
    physical = app_row - 1u;
    VGA_CURSOR = VGA_ENABLED | (visible ? 0u : VGA_HIDE_CURSOR) | (physical << 7) | column;
}
