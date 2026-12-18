#ifndef LAB12_AUDIO_APP_H
#define LAB12_AUDIO_APP_H

#include <stdint.h>

/* 音频控制层与板端的唯一接口。所有回调都非阻塞；poll_key 无键时返回 -1。
 * put_cell/set_cursor 由宿主模型或 VGA 终端实现，控制器本身不访问 MMIO。 */
typedef struct {
    uint8_t (*ready)(void);
    void (*write_sample)(uint8_t sample);
    int (*poll_key)(void);
    void (*put_cell)(unsigned row, unsigned col, char ch, unsigned style);
    void (*set_cursor)(unsigned row, unsigned col, unsigned visible);
    int (*stop)(void);                 /* 仅供宿主测试；板端为 0/NULL */
} AudioPlatform;

/* 进入 audio 后不返回；只有测试平台的 stop 回调可以让宿主模型退出。 */
void audio_app_run(const AudioPlatform *platform);
void audio_board_run(void); /* firmware/audio/audio_board.c，供 terminal 的 audio 命令 */

#endif /* LAB12_AUDIO_APP_H */
