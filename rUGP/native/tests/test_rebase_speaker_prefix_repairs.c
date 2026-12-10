/* Tests for rebase-speaker-prefix-repairs (rUGP/tests/text/test_rebase_speaker_prefix_repairs.py).
 *
 * rebase_delimiters_unit.json: the four Python tests' (current, before, target)
 * triples first, then type errors and 2400 random triples built from speaker
 * prefixes, layout controls and bracket characters; each holds Python's result
 * or exception line. rebase_speaker_prefix_repairs_cli.json: the whole command on
 * synthetic CVmMsg3 records (the Python module has no main() test; its CLI is the
 * same flow, see verify/writeback/pyref/rebase_speaker_prefix_repairs_cli.py).
 * The reviewed repairs in rUGP/games/<title>/text-data/increments/speaker-prefixes-20260906.json
 * (formerly checked by rUGP/tests/runtime/test_speaker_policy.py) must only move speaker
 * delimiters and be idempotent: before and target both rebase to target.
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

static void rugp_test_reviewed_prefix_repairs(void) {
    static const char *const titles[2] = {"photonflowers", "photonmelodies"};
    static const size_t expected_counts[2] = {53, 1};
    rugp_test_use_data("rUGP/games/", RUGP_TEST_WRITEBACK_TMP);
    for (int g = 0; g < 2; g++) {
        char *name = rugp_strprintf("%s/text-data/increments/speaker-prefixes-20260906.json", titles[g]);
        rugp_json *spec = rugp_test_load(name);
        const rugp_json *blocks = spec ? rugp_json_get(spec, "blocks") : NULL;
        size_t count = 0;
        for (size_t b = 0; blocks && b < blocks->u.array.len; b++) {
            const rugp_json *entries = rugp_json_get(blocks->u.array.items[b], "entries");
            for (size_t e = 0; entries && e < entries->u.array.len; e++, count++) {
                const rugp_json *before = rugp_json_get(entries->u.array.items[e], "before_text");
                const rugp_json *target = rugp_json_get(entries->u.array.items[e], "target_text");
                int strings = before && target && before->type == RUGP_JSON_STRING && target->type == RUGP_JSON_STRING;
                RUGP_CHECK(strings, "%s block %llu entry %llu: before_text/target_text are not strings", name,
                           (unsigned long long)b, (unsigned long long)e);
                for (int pass = 0; strings && pass < 2; pass++) {
                    const rugp_json *start = pass ? target : before;
                    rspr_text current = {NULL, 0}, out = {NULL, 0};
                    rspr_from_wtf8(&current, start->u.string.data, start->u.string.len);
                    rugp_err err = RUGP_ERR_INIT;
                    rugp_sb actual;
                    rugp_sb_init(&actual);
                    char *label = rugp_strprintf("%s block %llu entry %llu from %s", name, (unsigned long long)b,
                                                 (unsigned long long)e, pass ? "target" : "before");
                    int status = rspr_rebase(&current, before, target, &out, &err);
                    RUGP_CHECK(status == 0, "%s: %s: %s", label, rugp_err_kind_name(err.kind), err.msg ? err.msg : "");
                    if (status == 0) {
                        rspr_to_wtf8(&out, &actual);
                        if (!actual.data) rugp_sb_put(&actual, "", 0);
                        rugp_test_check_bytes(__FILE__, __LINE__, label, target->u.string.data, target->u.string.len,
                                              actual.data, actual.len);
                    }
                    free(label);
                    free(current.c);
                    free(out.c);
                    rugp_err_clear(&err);
                    rugp_sb_free(&actual);
                }
            }
        }
        RUGP_CHECK(count == expected_counts[g], "%s: %llu reviewed repairs, expected %llu", name,
                   (unsigned long long)count, (unsigned long long)expected_counts[g]);
        rugp_json_free(spec);
        free(name);
    }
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
    rugp_test_reviewed_prefix_repairs();
    rugp_test_use_data(NULL, NULL);
}
