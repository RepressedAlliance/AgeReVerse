/* Tests for verify-route-closure (rUGP/tests/images/test_verify_route_closure.py).
 *
 * verify_route_closure_unit.json: verify() on the Python test's two-row fixture
 * and mutations of it, with the result JSON or the exception text produced by
 * Python. The four Python tests map to the unit cases named in "python_test",
 * to rugp_test_vrc_public_authority below and to the real_data_* CLI cases.
 */

static void rugp_test_vrc_unit(void) {
    rugp_json *doc = rugp_test_load("verify_route_closure_unit.json");
    if (!doc) return;
    const rugp_json *cases = rugp_json_get(doc, "cases");
    for (size_t i = 0; i < cases->u.array.len; i++) {
        const rugp_json *c = cases->u.array.items[i];
        const char *name = rugp_test_str(c, "name");
        const rugp_json *expected = rugp_json_get(c, "expected");
        rugp_json *result = NULL;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_vrc_verify(rugp_json_get(c, "routes"), rugp_json_get(c, "images"),
                                     expected->u.array.items[0]->u.integer.value,
                                     expected->u.array.items[1]->u.integer.value,
                                     expected->u.array.items[2]->u.integer.value, &result, &err);
        const char *want = rugp_test_str(c, "result");
        if (want) {
            RUGP_CHECK(status == 0, "%s: unexpected error %s", name, err.msg ? err.msg : "");
            if (status == 0) {
                char *text = rugp_test_dump(result);
                rugp_test_check_bytes(__FILE__, __LINE__, name, want, strlen(want), text, strlen(text));
                free(text);
            }
        } else {
            const char *type = rugp_test_str(c, "error_type");
            rugp_err_kind kind = strcmp(type, "AttributeError") == 0 ? RUGP_E_ATTRIBUTE : RUGP_E_ROUTE;
            RUGP_CHECK(status < 0 && err.kind == kind, "%s: expected %s", name, type);
            if (status < 0)
                rugp_test_check_bytes(__FILE__, __LINE__, name, rugp_test_str(c, "error"), rugp_test_strlen(c, "error"),
                                      err.msg, err.len);
        }
        rugp_json_free(result);
        rugp_err_clear(&err);
    }
    rugp_json_free(doc);
}

/* test_public_authority_is_portable_and_still_closes_all_routes */
static void rugp_test_vrc_public_authority(void) {
    static const char *const paths[2] = {"rUGP/evidence/photon/routes/routes.json",
                                         "rUGP/evidence/photon/images/manifest.json"};
    rugp_json *docs[2] = {NULL, NULL};
    for (int i = 0; i < 2; i++) {
        rugp_sb text;
        rugp_sb_init(&text);
        rugp_err err = RUGP_ERR_INIT;
        RUGP_CHECK(rugp_read_text_py(paths[i], &text, &err) == 0 && rugp_json_parse(text.data, text.len, &docs[i], &err) == 0,
                   "cannot load %s: %s", paths[i], err.msg ? err.msg : "");
        rugp_err_clear(&err);
        rugp_sb_free(&text);
    }
    if (docs[0] && docs[1]) {
        const rugp_json *policy = rugp_json_get(docs[0], "artifact_locator_policy");
        const rugp_json *published = rugp_json_get(policy, "local_staging_paths_published");
        RUGP_CHECK(published && published->type == RUGP_JSON_BOOL && !published->u.boolean,
                   "local_staging_paths_published must be false");
        RUGP_CHECK(rugp_json_eq_int(rugp_json_get(policy, "removed_locator_fields"), 1355),
                   "removed_locator_fields must be 1355");
        rugp_sb serialized;
        rugp_sb_init(&serialized);
        rugp_json_dump_opts opts = {0, 0, -1};
        rugp_json_dump(&serialized, docs[0], &opts);
        RUGP_CHECK(!strstr(serialized.data, "outputs/") && !strstr(serialized.data, "local-internal/"),
                   "routes.json publishes a local staging path");
        rugp_sb_free(&serialized);
        rugp_json *result = NULL;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_vrc_verify(docs[0], docs[1], 1490, 1448, 42, &result, &err);
        RUGP_CHECK(status == 0 && rugp_json_is_str(rugp_json_get(result, "status"), "PASS"),
                   "public authority does not verify: %s", err.msg ? err.msg : "");
        rugp_json_free(result);
        rugp_err_clear(&err);
    }
    rugp_json_free(docs[0]);
    rugp_json_free(docs[1]);
}

void rugp_test_verify_route_closure(void) {
    rugp_test_vrc_unit();
    rugp_test_vrc_public_authority();
    rugp_test_cli_file("verify_route_closure_cli.json", rugp_cmd_verify_route_closure);
}
