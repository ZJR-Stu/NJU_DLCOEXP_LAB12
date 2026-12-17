/* 生成物：tools/mk_timbres.py，勿手改 */
#ifndef TIMBRES_H
#define TIMBRES_H

#include <stdint.h>

#define TIMBRES_N          18u
#define TIMBRES_REC_BYTES  24u
#define TIMBRES_BLOB_BYTES 452u
#define TIMBRES_BLOB_WORDS (TIMBRES_BLOB_BYTES / 4u)

extern const uint32_t timbres_blob[TIMBRES_BLOB_WORDS];

#endif /* TIMBRES_H */
