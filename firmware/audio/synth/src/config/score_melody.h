/* 生成物：tools/midi2score.py，勿手改 */
#ifndef ASY_SCORE_H
#define ASY_SCORE_H

#include <stdint.h>

#define ASY_SCORE_N_TRACKS   1u
#define ASY_SCORE_N_EVENTS   721u
#define ASY_SCORE_FS         22050u
#define ASY_SCORE_BLOB_BYTES 11576u
#define ASY_SCORE_BLOB_WORDS (ASY_SCORE_BLOB_BYTES / 4u)

/* 4 B 对齐（I4）；内容 = 16 B 容器头 + payload */
extern const uint32_t asy_score_blob[ASY_SCORE_BLOB_WORDS];

#endif /* ASY_SCORE_H */
