# Vendored: libchdr (decode-only)

Static, native CHD reader used by the setup to extract the Japanese disc
from a `.chd` without the external `chdman` tool.

Source: https://github.com/rtissera/libchdr
Pinned commit: `72db197125ab29f1ef3bec4066884ec0e10851c8`
(2026-11-28, "Merge pull request #202 from Clownacy/master")
License: BSD-3-Clause — see `LICENSE.txt`. Also used, per upstream's own
licensing: miniz 3.1.2 (MIT) in `deps/miniz-3.1.2/` and the LZMA SDK
decoder `LzmaDec` (public domain) in `deps/lzma-26.02/`. dr_flac.h
(`include/dr_libs/`, public domain / 0-clause BSL) provides the FLAC
decoder.

Trimmed for this project (decode-only, CD-ROM images):

- Kept: bitstream, chd, huffman, dr_flac wrapper, and the
  none/zlib/lzma/huffman/flac codecs plus their CD-ROM variants
  cdzl/cdlz/cdfl (`libchdr_codec_cdzl.c`, `libchdr_codec_cdlz.c`,
  `libchdr_codec_cdfl.c`).
- Stubbed (`src/chdr_stub.c`): `zstd` and `avhu` (A/V Huffman). Upstream
  registers every codec unconditionally; these two are not used by
  CD-ROM images and would drag in the zstd/FLAC-encoder dependency
  trees. Their headers keep the upstream struct layout so
  `libchdr_chd.c` still compiles; a CHD that genuinely needs them fails
  with `CHDERR_CODEC_ERROR` (reported as an unsupported-codec error),
  never as a silent wrong decode. The files zstd/avhuff code would
  serve are laserdisc/gdrom images — not CD-ROMs.
- Not vendored: `libchdr_cdrom.c` (track-to-hunk helpers used by
  chdman when CREATING images; the reader path does not call it),
  `libchdr_codec_zstd.c`, `libchdr_codec_avhuff.c`, `codec_zstd.h`'s
  `<zstd.h>` include, `libchdr_flac_microflac.cpp` (dr_flac is the FLAC
  backend), contrib/, tests/, cmake/ and the zstd dependency.

The launcher compiles these files directly (see CMakeLists.txt,
LONDON_PORTABLE target) and talks to the public API in
`include/libchdr/chd.h`; CHD extraction lives in install.cpp
(`readChd()`).
