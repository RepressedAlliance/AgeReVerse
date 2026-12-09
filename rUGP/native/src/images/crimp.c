#include "crimp.h"
#include "../../include/rugp/utf.h"

static const uint8_t rugp_crimp_marker[3] = {0xFF, 0xFE, 0xFF};
static const uint8_t rugp_crimp_descriptor[4] = {0x1A, 0x2F, 0x00, 0x00};

static int rugp_crimp_require(int condition, const char *message, rugp_err *err) {
    return condition ? 0 : rugp_fail(err, RUGP_E_CRIMP, "%s", message);
}

static size_t rugp_crimp_struct_count(const char *name, size_t len) {
    if (len == 9 && memcmp(name, "_CPoint32", 9) == 0) return 2;
    if (len == 10 && memcmp(name, "_CVector32", 10) == 0) return 3;
    return 0;
}

static int64_t rugp_crimp_i32(uint32_t word) {
    return word >= 0x80000000u ? (int64_t)word - 0x100000000LL : (int64_t)word;
}

int rugp_crimp_decode_value(const uint8_t *data, size_t len, size_t offset, rugp_crimp_value *out, size_t *end,
                            rugp_err *err) {
    memset(out, 0, sizeof *out);
    if (rugp_crimp_require(offset + 4 <= len && offset + 4 >= offset, "truncated CRimp value tag", err) < 0) return -1;
    uint32_t tag = rugp_le32(data + offset);
    if ((tag & 3) == 2) {
        int64_t value = rugp_crimp_i32(tag);
        out->integer = value >= 0 ? value / 4 : -((-value + 3) / 4);
        *end = offset + 4;
        return 0;
    }
    if (tag != 4) return rugp_fail(err, RUGP_E_CRIMP, "unsupported CRimp value tag 0x%08X", (unsigned)tag);
    if (rugp_crimp_require(offset + 10 <= len, "truncated inline descriptor", err) < 0) return -1;
    if (rugp_crimp_require(memcmp(data + offset + 4, rugp_crimp_descriptor, 4) == 0,
                           "unsupported inline descriptor profile", err) < 0)
        return -1;
    size_t name_length = rugp_le16(data + offset + 8);
    if (rugp_crimp_require(name_length > 0 && name_length <= 64 && offset + 10 + name_length <= len,
                           "invalid inline type name length", err) < 0)
        return -1;
    const char *name = (const char *)data + offset + 10;
    for (size_t i = 0; i < name_length; i++)
        if ((unsigned char)name[i] >= 0x80) return rugp_fail(err, RUGP_E_CRIMP, "non-ASCII inline type name");
    size_t count = rugp_crimp_struct_count(name, name_length);
    if (rugp_crimp_require(count != 0, "unsupported inline struct type", err) < 0) return -1;
    size_t body = offset + 10 + name_length;
    size_t stop = body + count * 4;
    if (rugp_crimp_require(stop <= len, "truncated inline struct body", err) < 0) return -1;
    out->is_struct = 1;
    out->struct_name = count == 2 ? "_CPoint32" : "_CVector32";
    out->component_count = count;
    for (size_t i = 0; i < count; i++) out->components[i] = rugp_crimp_i32(rugp_le32(data + body + 4 * i));
    *end = stop;
    return 0;
}

static void rugp_crimp_put_u32(rugp_sb *out, uint32_t value) {
    uint8_t bytes[4] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16), (uint8_t)(value >> 24)};
    rugp_sb_put(out, bytes, 4);
}

int rugp_crimp_value_to_bytes(const rugp_crimp_value *value, rugp_sb *out, rugp_err *err) {
    if (!value->is_struct) {
        if (rugp_crimp_require(value->integer >= -(1LL << 29) && value->integer < (1LL << 29),
                               "integer does not fit the signed 30-bit tagged representation", err) < 0)
            return -1;
        rugp_crimp_put_u32(out, (uint32_t)((uint64_t)(value->integer * 4) | 2u));
        return 0;
    }
    size_t name_len = value->struct_name ? strlen(value->struct_name) : 0;
    size_t count = value->struct_name ? rugp_crimp_struct_count(value->struct_name, name_len) : 0;
    if (rugp_crimp_require(count != 0, "unsupported CRimp value kind", err) < 0) return -1;
    int ok = value->component_count == count;
    for (size_t i = 0; ok && i < count; i++)
        ok = value->components[i] >= INT32_MIN && value->components[i] <= INT32_MAX;
    if (rugp_crimp_require(ok, "invalid raw struct components", err) < 0) return -1;
    rugp_crimp_put_u32(out, 4);
    rugp_sb_put(out, rugp_crimp_descriptor, 4);
    uint8_t length[2] = {(uint8_t)name_len, (uint8_t)(name_len >> 8)};
    rugp_sb_put(out, length, 2);
    rugp_sb_put(out, value->struct_name, name_len);
    for (size_t i = 0; i < count; i++) rugp_crimp_put_u32(out, (uint32_t)(uint64_t)value->components[i]);
    return 0;
}

rugp_json *rugp_crimp_value_as_dict(const rugp_crimp_value *value) {
    rugp_json *dict = rugp_json_new_object();
    if (!value->is_struct) {
        uint32_t word = (uint32_t)((uint64_t)(value->integer * 4) | 2u);
        char hex[16];
        snprintf(hex, sizeof hex, "0x%08X", (unsigned)word);
        rugp_json_obj_set(dict, "type", rugp_json_new_str("tagged_integer"));
        rugp_json_obj_set(dict, "tag_word_hex", rugp_json_new_str(hex));
        rugp_json_obj_set(dict, "value", rugp_json_new_int(value->integer));
        rugp_json_obj_set(dict, "semantic_units", rugp_json_new_str("not_established"));
        return dict;
    }
    rugp_json *components = rugp_json_new_array();
    for (size_t i = 0; i < value->component_count; i++)
        rugp_json_arr_push(components, rugp_json_new_int(value->components[i]));
    rugp_json_obj_set(dict, "type", rugp_json_new_str("inline_struct"));
    rugp_json_obj_set(dict, "struct_name", rugp_json_new_str(value->struct_name));
    rugp_json_obj_set(dict, "components_i32", components);
    rugp_json_obj_set(dict, "component_units", rugp_json_new_str("not_established"));
    rugp_json_obj_set(dict, "descriptor_hex", rugp_json_new_str("1a 2f 00 00"));
    return dict;
}

/* _decode_name: returns the UTF-16LE span and the decoded UTF-8 name. */
static int rugp_crimp_decode_name(const uint8_t *data, size_t len, size_t offset, size_t *raw_start, size_t *raw_len,
                                  size_t *name_len,
                                  char **name, size_t *end, rugp_err *err) {
    if (rugp_crimp_require(offset + 4 <= len && memcmp(data + offset, rugp_crimp_marker, 3) == 0,
                           "missing short Unicode property name", err) < 0)
        return -1;
    size_t count = data[offset + 3];
    if (rugp_crimp_require(count != 0xFF, "extended property-name length is outside this profile", err) < 0) return -1;
    size_t stop = offset + 4 + count * 2;
    if (rugp_crimp_require(stop <= len, "truncated Unicode property name", err) < 0) return -1;
    rugp_sb text;
    rugp_sb_init(&text);
    if (rugp_utf16le_to_utf8(&text, data + offset + 4, count * 2) < 0) {
        rugp_sb_free(&text);
        return rugp_fail(err, RUGP_E_CRIMP, "invalid UTF-16 property name");
    }
    *raw_start = offset + 4;
    *raw_len = count * 2;
    *name_len = text.len;
    *name = rugp_sb_take(&text);
    *end = stop;
    return 0;
}

int rugp_crimp_record_to_bytes(const rugp_crimp_record *record, rugp_sb *out, rugp_err *err) {
    if (rugp_crimp_require(record->count <= 4096, "unsupported CRimp record profile", err) < 0) return -1;
    uint8_t header[4] = {0x00, 0x04, (uint8_t)record->count, (uint8_t)(record->count >> 8)};
    rugp_sb_put(out, header, 4);
    for (size_t i = 0; i < record->count; i++) {
        const rugp_crimp_property *prop = &record->properties[i];
        int unique = prop->name_raw_len > 0;
        for (size_t j = 0; unique && j < i; j++)
            unique = !(record->properties[j].name_raw_len == prop->name_raw_len &&
                       memcmp(record->properties[j].name_raw, prop->name_raw, prop->name_raw_len) == 0);
        if (rugp_crimp_require(unique, "empty or duplicate property name", err) < 0) return -1;
        size_t units = prop->name_raw_len / 2;
        if (rugp_crimp_require(units < 0xFF, "extended property-name length is outside this profile", err) < 0)
            return -1;
        rugp_sb_put(out, rugp_crimp_marker, 3);
        rugp_sb_putc(out, (char)units);
        rugp_sb_put(out, prop->name_raw, prop->name_raw_len);
        if (rugp_crimp_value_to_bytes(&prop->value, out, err) < 0) return -1;
    }
    rugp_sb_put(out, record->post_map, 5);
    rugp_sb_put(out, rugp_crimp_marker, 3);
    rugp_sb_putc(out, 0);
    return 0;
}

void rugp_crimp_record_free(rugp_crimp_record *record) {
    for (size_t i = 0; i < record->count; i++) free(record->properties[i].name);
    free(record->properties);
    memset(record, 0, sizeof *record);
}

int rugp_crimp_parse(const uint8_t *data, size_t len, rugp_crimp_record *out, rugp_err *err) {
    memset(out, 0, sizeof *out);
    if (rugp_crimp_require(len >= 13 && len <= 1024 * 1024, "CRimp record size outside supported bounds", err) < 0)
        return -1;
    if (rugp_crimp_require(data[0] == 0x00 && data[1] == 0x04, "unsupported CRimp header profile", err) < 0) return -1;
    size_t count = rugp_le16(data + 2);
    if (rugp_crimp_require(count <= 4096 && count * 10 <= len - 13, "property count exceeds remaining bytes", err) < 0)
        return -1;
    out->properties = (rugp_crimp_property *)rugp_xcalloc(count ? count : 1, sizeof(rugp_crimp_property));
    size_t cursor = 4;
    for (size_t i = 0; i < count; i++) {
        rugp_crimp_property *prop = &out->properties[i];
        size_t raw_start = 0, raw_len = 0;
        prop->name_offset = cursor;
        if (rugp_crimp_decode_name(data, len, cursor, &raw_start, &raw_len, &prop->name_len, &prop->name, &cursor, err) < 0)
            goto fail;
        out->count = i + 1;
        prop->name_raw = data + raw_start;
        prop->name_raw_len = raw_len;
        int unique = raw_len > 0;
        for (size_t j = 0; unique && j < i; j++)
            unique = !(out->properties[j].name_raw_len == raw_len &&
                       memcmp(out->properties[j].name_raw, prop->name_raw, raw_len) == 0);
        if (rugp_crimp_require(unique, "empty or duplicate property name", err) < 0) goto fail;
        prop->value_offset = cursor;
        if (rugp_crimp_decode_value(data, len, cursor, &prop->value, &cursor, err) < 0) goto fail;
        prop->end_offset = cursor;
    }
    if (rugp_crimp_require(cursor + 9 == len, "unexpected post-map extent or trailing data", err) < 0) goto fail;
    memcpy(out->post_map, data + cursor, 5);
    {
        size_t raw_start = 0, raw_len = 0, end = 0, name_len = 0;
        char *terminal = NULL;
        if (rugp_crimp_decode_name(data, len, cursor + 5, &raw_start, &raw_len, &name_len, &terminal, &end, err) < 0)
            goto fail;
        int ok = terminal[0] == '\0' && raw_len == 0 && end == len;
        free(terminal);
        if (rugp_crimp_require(ok, "nonempty or invalid terminal name", err) < 0) goto fail;
    }
    {
        rugp_sb readback;
        rugp_sb_init(&readback);
        int failed = rugp_crimp_record_to_bytes(out, &readback, err) < 0;
        int same = !failed && readback.len == len && memcmp(readback.data, data, len) == 0;
        rugp_sb_free(&readback);
        if (failed) goto fail;
        if (rugp_crimp_require(same, "CRimp lossless readback mismatch", err) < 0) goto fail;
    }
    return 0;
fail:
    rugp_crimp_record_free(out);
    return -1;
}
