/* 生成物：tools/midi2score.py，勿手改 */
#ifndef SCORE_BRAINIAC_H
#define SCORE_BRAINIAC_H

#include <stdint.h>

#define SCORE_BRAINIAC_N_TRACKS   10u
#define SCORE_BRAINIAC_N_EVENTS   2830u
#define SCORE_BRAINIAC_FS         22050u
#define SCORE_BRAINIAC_BLOB_BYTES 45392u
#define SCORE_BRAINIAC_BLOB_WORDS (SCORE_BRAINIAC_BLOB_BYTES / 4u)

/* 与曲目名无关的统一别名：active_score.h 只需 #include 本文件即可切曲 */
#define SCORE_BLOB        score_brainiac_blob
#define SCORE_N_TRACKS    SCORE_BRAINIAC_N_TRACKS
#define SCORE_BLOB_WORDS  SCORE_BRAINIAC_BLOB_WORDS

/* 4 B 对齐（I4）；内容 = 16 B 容器头 + payload */
extern const uint32_t score_brainiac_blob[SCORE_BRAINIAC_BLOB_WORDS];

#endif /* SCORE_BRAINIAC_H */
