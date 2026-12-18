/* lab12 板端适配：MMIO 写样本/取键 + 现有 VGA 终端固定屏。
 * 退出时停止写音频/UI，逐键消费并弹出键盘 FIFO 中的残留键入，再重建普通终端。 */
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

/* 只读取并消费 FIFO 已有键；每次 KEY_POP 都发生在读走该键之后。 */
static void board_drain_keys(void)
{
    while (board_poll_key() >= 0) { }
}

void audio_board_run(void)
{
    static const AudioPlatform platform = {
        board_ready, board_write, board_poll_key, board_put_cell, board_cursor
    };
    term_audio_begin();
    audio_app_run(&platform);
    board_drain_keys();
    term_audio_end();
}
