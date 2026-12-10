/* Tests for the RIO crypto, RUO and SHA-256 code the write-back tools use
 * (the relevant parts of rUGP/tests/formats/rio/test_core.py).
 *
 * rio_core_unit.json, from the Python functions: extent offset and size encodings
 * with their round trips and errors; decode_encrypted_block on blocks made by
 * encode_encrypted_block with both keys (plus a flipped checksum byte and two
 * truncations); build_ruo for a base, a cumulative merge over it, unsorted and
 * invalid replacement lists (file bytes and report, with the two path fields
 * nulled); read_footer on short, invalid and valid footers.
 * The SHA-256 check compares the block-at-a-time path (SHA-NI when the CPU has
 * it) with byte-by-byte updates, which always take the portable path.
 */

static void rugp_test_rio_error(const char *label, const rugp_json *row, int status, const rugp_err *err) {
    rugp_sb actual;
    rugp_sb_init(&actual);
    if (status < 0) {
        rugp_sb_printf(&actual, "%s: ", rugp_err_kind_name(err->kind));
        if (err->msg) rugp_sb_put(&actual, err->msg, err->len);
    } else {
        rugp_sb_printf(&actual, "(no exception)");
    }
    rugp_test_check_bytes(__FILE__, __LINE__, label, rugp_test_str(row, "exception"), rugp_test_strlen(row, "exception"),
                          actual.data, actual.len);
    rugp_sb_free(&actual);
}

static void rugp_test_rio_extents(const rugp_json *doc) {
    const rugp_json *offsets = rugp_json_get(doc, "offsets"), *sizes = rugp_json_get(doc, "sizes");
    for (size_t i = 0; i < offsets->u.array.len; i++) {
        const rugp_json *row = offsets->u.array.items[i];
        uint64_t offset = (uint64_t)rugp_test_int(row, "offset"), unit = (uint64_t)rugp_test_int(row, "unit");
        uint32_t raw = 0;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_rio_encode_extent_offset(offset, unit, &raw, &err);
        char *label = rugp_strprintf("rio_core/offset %llu unit %llu", (unsigned long long)offset, (unsigned long long)unit);
        if (rugp_test_str(row, "exception")) {
            rugp_test_rio_error(label, row, status, &err);
        } else {
            RUGP_CHECK(status == 0 && raw == (uint32_t)rugp_test_int(row, "raw"), "%s: raw 0x%08X", label, raw);
            RUGP_CHECK(rugp_rio_decode_extent_offset(raw, unit) == (uint64_t)rugp_test_int(row, "decoded"),
                       "%s: decode", label);
        }
        free(label);
        rugp_err_clear(&err);
    }
    for (size_t i = 0; i < sizes->u.array.len; i++) {
        const rugp_json *row = sizes->u.array.items[i];
        uint64_t size = (uint64_t)rugp_test_int(row, "size");
        uint32_t raw = 0;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_rio_encode_extent_size(size, &raw, &err);
        char *label = rugp_strprintf("rio_core/size %llu", (unsigned long long)size);
        if (rugp_test_str(row, "exception")) {
            rugp_test_rio_error(label, row, status, &err);
        } else {
            RUGP_CHECK(status == 0 && raw == (uint32_t)rugp_test_int(row, "raw"), "%s: raw 0x%08X", label, raw);
            RUGP_CHECK(rugp_rio_decode_extent_size(raw) == (uint32_t)rugp_test_int(row, "decoded"), "%s: decode", label);
        }
        free(label);
        rugp_err_clear(&err);
    }
}

static void rugp_test_rio_blocks(const rugp_json *doc) {
    const rugp_json *blocks = rugp_json_get(doc, "blocks");
    for (size_t i = 0; i < blocks->u.array.len; i++) {
        const rugp_json *row = blocks->u.array.items[i];
        rugp_sb data, plain;
        rugp_sb_init(&data);
        rugp_sb_init(&plain);
        rugp_test_hex(rugp_test_str(row, "data"), &data);
        size_t consumed = 0;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_rio_decode_encrypted_block((const uint8_t *)(data.data ? data.data : ""), data.len,
                                                     (uint32_t)rugp_test_int(row, "key"), &plain, &consumed, &err);
        char *label = rugp_strprintf("rio_core/block %llu", (unsigned long long)i);
        if (rugp_test_str(row, "exception")) {
            rugp_test_rio_error(label, row, status, &err);
        } else {
            char hex[65];
            rugp_sha256_hex_upper(plain.data ? plain.data : "", plain.len, hex);
            RUGP_CHECK(status == 0 && strcmp(hex, rugp_test_str(row, "plain_sha256")) == 0 &&
                           consumed == (size_t)rugp_test_int(row, "consumed"),
                       "%s: plaintext or consumed size differs", label);
        }
        free(label);
        rugp_err_clear(&err);
        rugp_sb_free(&data);
        rugp_sb_free(&plain);
    }
}

static void rugp_test_rio_ruo(const rugp_json *doc) {
    const char *dir = RUGP_TEST_WRITEBACK_TMP "/rio_core";
    rugp_test_rmtree(dir);
    rugp_err merr = RUGP_ERR_INIT;
    rugp_mkdir_parents_py(dir, &merr);
    rugp_err_clear(&merr);
    const rugp_json *cases = rugp_json_get(doc, "ruo");
    for (size_t i = 0; i < cases->u.array.len; i++) {
        const rugp_json *row = cases->u.array.items[i];
        const char *name = rugp_test_str(row, "name"), *base = rugp_test_str(row, "base");
        const rugp_json *list = rugp_json_get(row, "replacements");
        size_t n = list->u.array.len;
        rugp_ruo_replacement *replacements = (rugp_ruo_replacement *)rugp_xcalloc(n ? n : 1, sizeof *replacements);
        rugp_sb *records = (rugp_sb *)rugp_xcalloc(n ? n : 1, sizeof *records);
        for (size_t k = 0; k < n; k++) {
            const rugp_json *pair = list->u.array.items[k];
            rugp_pyint_set_i64(&replacements[k].key, pair->u.array.items[0]->u.integer.value);
            rugp_sb_init(&records[k]);
            rugp_test_hex(pair->u.array.items[1]->u.string.data, &records[k]);
            replacements[k].record = (const uint8_t *)(records[k].data ? records[k].data : "");
            replacements[k].size = records[k].len;
        }
        char *output = rugp_strprintf("%s/%s.ruo", dir, name);
        char *base_path = base ? rugp_strprintf("%s/%s.ruo", dir, base) : NULL;
        rugp_json *report = NULL;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_ruo_build(output, 4, replacements, n, base_path, &report, &err);
        char *label = rugp_strprintf("rio_core/ruo %s", name);
        if (rugp_test_str(row, "exception")) {
            rugp_test_rio_error(label, row, status, &err);
        } else {
            RUGP_CHECK(status == 0, "%s: unexpected %s: %s", label, rugp_err_kind_name(err.kind), err.msg ? err.msg : "");
            if (status == 0) {
                rugp_json_obj_set(report, "output", rugp_json_new_null());
                rugp_json_obj_set(report, "base_ruo", rugp_json_new_null());
                rugp_json_dump_opts opts = {0, 0, -1};
                rugp_sb text, file, expected;
                rugp_sb_init(&text);
                rugp_sb_init(&file);
                rugp_sb_init(&expected);
                rugp_json_dump(&text, report, &opts);
                rugp_test_check_bytes(__FILE__, __LINE__, label, rugp_test_str(row, "report"),
                                      rugp_test_strlen(row, "report"), text.data, text.len);
                rugp_err ferr = RUGP_ERR_INIT;
                rugp_read_file_py(output, &file, &ferr);
                rugp_err_clear(&ferr);
                rugp_test_hex(rugp_test_str(row, "file"), &expected);
                rugp_test_check_bytes(__FILE__, __LINE__, label, expected.data ? expected.data : "", expected.len,
                                      file.data ? file.data : "", file.len);
                rugp_sb_free(&text);
                rugp_sb_free(&file);
                rugp_sb_free(&expected);
            }
        }
        if (report) rugp_json_free(report);
        for (size_t k = 0; k < n; k++) {
            rugp_pyint_free(&replacements[k].key);
            rugp_sb_free(&records[k]);
        }
        free(replacements);
        free(records);
        free(output);
        free(base_path);
        free(label);
        rugp_err_clear(&err);
    }
    const rugp_json *footers = rugp_json_get(doc, "footers");
    char *path = rugp_strprintf("%s/footer.bin", dir);
    for (size_t i = 0; i < footers->u.array.len; i++) {
        const rugp_json *row = footers->u.array.items[i];
        rugp_sb data;
        rugp_sb_init(&data);
        rugp_test_hex(rugp_test_str(row, "data"), &data);
        rugp_test_write_file(path, data.data ? data.data : "", data.len);
        uint64_t table = 0;
        rugp_ruo_redirect *redirects = NULL;
        size_t count = 0;
        rugp_err err = RUGP_ERR_INIT;
        int status = rugp_ruo_read_footer(path, 4, 0, &table, &redirects, &count, &err);
        char *label = rugp_strprintf("rio_core/footer %s", rugp_test_str(row, "name"));
        if (rugp_test_str(row, "exception")) {
            rugp_test_rio_error(label, row, status, &err);
        } else {
            const rugp_json *want = rugp_json_get(row, "redirects");
            int same = status == 0 && table == (uint64_t)rugp_test_int(row, "table_offset") && count == want->u.array.len;
            for (size_t k = 0; same && k < count; k++) {
                const rugp_json *r = want->u.array.items[k];
                same = redirects[k].source_raw_offset == (uint32_t)r->u.array.items[0]->u.integer.value &&
                       redirects[k].ruo_raw_offset == (uint32_t)r->u.array.items[1]->u.integer.value &&
                       redirects[k].replacement_raw_size == (uint32_t)r->u.array.items[2]->u.integer.value;
            }
            RUGP_CHECK(same, "%s: footer differs", label);
        }
        free(redirects);
        free(label);
        rugp_err_clear(&err);
        rugp_sb_free(&data);
    }
    free(path);
}

static void rugp_test_sha256_paths(void) {
    size_t size = (size_t)1 << 20;
    uint8_t *data = (uint8_t *)rugp_xmalloc(size + 300);
    uint32_t x = 20261210;
    for (size_t i = 0; i < size + 300; i++) {
        x = x * 1103515245u + 12345u;
        data[i] = (uint8_t)(x >> 16);
    }
    size_t lengths[] = {0, 1, 55, 56, 63, 64, 65, 127, 128, 129, 191, 192, 1000, 4096, 65537, (size_t)1 << 20};
    for (size_t i = 0; i < sizeof lengths / sizeof lengths[0]; i++) {
        for (size_t shift = 0; shift < 3; shift++) {
            rugp_sha256_ctx whole, bytes;
            uint8_t a[32], b[32];
            rugp_sha256_init(&whole);
            rugp_sha256_init(&bytes);
            rugp_sha256_update(&whole, data + shift, lengths[i]);
            for (size_t k = 0; k < lengths[i]; k++) rugp_sha256_update(&bytes, data + shift + k, 1);
            rugp_sha256_final(&whole, a);
            rugp_sha256_final(&bytes, b);
            RUGP_CHECK(memcmp(a, b, 32) == 0, "sha256: block and byte paths differ for %llu bytes at +%llu",
                       (unsigned long long)lengths[i], (unsigned long long)shift);
        }
    }
    char hex[65];
    rugp_sha256_hex_lower("abc", 3, hex);
    RUGP_CHECK(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0, "sha256(abc) = %s", hex);
    free(data);
}

void rugp_test_rio_core(void) {
    rugp_test_use_data(RUGP_TEST_WRITEBACK_DATA, RUGP_TEST_WRITEBACK_TMP);
    rugp_json *doc = rugp_test_load("rio_core_unit.json");
    if (doc) {
        rugp_test_rio_extents(doc);
        rugp_test_rio_blocks(doc);
        rugp_test_rio_ruo(doc);
        rugp_json_free(doc);
    }
    rugp_test_sha256_paths();
    rugp_test_use_data(NULL, NULL);
}
