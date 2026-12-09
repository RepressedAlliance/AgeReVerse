/* Standard AGES Cr6Ti records, ported from rUGP/formats/images/cr6ti_decode.py.
 *
 * Only what decode-record reaches: parse_standard_cr6ti_record() and
 * decode_standard_cr6ti_record() (kind 2 opaque and kind 3 transparent
 * branches, LSB-first bit reader, zero-padding check). DecodeStats are not kept
 * because the tool does not report them. png_rgba_bytes() is in png_write.h.
 *
 *   rugp_cr6ti_parse_standard_record(record, len, &header, err)
 *   rugp_cr6ti_decode_standard_record(record, len, &result, err)
 *       result.rgba is the full width*height*4 canvas in PNG RGBA order; free it
 *       with rugp_cr6ti_result_free(). Errors are ValueError (RUGP_E_VALUE) with
 *       the Python message; a failed canvas allocation is an empty RUGP_E_MEMORY
 *       (Python MemoryError).
 * The header mirrors dataclasses.asdict(Cr6TiHeader), including header_size
 * (0x2C) and trailer_size (2).
 */
#ifndef RUGP_IMAGES_CR6TI_DECODE_H
#define RUGP_IMAGES_CR6TI_DECODE_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"

#define RUGP_CR6TI_HEADER_SIZE 0x2C
#define RUGP_CR6TI_TRAILER_SIZE 2

typedef struct rugp_cr6ti_header {
    int64_t width;
    int64_t height;
    int64_t x_offset;
    int64_t y_offset;
    int64_t draw_width;
    int64_t draw_height;
    int64_t kind;
    int64_t depth;
    int64_t flags;
    int64_t payload_length;
    int64_t header_size;
    int64_t trailer_size;
} rugp_cr6ti_header;

typedef struct rugp_cr6ti_result {
    rugp_cr6ti_header header;
    uint8_t *rgba;
    size_t rgba_len;
} rugp_cr6ti_result;

int rugp_cr6ti_parse_standard_record(const uint8_t *record, size_t len, rugp_cr6ti_header *out, rugp_err *err);
int rugp_cr6ti_decode_standard_record(const uint8_t *record, size_t len, rugp_cr6ti_result *out, rugp_err *err);
void rugp_cr6ti_result_free(rugp_cr6ti_result *result);

#endif
