/* Tests for decode-record and the image decoders it uses.
 *
 * Fixtures are in rUGP/native/tests/data/images/ and were produced by the
 * Python code of the base commit:
 *  - decode_record_cli.json: CLI cases (rUGP/tests/tools/images/test_decode_record.py
 *    plus every codec, argument form, error path and create-only rule);
 *  - image_decode_unit.json "decode": decode_record(record, codec) results
 *    (width, height, RGBA SHA-256, header dict) or the exception class and
 *    text, for the records of test_cr6ti_decode.py, test_cr6ti_encode.py,
 *    test_crip007_decode.py, test_crip007_encode.py, test_crip008_encode.py,
 *    test_crmti_codec.py, test_crmti_layout_variants.py and
 *    test_decode_record.py ("python_test" names the source).
 * rugp_test_write_new_outputs ports test_publication_is_atomic_create_only_and_rejects_aliases,
 * which needs a hard link the fixtures cannot express.
 * Not ported (encoder side, no C encoder): the encode-only assertions of the
 * *_encode tests and test_crmti_capacity.py; their records are decoded here.
 */

static int rugp_test_error_kind_matches(const char *want, rugp_err_kind kind) {
    if (strcmp(want, "ValueError") == 0) return rugp_err_is_value_error(kind);
    if (strcmp(want, "ImageExtractError") == 0) return kind == RUGP_E_IMAGE_EXTRACT;
    if (strcmp(want, "EOFError") == 0) return kind == RUGP_E_EOF;
    return 0;
}

/* Checks one image_decode_unit.json "decode" entry against the C result. */
static void rugp_test_decode_result(const rugp_json *c, int status, const rugp_err *err, int64_t width, int64_t height,
                                    const uint8_t *rgba, size_t rgba_len, const rugp_json *header) {
    const char *name = rugp_test_str(c, "name");
    const char *want_kind = rugp_test_str(c, "error_kind");
    if (want_kind) {
        RUGP_CHECK(status < 0 && rugp_test_error_kind_matches(want_kind, err->kind), "%s: expected %s", name, want_kind);
        if (status < 0)
            rugp_test_check_bytes(__FILE__, __LINE__, name, rugp_test_str(c, "error"), rugp_test_strlen(c, "error"),
                                  err->msg ? err->msg : "", err->len);
        return;
    }
    RUGP_CHECK(status == 0, "%s: unexpected error %s", name, err->msg ? err->msg : "");
    if (status < 0) return;
    RUGP_CHECK(width == rugp_test_int(c, "width") && height == rugp_test_int(c, "height"), "%s: size %lldx%lld", name,
               (long long)width, (long long)height);
    char digest[65];
    rugp_sha256_hex_upper(rgba, rgba_len, digest);
    RUGP_CHECK(strcmp(digest, rugp_test_str(c, "rgba_sha256")) == 0, "%s: RGBA SHA-256 %s", name, digest);
    char *dumped = rugp_test_dump(header);
    rugp_test_check_bytes(__FILE__, __LINE__, name, rugp_test_str(c, "header"), rugp_test_strlen(c, "header"), dumped,
                          strlen(dumped));
    free(dumped);
}

static void rugp_test_decode_unit(void) {
    rugp_json *doc = rugp_test_load("../images/image_decode_unit.json");
    if (!doc) return;
    const rugp_json *cases = rugp_json_get(doc, "decode");
    for (size_t i = 0; i < cases->u.array.len; i++) {
        const rugp_json *c = cases->u.array.items[i];
        const char *codec = rugp_test_str(c, "codec");
        if (strcmp(codec, "standalone") == 0) continue; /* test_decode_crmti.c */
        rugp_sb record;
        rugp_sb_init(&record);
        rugp_test_hex(rugp_test_str(c, "hex"), &record);
        int64_t width = 0, height = 0;
        uint8_t *rgba = NULL;
        size_t rgba_len = 0;
        rugp_json *header = NULL;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_drec_decode((const uint8_t *)record.data, record.len, codec, &width, &height, &rgba,
                                      &rgba_len, &header, &err);
        rugp_test_decode_result(c, status, &err, width, height, rgba, rgba_len, header);
        rugp_json_free(header);
        free(rgba);
        rugp_err_clear(&err);
        rugp_sb_free(&record);
    }
    rugp_json_free(doc);
}

/* test_publication_is_atomic_create_only_and_rejects_aliases */
static void rugp_test_write_new_outputs(void) {
    const char *dir = RUGP_TEST_TMP "/../images/write_new_outputs";
    rugp_test_rmtree(dir);
    rugp_err err = RUGP_ERR_INIT;
    rugp_mkdir_parents_py(dir, &err);
    rugp_err_clear(&err);
    char *source = rugp_strprintf("%s/sample.rio", dir), *output = rugp_strprintf("%s/review.png", dir);
    char *report_path = rugp_strprintf("%s/review.json", dir), *alias = rugp_strprintf("%s/source-hardlink.rio", dir);
    char *other = rugp_strprintf("%s/other.json", dir);
    static const char data[] = "prefix-record-tail";
    RUGP_CHECK(rugp_test_write_file(source, data, sizeof data - 1) == 0, "cannot write %s", source);
    rugp_sb png;
    rugp_sb_init(&png);
    rugp_sb_puts(&png, "\x89PNG\r\n\x1a\n");
    rugp_json *report = rugp_json_new_object();
    rugp_json_obj_set(report, "source_file", rugp_json_new_str("sample.rio"));
    RUGP_CHECK(rugp_img_write_new_outputs(source, output, &png, report_path, report, &err) == 0, "first publish failed: %s",
               err.msg ? err.msg : "");
    rugp_err_clear(&err);
    rugp_sb back;
    rugp_sb_init(&back);
    RUGP_CHECK(rugp_read_file_py(source, &back, &err) == 0 && back.len == sizeof data - 1 &&
                   memcmp(back.data, data, back.len) == 0,
               "source changed");
    rugp_err_clear(&err);
    RUGP_CHECK(rugp_img_write_new_outputs(source, output, &png, report_path, report, &err) < 0 &&
                   err.kind == RUGP_E_IMAGE_EXTRACT && strstr(err.msg, "overwrite"),
               "second publish was not refused");
    rugp_err_clear(&err);
#ifdef _WIN32
    wchar_t *wide_alias = rugp_win_widen(alias), *wide_source = rugp_win_widen(source);
    int linked = CreateHardLinkW(wide_alias, wide_source, NULL) != 0;
    free(wide_alias);
    free(wide_source);
#else
    int linked = link(source, alias) == 0;
#endif
    RUGP_CHECK(linked, "cannot create hard link %s", alias);
    RUGP_CHECK(rugp_img_write_new_outputs(source, alias, &png, other, report, &err) < 0 &&
                   err.kind == RUGP_E_IMAGE_EXTRACT && strstr(err.msg, "alias"),
               "hard-linked alias was not refused");
    rugp_err_clear(&err);
    rugp_json_free(report);
    rugp_sb_free(&png);
    rugp_sb_free(&back);
    free(source);
    free(output);
    free(report_path);
    free(alias);
    free(other);
}

void rugp_test_decode_record(void) {
    rugp_test_cli_file("../images/decode_record_cli.json", rugp_cmd_decode_record);
    rugp_test_decode_unit();
    rugp_test_write_new_outputs();
}
