/* CRmt containers, their inline CRmti children and standalone CRmti records,
 * ported from rUGP/formats/images/crmti_decode.py (parse_crmt, decode_level,
 * decode_crmt) and crmti_record.py (parse_standalone_crmti and
 * decode_standalone_crmti). The encoder side is not ported.
 *
 *   rugp_crmt_parse(record, len, &levels, &count, &trailer_offset, err)
 *       parse_crmt: the five audited parent layouts; levels[i].blob points into
 *       record; the parent trailer is record[trailer_offset:]. Free levels with
 *       free().
 *   rugp_crmti_decode_level(&level, &result, err)
 *       decode_level: result.rgba is a malloc'ed width*height*4 RGBA buffer
 *       (free with rugp_crmti_result_free) and result.stats mirrors DecodeStats.
 *   rugp_crmti_standalone_level(record, len, &level, err)
 *       parse_standalone_crmti(record).as_level(): StandaloneCrmtiError texts
 *       (a ValueError).
 * Errors are ValueError (RUGP_E_VALUE) with Python's text; a failed canvas
 * allocation is an empty RUGP_E_MEMORY.
 */
#ifndef RUGP_IMAGES_CRMTI_DECODE_H
#define RUGP_IMAGES_CRMTI_DECODE_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"
#include "../../include/rugp/json.h"

typedef struct rugp_crmti_level {
    int64_t index;
    int64_t width;
    int64_t height;
    uint32_t meta;
    int64_t blob_length;
    int64_t decoded_size_hint;
    int64_t active_row_count;
    const uint8_t *blob;
} rugp_crmti_level;

typedef struct rugp_crmti_stats {
    int64_t active_rows;
    int64_t active_pixels;
    int64_t transparent_pixels;
    int64_t repeated_pixels;
    int64_t copied_from_above;
    int64_t delta_pixels;
    int64_t consumed_bits;
    int64_t payload_bits;
    int64_t zero_padding_bits;
} rugp_crmti_stats;

typedef struct rugp_crmti_result {
    uint8_t *rgba;
    size_t rgba_len;
    rugp_crmti_stats stats;
} rugp_crmti_result;

int rugp_crmt_parse(const uint8_t *record, size_t len, rugp_crmti_level **levels, size_t *count,
                    size_t *trailer_offset, rugp_err *err);
int rugp_crmti_decode_level(const rugp_crmti_level *level, rugp_crmti_result *result, rugp_err *err);
void rugp_crmti_result_free(rugp_crmti_result *result);
int rugp_crmti_standalone_level(const uint8_t *record, size_t len, rugp_crmti_level *level, rugp_err *err);
rugp_json *rugp_crmti_stats_json(const rugp_crmti_stats *stats);

#endif
