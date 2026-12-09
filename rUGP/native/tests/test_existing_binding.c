/* Tests for existing-binding (rUGP/tests/tools/images/test_existing_binding.py).
 *
 * existing_binding_cases.json holds one synthetic baseline (a three-row
 * Ages3ResT.dll with pins, table locations, historical runtime and selection
 * evidence, plus per-case evidence files) and requests with root "."; "{ROOT_JSON}"
 * stands for the resolved case directory inside ensure_ascii JSON text. Expected
 * stdout/stderr are the subcommand protocol applied to what the original
 * authenticate_existing_binding returned or raised. The Python tests map to:
 *   actual row authenticated               base
 *   new/shared/special rejected            unit-integration, unit-transport, unit-origin,
 *                                          unit-language (#2)
 *   DLL hash / table game                  rand*-dll*, offset-*
 *   table offset and row fields            unit-row-*, offset-65
 *   actual DLL row read                    rand*-dll-pinned
 *   locked SHA, alias, geometry, codec     unit-payload, unit-source_asset_id, unit-codec,
 *                                          unit-target, pointer-*
 * plus selection kinds, JSON pointers, paths, non-dict identities, nesting near
 * the recursion limit and random identity/evidence mutations.
 */

void rugp_test_existing_binding(void) {
    rugp_test_use_data(RUGP_TEST_DISPLAY_DATA, RUGP_TEST_DISPLAY_TMP);
    rugp_json *doc = rugp_test_load("existing_binding_cases.json");
    rugp_test_use_data(NULL, NULL);
    if (!doc) return;
    char *dir = rugp_strprintf("%s/existing_binding", RUGP_TEST_DISPLAY_TMP);
    rugp_test_rmtree(dir);
    rugp_err err = RUGP_ERR_INIT;
    rugp_mkdir_parents_py(dir, &err);
    rugp_err_clear(&err);
    if (rugp_test_chdir(dir) != 0) {
        rugp_test_fail(__FILE__, __LINE__, "cannot enter %s", dir);
        free(dir);
        rugp_json_free(doc);
        return;
    }
    rugp_sb data, out, err_text, request, want_out, want_err;
    rugp_sb_init(&data);
    rugp_sb_init(&out);
    rugp_sb_init(&err_text);
    rugp_sb_init(&request);
    rugp_sb_init(&want_out);
    rugp_sb_init(&want_err);
    /* "{ROOT_JSON}" is this directory (resolved) as it appears inside ensure_ascii JSON text. */
    char *root = NULL;
    if (rugp_resolve_py(".", 0, &root, &err) < 0) root = rugp_xstrdup(".");
    rugp_err_clear(&err);
    rugp_sb quoted;
    rugp_sb_init(&quoted);
    rugp_json_dump_string(&quoted, root, strlen(root), 1);
    rugp_sb inner;
    rugp_sb_init(&inner);
    rugp_sb_put(&inner, quoted.data + 1, quoted.len - 2);
    char *root_json = rugp_sb_take(&inner);
    rugp_sb_free(&quoted);
    const rugp_json *files = rugp_json_get(doc, "files");
    for (size_t i = 0; i < files->u.array.len; i++) {
        const rugp_json *entry = files->u.array.items[i];
        rugp_test_blob(entry, &data);
        RUGP_CHECK(rugp_test_write_file(rugp_test_str(entry, "path"), data.data, data.len) == 0,
                   "cannot write input %s", rugp_test_str(entry, "path"));
    }
    const rugp_json *cases = rugp_json_get(doc, "cases");
    for (size_t i = 0; i < cases->u.array.len; i++) {
        const rugp_json *c = cases->u.array.items[i];
        const char *name = rugp_test_str(c, "name");
#ifndef _WIN32
        const char *platform = rugp_test_str(c, "platform");
        if (platform && strcmp(platform, "win32") == 0) {
            rugp_test_skipped++;
            continue;
        }
#endif
        out.len = err_text.len = 0;
        rugp_sb_put(&out, "", 0);
        rugp_sb_put(&err_text, "", 0);
        rugp_test_replace(&request, rugp_test_str(c, "request"), rugp_test_strlen(c, "request"), "{ROOT_JSON}",
                          root_json);
        rugp_test_replace(&want_out, rugp_test_str(c, "stdout"), rugp_test_strlen(c, "stdout"), "{ROOT_JSON}",
                          root_json);
        rugp_test_replace(&want_err, rugp_test_str(c, "stderr"), rugp_test_strlen(c, "stderr"), "{ROOT_JSON}",
                          root_json);
        int status = rugp_existing_binding_request(request.data, request.len, &out, &err_text);
        RUGP_CHECK(status == rugp_test_int(c, "exit"), "%s: exit %d, expected %lld", name, status,
                   (long long)rugp_test_int(c, "exit"));
        char *label = rugp_strprintf("existing_binding/%s stdout", name);
        rugp_test_check_bytes(__FILE__, __LINE__, label, want_out.data, want_out.len, out.data, out.len);
        free(label);
        label = rugp_strprintf("existing_binding/%s stderr", name);
        rugp_test_check_bytes(__FILE__, __LINE__, label, want_err.data, want_err.len, err_text.data, err_text.len);
        free(label);
    }
    /* Malformed requests exit 2 without a Python counterpart. */
    static const char *const bad[] = {"", "[1]", "{\"identity\": {}}", "{\"identity\": {}, \"root\": 5}",
                                      "{\"identity\": {}, \"root\": \"a\\u0000b\"}",
                                      "{\"identity\": {}, \"root\": \".\", \"pins\": {\"pm\": 1}}"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        out.len = err_text.len = 0;
        int status = rugp_existing_binding_request(bad[i], strlen(bad[i]), &out, &err_text);
        RUGP_CHECK(status == 2 && out.len == 0 && err_text.len > 0, "malformed request %s: exit %d", bad[i], status);
    }
    rugp_test_chdir(rugp_test_repo_root);
    rugp_sb_free(&data);
    rugp_sb_free(&out);
    rugp_sb_free(&err_text);
    rugp_sb_free(&request);
    rugp_sb_free(&want_out);
    rugp_sb_free(&want_err);
    free(root);
    free(root_json);
    free(dir);
    rugp_json_free(doc);
}
