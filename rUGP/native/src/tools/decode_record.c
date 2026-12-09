/* decode-record: port of the command line of rUGP/tools/images/decode_record.py.
 * Reads one exact image extent, decodes it with the chosen codec (cr6ti,
 * crip007, crip008 or crmt top level) and publishes a review PNG plus a JSON
 * report through create-only hard links (write_new_outputs).
 *
 * The rugp_img_* helpers below are shared with decode-crmti and
 * export-crmt-layers (included after this file in the unity build).
 */
#include "../../include/rugp/args.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/io.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/sha256.h"
#include "../../include/rugp/utf.h"
#include "../images/cr6ti_decode.h"
#include "../images/crip007_decode.h"
#include "../images/crip008_decode.h"
#include "../images/crmti_decode.h"
#include "../images/png_write.h"

#define RUGP_DREC_PROG "decode_record.py"

#ifdef _WIN32
#define RUGP_IMG_CRLF 1
#else
#define RUGP_IMG_CRLF 0
#endif

/* ---------- helpers shared by the image tools ---------- */

/* print(json.dumps(value, ensure_ascii=False[, sort_keys=True])); fails with
 * Python's UnicodeEncodeError text when the text holds a lone surrogate. */
static int rugp_img_print_json(const rugp_json *value, int sort_keys, rugp_err *err) {
    rugp_sb text;
    rugp_sb_init(&text);
    rugp_json_dump_opts opts = {0, sort_keys, -1};
    rugp_json_dump(&text, value, &opts);
    int ok = rugp_py_utf8_encodable(text.data, text.len, RUGP_IMG_CRLF, err) == 0;
    if (ok) {
        rugp_sb_putc(&text, '\n');
        rugp_io_write(RUGP_STDOUT, text.data, text.len);
    }
    rugp_sb_free(&text);
    return ok ? 0 : -1;
}

/* except ...: print(json.dumps({"status": "FAIL", "error": str(error)}, ensure_ascii=False)); return 1.
 * When that print itself fails the tool ends like an uncaught exception. */
static int rugp_img_print_fail(const char *prog, const rugp_err *err) {
    rugp_json *fail = rugp_json_new_object();
    rugp_json_obj_set(fail, "status", rugp_json_new_str("FAIL"));
    rugp_json_obj_set(fail, "error", rugp_json_new_strn(err->msg ? err->msg : "", err->len));
    rugp_err encode = RUGP_ERR_INIT;
    int status = rugp_img_print_json(fail, 0, &encode) == 0 ? 1 : rugp_uncaught(prog, &encode);
    rugp_err_clear(&encode);
    rugp_json_free(fail);
    return status;
}

/* args.output.with_suffix(args.output.suffix + ".json"): the name plus ".json";
 * an empty name is Python's uncaught ValueError. */
static int rugp_img_default_report(const char *output, char **report, rugp_err *err) {
    if (!rugp_path_name(output)[0]) {
        rugp_sb repr;
        rugp_sb_init(&repr);
#ifdef _WIN32
        char *posix = rugp_xstrdup(output);
        for (char *c = posix; *c; c++)
            if (*c == '\\') *c = '/';
        rugp_sb_puts(&repr, "WindowsPath(");
        rugp_py_repr_str(&repr, posix, strlen(posix));
        free(posix);
#else
        rugp_sb_puts(&repr, "PosixPath(");
        rugp_py_repr_str(&repr, output, strlen(output));
#endif
        rugp_sb_puts(&repr, ") has an empty name");
        return rugp_fail_sb(err, RUGP_E_VALUE, &repr);
    }
    *report = rugp_strprintf("%s.json", output);
    return 0;
}

static char *rugp_img_parent(const char *path) {
    char *head, *tail;
    rugp_path_split(path, &head, &tail);
    free(tail);
    if (!head[0]) {
        free(head);
        return rugp_xstrdup(".");
    }
    return head;
}

/* os.path.samefile(a, b) */
static int rugp_img_samefile(const char *a, const char *b, rugp_err *err) {
    rugp_stat_info sa, sb;
    if (rugp_stat_py(a, &sa, err) < 0 || rugp_stat_py(b, &sb, err) < 0) return -1;
    return sa.ino == sb.ino && sa.dev == sb.dev;
}

/* write_new_outputs(source, output, png, report_path, report) */
static int rugp_img_write_new_outputs(const char *source, const char *output, const rugp_sb *png,
                                      const char *report_path, const rugp_json *report, rugp_err *err) {
    char *source_id = NULL, *output_id = NULL, *report_id = NULL;
    const char *paths[2] = {output, report_path};
    rugp_sb text;
    rugp_sb_init(&text);
    int published = 0, result = -1;
    if (rugp_resolve_py(source, 1, &source_id, err) < 0 || rugp_resolve_py(output, 0, &output_id, err) < 0 ||
        rugp_resolve_py(report_path, 0, &report_id, err) < 0)
        goto done;
    if (rugp_path_equal(output_id, report_id)) {
        rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "PNG and report must resolve to different files");
        goto done;
    }
    int aliases = rugp_path_equal(source_id, output_id) || rugp_path_equal(source_id, report_id);
    for (int i = 0; i < 2 && !aliases; i++) {
        int exists = rugp_exists_py(paths[i], err);
        if (exists < 0) goto done;
        if (exists) {
            int same = rugp_img_samefile(paths[i], source, err);
            if (same < 0) goto done;
            aliases = same;
        }
    }
    if (aliases) {
        rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "outputs must not alias the RIO/source input");
        goto done;
    }
    for (int i = 0; i < 2; i++) {
        int exists = rugp_exists_py(paths[i], err);
        if (exists < 0) goto done;
        if (exists) {
            rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "refusing to overwrite existing image evidence");
            goto done;
        }
    }
    rugp_json_dump_opts opts = {0, 1, 2};
    rugp_json_dump(&text, report, &opts);
    rugp_sb_putc(&text, '\n');
    if (rugp_py_utf8_encodable(text.data, text.len, 0, err) < 0) goto done;
    for (int i = 0; i < 2; i++) {
        char *parent = rugp_img_parent(paths[i]);
        int status = rugp_mkdir_parents_py(parent, err);
        free(parent);
        if (status == 0) {
            const rugp_sb *payload = i == 0 ? png : &text;
            status = rugp_link_new_py(paths[i], payload->data, payload->len, err);
            if (status == -2) status = rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "refusing to overwrite existing file: %s", paths[i]);
        }
        if (status < 0) {
            while (published > 0) rugp_unlink_quiet(paths[--published]);
            goto done;
        }
        published++;
    }
    result = 0;
done:
    free(source_id);
    free(output_id);
    free(report_id);
    rugp_sb_free(&text);
    return result;
}

static void rugp_img_sha(const void *data, size_t len, char out[65]) {
    rugp_sha256_hex_upper(data, len, out);
}

/* ---------- decode_record(record, codec) ---------- */

static rugp_json *rugp_drec_cr6ti_header(const rugp_cr6ti_header *h) {
    rugp_json *o = rugp_json_new_object();
    rugp_json_obj_set(o, "width", rugp_json_new_int(h->width));
    rugp_json_obj_set(o, "height", rugp_json_new_int(h->height));
    rugp_json_obj_set(o, "x_offset", rugp_json_new_int(h->x_offset));
    rugp_json_obj_set(o, "y_offset", rugp_json_new_int(h->y_offset));
    rugp_json_obj_set(o, "draw_width", rugp_json_new_int(h->draw_width));
    rugp_json_obj_set(o, "draw_height", rugp_json_new_int(h->draw_height));
    rugp_json_obj_set(o, "kind", rugp_json_new_int(h->kind));
    rugp_json_obj_set(o, "depth", rugp_json_new_int(h->depth));
    rugp_json_obj_set(o, "flags", rugp_json_new_int(h->flags));
    rugp_json_obj_set(o, "payload_length", rugp_json_new_int(h->payload_length));
    rugp_json_obj_set(o, "header_size", rugp_json_new_int(h->header_size));
    rugp_json_obj_set(o, "trailer_size", rugp_json_new_int(h->trailer_size));
    return o;
}

static rugp_json *rugp_drec_crip007_header(const rugp_crip007_header *h) {
    rugp_json *o = rugp_json_new_object();
    rugp_json_obj_set(o, "width", rugp_json_new_int(h->width));
    rugp_json_obj_set(o, "height", rugp_json_new_int(h->height));
    rugp_json_obj_set(o, "draw_width", rugp_json_new_int(h->draw_width));
    rugp_json_obj_set(o, "draw_height", rugp_json_new_int(h->draw_height));
    rugp_json_obj_set(o, "kind", rugp_json_new_int(h->kind));
    rugp_json_obj_set(o, "q", rugp_json_new_int(h->q));
    rugp_json_obj_set(o, "pred_flag", rugp_json_new_int(h->pred_flag));
    rugp_json_obj_set(o, "b_bits", rugp_json_new_int(h->b_bits));
    rugp_json_obj_set(o, "g_bits", rugp_json_new_int(h->g_bits));
    rugp_json_obj_set(o, "r_bits", rugp_json_new_int(h->r_bits));
    rugp_json_obj_set(o, "payload_length", rugp_json_new_int(h->payload_length));
    return o;
}

/* Decodes record with codec; sets width/height, a malloc'ed RGBA buffer and the header dict. */
static int rugp_drec_decode(const uint8_t *record, size_t len, const char *codec, int64_t *width, int64_t *height,
                            uint8_t **rgba, size_t *rgba_len, rugp_json **header, rugp_err *err) {
    *rgba = NULL;
    *header = NULL;
    if (strcmp(codec, "cr6ti") == 0) {
        rugp_cr6ti_result result;
        if (rugp_cr6ti_decode_standard_record(record, len, &result, err) < 0) return -1;
        *width = result.header.width;
        *height = result.header.height;
        *rgba = result.rgba;
        *rgba_len = result.rgba_len;
        *header = rugp_drec_cr6ti_header(&result.header);
        return 0;
    }
    if (strcmp(codec, "crip007") == 0) {
        rugp_crip007_header h;
        if (rugp_crip007_decode_record_rgba(record, len, &h, rgba, rgba_len, err) < 0) return -1;
        *width = h.width;
        *height = h.height;
        *header = rugp_drec_crip007_header(&h);
        return 0;
    }
    if (strcmp(codec, "crip008") == 0) {
        rugp_crip008_header h;
        if (rugp_crip008_parse_header(record, len, &h, err) < 0) return -1;
        int64_t declared = h.payload_start + h.payload_length;
        if (declared != (int64_t)len)
            return rugp_fail(err, RUGP_E_IMAGE_EXTRACT,
                             "CRip008 extent must equal the declared record length: %llu != %lld",
                             (unsigned long long)len, (long long)declared);
        if (h.kind != 2 && h.kind != 3)
            return rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "unsupported CRip008 kind: %lld", (long long)h.kind);
        if (rugp_crip008_decode_rgba(record + h.payload_start, (size_t)h.payload_length, &h, rgba, rgba_len, err) < 0)
            return -1;
        *width = h.width;
        *height = h.height;
        *header = rugp_crip008_header_json(&h);
        return 0;
    }
    /* crmt: decode every inline level, keep the top one. */
    rugp_crmti_level *levels = NULL;
    size_t count = 0, trailer = 0;
    if (rugp_crmt_parse(record, len, &levels, &count, &trailer, err) < 0) return -1;
    rugp_crmti_result top;
    memset(&top, 0, sizeof top);
    for (size_t i = 0; i < count; i++) {
        rugp_crmti_result level;
        if (rugp_crmti_decode_level(&levels[i], &level, err) < 0) {
            rugp_crmti_result_free(&top);
            free(levels);
            return -1;
        }
        if (i == 0) top = level;
        else rugp_crmti_result_free(&level);
    }
    char meta[16];
    snprintf(meta, sizeof meta, "0x%08X", (unsigned)levels[0].meta);
    rugp_json *o = rugp_json_new_object();
    rugp_json_obj_set(o, "level_count", rugp_json_new_int((int64_t)count));
    rugp_json_obj_set(o, "top_meta_hex", rugp_json_new_str(meta));
    rugp_json_obj_set(o, "top_active_row_count", rugp_json_new_int(levels[0].active_row_count));
    rugp_json_obj_set(o, "trailer_bytes", rugp_json_new_int((int64_t)(len - trailer)));
    *width = levels[0].width;
    *height = levels[0].height;
    *rgba = top.rgba;
    *rgba_len = top.rgba_len;
    *header = o;
    free(levels);
    return 0;
}

/* build_outputs(source, offset, extent, codec, output_name) */
static int rugp_drec_build(const char *source, const rugp_pyint *offset, const rugp_pyint *extent, const char *codec,
                           const char *output_name, rugp_sb *png, rugp_json **report, rugp_err *err) {
    rugp_sb record;
    rugp_sb_init(&record);
    uint8_t *rgba = NULL;
    size_t rgba_len = 0;
    int64_t width = 0, height = 0;
    rugp_json *header = NULL;
    int result = -1;
    if (rugp_read_exact_extent(source, offset, extent, &record, err) < 0) goto done;
    if (rugp_drec_decode((const uint8_t *)record.data, record.len, codec, &width, &height, &rgba, &rgba_len, &header,
                         err) < 0)
        goto done;
    if (rugp_png_rgba_bytes((uint32_t)width, (uint32_t)height, rgba, rgba_len, png, err) < 0) goto done;
    char record_sha[65], png_sha[65];
    rugp_img_sha(record.data, record.len, record_sha);
    rugp_img_sha(png->data, png->len, png_sha);
    rugp_json *o = rugp_json_new_object();
    rugp_json_obj_set(o, "schema", rugp_json_new_str("rugp-read-only-image-decode/1"));
    rugp_json_obj_set(o, "codec", rugp_json_new_str(codec));
    rugp_json_obj_set(o, "source_file", rugp_json_new_str(rugp_path_name(source)));
    rugp_json_obj_set(o, "offset", rugp_json_new_pyint(offset));
    rugp_json_obj_set(o, "extent", rugp_json_new_pyint(extent));
    rugp_json_obj_set(o, "record_sha256", rugp_json_new_str(record_sha));
    rugp_json_obj_set(o, "header", header);
    header = NULL;
    rugp_json_obj_set(o, "output_file", rugp_json_new_str(output_name));
    rugp_json_obj_set(o, "png_bytes", rugp_json_new_int((int64_t)png->len));
    rugp_json_obj_set(o, "png_sha256", rugp_json_new_str(png_sha));
    rugp_json_obj_set(o, "input_modified", rugp_json_new_bool(0));
    *report = o;
    result = 0;
done:
    rugp_json_free(header);
    free(rgba);
    rugp_sb_free(&record);
    return result;
}

static int rugp_drec_check_codec(const char *value) {
    static const char *const codecs[] = {"cr6ti", "crip007", "crip008", "crmt"};
    for (size_t i = 0; i < 4; i++)
        if (strcmp(value, codecs[i]) == 0) return 0;
    return RUGP_ARG_BAD_CHOICE;
}

int rugp_cmd_decode_record(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_STORE, "--source", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--offset", NULL, 1, "_integer", rugp_args_check_int0, NULL},
        {RUGP_ARG_STORE, "--extent", NULL, 1, "_integer", rugp_args_check_int0, NULL},
        {RUGP_ARG_STORE, "--codec", "{cr6ti,crip007,crip008,crmt}", 1, "cr6ti, crip007, crip008, crmt",
         rugp_drec_check_codec, NULL},
        {RUGP_ARG_STORE, "--output", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--report", NULL, 0, NULL, NULL, NULL},
    };
    rugp_argparser parser = {RUGP_DREC_PROG, "Read one catalogued rUGP image extent and create a review PNG safely.",
                             specs, sizeof specs / sizeof specs[0], NULL};
    int status = 0;
    if (rugp_args_parse(&parser, argc - 1, argv + 1, &status)) {
        rugp_args_free(&parser);
        return status;
    }
    char *source = rugp_path_display(parser.values[0].value);
    char *output = rugp_path_display(parser.values[4].value);
    char *report_path = NULL;
    rugp_pyint offset = RUGP_PYINT_INIT, extent = RUGP_PYINT_INIT;
    rugp_pyint_parse(parser.values[1].value, strlen(parser.values[1].value), 0, &offset);
    rugp_pyint_parse(parser.values[2].value, strlen(parser.values[2].value), 0, &extent);
    rugp_err err = RUGP_ERR_INIT;
    rugp_sb png;
    rugp_sb_init(&png);
    rugp_json *report = NULL;
    int exit_code;
    if (parser.values[5].seen) {
        report_path = rugp_path_display(parser.values[5].value);
    } else if (rugp_img_default_report(output, &report_path, &err) < 0) {
        exit_code = rugp_uncaught(RUGP_DREC_PROG, &err);
        goto done;
    }
    /* try: ... except Exception */
    if (rugp_drec_build(source, &offset, &extent, parser.values[3].value, rugp_path_name(output), &png, &report,
                        &err) == 0 &&
        rugp_img_write_new_outputs(source, output, &png, report_path, report, &err) == 0 &&
        rugp_img_print_json(report, 1, &err) == 0)
        exit_code = 0;
    else
        exit_code = rugp_img_print_fail(RUGP_DREC_PROG, &err);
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
