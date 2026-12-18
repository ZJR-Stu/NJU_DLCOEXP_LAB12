#include "mmio.h"
#include "terminal.h"
#include "audio/audio_app.h"

static int equal(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static char *skip_spaces(char *s) {
    while (*s == ' ') ++s;
    return s;
}

static void fib(const char *arg) {
    unsigned n = 0;
    const char *p = arg;
    while (*p >= '0' && *p <= '9') {
        n = (n << 3) + (n << 1) + (unsigned)(*p++ - '0');
        if (n > 47) break;
    }
    if (arg == p || *p || n > 47) {
        term_print("Usage: fib n (0..47)", ERROR_TEXT);
        return;
    }
    uint32_t a = 0, b = 1;
    for (unsigned i = 0; i < n; ++i) {
        uint32_t next = a + b;
        a = b;
        b = next;
    }
    term_unsigned(a);
}

static void execute(char *line) {
    char *cmd = skip_spaces(line);
    char *end = cmd;
    while (*end) ++end;
    while (end > cmd && end[-1] == ' ') *--end = 0;
    if (!*cmd) return;

    char *arg = cmd;
    while (*arg && *arg != ' ') ++arg;
    if (*arg) *arg++ = 0;
    arg = skip_spaces(arg);
    if (equal(cmd, "help")) {
        if (*arg) {
            term_print("Usage: help", ERROR_TEXT);
        } else {
            static const char *const lines[] = {
                "Available commands:",
                "  help     Show this command list",
                "  hello    Print a greeting",
                "  time     Show uptime in seconds",
                "  fib N    Print Fibonacci number N (0..47)",
                "  audio    Enter player / synth (Ctrl+C exits; quit at HOME/synth)"
            };
            for (unsigned i = 0; i < sizeof lines / sizeof lines[0]; ++i) {
                if (i) term_newline();
                term_print(lines[i], RESULT);
            }
        }
    } else if (equal(cmd, "hello") && !*arg) {
        term_print("Hello World!", RESULT);
    } else if (equal(cmd, "time") && !*arg) {
        uint32_t seconds = TIMER_SECONDS;
        term_print("Uptime: ", RESULT);
        term_unsigned(seconds);
        term_print(" s", RESULT);
    } else if (equal(cmd, "audio")) {
        if (*arg) {
            term_print("Usage: audio", ERROR_TEXT);
        } else {
            audio_board_run();      /* 正常返回时已重建普通终端；继续原 REPL */
            return;                 /* 屏幕已回到原输入位置，不再补空行 */
        }
    } else if (equal(cmd, "fib")) {
        fib(arg);
    } else {
        term_print("Unknown Command", ERROR_TEXT);
    }
    term_newline();
}

int main(void) {
    char line[128];
    unsigned used = 0;
    terminal_init();
    term_print("> ", PROMPT);
    for (;;) {
        char ch = term_read();
        if (ch == '\r') {
            line[used] = 0;
            term_newline();
            execute(line);
            used = 0;
            term_print("> ", PROMPT);
        } else if (ch == '\b') {
            if (used) { --used; term_backspace(); }
        } else if (ch >= ' ' && ch <= '~' && used < sizeof line - 1) {
            line[used++] = ch;
            term_put(ch, NORMAL);
        }
    }
}
