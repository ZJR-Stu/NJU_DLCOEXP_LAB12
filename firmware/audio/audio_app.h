#ifndef LAB12_AUDIO_APP_H
#define LAB12_AUDIO_APP_H

#include <stdint.h>

/* 音频控制层与板端的唯一接口。所有回调都非阻塞；poll_key 无键时返回 -1。
 * put_cell/set_cursor 由宿主模型或 VGA 终端实现，控制器本身不访问 MMIO。
 * ready/write_sample 完成一次握手：只有 ready 非零才写一个样本。 */
typedef struct {
    uint8_t (*ready)(void);
    void (*write_sample)(uint8_t sample);
    int (*poll_key)(void);
    void (*put_cell)(unsigned row, unsigned col, char ch, unsigned style);
    void (*set_cursor)(unsigned row, unsigned col, unsigned visible);
} AudioPlatform;

/* 阻塞运行 audio 界面。用户在 HOME 输入 quit 回车，或在 HOME/player/synth
 * 的任意状态（含编辑输入）按 Ctrl+C 时，交付当前已算出的样本并把输出停在
 * MID 静音后正常返回；返回后不再写样本或显示，由调用者重建普通终端。 */
void audio_app_run(const AudioPlatform *platform);
/* firmware/audio/audio_board.c：进入固定屏、运行到退出、排空残留按键并重建终端。 */
void audio_board_run(void);

#endif /* LAB12_AUDIO_APP_H */
