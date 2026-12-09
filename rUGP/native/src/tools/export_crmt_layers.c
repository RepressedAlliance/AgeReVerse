/* export-crmt-layers: port of rUGP/tools/images/export_crmt_layers.py.
 * Exports every inline CRmti layer of one SHA-256-locked CRmt extent as PNG
 * files plus manifest.json in a new directory; never follows references.
 * Uses the rugp_img_* helpers in decode_record.c.
 */
#define RUGP_ECL_PROG "export_crmt_layers.py"

/* str(Path(output) / name) */
static char *rugp_ecl_child(const char *output, const char *name) {
    if (strcmp(output, ".") == 0) return rugp_xstrdup(name);
    return rugp_path_join2(output, name);
}

/* Text-mode "\n" -> os.linesep for files opened with open(..., "x", encoding="utf-8"). */
static void rugp_ecl_text_mode(rugp_sb *out, const char *text, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (text[i] == '\n' && RUGP_IMG_CRLF) rugp_sb_putc(out, '\r');
        rugp_sb_putc(out, text[i]);
    }
    if (!out->data) rugp_sb_put(out, "", 0);
}

/* json.dump(report, stream, ensure_ascii=False, indent=2); stream.write("\n").
 * json.dump writes chunk by chunk, so when the source_file chunk cannot be
 * encoded (a lone surrogate) the file keeps the chunks before it. */
static int rugp_ecl_write_manifest(const char *path, const rugp_json *report, rugp_err *err) {
    rugp_sb text, chunk, bytes;
    rugp_sb_init(&text);
    rugp_sb_init(&chunk);
    rugp_sb_init(&bytes);
    rugp_json_dump_opts opts = {0, 0, 2};
    rugp_json_dump(&text, report, &opts);
    rugp_sb_putc(&text, '\n');
    const rugp_json *name = rugp_json_get(report, "source_file");
    rugp_json_dump_string(&chunk, name->u.string.data, name->u.string.len, 0);
    rugp_err encode = RUGP_ERR_INIT;
    int status;
    if (rugp_py_utf8_encodable(chunk.data, chunk.len, 0, &encode) < 0) {
        static const char prefix[] = "{\n  \"schema\": \"rugp-crmt-inline-layer-export/1\",\n  \"source_file\": ";
        rugp_ecl_text_mode(&bytes, prefix, sizeof prefix - 1);
        status = rugp_write_new_py(path, bytes.data, bytes.len, err);
        if (status == 0) {
            rugp_err_clear(err);
            *err = encode;
            encode.msg = NULL;
            status = -1;
        }
    } else {
        rugp_ecl_text_mode(&bytes, text.data, text.len);
        status = rugp_write_new_py(path, bytes.data, bytes.len, err);
    }
    rugp_err_clear(&encode);
    rugp_sb_free(&text);
    rugp_sb_free(&chunk);
    rugp_sb_free(&bytes);
    return status;
}

/* export_layers(source, offset, extent, expected_sha256, output) */
static int rugp_ecl_export(const char *source, const rugp_pyint *offset, const rugp_pyint *extent, const char *expected,
                           const char *output, rugp_json **out, rugp_err *err) {
    int exists = rugp_exists_py(output, err);
    if (exists < 0) return -1;
    if (exists) return rugp_fail(err, RUGP_E_VALUE, "output directory must be new");
    rugp_sb raw, upper;
    rugp_sb_init(&raw);
    rugp_sb_init(&upper);
    rugp_crmti_level *levels = NULL;
    size_t count = 0, trailer = 0, decoded = 0;
    rugp_crmti_result *results = NULL;
    rugp_sb *pngs = NULL;
    char **names = NULL;
    rugp_json *report = NULL;
    int status = -1;
    if (rugp_read_exact_extent(source, offset, extent, &raw, err) < 0) goto done;
    char digest[65];
    rugp_img_sha(raw.data, raw.len, digest);
    rugp_py_upper_utf8(&upper, expected, strlen(expected));
    if (upper.len != 64 || memcmp(upper.data, digest, 64) != 0) {
        rugp_fail(err, RUGP_E_VALUE, "source record SHA-256 mismatch");
        goto done;
    }
    if (rugp_crmt_parse((const uint8_t *)raw.data, raw.len, &levels, &count, &trailer, err) < 0) goto done;
    results = (rugp_crmti_result *)rugp_xcalloc(count, sizeof *results);
    for (; decoded < count; decoded++)
        if (rugp_crmti_decode_level(&levels[decoded], &results[decoded], err) < 0) goto done;
    pngs = (rugp_sb *)rugp_xcalloc(count, sizeof *pngs);
    names = (char **)rugp_xcalloc(count, sizeof *names);
    rugp_json *rows = rugp_json_new_array();
    for (size_t i = 0; i < count; i++) {
        const rugp_crmti_level *lv = &levels[i];
        if (rugp_png_rgba_bytes((uint32_t)lv->width, (uint32_t)lv->height, results[i].rgba, results[i].rgba_len,
                                &pngs[i], err) < 0) {
            rugp_json_free(rows);
            goto done;
        }
        names[i] = rugp_strprintf("L%02lld-%lldx%lld.png", (long long)lv->index, (long long)lv->width,
                                  (long long)lv->height);
        char png_sha[65], rgba_sha[65];
        rugp_img_sha(pngs[i].data, pngs[i].len, png_sha);
        rugp_img_sha(results[i].rgba, results[i].rgba_len, rgba_sha);
        rugp_json *row = rugp_json_new_object();
        rugp_json_obj_set(row, "level", rugp_json_new_int(lv->index));
        rugp_json_obj_set(row, "width", rugp_json_new_int(lv->width));
        rugp_json_obj_set(row, "height", rugp_json_new_int(lv->height));
        rugp_json_obj_set(row, "file", rugp_json_new_str(names[i]));
        rugp_json_obj_set(row, "png_sha256", rugp_json_new_str(png_sha));
        rugp_json_obj_set(row, "rgba_sha256", rugp_json_new_str(rgba_sha));
        rugp_json_arr_push(rows, row);
    }
    report = rugp_json_new_object();
    rugp_json_obj_set(report, "schema", rugp_json_new_str("rugp-crmt-inline-layer-export/1"));
    rugp_json_obj_set(report, "source_file", rugp_json_new_str(rugp_path_name(source)));
    rugp_json_obj_set(report, "offset", rugp_json_new_pyint(offset));
    rugp_json_obj_set(report, "extent", rugp_json_new_pyint(extent));
    rugp_json_obj_set(report, "record_sha256", rugp_json_new_str(digest));
    rugp_json_obj_set(report, "levels", rows);
    rugp_json_obj_set(report, "trailer_bytes", rugp_json_new_int((int64_t)(raw.len - trailer)));
    rugp_json_obj_set(report, "input_modified", rugp_json_new_bool(0));
    rugp_json_obj_set(report, "external_image_fetched", rugp_json_new_bool(0));
    rugp_json_obj_set(report, "boundary",
                      rugp_json_new_str("All inline layers only. Layer index is not an animation frame or a "
                                        "cross-language size match."));
    /* Decode and validate before creating anything; partial output is kept on I/O failure. */
    if (rugp_mkdir_new_py(output, err) < 0) goto done;
    for (size_t i = 0; i < count; i++) {
        char *path = rugp_ecl_child(output, names[i]);
        int written = rugp_write_new_py(path, pngs[i].data, pngs[i].len, err);
        free(path);
        if (written < 0) goto done;
    }
    char *manifest = rugp_ecl_child(output, "manifest.json");
    int written = rugp_ecl_write_manifest(manifest, report, err);
    free(manifest);
    if (written < 0) goto done;
    *out = report;
    report = NULL;
    status = 0;
done:
    rugp_json_free(report);
    for (size_t i = 0; results && i < decoded; i++) rugp_crmti_result_free(&results[i]);
    for (size_t i = 0; pngs && i < count; i++) rugp_sb_free(&pngs[i]);
    for (size_t i = 0; names && i < count; i++) free(names[i]);
    free(results);
    free(pngs);
    free(names);
    free(levels);
    rugp_sb_free(&raw);
    rugp_sb_free(&upper);
    return status;
}

int rugp_cmd_export_crmt_layers(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_STORE, "--source", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--offset", NULL, 1, "<lambda>", rugp_args_check_int0, NULL},
        {RUGP_ARG_STORE, "--extent", NULL, 1, "<lambda>", rugp_args_check_int0, NULL},
        {RUGP_ARG_STORE, "--sha256", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--output-dir", NULL, 1, NULL, NULL, NULL},
    };
    rugp_argparser parser = {RUGP_ECL_PROG,
                             "Export every inline CRmti layer from a hash-locked CRmt; never follow guessed references.",
                             specs, sizeof specs / sizeof specs[0], NULL};
    int status = 0;
    if (rugp_args_parse(&parser, argc - 1, argv + 1, &status)) {
        rugp_args_free(&parser);
        return status;
    }
    char *source = rugp_path_display(parser.values[0].value);
    char *output = rugp_path_display(parser.values[4].value);
    rugp_pyint offset = RUGP_PYINT_INIT, extent = RUGP_PYINT_INIT;
    rugp_pyint_parse(parser.values[1].value, strlen(parser.values[1].value), 0, &offset);
    rugp_pyint_parse(parser.values[2].value, strlen(parser.values[2].value), 0, &extent);
    rugp_err err = RUGP_ERR_INIT;
    rugp_json *report = NULL;
    int exit_code;
    if (rugp_ecl_export(source, &offset, &extent, parser.values[3].value, output, &report, &err) < 0) {
        /* except (ValueError, OSError) */
        if (rugp_err_is_value_error(err.kind) || err.kind == RUGP_E_OS)
            exit_code = rugp_img_print_fail(RUGP_ECL_PROG, &err);
        else
            exit_code = rugp_uncaught(RUGP_ECL_PROG, &err);
    } else if (rugp_img_print_json(report, 0, &err) < 0) {
        exit_code = rugp_uncaught(RUGP_ECL_PROG, &err);
    } else {
        exit_code = 0;
    }
    rugp_json_free(report);
    rugp_err_clear(&err);
    rugp_pyint_free(&offset);
    rugp_pyint_free(&extent);
    free(source);
    free(output);
    rugp_args_free(&parser);
    return exit_code;
}
