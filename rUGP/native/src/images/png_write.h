/* RGBA PNG writer matching png_rgba_bytes() in rUGP/formats/images/cr6ti_decode.py.
 *
 * rugp_png_rgba_bytes(width, height, rgba, rgba_len, out, err) appends to out the
 * exact bytes Python builds: signature, IHDR (8-bit RGBA, no interlace), one IDAT
 * holding zlib.compress(rows, 9) where every row is filter byte 0 + RGBA, and an
 * empty IEND. Compression uses the vendored zlib 1.3.1 (deflateInit level 9),
 * the same version Python 3.12 links, so the bytes are identical.
 * Fails with "RGBA length does not match PNG dimensions" (ValueError) like Python,
 * or with RUGP_E_MEMORY (MemoryError) when memory runs out.
 *
 * rugp_png_crc32(crc, data, len) is the PNG/zlib CRC-32 (start with crc = 0);
 * zlib's own crc32 is not vendored, so the PNG chunk CRC lives here.
 */
#ifndef RUGP_IMAGES_PNG_WRITE_H
#define RUGP_IMAGES_PNG_WRITE_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"

uint32_t rugp_png_crc32(uint32_t crc, const uint8_t *data, size_t len);
int rugp_png_rgba_bytes(uint32_t width, uint32_t height, const uint8_t *rgba, size_t rgba_len,
                        rugp_sb *out, rugp_err *err);

#endif
