/* CRip008 review decoder, ported from rUGP/formats/images/crip008_decode.py.
 *
 * Only what decode-record reaches: parse_crip008_header, the profile checks,
 * NativeMsbBitReader (with the 4096-entry GetInt code table built at run time),
 * decode_crip008_kind2_native, decode_crip008_kind3_native and
 * native_crip008_to_rgba (alpha normalization plus the c2,c0,c1 channel order).
 *
 *   rugp_crip008_parse_header(data, len, &header, err)
 *       "CRip008 header is truncated" (len < 0x29) or the magic error.
 *   rugp_crip008_decode_rgba(payload, len, &header, &rgba, &rgba_len, err)
 *       kind 2 or 3 (the caller rejects other kinds first, as decode_record
 *       does); rgba is a malloc'ed width*height*4 PNG RGBA canvas. Errors are
 *       ValueError (RUGP_E_VALUE) with Python's text; a failed canvas
 *       allocation is an empty RUGP_E_MEMORY.
 * The header mirrors dataclasses.asdict(Crip008Header); rugp_crip008_header_json
 * builds that dict (booleans included).
 */
#ifndef RUGP_IMAGES_CRIP008_DECODE_H
#define RUGP_IMAGES_CRIP008_DECODE_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"
#include "../../include/rugp/json.h"

#define RUGP_CRIP008_PAYLOAD_START 0x29

typedef struct rugp_crip008_header {
    int64_t width;
    int64_t height;
    int64_t x_offset;
    int64_t y_offset;
    int64_t draw_width;
    int64_t draw_height;
    int64_t kind;
    int64_t depth;
    int64_t header_version;
    int64_t compress_flags;
    int64_t b_bits;
    int64_t g_bits;
    int64_t r_bits;
    int predict_green;
    int predict_red_blue;
    int flag7;
    int flag8;
    int flag_c;
    int64_t payload_start;
    int64_t payload_length;
} rugp_crip008_header;

int rugp_crip008_parse_header(const uint8_t *data, size_t len, rugp_crip008_header *out, rugp_err *err);
int rugp_crip008_decode_rgba(const uint8_t *payload, size_t len, const rugp_crip008_header *header, uint8_t **rgba,
                             size_t *rgba_len, rugp_err *err);
rugp_json *rugp_crip008_header_json(const rugp_crip008_header *header);

#endif
