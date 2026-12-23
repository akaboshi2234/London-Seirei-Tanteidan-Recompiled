/* license:BSD-3-Clause
 * copyright-holders:London Seirei Tanteidan Recompiled
 *
 * chdr_stub.c — stubs for the libchdr codecs this build does not vendor.
 *
 * Upstream libchdr (BSD-3-Clause, https://github.com/rtissera/libchdr)
 * registers every codec unconditionally in libchdr_chd.c. This build only
 * needs to DECODE CD-ROM CHDs (cdzl / cdlz / cdfl plus the plain
 * none/zlib/lzma/huffman/flac codecs), so the zstd and A/V Huffman codecs
 * are replaced by stubs that report a clear unsupported-codec error
 * instead of pulling the zstd/FLAC-encoder dependency trees into the
 * launcher.
 */

#include "codec_zstd.h"
#include "codec_cdzs.h"
#include "codec_avhuff.h"

static chd_error unsupported_codec(void)
{
	return CHDERR_CODEC_ERROR;
}

/* zstd compression codec (stubbed) */
chd_error zstd_codec_init(void *codec, uint32_t hunkbytes)
{
	(void)codec;
	(void)hunkbytes;
	return unsupported_codec();
}

void zstd_codec_free(void *codec)
{
	(void)codec;
}

chd_error zstd_codec_decompress(void *codec, const uint8_t *src, uint32_t complen, uint8_t *dest, uint32_t destlen)
{
	(void)codec;
	(void)src;
	(void)complen;
	(void)dest;
	(void)destlen;
	return unsupported_codec();
}

/* CD zstd compression codec (stubbed) */
chd_error cdzs_codec_init(void *codec, uint32_t hunkbytes)
{
	(void)codec;
	(void)hunkbytes;
	return unsupported_codec();
}

void cdzs_codec_free(void *codec)
{
	(void)codec;
}

chd_error cdzs_codec_decompress(void *codec, const uint8_t *src, uint32_t complen, uint8_t *dest, uint32_t destlen)
{
	(void)codec;
	(void)src;
	(void)complen;
	(void)dest;
	(void)destlen;
	return unsupported_codec();
}

/* A/V Huffman codec (stubbed) */
chd_error avhuff_codec_init(void *codec, uint32_t hunkbytes)
{
	(void)codec;
	(void)hunkbytes;
	return unsupported_codec();
}

void avhuff_codec_free(void *codec)
{
	(void)codec;
}

chd_error avhuff_codec_decompress(void *codec, const uint8_t *src, uint32_t complen,
                                  uint8_t *dest, uint32_t destlen)
{
	(void)codec;
	(void)src;
	(void)complen;
	(void)dest;
	(void)destlen;
	return unsupported_codec();
}
