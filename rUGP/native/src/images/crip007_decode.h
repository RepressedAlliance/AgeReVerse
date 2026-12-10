/* Legacy CRip007 RGB records, ported from rUGP/formats/images/crip007_encode.py
 * (parse_legacy_record, decode_record_rgba) and crip007_decode.py (MsbBitReader,
 * rip_get_int/rip_get_signed, rip_quant, decode_legacy_rip007_bgra and
 * legacy_bgra_to_rgba with force_opaque=True). The encoder is not ported.
 *
 *   rugp_crip007_parse_legacy_record(record, len, &header, err)
 *       CRip007EncodeError (a ValueError, RUGP_E_VALUE) with Python's text.
 *   rugp_crip007_decode_record_rgba(record, len, &header, &rgba, &rgba_len, err)
 *       rgba is a malloc'ed width*height*4 PNG RGBA buffer (alpha always 0xFF).
 *       Decoder errors are ValueError; a payload that ends early is EOFError
 *       (RUGP_E_EOF) "CRip007 bitstream ended early". Python ints are unbounded:
 *       GetInt codes of 62 bits or more keep their exact value through the
 *       payload bits, so error messages print the same decimal numbers (or
 *       Python's 4300-digit int-to-str limit message), and green deltas wrap like
 *       Python's & 0xFFFFFFFF.
 */
#ifndef RUGP_IMAGES_CRIP007_DECODE_H
#define RUGP_IMAGES_CRIP007_DECODE_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"

#define RUGP_CRIP007_HEADER_SIZE 0x28

typedef struct rugp_crip007_header {
    int64_t width;
    int64_t height;
    int64_t draw_width;
    int64_t draw_height;
    int64_t kind;
    int64_t q;
    int64_t pred_flag;
    int64_t b_bits;
    int64_t g_bits;
    int64_t r_bits;
    int64_t payload_length;
} rugp_crip007_header;

int rugp_crip007_parse_legacy_record(const uint8_t *record, size_t len, rugp_crip007_header *out, rugp_err *err);
int rugp_crip007_decode_record_rgba(const uint8_t *record, size_t len, rugp_crip007_header *header, uint8_t **rgba,
                               size_t *rgba_len, rugp_err *err);

#endif
