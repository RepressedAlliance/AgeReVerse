/* Tests for the CRsa native field editor (rUGP/tests/formats/rio/test_crsa_vm_edit.py).
 *
 * crsa_vm_edit_unit.json holds one case per Python test path of edit_native_fields
 * (built from the same fixture() and entries_for() helpers) plus extra error paths;
 * crsa_vm_edit_fuzz.json holds 420 randomly mutated entry lists. Each case gives the
 * payload (by name, hex in "payloads"), game, entries and expected payload hash, and
 * either Python's result (SHA-256 of the edited payload and json.dumps(report,
 * ensure_ascii=False)) or the exception line "<Kind>: <message>".
 */

static void rugp_test_edit_case(const char *file, const rugp_json *payloads, const rugp_json *c) {
    const char *name = rugp_test_str(c, "name");
    rugp_sb payload, actual, expected;
    rugp_sb_init(&payload);
    rugp_sb_init(&actual);
    rugp_sb_init(&expected);
    rugp_test_hex(rugp_test_str(payloads, rugp_test_str(c, "payload")), &payload);
    crsa_vm_edit_result result;
    rugp_err err = RUGP_ERR_INIT;
    int status = crsa_vm_edit_native_fields((const uint8_t *)(payload.data ? payload.data : ""), payload.len,
                                            rugp_json_get(c, "game"), rugp_json_get(c, "entries"),
                                            rugp_json_get(c, "expected"), &result, &err);
    char *label = rugp_strprintf("%s/%s", file, name);
    const char *exception = rugp_test_str(c, "exception");
    if (exception) {
        if (status < 0) {
            rugp_sb_printf(&actual, "%s: ", rugp_err_kind_name(err.kind));
            if (err.msg) rugp_sb_put(&actual, err.msg, err.len);
        } else {
            rugp_sb_printf(&actual, "(no exception)");
        }
        rugp_test_check_bytes(__FILE__, __LINE__, label, exception, rugp_test_strlen(c, "exception"),
                              actual.data, actual.len);
    } else {
        RUGP_CHECK(status == 0, "%s: unexpected %s: %s", label, rugp_err_kind_name(err.kind), err.msg ? err.msg : "");
        if (status == 0) {
            char hex[65];
            crsa_vm_digest(result.payload.data ? result.payload.data : "", result.payload.len, hex);
            const char *want = rugp_test_str(c, "payload_sha256");
            RUGP_CHECK(strcmp(hex, want) == 0, "%s: payload SHA-256 %s, expected %s", label, hex, want);
            rugp_json_dump_opts opts;
            memset(&opts, 0, sizeof opts);
            opts.indent = -1;
            rugp_json_dump(&actual, result.report, &opts);
            rugp_test_check_bytes(__FILE__, __LINE__, label, rugp_test_str(c, "report"), rugp_test_strlen(c, "report"),
                                  actual.data, actual.len);
        }
    }
    if (status == 0) crsa_vm_edit_result_free(&result);
    free(label);
    rugp_err_clear(&err);
    rugp_sb_free(&payload);
    rugp_sb_free(&actual);
    rugp_sb_free(&expected);
}

static void rugp_test_edit_file(const char *file) {
    rugp_json *doc = rugp_test_load(file);
    if (!doc) return;
    const rugp_json *payloads = rugp_json_get(doc, "payloads");
    const rugp_json *cases = rugp_json_get(doc, "cases");
    for (size_t i = 0; i < cases->u.array.len; i++) rugp_test_edit_case(file, payloads, cases->u.array.items[i]);
    rugp_json_free(doc);
}

void rugp_test_crsa_vm_edit(void) {
    rugp_test_use_data(RUGP_TEST_WRITEBACK_DATA, RUGP_TEST_WRITEBACK_TMP);
    rugp_test_edit_file("crsa_vm_edit_unit.json");
    rugp_test_edit_file("crsa_vm_edit_fuzz.json");
    rugp_test_use_data(NULL, NULL);
}
