/* Port of rUGP/formats/images/crimp.py: the sequential, lossless reader for
 * the observed schema-4 CRimp property map (metadata, not a raster image).
 *
 * rugp_crimp_decode_value  decode_value(data, offset): one tagged integer
 *                          (tag & 3 == 2, signed value >> 2) or tag 4 with the
 *                          inline _CPoint32/_CVector32 descriptor.
 * rugp_crimp_value_to_bytes CrimpValue.to_bytes (validates like Python).
 * rugp_crimp_value_as_dict CrimpValue.as_dict as a JSON object.
 * rugp_crimp_parse         parse_crimp(data); errors are RUGP_E_CRIMP with the
 *                          CrimpDecodeError text of the Python module.
 * rugp_crimp_record_to_bytes CrimpRecord.to_bytes for a parsed record.
 */
#ifndef RUGP_CRIMP_H
#define RUGP_CRIMP_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"
#include "../../include/rugp/json.h"

typedef struct rugp_crimp_value {
    int is_struct;           /* 0: "tagged_integer", 1: "inline_struct" */
    int64_t integer;
    const char *struct_name; /* "_CPoint32" or "_CVector32" */
    int64_t components[3];
    size_t component_count;
} rugp_crimp_value;

typedef struct rugp_crimp_property {
    char *name;               /* UTF-8 (may contain NUL code points) */
    size_t name_len;
    const uint8_t *name_raw;  /* UTF-16LE bytes inside the parsed data */
    size_t name_raw_len;
    rugp_crimp_value value;
    size_t name_offset;
    size_t value_offset;
    size_t end_offset;
} rugp_crimp_property;

typedef struct rugp_crimp_record {
    rugp_crimp_property *properties;
    size_t count;
    uint8_t post_map[5];
} rugp_crimp_record;

int rugp_crimp_decode_value(const uint8_t *data, size_t len, size_t offset, rugp_crimp_value *out, size_t *end,
                            rugp_err *err);
int rugp_crimp_value_to_bytes(const rugp_crimp_value *value, rugp_sb *out, rugp_err *err);
rugp_json *rugp_crimp_value_as_dict(const rugp_crimp_value *value);
int rugp_crimp_parse(const uint8_t *data, size_t len, rugp_crimp_record *out, rugp_err *err);
int rugp_crimp_record_to_bytes(const rugp_crimp_record *record, rugp_sb *out, rugp_err *err);
void rugp_crimp_record_free(rugp_crimp_record *record);

#endif
