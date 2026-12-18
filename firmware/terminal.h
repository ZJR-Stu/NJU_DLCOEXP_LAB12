#ifndef LAB12_TERMINAL_H
#define LAB12_TERMINAL_H
#include <stdint.h>

enum text_style { NORMAL, PROMPT, RESULT, ERROR_TEXT, TITLE };
void terminal_init(void);
void term_put(char ch, enum text_style style);
void term_print(const char *text, enum text_style style);
void term_unsigned(uint32_t value);
void term_backspace(void);
void term_newline(void);
char term_read(void);

/* audio 固定屏：app 行 0 == 原始终端标题栏（物理行 127），app 行 1..29
 * == 29 行正文。与上面的滚动终端共用同一块显存。
 * term_audio_end 清掉音频画面并重新初始化普通终端（标题、新输入行和光标），
 * 旧终端屏幕与回看历史不保留。 */
void term_audio_begin(void);
void term_audio_put(unsigned app_row, unsigned column, char ch, enum text_style style);
void term_audio_cursor(unsigned app_row, unsigned column, unsigned visible);
void term_audio_end(void);
#endif
