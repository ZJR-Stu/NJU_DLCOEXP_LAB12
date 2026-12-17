/* 生成物：tools/mk_timbres.py，勿手改 */
#ifndef ASY_TIMBRES_H
#define ASY_TIMBRES_H

#include <stdint.h>

#define ASY_TIMBRES_N          18u
#define ASY_TIMBRES_REC_BYTES  24u
#define ASY_TIMBRES_BLOB_BYTES 452u
#define ASY_TIMBRES_BLOB_WORDS (ASY_TIMBRES_BLOB_BYTES / 4u)

extern const uint32_t asy_timbres_blob[ASY_TIMBRES_BLOB_WORDS];

#endif /* ASY_TIMBRES_H */
