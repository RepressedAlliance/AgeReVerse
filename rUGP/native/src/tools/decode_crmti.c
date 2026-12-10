/* decode-crmti: port of rUGP/tools/images/decode_crmti.py.
 * Decodes one standalone schema-1 CRmti extent at its full serialized size and
 * publishes a review PNG plus a JSON report with decode-record's create-only
 * write_new_outputs (rugp_img_* helpers in decode_record.c).
 */
#define RUGP_DCRMTI_PROG "decode_crmti.py"

/* build_outputs(source, offset, extent, output_name) */
static int rugp_dcrmti_build(const char *source, const rugp_pyint *offset, const rugp_pyint *extent,
                             const char *output_name, rugp_sb *png, rugp_json **report, rugp_err *err) {
    rugp_sb record;
    rugp_sb_init(&record);
    rugp_crmti_result result;
    memset(&result, 0, sizeof result);
    rugp_crmti_level level;
    int status = -1;
    if (rugp_read_exact_extent(source, offset, extent, &record, err) < 0 ||
        rugp_crmti_standalone_level((const uint8_t *)record.data, record.len, &level, err) < 0 ||
        rugp_crmti_decode_level(&level, &result, err) < 0 ||
        rugp_png_rgba_bytes((uint32_t)level.width, (uint32_t)level.height, result.rgba, result.rgba_len, png, err) < 0)
        goto done;
    char record_sha[65], rgba_sha[65], png_sha[65], meta[16], compact[5];
    rugp_img_sha(record.data, record.len, record_sha);
    rugp_img_sha(result.rgba, result.rgba_len, rgba_sha);
    rugp_img_sha(png->data, png->len, png_sha);
    snprintf(meta, sizeof meta, "0x%08X", (unsigned)level.meta);
    snprintf(compact, sizeof compact, "%02x%02x", (unsigned char)record.data[0], (unsigned char)record.data[1]);
    rugp_json *o = rugp_json_new_object();
    rugp_json_obj_set(o, "schema", rugp_json_new_str("rugp-read-only-standalone-crmti-decode/1"));
    rugp_json_obj_set(o, "codec", rugp_json_new_str("standalone_crmti"));
    rugp_json_obj_set(o, "source_file", rugp_json_new_str(rugp_path_name(source)));
    rugp_json_obj_set(o, "offset", rugp_json_new_pyint(offset));
    rugp_json_obj_set(o, "extent", rugp_json_new_pyint(extent));
    rugp_json_obj_set(o, "record_sha256", rugp_json_new_str(record_sha));
    rugp_json_obj_set(o, "compact_header_hex", rugp_json_new_str(compact));
    rugp_json_obj_set(o, "width", rugp_json_new_int(level.width));
    rugp_json_obj_set(o, "height", rugp_json_new_int(level.height));
    rugp_json_obj_set(o, "meta_hex", rugp_json_new_str(meta));
    rugp_json_obj_set(o, "blob_length", rugp_json_new_int(level.blob_length));
    rugp_json_obj_set(o, "decoded_size_hint", rugp_json_new_int(level.decoded_size_hint));
    rugp_json_obj_set(o, "active_row_count", rugp_json_new_int(level.active_row_count));
    rugp_json_obj_set(o, "rgba_sha256", rugp_json_new_str(rgba_sha));
    rugp_json_obj_set(o, "decode_stats", rugp_crmti_stats_json(&result.stats));
    rugp_json_obj_set(o, "output_file", rugp_json_new_str(output_name));
    rugp_json_obj_set(o, "png_bytes", rugp_json_new_int((int64_t)png->len));
    rugp_json_obj_set(o, "png_sha256", rugp_json_new_str(png_sha));
    rugp_json_obj_set(o, "input_modified", rugp_json_new_bool(0));
    rugp_json_obj_set(o, "standalone_not_inline_child", rugp_json_new_bool(1));
    rugp_json_obj_set(o, "runtime_acceptance", rugp_json_new_bool(0));
    rugp_json_obj_set(o, "language_pair_inferred", rugp_json_new_bool(0));
    *report = o;
    status = 0;
done:
    rugp_crmti_result_free(&result);
    rugp_sb_free(&record);
    return status;
}

int rugp_cmd_decode_crmti(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_STORE, "--source", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--offset", NULL, 1, "<lambda>", rugp_args_check_int0, NULL},
        {RUGP_ARG_STORE, "--extent", NULL, 1, "<lambda>", rugp_args_check_int0, NULL},
        {RUGP_ARG_STORE, "--output", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--report", NULL, 0, NULL, NULL, NULL},
    };
    rugp_argparser parser = {RUGP_DCRMTI_PROG,
                             "Decode one reference-confirmed standalone CRmti extent to create-only review files.", specs,
                             sizeof specs / sizeof specs[0], NULL};
    int status = 0;
    if (rugp_args_parse(&parser, argc - 1, argv + 1, &status)) {
        rugp_args_free(&parser);
        return status;
    }
    char *source = rugp_path_display(parser.values[0].value);
    char *output = rugp_path_display(parser.values[3].value);
    char *report_path = NULL;
    rugp_pyint offset = RUGP_PYINT_INIT, extent = RUGP_PYINT_INIT;
    rugp_pyint_parse(parser.values[1].value, strlen(parser.values[1].value), 0, &offset);
    rugp_pyint_parse(parser.values[2].value, strlen(parser.values[2].value), 0, &extent);
    rugp_err err = RUGP_ERR_INIT;
    rugp_sb png;
    rugp_sb_init(&png);
    rugp_json *report = NULL;
    int exit_code;
    if (parser.values[4].seen) {
        report_path = rugp_path_display(parser.values[4].value);
    } else if (rugp_img_default_report(output, &report_path, &err) < 0) {
        exit_code = rugp_uncaught(RUGP_DCRMTI_PROG, &err);
        goto done;
    }
    if (rugp_dcrmti_build(source, &offset, &extent, rugp_path_name(output), &png, &report, &err) == 0 &&
        rugp_img_write_new_outputs(source, output, &png, report_path, report, &err) == 0 &&
        rugp_img_print_json(report, 1, &err) == 0)
        exit_code = 0;
    else if (rugp_err_is_value_error(err.kind) || err.kind == RUGP_E_OS || err.kind == RUGP_E_RUNTIME ||
             err.kind == RUGP_E_IMAGE_EXTRACT) /* except (ValueError, OSError, RuntimeError) */
        exit_code = rugp_img_print_fail(RUGP_DCRMTI_PROG, &err);
    else
        exit_code = rugp_uncaught(RUGP_DCRMTI_PROG, &err);
done:
    rugp_json_free(report);
    rugp_err_clear(&err);
    rugp_sb_free(&png);
    rugp_pyint_free(&offset);
    rugp_pyint_free(&extent);
    free(source);
    free(output);
    free(report_path);
    rugp_args_free(&parser);
    return exit_code;
}
