/* lab12 板端适配：MMIO 写样本/取键 + 现有 VGA 终端固定屏。 */
#include "audio_app.h"
#include "../terminal.h"
#include "../mmio.h"

#define AUDIO_SAMPLE REG32(0x00500000u)
#define AUDIO_READY  REG32(0x00500004u)

static uint8_t board_ready(void) { return (uint8_t)(AUDIO_READY & 1u); }

static void board_write(uint8_t sample)
{
    AUDIO_SAMPLE = (uint32_t)sample;
    AUDIO_READY = 0u;
}

static int board_poll_key(void)
{
    int key;
    if (!(KEY_READY & 1u)) return -1;
    key = (int)(KEY_DATA & 0xffu);
    KEY_POP = 1u;
    return key;
}

static void board_put_cell(unsigned row, unsigned col, char ch, unsigned style)
{
    term_audio_put(row, col, ch, (enum text_style)style);
}

static void board_cursor(unsigned row, unsigned col, unsigned visible)
{
    term_audio_cursor(row, col, visible);
}

void audio_board_run(void)
{
    static const AudioPlatform platform = {
        board_ready, board_write, board_poll_key, board_put_cell, board_cursor, 0
    };
    term_audio_begin();
    audio_app_run(&platform);
}
