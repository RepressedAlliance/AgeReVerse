/* Tests for inspect-crimp and the CRimp codec (rUGP/tests/formats/images/test_crimp.py).
 *
 * crimp_unit.json holds decode_value, CrimpValue.to_bytes, parse_crimp (through
 * inspect_record) and CrimpRecord.to_bytes cases with the bytes, reports or
 * CrimpDecodeError texts produced by Python; "python_test" names the test
 * each case comes from. inspect_crimp_cli.json covers the two CLI tests.
 * Not representable in C and therefore not ported: CrimpValue objects whose
 * fields contradict their kind (integer=True, struct fields on an integer).
 */

static void rugp_test_crimp_value(const rugp_json *spec, rugp_crimp_value *value) {
    memset(value, 0, sizeof *value);
    if (rugp_json_is_str(rugp_json_get(spec, "kind"), "tagged_integer")) {
        value->integer = rugp_test_int(spec, "integer");
        return;
    }
    value->is_struct = 1;
    value->struct_name = rugp_test_str(spec, "struct_name");
    const rugp_json *components = rugp_json_get(spec, "components");
    value->component_count = components->u.array.len < 3 ? components->u.array.len : 3;
    for (size_t i = 0; i < value->component_count; i++) value->components[i] = components->u.array.items[i]->u.integer.value;
}

static int rugp_test_crimp_value_equal(const rugp_crimp_value *a, const rugp_crimp_value *b) {
    if (a->is_struct != b->is_struct) return 0;
    if (!a->is_struct) return a->integer == b->integer;
    if (strcmp(a->struct_name, b->struct_name) != 0 || a->component_count != b->component_count) return 0;
    for (size_t i = 0; i < a->component_count; i++)
        if (a->components[i] != b->components[i]) return 0;
    return 1;
}

static void rugp_test_crimp_hex_check(const char *name, const char *want_hex, const rugp_sb *actual) {
    rugp_sb want;
    rugp_sb_init(&want);
    rugp_test_hex(want_hex, &want);
    rugp_test_check_bytes(__FILE__, __LINE__, name, want.data, want.len, actual->data ? actual->data : "", actual->len);
    rugp_sb_free(&want);
}

static void rugp_test_crimp_error_check(const char *name, const rugp_json *c, int status, const rugp_err *err) {
    RUGP_CHECK(status < 0 && err->kind == RUGP_E_CRIMP, "%s: expected CrimpDecodeError", name);
    if (status < 0 && err->msg)
        rugp_test_check_bytes(__FILE__, __LINE__, name, rugp_test_str(c, "error"), rugp_test_strlen(c, "error"), err->msg,
                              err->len);
}

static void rugp_test_crimp_decode(const rugp_json *cases) {
    for (size_t i = 0; i < cases->u.array.len; i++) {
        const rugp_json *c = cases->u.array.items[i];
        const char *name = rugp_test_str(c, "name");
        rugp_sb raw, bytes;
        rugp_sb_init(&raw);
        rugp_sb_init(&bytes);
        rugp_test_hex(rugp_test_str(c, "hex"), &raw);
        rugp_crimp_value value;
        size_t end = 0;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_crimp_decode_value((const uint8_t *)raw.data, raw.len, (size_t)rugp_test_int(c, "offset"),
                                             &value, &end, &err);
        if (rugp_json_get(c, "error")) {
            rugp_test_crimp_error_check(name, c, status, &err);
        } else {
            RUGP_CHECK(status == 0, "%s: unexpected error %s", name, err.msg ? err.msg : "");
            if (status == 0) {
                rugp_crimp_value want;
                rugp_test_crimp_value(rugp_json_get(c, "value"), &want);
                RUGP_CHECK(rugp_test_crimp_value_equal(&want, &value), "%s: decoded value differs", name);
                RUGP_CHECK((int64_t)end == rugp_test_int(c, "end"), "%s: end %llu", name, (unsigned long long)end);
                rugp_json *dict = rugp_crimp_value_as_dict(&value);
                char *text = rugp_test_dump(dict);
                rugp_test_check_bytes(__FILE__, __LINE__, name, rugp_test_str(c, "as_dict"), rugp_test_strlen(c, "as_dict"),
                                      text, strlen(text));
                free(text);
                rugp_json_free(dict);
                RUGP_CHECK(rugp_crimp_value_to_bytes(&value, &bytes, &err) == 0, "%s: to_bytes failed", name);
                rugp_test_crimp_hex_check(name, rugp_test_str(c, "to_bytes"), &bytes);
                /* compact_crimp (exporter test): a property value must end exactly at its last byte. */
                if (strcmp(name, "exporter_value_exact") == 0) RUGP_CHECK(end == raw.len, "%s: trailing bytes", name);
                if (strcmp(name, "exporter_value_trailing") == 0) RUGP_CHECK(end != raw.len, "%s: trailing bytes not seen", name);
            }
        }
        rugp_err_clear(&err);
        rugp_sb_free(&raw);
        rugp_sb_free(&bytes);
    }
}

static void rugp_test_crimp_encode(const rugp_json *cases) {
    for (size_t i = 0; i < cases->u.array.len; i++) {
        const rugp_json *c = cases->u.array.items[i];
        const char *name = rugp_test_str(c, "name");
        rugp_crimp_value value;
        rugp_test_crimp_value(rugp_json_get(c, "value"), &value);
        rugp_sb bytes;
        rugp_sb_init(&bytes);
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_crimp_value_to_bytes(&value, &bytes, &err);
        if (rugp_json_get(c, "error")) {
            rugp_test_crimp_error_check(name, c, status, &err);
        } else {
            RUGP_CHECK(status == 0, "%s: unexpected error %s", name, err.msg ? err.msg : "");
            rugp_test_crimp_hex_check(name, rugp_test_str(c, "hex"), &bytes);
        }
        rugp_err_clear(&err);
        rugp_sb_free(&bytes);
    }
}

static void rugp_test_crimp_parse(const rugp_json *cases) {
    for (size_t i = 0; i < cases->u.array.len; i++) {
        const rugp_json *c = cases->u.array.items[i];
        const char *name = rugp_test_str(c, "name");
        rugp_sb raw;
        rugp_sb_init(&raw);
        rugp_test_hex(rugp_test_str(c, "hex"), &raw);
        rugp_json *report = NULL;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_icr_inspect((const uint8_t *)raw.data, raw.len, &report, &err);
        if (rugp_json_get(c, "error")) {
            rugp_test_crimp_error_check(name, c, status, &err);
        } else {
            RUGP_CHECK(status == 0, "%s: unexpected error %s", name, err.msg ? err.msg : "");
            if (status == 0) {
                char *text = rugp_test_dump(report);
                rugp_test_check_bytes(__FILE__, __LINE__, name, rugp_test_str(c, "report"), rugp_test_strlen(c, "report"),
                                      text, strlen(text));
                free(text);
            }
        }
        rugp_json_free(report);
        rugp_err_clear(&err);
        rugp_sb_free(&raw);
    }
}

static void rugp_test_crimp_records(const rugp_json *cases) {
    for (size_t i = 0; i < cases->u.array.len; i++) {
        const rugp_json *c = cases->u.array.items[i];
        const char *name = rugp_test_str(c, "name");
        const rugp_json *props = rugp_json_get(c, "properties");
        rugp_crimp_record record;
        memset(&record, 0, sizeof record);
        record.count = props->u.array.len;
        record.properties = (rugp_crimp_property *)rugp_xcalloc(record.count ? record.count : 1, sizeof(rugp_crimp_property));
        rugp_sb *names = (rugp_sb *)rugp_xcalloc(record.count ? record.count : 1, sizeof(rugp_sb));
        for (size_t k = 0; k < record.count; k++) {
            const rugp_json *p = props->u.array.items[k];
            rugp_test_hex(rugp_test_str(p, "name_utf16le"), &names[k]);
            record.properties[k].name_raw = (const uint8_t *)names[k].data;
            record.properties[k].name_raw_len = names[k].len;
            rugp_test_crimp_value(rugp_json_get(p, "value"), &record.properties[k].value);
        }
        rugp_sb post;
        rugp_sb_init(&post);
        rugp_test_hex(rugp_test_str(c, "post_map"), &post);
        memcpy(record.post_map, post.data, 5);
        rugp_sb bytes;
        rugp_sb_init(&bytes);
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_crimp_record_to_bytes(&record, &bytes, &err);
        if (rugp_json_get(c, "error")) {
            rugp_test_crimp_error_check(name, c, status, &err);
        } else {
            RUGP_CHECK(status == 0, "%s: unexpected error %s", name, err.msg ? err.msg : "");
            rugp_test_crimp_hex_check(name, rugp_test_str(c, "hex"), &bytes);
        }
        rugp_err_clear(&err);
        for (size_t k = 0; k < record.count; k++) rugp_sb_free(&names[k]);
        free(names);
        free(record.properties);
        rugp_sb_free(&post);
        rugp_sb_free(&bytes);
    }
}

/* test_record_exact_byte_roundtrip_and_offsets */
static void rugp_test_crimp_example(const rugp_json *doc) {
    rugp_sb raw, back;
    rugp_sb_init(&raw);
    rugp_sb_init(&back);
    rugp_test_hex(rugp_test_str(doc, "example_record_hex"), &raw);
    RUGP_CHECK(raw.len == 64, "example record is %llu bytes", (unsigned long long)raw.len);
    rugp_crimp_record record;
    rugp_err err = RUGP_ERR_INIT;
    int status = rugp_crimp_parse((const uint8_t *)raw.data, raw.len, &record, &err);
    RUGP_CHECK(status == 0, "example record does not parse: %s", err.msg ? err.msg : "");
    if (status == 0) {
        const rugp_json *offsets = rugp_json_get(doc, "example_offsets");
        RUGP_CHECK(record.count == offsets->u.array.len, "example property count");
        for (size_t i = 0; i < record.count && i < offsets->u.array.len; i++) {
            const rugp_json *o = offsets->u.array.items[i];
            RUGP_CHECK((int64_t)record.properties[i].name_offset == o->u.array.items[0]->u.integer.value &&
                           (int64_t)record.properties[i].value_offset == o->u.array.items[1]->u.integer.value &&
                           (int64_t)record.properties[i].end_offset == o->u.array.items[2]->u.integer.value,
                       "example offsets of property %llu", (unsigned long long)i);
        }
        RUGP_CHECK(rugp_crimp_record_to_bytes(&record, &back, &err) == 0 && back.len == raw.len &&
                       memcmp(back.data, raw.data, raw.len) == 0,
                   "example record does not round-trip");
        rugp_crimp_record_free(&record);
    }
    rugp_json *report = NULL;
    if (rugp_icr_inspect((const uint8_t *)raw.data, raw.len, &report, &err) == 0) {
        char *text = rugp_test_dump(report);
        rugp_test_check_bytes(__FILE__, __LINE__, "example report", rugp_test_str(doc, "example_report"),
                              rugp_test_strlen(doc, "example_report"), text, strlen(text));
        free(text);
        rugp_json_free(report);
    }
    rugp_err_clear(&err);
    rugp_sb_free(&raw);
    rugp_sb_free(&back);
}

void rugp_test_inspect_crimp(void) {
    rugp_json *doc = rugp_test_load("crimp_unit.json");
    if (doc) {
        rugp_test_crimp_example(doc);
        rugp_test_crimp_decode(rugp_json_get(doc, "decode"));
        rugp_test_crimp_encode(rugp_json_get(doc, "encode"));
        rugp_test_crimp_parse(rugp_json_get(doc, "parse"));
        rugp_test_crimp_records(rugp_json_get(doc, "records"));
        rugp_json_free(doc);
    }
    rugp_test_cli_file("inspect_crimp_cli.json", rugp_cmd_inspect_crimp);
}
