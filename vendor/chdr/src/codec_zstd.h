/* license:BSD-3-Clause
 * copyright-holders:Aaron Giles
 *
 * codec_zstd.h (trimmed vendor stub, London Seirei Tanteidan Recompiled)
 *
 * The upstream header pulls in the zstd dependency tree. This build only
 * decodes CD-ROM CHDs (cdzl/cdlz/cdfl), so the zstd codec ships as a stub
 * in chdr_stub.c: any CHD that actually needs zstd fails with a clear
 * CHDERR_CODEC_ERROR instead of silently decoding garbage. See
 * src/README.md for provenance.
 */

#ifndef LIBCHDR_CODEC_ZSTD_H
#define LIBCHDR_CODEC_ZSTD_H

#include <stdint.h>

#include "../include/libchdr/chd.h"

/* codec-private data for the ZSTD codec (stubbed) */

typedef struct _zstd_codec_data zstd_codec_data;
struct _zstd_codec_data
{
	void *dstream;
};

/* zstd compression codec */
chd_error zstd_codec_init(void *codec, uint32_t hunkbytes);
void zstd_codec_free(void *codec);
chd_error zstd_codec_decompress(void *codec, const uint8_t *src, uint32_t complen, uint8_t *dest, uint32_t destlen);

#endif /* LIBCHDR_CODEC_ZSTD_H */
