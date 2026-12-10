/* inspect-crimp: port of rUGP/tools/images/inspect_crimp.py.
 * Reads one exact CRimp metadata extent and prints typed JSON; creates no files.
 */
#include "../../include/rugp/args.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/io.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/sha256.h"
#include "../../include/rugp/utf.h"
#include "../images/crimp.h"

#define RUGP_ICR_PROG "inspect_crimp.py"

#ifdef _WIN32
#define RUGP_ICR_CRLF 1
#else
#define RUGP_ICR_CRLF 0
#endif

/* inspect_record(data) */
static int rugp_icr_inspect(const uint8_t *data, size_t len, rugp_json **out, rugp_err *err) {
    rugp_crimp_record record;
    if (rugp_crimp_parse(data, len, &record, err) < 0) return -1;
    rugp_sb readback;
    rugp_sb_init(&readback);
    if (rugp_crimp_record_to_bytes(&record, &readback, err) < 0) {
        rugp_sb_free(&readback);
        rugp_crimp_record_free(&record);
        return -1;
    }
    char digest[65];
    rugp_sha256_hex_upper(data, len, digest);
    rugp_json *report = rugp_json_new_object();
    rugp_json_obj_set(report, "schema", rugp_json_new_str("rugp-crimp-typed-properties/1"));
    rugp_json_obj_set(report, "record_bytes", rugp_json_new_int((int64_t)len));
    rugp_json_obj_set(report, "record_sha256", rugp_json_new_str(digest));
    rugp_json_obj_set(report, "property_count", rugp_json_new_int((int64_t)record.count));
    rugp_json_obj_set(report, "lossless_readback",
                      rugp_json_new_bool(readback.len == len && memcmp(readback.data, data, len) == 0));
    rugp_sb hex;
    rugp_sb_init(&hex);
    rugp_hex_spaced(&hex, record.post_map, 5);
    rugp_json_obj_set(report, "post_map_bytes_hex", rugp_json_new_str(hex.data));
    rugp_json_obj_set(report, "post_map_cache_identity_resolved", rugp_json_new_bool(0));
    rugp_json *properties = rugp_json_new_array();
    for (size_t i = 0; i < record.count; i++) {
        const rugp_crimp_property *prop = &record.properties[i];
        rugp_sb value_bytes;
        rugp_sb_init(&value_bytes);
        rugp_crimp_value_to_bytes(&prop->value, &value_bytes, err);
        hex.len = 0;
        rugp_hex_spaced(&hex, (const uint8_t *)value_bytes.data, value_bytes.len);
        rugp_json *item = rugp_json_new_object();
        rugp_json_obj_set(item, "name", rugp_json_new_strn(prop->name, prop->name_len));
        rugp_json_obj_set(item, "name_offset", rugp_json_new_int((int64_t)prop->name_offset));
        rugp_json_obj_set(item, "value_offset", rugp_json_new_int((int64_t)prop->value_offset));
        rugp_json_obj_set(item, "end_offset", rugp_json_new_int((int64_t)prop->end_offset));
        rugp_json_obj_set(item, "value_hex", rugp_json_new_str(hex.data ? hex.data : ""));
        rugp_json_obj_set(item, "value_kind", rugp_json_new_str(prop->value.is_struct ? "inline_struct" : "tagged_integer"));
        rugp_json_obj_set(item, "decoded_value", rugp_crimp_value_as_dict(&prop->value));
        rugp_json_arr_push(properties, item);
        rugp_sb_free(&value_bytes);
    }
    rugp_json_obj_set(report, "properties", properties);
    rugp_sb_free(&hex);
    rugp_sb_free(&readback);
    rugp_crimp_record_free(&record);
    *out = report;
    return 0;
}

static int rugp_icr_check_int0(const char *value) {
    return rugp_args_check_int0(value);
}

int rugp_cmd_inspect_crimp(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_STORE, "--source", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--offset", NULL, 1, "<lambda>", rugp_icr_check_int0, NULL},
        {RUGP_ARG_STORE, "--extent", NULL, 1, "<lambda>", rugp_icr_check_int0, NULL},
    };
    rugp_argparser parser = {RUGP_ICR_PROG,
                             "Read one exact CRimp metadata extent and print typed JSON; create no files.", specs,
                             sizeof specs / sizeof specs[0], NULL};
    int status = 0;
    if (rugp_args_parse(&parser, argc - 1, argv + 1, &status)) {
        rugp_args_free(&parser);
        return status;
    }
    char *source = rugp_path_display(parser.values[0].value);
    rugp_pyint offset = RUGP_PYINT_INIT, extent = RUGP_PYINT_INIT;
    rugp_pyint_parse(parser.values[1].value, strlen(parser.values[1].value), 0, &offset);
    rugp_pyint_parse(parser.values[2].value, strlen(parser.values[2].value), 0, &extent);
    rugp_err err = RUGP_ERR_INIT;
    rugp_sb data, text;
    rugp_sb_init(&data);
    rugp_sb_init(&text);
    rugp_json *report = NULL;
    int ok = rugp_read_exact_extent(source, &offset, &extent, &data, &err) == 0 &&
             rugp_icr_inspect((const uint8_t *)data.data, data.len, &report, &err) == 0;
    int exit_code = 0;
    if (ok) {
        rugp_json_obj_set(report, "source_file", rugp_json_new_str(rugp_path_name(source)));
        rugp_json_obj_set(report, "offset", rugp_json_new_pyint(&offset));
        rugp_json_obj_set(report, "extent", rugp_json_new_pyint(&extent));
        rugp_json_obj_set(report, "files_written", rugp_json_new_int(0));
        rugp_json_obj_set(report, "is_raster_image", rugp_json_new_bool(0));
        rugp_json_dump_opts opts = {0, 1, -1};
        rugp_json_dump(&text, report, &opts);
        rugp_json_free(report);
        ok = rugp_py_utf8_encodable(text.data, text.len, RUGP_ICR_CRLF, &err) == 0;
        if (ok) {
            rugp_sb_putc(&text, '\n');
            rugp_io_write(RUGP_STDOUT, text.data, text.len);
        }
    }
    if (!ok) {
        /* except (ValueError, OSError, ImageExtractError) */
        if (rugp_err_is_value_error(err.kind) || err.kind == RUGP_E_OS || err.kind == RUGP_E_IMAGE_EXTRACT) {
            rugp_json *fail = rugp_json_new_object();
            rugp_json_obj_set(fail, "status", rugp_json_new_str("FAIL"));
            rugp_json_obj_set(fail, "error", rugp_json_new_strn(err.msg ? err.msg : "", err.len));
            text.len = 0;
            rugp_json_dump_opts opts = {0, 0, -1};
            rugp_json_dump(&text, fail, &opts);
            rugp_json_free(fail);
            rugp_err encode = RUGP_ERR_INIT;
            if (rugp_py_utf8_encodable(text.data, text.len, RUGP_ICR_CRLF, &encode) < 0) {
                exit_code = rugp_uncaught(RUGP_ICR_PROG, &encode);
            } else {
                rugp_sb_putc(&text, '\n');
                rugp_io_write(RUGP_STDOUT, text.data, text.len);
                exit_code = 1;
            }
            rugp_err_clear(&encode);
        } else {
            exit_code = rugp_uncaught(RUGP_ICR_PROG, &err);
        }
    }
    rugp_err_clear(&err);
    rugp_sb_free(&data);
    rugp_sb_free(&text);
    rugp_pyint_free(&offset);
    rugp_pyint_free(&extent);
    free(source);
    rugp_args_free(&parser);
    return exit_code;
}
