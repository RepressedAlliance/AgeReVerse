/* verify-route-closure: port of rUGP/tools/images/verify_route_closure.py.
 * Verifies the 1,490-image Photon locale-route closure without game assets.
 * Every failure inside the Python `try` (including OSError, JSON and
 * AttributeError cases) prints {"status": "FAIL", "error": ...} and exits 1.
 */
#include "../../include/rugp/args.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/io.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/sha256.h"
#include "../../include/rugp/utf.h"

#define RUGP_VRC_PROG "verify_route_closure.py"
#define RUGP_VRC_TRANSLATION "translation_peer_native_range"
#define RUGP_VRC_SHARED "proven_shared_native_range"

#ifdef _WIN32
#define RUGP_VRC_CRLF 1
#else
#define RUGP_VRC_CRLF 0
#endif

typedef struct rugp_vrc_strings {
    char **items;
    size_t *lens;
    size_t count;
} rugp_vrc_strings;

static long rugp_vrc_find(const rugp_vrc_strings *set, const char *text, size_t len) {
    for (size_t i = 0; i < set->count; i++)
        if (set->lens[i] == len && memcmp(set->items[i], text, len) == 0) return (long)i;
    return -1;
}

static int rugp_vrc_add(rugp_vrc_strings *set, const char *text, size_t len) {
    if (rugp_vrc_find(set, text, len) >= 0) return 0;
    set->items = (char **)rugp_xrealloc(set->items, (set->count + 1) * sizeof(char *));
    set->lens = (size_t *)rugp_xrealloc(set->lens, (set->count + 1) * sizeof(size_t));
    char *copy = (char *)rugp_xmalloc(len + 1);
    memcpy(copy, text, len);
    copy[len] = '\0';
    set->items[set->count] = copy;
    set->lens[set->count++] = len;
    return 1;
}

static void rugp_vrc_free(rugp_vrc_strings *set) {
    for (size_t i = 0; i < set->count; i++) free(set->items[i]);
    free(set->items);
    free(set->lens);
    memset(set, 0, sizeof *set);
}

/* _sha: str matching [0-9A-Fa-f]{64} exactly. */
static int rugp_vrc_sha(const rugp_json *value) {
    if (!value || value->type != RUGP_JSON_STRING || value->u.string.len != 64) return 0;
    for (size_t i = 0; i < 64; i++) {
        char c = value->u.string.data[i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return 1;
}

static int rugp_vrc_fail_repr(rugp_err *err, const char *prefix, const rugp_json *value) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_puts(&sb, prefix);
    rugp_py_repr(&sb, value);
    return rugp_fail_sb(err, RUGP_E_ROUTE, &sb);
}

static int rugp_vrc_fail_text(rugp_err *err, const char *prefix, const char *text, size_t len) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_puts(&sb, prefix);
    rugp_sb_put(&sb, text, len);
    return rugp_fail_sb(err, RUGP_E_ROUTE, &sb);
}

/* _asset_id: the first three ':'-separated parts, all non-empty. */
static int rugp_vrc_asset_id(const rugp_json *value, rugp_sb *out, rugp_err *err) {
    if (!value || value->type != RUGP_JSON_STRING) return rugp_vrc_fail_repr(err, "invalid asset identity: ", value);
    const char *text = value->u.string.data;
    size_t len = value->u.string.len, parts = 0, part_start = 0, cut = len;
    int empty = 0;
    for (size_t i = 0; i <= len && parts < 3; i++) {
        if (i == len || text[i] == ':') {
            if (i == part_start) empty = 1;
            parts++;
            if (parts == 3) cut = i;
            part_start = i + 1;
        }
    }
    if (parts < 3 || empty) return rugp_vrc_fail_repr(err, "invalid asset identity: ", value);
    out->len = 0;
    rugp_sb_put(out, text, cut);
    return 0;
}

static int rugp_vrc_is_int(const rugp_json *value) {
    return value && (value->type == RUGP_JSON_INT || value->type == RUGP_JSON_BOOL);
}

/* Python `value > 0` for an int or bool JSON value. */
static int rugp_vrc_positive(const rugp_json *value) {
    rugp_pyint number = RUGP_PYINT_INIT;
    rugp_err ignored = RUGP_ERR_INIT;
    int positive = rugp_json_to_pyint(value, &number, &ignored) == 0 && rugp_pyint_cmp_i64(&number, 0) > 0;
    rugp_pyint_free(&number);
    rugp_err_clear(&ignored);
    return positive;
}

static int rugp_vrc_translation_proven(const rugp_json *authority) {
    const rugp_json *count = rugp_json_get(authority, "evidence_count");
    const rugp_json *hashes = rugp_json_get(authority, "evidence_sha256");
    int slot_map = rugp_vrc_sha(rugp_json_get(authority, "slot_map_sha256")) && count &&
                   count->type == RUGP_JSON_INT && rugp_vrc_positive(count) && hashes &&
                   hashes->type == RUGP_JSON_ARRAY;
    for (size_t i = 0; slot_map && i < hashes->u.array.len; i++) slot_map = rugp_vrc_sha(hashes->u.array.items[i]);
    slot_map = slot_map && rugp_json_truthy(rugp_json_get(authority, "confidence")) &&
               rugp_json_truthy(rugp_json_get(authority, "slot_form"));
    const rugp_json *peer = rugp_json_get(authority, "semantic_peer_proven");
    int handoff = peer && peer->type == RUGP_JSON_BOOL && peer->u.boolean &&
                  rugp_vrc_sha(rugp_json_get(authority, "route_handoff_v2_sha256"));
    return rugp_json_truthy(rugp_json_get(authority, "authority")) && (slot_map || handoff);
}

static int rugp_vrc_shared_proven(const rugp_json *authority) {
    const rugp_json *evidence = rugp_json_get(authority, "evidence");
    const rugp_json *shared = rugp_json_get(authority, "shared_across_locales_proven");
    return rugp_json_truthy(rugp_json_get(authority, "authority")) && shared && shared->type == RUGP_JSON_BOOL &&
           shared->u.boolean && rugp_vrc_sha(rugp_json_get(authority, "remaining42_manifest_sha256")) &&
           rugp_vrc_sha(rugp_json_get(authority, "remaining42_parent_sha256")) &&
           rugp_vrc_sha(rugp_json_get(authority, "family_shared_proof_sha256")) &&
           rugp_vrc_sha(rugp_json_get(authority, "family_transports_sha256")) && evidence &&
           evidence->type == RUGP_JSON_OBJECT && rugp_json_truthy(rugp_json_get(evidence, "parent_evidence_id")) &&
           rugp_json_truthy(rugp_json_get(evidence, "interpretation"));
}

static int rugp_vrc_no_get(const rugp_json *value, rugp_err *err) {
    return rugp_fail(err, RUGP_E_ATTRIBUTE, "'%s' object has no attribute 'get'", rugp_py_type_name(value));
}

typedef struct rugp_vrc_state {
    rugp_vrc_strings seen, targets, images;
    rugp_pyint *ordinals;
    size_t nordinals;
    rugp_sb source, target, scratch;
} rugp_vrc_state;

static void rugp_vrc_state_free(rugp_vrc_state *s) {
    rugp_vrc_free(&s->seen);
    rugp_vrc_free(&s->targets);
    rugp_vrc_free(&s->images);
    for (size_t i = 0; i < s->nordinals; i++) rugp_pyint_free(&s->ordinals[i]);
    free(s->ordinals);
    rugp_sb_free(&s->source);
    rugp_sb_free(&s->target);
    rugp_sb_free(&s->scratch);
}

static int rugp_vrc_check_row(rugp_vrc_state *s, const rugp_json *row, int64_t counts[2], int order[2],
                              int *norder, rugp_err *err) {
    if (!row || row->type != RUGP_JSON_OBJECT)
        return rugp_fail(err, RUGP_E_ROUTE, "route closure contains a non-object row");
    if (rugp_vrc_asset_id(rugp_json_get(row, "source_asset_id"), &s->source, err) < 0) return -1;
    if (rugp_vrc_asset_id(rugp_json_get(row, "target_asset_id"), &s->target, err) < 0) return -1;
    const char *source = s->source.data;
    size_t source_len = s->source.len;
    if (rugp_vrc_find(&s->seen, source, source_len) >= 0)
        return rugp_vrc_fail_text(err, "duplicate route source: ", source, source_len);
    rugp_vrc_add(&s->seen, source, source_len);
    rugp_vrc_add(&s->targets, s->target.data, s->target.len);
    const rugp_json *ordinal = rugp_json_get(row, "ordinal");
    rugp_pyint number = RUGP_PYINT_INIT;
    int valid = rugp_vrc_is_int(ordinal) && rugp_json_to_pyint(ordinal, &number, err) == 0 &&
                rugp_pyint_cmp_i64(&number, 1) >= 0;
    for (size_t i = 0; valid && i < s->nordinals; i++) valid = rugp_pyint_cmp(&s->ordinals[i], &number) != 0;
    if (!valid) {
        rugp_pyint_free(&number);
        return rugp_vrc_fail_repr(err, "invalid route ordinal: ", ordinal);
    }
    s->ordinals = (rugp_pyint *)rugp_xrealloc(s->ordinals, (s->nordinals + 1) * sizeof(rugp_pyint));
    s->ordinals[s->nordinals++] = number;
    const rugp_json *kind = rugp_json_get(row, "route_kind");
    const rugp_json *authority = rugp_json_get(row, "route_authority");
    if (!authority || authority->type != RUGP_JSON_OBJECT)
        return rugp_vrc_fail_text(err, "missing route authority: ", source, source_len);
    int same = source_len == s->target.len && memcmp(source, s->target.data, source_len) == 0;
    int which;
    if (rugp_json_is_str(kind, RUGP_VRC_TRANSLATION)) {
        if (same || !rugp_vrc_translation_proven(authority))
            return rugp_vrc_fail_text(err, "unproven translation peer: ", source, source_len);
        which = 0;
    } else if (rugp_json_is_str(kind, RUGP_VRC_SHARED)) {
        if (!same || !rugp_vrc_shared_proven(authority))
            return rugp_vrc_fail_text(err, "unproven shared endpoint: ", source, source_len);
        which = 1;
    } else {
        return rugp_vrc_fail_repr(err, "unsupported route kind: ", kind);
    }
    if (counts[which]++ == 0) order[(*norder)++] = which;
    if (!rugp_json_truthy(rugp_json_get(row, "source_codec")) || !rugp_json_truthy(rugp_json_get(row, "target_codec")))
        return rugp_vrc_fail_text(err, "missing codec identity: ", source, source_len);
    const rugp_json *size = rugp_json_get(row, "target_size");
    int geometry = size && size->type == RUGP_JSON_ARRAY && size->u.array.len == 2;
    for (size_t i = 0; geometry && i < 2; i++)
        geometry = rugp_vrc_is_int(size->u.array.items[i]) && rugp_vrc_positive(size->u.array.items[i]);
    if (!geometry) return rugp_vrc_fail_text(err, "invalid target geometry: ", source, source_len);
    if (!rugp_vrc_is_int(rugp_json_get(row, "target_kind")))
        return rugp_vrc_fail_text(err, "invalid target kind: ", source, source_len);
    if (!rugp_vrc_sha(rugp_json_get(row, "encoder_record_sha256")))
        return rugp_vrc_fail_text(err, "invalid encoder record hash: ", source, source_len);
    return 0;
}

static int rugp_vrc_string_cmp(const void *a, const void *b) {
    /* entries are {char *text, size_t len} pairs packed as rugp_sb */
    const rugp_sb *x = (const rugp_sb *)a, *y = (const rugp_sb *)b;
    size_t n = x->len < y->len ? x->len : y->len;
    int c = memcmp(x->data, y->data, n);
    if (c) return c;
    return x->len < y->len ? -1 : x->len > y->len ? 1 : 0;
}

/* verify(routes, image_manifest, expected_total=..., ...) */
static int rugp_vrc_verify(const rugp_json *routes, const rugp_json *images, int64_t expected_total,
                           int64_t expected_translation, int64_t expected_shared, rugp_json **result, rugp_err *err) {
    if (!routes || routes->type != RUGP_JSON_OBJECT) return rugp_vrc_no_get(routes, err);
    const rugp_json *rows = rugp_json_get(routes, "rows");
    if (!rugp_json_is_str(rugp_json_get(routes, "schema"), "photon-image-routes-1490/v1") || !rows ||
        rows->type != RUGP_JSON_ARRAY)
        return rugp_fail(err, RUGP_E_ROUTE, "route closure schema/rows mismatch");
    if (!rugp_json_eq_int(rugp_json_get(routes, "count"), (int64_t)rows->u.array.len) ||
        (int64_t)rows->u.array.len != expected_total)
        return rugp_fail(err, RUGP_E_ROUTE, "route closure count mismatch");
    if (!images || images->type != RUGP_JSON_OBJECT) return rugp_vrc_no_get(images, err);
    const rugp_json *entries = rugp_json_get(images, "entries");
    if (!entries || entries->type != RUGP_JSON_ARRAY ||
        !rugp_json_eq_int(rugp_json_get(images, "asset_count"), (int64_t)entries->u.array.len))
        return rugp_fail(err, RUGP_E_ROUTE, "image authority count mismatch");

    rugp_vrc_state s;
    memset(&s, 0, sizeof s);
    int64_t counts[2] = {0, 0};
    int order[2] = {0, 0}, norder = 0, failed = 0;
    for (size_t i = 0; i < rows->u.array.len && !failed; i++)
        failed = rugp_vrc_check_row(&s, rows->u.array.items[i], counts, order, &norder, err) < 0;
    if (!failed) {
        for (size_t i = 0; i < s.nordinals && !failed; i++) {
            if (rugp_pyint_cmp_i64(&s.ordinals[i], expected_total) > 0) {
                rugp_fail(err, RUGP_E_ROUTE, "route ordinals are not contiguous");
                failed = 1;
            }
        }
    }
    if (!failed && (counts[0] != expected_translation || counts[1] != expected_shared)) {
        rugp_sb census;
        rugp_sb_init(&census);
        rugp_sb_putc(&census, '{');
        for (int k = 0; k < norder; k++) {
            if (k) rugp_sb_puts(&census, ", ");
            rugp_sb_printf(&census, "'%s': %lld", order[k] == 0 ? RUGP_VRC_TRANSLATION : RUGP_VRC_SHARED,
                           (long long)counts[order[k]]);
        }
        rugp_sb_putc(&census, '}');
        rugp_fail(err, RUGP_E_ROUTE, "route kind census mismatch: %s", census.data);
        rugp_sb_free(&census);
        failed = 1;
    }
    for (size_t i = 0; i < entries->u.array.len && !failed; i++) {
        const rugp_json *entry = entries->u.array.items[i];
        if (!entry || entry->type != RUGP_JSON_OBJECT) continue;
        if (rugp_vrc_asset_id(rugp_json_get(entry, "asset_id"), &s.scratch, err) < 0) failed = 1;
        else rugp_vrc_add(&s.images, s.scratch.data, s.scratch.len);
    }
    if (!failed) {
        size_t missing = 0, extra = 0;
        for (size_t i = 0; i < s.images.count; i++)
            if (rugp_vrc_find(&s.seen, s.images.items[i], s.images.lens[i]) < 0) missing++;
        for (size_t i = 0; i < s.seen.count; i++)
            if (rugp_vrc_find(&s.images, s.seen.items[i], s.seen.lens[i]) < 0) extra++;
        if (missing || extra) {
            rugp_fail(err, RUGP_E_ROUTE, "route/image source set mismatch: missing=%llu extra=%llu",
                      (unsigned long long)missing, (unsigned long long)extra);
            failed = 1;
        }
    }
    if (failed) {
        rugp_vrc_state_free(&s);
        return -1;
    }
    /* games = Counter(source.split(":", 1)[0].upper()), sorted by key */
    rugp_sb *games = (rugp_sb *)rugp_xcalloc(s.seen.count ? s.seen.count : 1, sizeof(rugp_sb));
    int64_t *game_counts = (int64_t *)rugp_xcalloc(s.seen.count ? s.seen.count : 1, sizeof(int64_t));
    size_t ngames = 0;
    for (size_t i = 0; i < s.seen.count; i++) {
        const char *colon = (const char *)memchr(s.seen.items[i], ':', s.seen.lens[i]);
        size_t head = colon ? (size_t)(colon - s.seen.items[i]) : s.seen.lens[i];
        rugp_sb upper;
        rugp_sb_init(&upper);
        rugp_py_upper_utf8(&upper, s.seen.items[i], head);
        if (!upper.data) rugp_sb_put(&upper, "", 0);
        size_t k;
        for (k = 0; k < ngames; k++)
            if (games[k].len == upper.len && memcmp(games[k].data, upper.data, upper.len) == 0) break;
        if (k == ngames) games[ngames++] = upper;
        else rugp_sb_free(&upper);
        game_counts[k]++;
    }
    /* sort keys and counts together */
    for (size_t a = 1; a < ngames; a++) {
        for (size_t b = a; b > 0 && rugp_vrc_string_cmp(&games[b - 1], &games[b]) > 0; b--) {
            rugp_sb t = games[b - 1];
            games[b - 1] = games[b];
            games[b] = t;
            int64_t c = game_counts[b - 1];
            game_counts[b - 1] = game_counts[b];
            game_counts[b] = c;
        }
    }
    rugp_json *game_object = rugp_json_new_object();
    for (size_t k = 0; k < ngames; k++) {
        rugp_json_obj_setn(game_object, games[k].data, games[k].len, rugp_json_new_int(game_counts[k]));
        rugp_sb_free(&games[k]);
    }
    free(games);
    free(game_counts);
    rugp_json *out = rugp_json_new_object();
    rugp_json_obj_set(out, "schema", rugp_json_new_str("muvluv-photon-route-verification/v1"));
    rugp_json_obj_set(out, "status", rugp_json_new_str("PASS"));
    rugp_json_obj_set(out, "routes", rugp_json_new_int((int64_t)s.seen.count));
    rugp_json_obj_set(out, "translation_peer_routes", rugp_json_new_int(counts[0]));
    rugp_json_obj_set(out, "proven_shared_routes", rugp_json_new_int(counts[1]));
    rugp_json_obj_set(out, "games", game_object);
    rugp_json_obj_set(out, "unique_targets", rugp_json_new_int((int64_t)s.targets.count));
    rugp_json_obj_set(out, "claim_boundary",
                      rugp_json_new_str("semantic locale endpoint closure only; transport fit, runtime timing, "
                                        "visual output and release authorization are separate gates"));
    rugp_vrc_state_free(&s);
    *result = out;
    return 0;
}

static int rugp_vrc_load(const char *display, rugp_json **out, rugp_err *err) {
    rugp_sb text;
    rugp_sb_init(&text);
    int result = rugp_read_text_py(display, &text, err);
    if (result == 0) result = rugp_json_parse(text.data, text.len, out, err);
    rugp_sb_free(&text);
    return result;
}

/* The body of main()'s try block; on success *stdout_text is the PASS JSON. */
static int rugp_vrc_run(const char *routes_display, const char *images_display, const char *expect_routes,
                        const char *expect_images, rugp_sb *stdout_text, rugp_err *err) {
    const char *paths[2] = {routes_display, images_display};
    const char *expected[2] = {expect_routes, expect_images};
    for (int i = 0; i < 2; i++) {
        if (!expected[i] || !expected[i][0]) continue;
        rugp_sb data, upper;
        rugp_sb_init(&data);
        rugp_sb_init(&upper);
        if (rugp_read_file_py(paths[i], &data, err) < 0) {
            rugp_sb_free(&data);
            return -1;
        }
        char digest[65];
        rugp_sha256_hex_upper(data.data, data.len, digest);
        rugp_py_upper_utf8(&upper, expected[i], strlen(expected[i]));
        int match = upper.data && upper.len == 64 && memcmp(upper.data, digest, 64) == 0;
        rugp_sb_free(&data);
        rugp_sb_free(&upper);
        if (!match) return rugp_fail(err, RUGP_E_ROUTE, "input SHA-256 mismatch: %s", paths[i]);
    }
    rugp_json *routes = NULL, *images = NULL, *result = NULL;
    if (rugp_vrc_load(routes_display, &routes, err) < 0) return -1;
    if (rugp_vrc_load(images_display, &images, err) < 0) {
        rugp_json_free(routes);
        return -1;
    }
    int status = rugp_vrc_verify(routes, images, 1490, 1448, 42, &result, err);
    rugp_json_free(routes);
    rugp_json_free(images);
    if (status < 0) return -1;
    rugp_json_dump_opts opts = {0, 1, 2};
    rugp_json_dump(stdout_text, result, &opts);
    rugp_json_free(result);
    if (rugp_py_utf8_encodable(stdout_text->data, stdout_text->len, RUGP_VRC_CRLF, err) < 0) return -1;
    rugp_sb_putc(stdout_text, '\n');
    return 0;
}

int rugp_cmd_verify_route_closure(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_POSITIONAL, "routes", NULL, 0, NULL, NULL, NULL},
        {RUGP_ARG_POSITIONAL, "image_manifest", NULL, 0, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--expect-routes-sha256", NULL, 0, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--expect-images-sha256", NULL, 0, NULL, NULL, NULL},
    };
    rugp_argparser parser = {RUGP_VRC_PROG,
                             "Verify the 1,490-image Photon locale-route closure without game assets.", specs,
                             sizeof specs / sizeof specs[0], NULL};
    int status = 0;
    if (rugp_args_parse(&parser, argc - 1, argv + 1, &status)) {
        rugp_args_free(&parser);
        return status;
    }
    char *routes = rugp_path_display(parser.values[0].value);
    char *images = rugp_path_display(parser.values[1].value);
    rugp_sb out;
    rugp_sb_init(&out);
    rugp_err err = RUGP_ERR_INIT;
    int exit_code = 0;
    if (rugp_vrc_run(routes, images, parser.values[2].value, parser.values[3].value, &out, &err) == 0) {
        rugp_io_write(RUGP_STDOUT, out.data, out.len);
    } else {
        rugp_json *fail = rugp_json_new_object();
        rugp_json_obj_set(fail, "status", rugp_json_new_str("FAIL"));
        rugp_json_obj_set(fail, "error", rugp_json_new_strn(err.msg ? err.msg : "", err.len));
        rugp_sb text;
        rugp_sb_init(&text);
        rugp_json_dump_opts opts = {0, 0, -1};
        rugp_json_dump(&text, fail, &opts);
        rugp_json_free(fail);
        rugp_err encode = RUGP_ERR_INIT;
        if (rugp_py_utf8_encodable(text.data, text.len, RUGP_VRC_CRLF, &encode) < 0) {
            exit_code = rugp_uncaught(RUGP_VRC_PROG, &encode);
        } else {
            rugp_sb_putc(&text, '\n');
            rugp_io_write(RUGP_STDOUT, text.data, text.len);
            exit_code = 1;
        }
        rugp_err_clear(&encode);
        rugp_sb_free(&text);
    }
    rugp_err_clear(&err);
    rugp_sb_free(&out);
    free(routes);
    free(images);
    rugp_args_free(&parser);
    return exit_code;
}
