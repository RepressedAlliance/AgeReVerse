/* Port of rUGP/formats/rio/ruo.py (read_footer, build_ruo); see ruo.h. */
#ifndef RUGP_RIO_RUO_C
#define RUGP_RIO_RUO_C

#include "ruo.h"
#include "crypto.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/sha256.h"

#include <errno.h>

int rugp_ruo_read_footer(const char *path, uint64_t unit_size, int unit_is_float, uint64_t *table_offset,
                         rugp_ruo_redirect **redirects, size_t *count, rugp_err *err) {
    *redirects = NULL;
    *count = 0;
    rugp_stat_info info;
    if (rugp_stat_py(path, &info, err) < 0) return -1;
    uint64_t size = info.size;
    if (size < 4) return rugp_fail(err, RUGP_E_VALUE, "RUO is too short for a footer count");
    FILE *file = rugp_fopen(path, "rb");
    if (!file) return rugp_oserror_errno(err, errno, path);
    uint8_t raw[4] = {0, 0, 0, 0};
    size_t got = rugp_fseek64(file, (int64_t)size - 4) == 0 ? fread(raw, 1, 4, file) : 0;
    if (got != 4) {
        fclose(file);
        return rugp_fail(err, RUGP_E_STRUCT, "unpack requires a buffer of 4 bytes");
    }
    uint32_t n = rugp_le32(raw);
    if (n >= 0x20000) {
        fclose(file);
        return rugp_fail(err, RUGP_E_VALUE, "RUO redirect count 0x%lX is rejected by the game loader", (unsigned long)n);
    }
    uint64_t table_size = (uint64_t)n * 12;
    if (size - 4 < table_size) {
        fclose(file);
        return rugp_fail(err, RUGP_E_VALUE, "RUO footer count points before the start of the file");
    }
    uint64_t offset = size - 4 - table_size;
    uint8_t *table = (uint8_t *)rugp_xmalloc(table_size ? (size_t)table_size : 1);
    got = rugp_fseek64(file, (int64_t)offset) == 0 ? fread(table, 1, (size_t)table_size, file) : 0;
    fclose(file);
    if (got != table_size) {
        free(table);
        return rugp_fail(err, RUGP_E_STRUCT, "iterative unpacking requires a buffer of a multiple of 12 bytes");
    }
    rugp_ruo_redirect *items = (rugp_ruo_redirect *)rugp_xmalloc((n ? n : 1) * sizeof *items);
    for (uint32_t i = 0; i < n; i++) {
        items[i].source_raw_offset = rugp_le32(table + 12 * i);
        items[i].ruo_raw_offset = rugp_le32(table + 12 * i + 4);
        items[i].replacement_raw_size = rugp_le32(table + 12 * i + 8);
    }
    free(table);
    for (uint32_t i = 0; i < n; i++) {
        uint64_t destination = rugp_rio_decode_extent_offset(items[i].ruo_raw_offset, unit_size);
        uint64_t extent = rugp_rio_decode_extent_size(items[i].replacement_raw_size);
        if (destination + extent > offset) {
            free(items);
            if (unit_is_float) return rugp_fail(err, RUGP_E_VALUE, "Unknown format code 'X' for object of type 'float'");
            return rugp_fail(err, RUGP_E_VALUE, "replacement extent 0x%llX+0x%llX overlaps the footer",
                             (unsigned long long)destination, (unsigned long long)extent);
        }
    }
    *table_offset = offset;
    *redirects = items;
    *count = n;
    return 0;
}

static int64_t rugp_ruo_signed(uint32_t value) {
    return value < 0x80000000u ? (int64_t)value : (int64_t)value - INT64_C(0x100000000);
}

typedef struct rugp_ruo_slot {
    rugp_pyint source; /* key; u32 for inherited entries */
    rugp_ruo_redirect redirect;
    int in_range;
} rugp_ruo_slot;

static int rugp_ruo_slot_cmp(const void *left, const void *right) {
    const rugp_ruo_slot *a = (const rugp_ruo_slot *)left, *b = (const rugp_ruo_slot *)right;
    int64_t x = rugp_ruo_signed(a->redirect.source_raw_offset), y = rugp_ruo_signed(b->redirect.source_raw_offset);
    return x < y ? -1 : (x > y ? 1 : 0);
}

static void rugp_ruo_hex(rugp_sb *out, const uint8_t *data, size_t size, char hex[65]) {
    (void)out;
    rugp_sha256_hex_lower(data, size, hex);
}

static rugp_json *rugp_ruo_hexstr(const char *format, unsigned long long value) {
    char buffer[64];
    snprintf(buffer, sizeof buffer, format, value);
    return rugp_json_new_str(buffer);
}

int rugp_ruo_build(const char *output, uint64_t unit_size, const rugp_ruo_replacement *replacements, size_t n,
                   const char *base_ruo, rugp_json **report, rugp_err *err) {
    *report = NULL;
    if (unit_size == 0) return rugp_fail(err, RUGP_E_VALUE, "unit size must be positive");
    if (!n) return rugp_fail(err, RUGP_E_VALUE, "at least one replacement is required");
    for (size_t i = 0; i < n; i++)
        for (size_t j = i + 1; j < n; j++)
            if (rugp_pyint_cmp(&replacements[i].key, &replacements[j].key) == 0)
                return rugp_fail(err, RUGP_E_VALUE, "duplicate source offsets are not allowed");

    rugp_ruo_redirect *inherited = NULL;
    size_t inherited_count = 0;
    uint64_t inherited_data_size = 0;
    char base_hex[65] = {0};
    char *base_resolved = NULL;
    rugp_sb blob;
    rugp_sb_init(&blob);
    if (base_ruo) {
        char *a = NULL, *b = NULL;
        if (rugp_resolve_py(output, 0, &a, err) < 0) return -1;
        if (rugp_resolve_py(base_ruo, 0, &b, err) < 0) {
            free(a);
            return -1;
        }
        int same = rugp_path_equal(a, b);
        free(a);
        free(b);
        if (same) return rugp_fail(err, RUGP_E_VALUE, "output must not overwrite the base RUO");
        if (rugp_ruo_read_footer(base_ruo, unit_size, 0, &inherited_data_size, &inherited, &inherited_count, err) < 0)
            return -1;
        rugp_sb base_bytes;
        rugp_sb_init(&base_bytes);
        if (rugp_read_file_py(base_ruo, &base_bytes, err) < 0) {
            rugp_sb_free(&base_bytes);
            free(inherited);
            return -1;
        }
        rugp_sha256_hex_lower(base_bytes.data, base_bytes.len, base_hex);
        size_t keep = inherited_data_size < base_bytes.len ? (size_t)inherited_data_size : base_bytes.len;
        rugp_sb_put(&blob, base_bytes.data, keep);
        rugp_sb_free(&base_bytes);
    }

    /* redirect_by_source: inherited entries keep their first position and last value. */
    size_t cap = inherited_count + n + 1, used = 0;
    rugp_ruo_slot *slots = (rugp_ruo_slot *)rugp_xcalloc(cap, sizeof *slots);
    for (size_t i = 0; i < inherited_count; i++) {
        size_t k = 0;
        while (k < used && rugp_pyint_cmp_i64(&slots[k].source, inherited[i].source_raw_offset) != 0) k++;
        if (k == used) {
            rugp_pyint_set_i64(&slots[used].source, inherited[i].source_raw_offset);
            slots[used].in_range = 1;
            used++;
        }
        slots[k].redirect = inherited[i];
    }

    rugp_json *records = rugp_json_new_array();
    int failed = 0;
    for (size_t r = 0; r < n && !failed; r++) {
        const rugp_ruo_replacement *rep = &replacements[r];
        uint64_t destination = rugp_rio_round_up(blob.len, unit_size);
        while (blob.len < destination) rugp_sb_putc(&blob, '\0');
        rugp_sb_put(&blob, rep->record, rep->size);
        uint64_t padded_end = rugp_rio_round_up(blob.len, unit_size);
        while (blob.len < padded_end) rugp_sb_putc(&blob, '\0');
        uint32_t ruo_raw = 0, size_raw = 0;
        if (rugp_rio_encode_extent_offset(destination, unit_size, &ruo_raw, err) < 0 ||
            rugp_rio_encode_extent_size(rep->size, &size_raw, err) < 0) {
            failed = 1;
            break;
        }
        size_t k = 0;
        while (k < used && rugp_pyint_cmp(&slots[k].source, &rep->key) != 0) k++;
        int replaced = k < used;
        if (!replaced) {
            rugp_pyint_copy(&slots[used].source, &rep->key);
            slots[used].in_range = rep->key.mag == NULL && rep->key.small >= 0 && rep->key.small <= 0xFFFFFFFFLL;
            used++;
        }
        slots[k].redirect.source_raw_offset = rugp_pyint_low_u32(&rep->key);
        slots[k].redirect.ruo_raw_offset = ruo_raw;
        slots[k].redirect.replacement_raw_size = size_raw;

        rugp_json *row = rugp_json_new_object();
        rugp_sb hex;
        rugp_sb_init(&hex);
        rugp_sb_puts(&hex, "0x");
        {
            /* f"0x{source:08X}" for any Python int */
            rugp_sb digits;
            rugp_sb_init(&digits);
            rugp_pyint_format(&digits, &rep->key, 1);
            const char *d = digits.data;
            int neg = d[0] == '-';
            size_t width = digits.len;
            if (neg) rugp_sb_putc(&hex, '-');
            for (size_t pad = width; pad < 8; pad++) rugp_sb_putc(&hex, '0');
            rugp_sb_puts(&hex, d + neg);
            rugp_sb_free(&digits);
        }
        rugp_json_obj_set(row, "source_raw_offset_hex", rugp_json_new_strn(hex.data, hex.len));
        rugp_sb_free(&hex);
        rugp_json_obj_set(row, "destination_byte_offset", rugp_json_new_int((int64_t)destination));
        rugp_json_obj_set(row, "destination_byte_offset_hex", rugp_ruo_hexstr("0x%llX", destination));
        rugp_json_obj_set(row, "ruo_raw_offset_hex", rugp_ruo_hexstr("0x%08llX", ruo_raw));
        rugp_json_obj_set(row, "input_record_size", rugp_json_new_int((int64_t)rep->size));
        rugp_json_obj_set(row, "replacement_extent_size", rugp_json_new_int((int64_t)rep->size));
        rugp_json_obj_set(row, "placement_span_with_alignment", rugp_json_new_int((int64_t)(padded_end - destination)));
        rugp_json_obj_set(row, "replacement_raw_size_hex", rugp_ruo_hexstr("0x%08llX", size_raw));
        char record_hex[65];
        rugp_ruo_hex(NULL, rep->record, rep->size, record_hex);
        rugp_json_obj_set(row, "record_sha256", rugp_json_new_str(record_hex));
        rugp_json_obj_set(row, "replaced_inherited_redirect", rugp_json_new_bool(replaced));
        rugp_json_arr_push(records, row);
    }
    if (!failed && used >= 0x20000) {
        rugp_fail(err, RUGP_E_VALUE, "the game loader requires fewer than 0x20000 redirect records");
        failed = 1;
    }
    if (!failed) {
        /* sort by signed_u32(source); a key outside u32 then fails in struct.pack */
        for (size_t k = 0; k < used && !failed; k++) {
            if (!slots[k].in_range) {
                rugp_fail(err, RUGP_E_STRUCT, "'I' format requires 0 <= number <= 4294967295");
                failed = 1;
            }
        }
    }
    uint64_t footer_offset = blob.len;
    if (!failed) {
        qsort(slots, used, sizeof *slots, rugp_ruo_slot_cmp);
        for (size_t k = 0; k < used; k++) {
            uint8_t packed[12];
            rugp_put_le32(packed, slots[k].redirect.source_raw_offset);
            rugp_put_le32(packed + 4, slots[k].redirect.ruo_raw_offset);
            rugp_put_le32(packed + 8, slots[k].redirect.replacement_raw_size);
            rugp_sb_put(&blob, packed, 12);
        }
        uint8_t count[4];
        rugp_put_le32(count, (uint32_t)used);
        rugp_sb_put(&blob, count, 4);
        char *dir = NULL, *name = NULL;
        rugp_path_split(output, &dir, &name);
        if (rugp_mkdir_parents_py(dir[0] ? dir : ".", err) < 0 || rugp_write_bytes_py(output, blob.data, blob.len, err) < 0)
            failed = 1;
        free(dir);
        free(name);
    }
    if (!failed) {
        uint64_t parsed_offset = 0;
        rugp_ruo_redirect *parsed = NULL;
        size_t parsed_count = 0;
        if (rugp_ruo_read_footer(output, unit_size, 0, &parsed_offset, &parsed, &parsed_count, err) < 0) {
            failed = 1;
        } else {
            int same = parsed_offset == footer_offset && parsed_count == used;
            for (size_t k = 0; same && k < used; k++)
                same = parsed[k].source_raw_offset == slots[k].redirect.source_raw_offset &&
                       parsed[k].ruo_raw_offset == slots[k].redirect.ruo_raw_offset &&
                       parsed[k].replacement_raw_size == slots[k].redirect.replacement_raw_size;
            free(parsed);
            if (!same) {
                rugp_fail(err, RUGP_E_RUNTIME, "RUO footer readback did not match the data that was written");
                failed = 1;
            }
        }
    }
    char *output_resolved = NULL;
    if (!failed && rugp_resolve_py(output, 0, &output_resolved, err) < 0) failed = 1;
    if (!failed && base_ruo && rugp_resolve_py(base_ruo, 0, &base_resolved, err) < 0) failed = 1;
    if (failed) {
        for (size_t k = 0; k < cap; k++) rugp_pyint_free(&slots[k].source);
        free(slots);
        free(inherited);
        rugp_json_free(records);
        rugp_sb_free(&blob);
        free(output_resolved);
        free(base_resolved);
        return -1;
    }

    rugp_json *out = rugp_json_new_object();
    rugp_json_obj_set(out, "schema", rugp_json_new_int(1));
    rugp_json_obj_set(out, "format", rugp_json_new_str("rUGP relative archive redirect overlay (RUO)"));
    rugp_json_obj_set(out, "output", rugp_json_new_str(output_resolved));
    rugp_json_obj_set(out, "unit_size", rugp_json_new_int((int64_t)unit_size));
    rugp_json_obj_set(out, "data_offset", rugp_json_new_int(0));
    rugp_json_obj_set(out, "base_ruo", base_ruo ? rugp_json_new_str(base_resolved) : rugp_json_new_null());
    rugp_json_obj_set(out, "base_ruo_sha256", base_ruo ? rugp_json_new_str(base_hex) : rugp_json_new_null());
    rugp_json_obj_set(out, "inherited_data_size", rugp_json_new_int((int64_t)inherited_data_size));
    rugp_json_obj_set(out, "inherited_redirect_count", rugp_json_new_int((int64_t)inherited_count));
    rugp_json_obj_set(out, "footer_offset", rugp_json_new_int((int64_t)footer_offset));
    rugp_json_obj_set(out, "footer_offset_hex", rugp_ruo_hexstr("0x%llX", footer_offset));
    rugp_json_obj_set(out, "redirect_count", rugp_json_new_int((int64_t)used));
    rugp_json_obj_set(out, "file_size", rugp_json_new_int((int64_t)blob.len));
    char file_hex[65];
    rugp_sha256_hex_lower(blob.data, blob.len, file_hex);
    rugp_json_obj_set(out, "file_sha256", rugp_json_new_str(file_hex));
    rugp_json_obj_set(out, "records", records);
    rugp_json *footer = rugp_json_new_array();
    for (size_t k = 0; k < used; k++) {
        const rugp_ruo_redirect *item = &slots[k].redirect;
        rugp_json *row = rugp_json_new_object();
        rugp_json_obj_set(row, "source_raw_offset", rugp_json_new_int(item->source_raw_offset));
        rugp_json_obj_set(row, "ruo_raw_offset", rugp_json_new_int(item->ruo_raw_offset));
        rugp_json_obj_set(row, "replacement_raw_size", rugp_json_new_int(item->replacement_raw_size));
        rugp_json_obj_set(row, "source_raw_offset_hex", rugp_ruo_hexstr("0x%08llX", item->source_raw_offset));
        rugp_json_obj_set(row, "ruo_raw_offset_hex", rugp_ruo_hexstr("0x%08llX", item->ruo_raw_offset));
        rugp_json_obj_set(row, "replacement_raw_size_hex", rugp_ruo_hexstr("0x%08llX", item->replacement_raw_size));
        rugp_json_arr_push(footer, row);
    }
    rugp_json_obj_set(out, "footer_records", footer);
    rugp_json *verification = rugp_json_new_object();
    rugp_json_obj_set(verification, "footer_readback", rugp_json_new_bool(1));
    rugp_json_obj_set(verification, "deterministic_signed_source_order", rugp_json_new_bool(1));
    rugp_json_obj_set(verification, "replacement_extents_before_footer", rugp_json_new_bool(1));
    rugp_json_obj_set(out, "verification", verification);

    for (size_t k = 0; k < cap; k++) rugp_pyint_free(&slots[k].source);
    free(slots);
    free(inherited);
    rugp_sb_free(&blob);
    free(output_resolved);
    free(base_resolved);
    *report = out;
    return 0;
}

#endif
