/* Tests for rebase-speaker-prefix-repairs (rUGP/tests/text/test_rebase_speaker_prefix_repairs.py).
 *
 * rebase_delimiters_unit.json: the four Python tests' (current, before, target)
 * triples first, then type errors and 2400 random triples built from speaker
 * prefixes, layout controls and bracket characters; each holds Python's result
 * or exception line. rebase_speaker_prefix_repairs_cli.json: the whole command on
 * synthetic CVmMsg3 records (the Python module has no main() test; its CLI is the
 * same flow, see verify/writeback/pyref/rebase_speaker_prefix_repairs_cli.py).
 */

static void rugp_test_rebase_case(size_t number, const rugp_json *c) {
    const rugp_json *current_json = rugp_json_get(c, "current");
    rspr_text current = {NULL, 0}, out = {NULL, 0};
    int has_current = current_json && current_json->type == RUGP_JSON_STRING;
    if (has_current) rspr_from_wtf8(&current, current_json->u.string.data, current_json->u.string.len);
    rugp_err err = RUGP_ERR_INIT;
    int status = rspr_rebase(has_current ? &current : NULL, rugp_json_get(c, "before"), rugp_json_get(c, "target"), &out,
                             &err);
    rugp_sb actual;
    rugp_sb_init(&actual);
    char *label = rugp_strprintf("rebase_delimiters_unit/%llu", (unsigned long long)number);
    const char *exception = rugp_test_str(c, "exception");
    if (exception) {
        if (status < 0) {
            rugp_sb_printf(&actual, "%s: ", rugp_err_kind_name(err.kind));
            if (err.msg) rugp_sb_put(&actual, err.msg, err.len);
        } else {
            rugp_sb_printf(&actual, "(no exception)");
        }
        rugp_test_check_bytes(__FILE__, __LINE__, label, exception, rugp_test_strlen(c, "exception"), actual.data,
                              actual.len);
    } else {
        RUGP_CHECK(status == 0, "%s: unexpected %s: %s", label, rugp_err_kind_name(err.kind), err.msg ? err.msg : "");
        if (status == 0) {
            rspr_to_wtf8(&out, &actual);
            if (!actual.data) rugp_sb_put(&actual, "", 0);
            rugp_test_check_bytes(__FILE__, __LINE__, label, rugp_test_str(c, "result"), rugp_test_strlen(c, "result"),
                                  actual.data, actual.len);
        }
    }
    free(label);
    free(current.c);
    free(out.c);
    rugp_err_clear(&err);
    rugp_sb_free(&actual);
}

void rugp_test_rebase_speaker_prefix_repairs(void) {
    rugp_test_use_data(RUGP_TEST_WRITEBACK_DATA, RUGP_TEST_WRITEBACK_TMP);
    rugp_json *doc = rugp_test_load("rebase_delimiters_unit.json");
    if (doc) {
        const rugp_json *cases = rugp_json_get(doc, "cases");
        for (size_t i = 0; i < cases->u.array.len; i++) rugp_test_rebase_case(i, cases->u.array.items[i]);
        rugp_json_free(doc);
    }
    rugp_test_cli_file("rebase_speaker_prefix_repairs_cli.json", rugp_cmd_rebase_speaker_prefix_repairs);
    rugp_test_use_data(NULL, NULL);
}
