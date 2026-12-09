/* Port of read_footer and build_ruo from rUGP/formats/rio/ruo.py.
 *
 * rugp_ruo_read_footer(path, unit_size, unit_is_float, &table_offset, &redirects, &count, err)
 *     reads only the footer. unit_is_float reproduces a float unit size
 *     (4.0 from a JSON spec): the overlap message then fails to format, as
 *     Python's f"{float:X}" does. Errors: ValueError texts, OSError.
 * rugp_ruo_build(output, unit_size, replacements, n, base_ruo, &report, err)
 *     build_ruo(output, unit_size, replacements, data_offset=0, base_ruo):
 *     writes the RUO and returns the report dict (rugp_json) with Python's
 *     key order. output and base_ruo are display paths (base_ruo may be NULL).
 *     Replacement keys are Python ints; a key outside 0..0xFFFFFFFF fails with
 *     struct.error before anything is written, at the point Python packs it.
 */
#ifndef RUGP_RIO_RUO_H
#define RUGP_RIO_RUO_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/pyint.h"

typedef struct rugp_ruo_redirect {
    uint32_t source_raw_offset;
    uint32_t ruo_raw_offset;
    uint32_t replacement_raw_size;
} rugp_ruo_redirect;

typedef struct rugp_ruo_replacement {
    rugp_pyint key;
    const uint8_t *record;
    size_t size;
} rugp_ruo_replacement;

int rugp_ruo_read_footer(const char *path, uint64_t unit_size, int unit_is_float, uint64_t *table_offset,
                         rugp_ruo_redirect **redirects, size_t *count, rugp_err *err);
int rugp_ruo_build(const char *output, uint64_t unit_size, const rugp_ruo_replacement *replacements, size_t n,
                   const char *base_ruo, rugp_json **report, rugp_err *err);

#endif
