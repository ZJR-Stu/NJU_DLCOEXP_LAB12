/* 生成物：tools/midi2score.py，勿手改 */
#ifndef SCORE_SONG_H
#define SCORE_SONG_H

#include <stdint.h>

#define SCORE_SONG_N_TRACKS   10u
#define SCORE_SONG_N_EVENTS   3603u
#define SCORE_SONG_FS         22050u
#define SCORE_SONG_BLOB_BYTES 57760u
#define SCORE_SONG_BLOB_WORDS (SCORE_SONG_BLOB_BYTES / 4u)

/* 与曲目名无关的统一别名：active_score.h 只需 #include 本文件即可切曲 */
#define SCORE_BLOB        score_song_blob
#define SCORE_N_TRACKS    SCORE_SONG_N_TRACKS
#define SCORE_BLOB_WORDS  SCORE_SONG_BLOB_WORDS

/* 4 B 对齐（I4）；内容 = 16 B 容器头 + payload */
extern const uint32_t score_song_blob[SCORE_SONG_BLOB_WORDS];

#endif /* SCORE_SONG_H */
