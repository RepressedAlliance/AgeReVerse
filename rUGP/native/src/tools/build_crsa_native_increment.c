/* build-crsa-native-increment: port of rUGP/tools/text/build_crsa_native_increment.py.
 * Builds a reviewed PF native-field CRsa increment as a cumulative candidate
 * RUO. Inputs are pinned by whole-volume, inherited-RUO, record and field
 * hashes; inputs are never overwritten. The Python tool catches nothing, so
 * every failure is an uncaught exception: exit 1 with one internal-error line.
 */
#include "../../include/rugp/args.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/io.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/pyjson.h"
#include "../../include/rugp/utf.h"
#include "../rio/crsa.h"
#include "../rio/crsa_vm_edit.h"
#include "../rio/crypto.h"
#include "../rio/ruo.h"

#define RUGP_BCNI_PROG "build_crsa_native_increment.py"

typedef struct bcni_volume {
    const rugp_json *name;
    const rugp_json *expected;
} bcni_volume;

typedef struct bcni_stat {
    char *path;
    uint64_t size;
    int64_t mtime_ns;
} bcni_stat;

typedef struct bcni_state {
    rugp_json *report;
    char *source_dir, *output, *base, *report_path;
    rugp_sb base_bytes;
    int has_base_bytes;
    rugp_ruo_redirect *inherited, *written;
    size_t inherited_count, written_count;
    bcni_volume *volumes;
    size_t volume_count;
    bcni_stat *stats;
    size_t stat_count;
    rugp_pyint *keys;
    size_t key_count;
    const rugp_json **stable_ids;
    size_t stable_id_count;
    rugp_ruo_replacement *replacements;
    rugp_sb *records;
    size_t replacement_count;
    rugp_json *reports;
} bcni_state;

static void bcni_free(bcni_state *s) {
    if (s->report) rugp_json_free(s->report);
    free(s->source_dir);
    free(s->output);
    free(s->base);
    free(s->report_path);
    rugp_sb_free(&s->base_bytes);
    free(s->inherited);
    free(s->written);
    free(s->volumes);
    for (size_t i = 0; i < s->stat_count; i++) free(s->stats[i].path);
    free(s->stats);
    for (size_t i = 0; i < s->key_count; i++) rugp_pyint_free(&s->keys[i]);
    free(s->keys);
    free(s->stable_ids);
    for (size_t i = 0; i < s->replacement_count; i++) {
        rugp_pyint_free(&s->replacements[i].key);
        rugp_sb_free(&s->records[i]);
    }
    free(s->replacements);
    free(s->records);
    if (s->reports) rugp_json_free(s->reports);
}

/* Path(name).name != name for a json value (TypeError for a non-str). */
static int bcni_not_basename(const rugp_json *name, int *result, rugp_err *err) {
    if (name->type != RUGP_JSON_STRING)
        return rugp_fail(err, RUGP_E_TYPE,
                         "argument should be a str or an os.PathLike object where __fspath__ returns a str, not '%s'",
                         rugp_py_type_name(name));
    /* NUL has no meaning to pathlib's parser; keep the length comparison exact. */
    char *copy = (char *)rugp_xmemdup(name->u.string.data, name->u.string.len + 1);
    for (size_t i = 0; i < name->u.string.len; i++)
        if (!copy[i]) copy[i] = 'x';
    copy[name->u.string.len] = '\0';
    char *display = rugp_path_display(copy);
    const char *base = rugp_path_name(display);
    *result = strlen(base) != name->u.string.len || memcmp(base, copy, name->u.string.len) != 0;
    free(display);
    free(copy);
    return 0;
}

static int bcni_has_nul(const rugp_json *text) {
    return memchr(text->u.string.data, 0, text->u.string.len) != NULL;
}

/* volumes[value] for a dict keyed by volume names */
static int bcni_volume_lookup(const bcni_state *s, const rugp_json *value, const bcni_volume **out, rugp_err *err) {
    *out = NULL;
    if (rugp_pj_hashable(value, err) < 0) return -1;
    for (size_t i = 0; i < s->volume_count && !*out; i++)
        if (rugp_pj_same(s->volumes[i].name, value)) *out = &s->volumes[i];
    if (*out) return 0;
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_py_repr(&sb, value);
    return rugp_fail_sb(err, RUGP_E_KEY, &sb);
}

static void bcni_add_stat(bcni_state *s, const char *path, const rugp_stat_info *info) {
    for (size_t i = 0; i < s->stat_count; i++) {
        if (rugp_path_equal(s->stats[i].path, path)) {
            s->stats[i].size = info->size;
            s->stats[i].mtime_ns = info->mtime_ns;
            return;
        }
    }
    s->stats = (bcni_stat *)rugp_xrealloc(s->stats, (s->stat_count + 1) * sizeof *s->stats);
    s->stats[s->stat_count].path = rugp_xstrdup(path);
    s->stats[s->stat_count].size = info->size;
    s->stats[s->stat_count].mtime_ns = info->mtime_ns;
    s->stat_count++;
}

static int bcni_key_known(const bcni_state *s, const rugp_pyint *key) {
    for (size_t i = 0; i < s->key_count; i++)
        if (rugp_pyint_cmp(&s->keys[i], key) == 0) return 1;
    return 0;
}

static int bcni_key_is_u32(const rugp_pyint *key, uint32_t value) {
    return rugp_pyint_cmp_i64(key, (int64_t)value) == 0;
}

/* routes / by_key: the last redirect for a source offset, as a dict keeps it */
static const rugp_ruo_redirect *bcni_route(const rugp_ruo_redirect *rows, size_t count, const rugp_pyint *key) {
    const rugp_ruo_redirect *found = NULL;
    for (size_t i = 0; i < count; i++)
        if (bcni_key_is_u32(key, rows[i].source_raw_offset)) found = &rows[i];
    return found;
}

static int bcni_key_error(const rugp_pyint *key, rugp_err *err) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_pyint_format(&sb, key, 0);
    return rugp_fail_sb(err, RUGP_E_KEY, &sb);
}

static int bcni_volumes(bcni_state *s, const rugp_json *spec, rugp_err *err) {
    rugp_json *list;
    if (rugp_pj_sub(spec, "volumes", &list, err) < 0) return -1;
    rugp_pj_iter it;
    if (rugp_pj_iter_of(list, &it, err) < 0) return -1;
    int status = -1;
    for (size_t i = 0; i < it.len; i++) {
        const rugp_json *expected = it.items[i];
        rugp_json *name, *value;
        if (rugp_pj_sub(expected, "name", &name, err) < 0) goto done;
        int bad = !rugp_json_truthy(name);
        if (!bad && bcni_not_basename(name, &bad, err) < 0) goto done;
        for (size_t k = 0; k < s->volume_count && !bad; k++) bad = rugp_pj_same(s->volumes[k].name, name);
        if (bad) {
            rugp_fail(err, RUGP_E_VALUE, "volume names must be unique basenames");
            goto done;
        }
        char *path = rugp_path_join2(s->source_dir, name->u.string.data);
        if (!bcni_has_nul(name) && rugp_path_equal(path, s->output)) {
            free(path);
            rugp_fail(err, RUGP_E_VALUE, "source volume extent changed");
            goto done;
        }
        if (bcni_has_nul(name)) {
            free(path);
            rugp_fail(err, RUGP_E_VALUE, "stat: embedded null character in path");
            goto done;
        }
        rugp_stat_info info;
        if (rugp_stat_py(path, &info, err) < 0 || rugp_pj_sub(expected, "bytes", &value, err) < 0) {
            free(path);
            goto done;
        }
        if (!rugp_json_eq_int(value, (int64_t)info.size)) {
            free(path);
            rugp_fail(err, RUGP_E_VALUE, "source volume extent changed");
            goto done;
        }
        char hex[65];
        if (rugp_hash_file_py(path, hex, 1, err) < 0 || rugp_pj_sub(expected, "sha256", &value, err) < 0 ||
            crsa_vm_require_hash(hex, value, "source volume", err) < 0) {
            free(path);
            goto done;
        }
        s->volumes = (bcni_volume *)rugp_xrealloc(s->volumes, (s->volume_count + 1) * sizeof *s->volumes);
        s->volumes[s->volume_count].name = name;
        s->volumes[s->volume_count].expected = expected;
        s->volume_count++;
        bcni_add_stat(s, path, &info);
        free(path);
    }
    status = 0;
done:
    rugp_pj_iter_free(&it);
    return status;
}

static int bcni_block(bcni_state *s, const rugp_json *spec, const rugp_json *block, rugp_err *err) {
    rugp_json *value, *volume_name, *logical, *offset, *sum = NULL;
    rugp_pyint key = RUGP_PYINT_INIT;
    rugp_crsa_record original;
    memset(&original, 0, sizeof original);
    rugp_sb_init(&original.plaintext);
    rugp_sb_init(&original.record);
    crsa_vm_edit_result edited;
    memset(&edited, 0, sizeof edited);
    rugp_sb record;
    rugp_sb_init(&record);
    rugp_pj_iter it = {NULL, 0, NULL};
    int status = -1;
    if (rugp_pj_sub(block, "source_raw_key", &value, err) < 0 || rugp_pj_int_base0(value, &key, err) < 0) goto done;
    if (bcni_key_known(s, &key)) {
        rugp_fail(err, RUGP_E_VALUE, "duplicate CRsa route key");
        goto done;
    }
    s->keys = (rugp_pyint *)rugp_xrealloc(s->keys, (s->key_count + 1) * sizeof *s->keys);
    s->keys[s->key_count] = (rugp_pyint)RUGP_PYINT_INIT;
    rugp_pyint_copy(&s->keys[s->key_count++], &key);
    const bcni_volume *volume;
    if (rugp_pj_sub(block, "volume", &volume_name, err) < 0 || bcni_volume_lookup(s, volume_name, &volume, err) < 0)
        goto done;
    uint64_t physical = rugp_rio_decode_extent_offset(rugp_pyint_low_u32(&key), 4);
    if (rugp_pj_sub(volume->expected, "logical_offset", &logical, err) < 0 ||
        rugp_pj_sub(block, "block_offset", &offset, err) < 0 || rugp_pj_add(logical, offset, &sum, err) < 0)
        goto done;
    if (!rugp_json_eq_int(sum, (int64_t)physical)) {
        rugp_fail(err, RUGP_E_VALUE, "CRsa physical extent does not match its logical route");
        goto done;
    }
    const rugp_ruo_redirect *route = bcni_route(s->inherited, s->inherited_count, &key);
    if (route) {
        if (rugp_crsa_read_record(s->base, (int64_t)rugp_rio_decode_extent_offset(route->ruo_raw_offset, 4), &original,
                                  err) < 0)
            goto done;
        if (original.record.len != rugp_rio_decode_extent_size(route->replacement_raw_size)) {
            rugp_fail(err, RUGP_E_VALUE, "inherited route has a mismatched CRsa extent");
            goto done;
        }
    } else {
        char *path = rugp_path_join2(s->source_dir, volume_name->u.string.data);
        int read = crsa_vm_read_record_at(path, offset, &original, err);
        free(path);
        if (read < 0) goto done;
    }
    char before_hex[65], after_hex[65];
    crsa_vm_digest(original.record.data, original.record.len, before_hex);
    if (rugp_pj_sub(block, "effective_record_sha256", &value, err) < 0 ||
        crsa_vm_require_hash(before_hex, value, "effective CRsa", err) < 0)
        goto done;
    rugp_json *entries;
    if (rugp_pj_sub(block, "entries", &entries, err) < 0 || rugp_pj_iter_of(entries, &it, err) < 0) goto done;
    for (size_t i = 0; i < it.len; i++) {
        rugp_json *stable_id;
        if (rugp_pj_sub(it.items[i], "stable_id", &stable_id, err) < 0 || rugp_pj_hashable(stable_id, err) < 0) goto done;
        for (size_t k = 0; k < s->stable_id_count; k++) {
            if (rugp_pj_same(s->stable_ids[k], stable_id)) {
                rugp_fail(err, RUGP_E_VALUE, "duplicate stable ID across blocks");
                goto done;
            }
        }
        s->stable_ids = (const rugp_json **)rugp_xrealloc(s->stable_ids, (s->stable_id_count + 1) * sizeof *s->stable_ids);
        s->stable_ids[s->stable_id_count++] = stable_id;
    }
    if (crsa_vm_identity_check(&original, err) < 0) goto done;
    rugp_json *game, *payload_sha256;
    if (rugp_pj_sub(spec, "game", &game, err) < 0 || rugp_pj_sub(block, "entries", &entries, err) < 0 ||
        rugp_pj_sub(block, "payload_sha256", &payload_sha256, err) < 0)
        goto done;
    if (crsa_vm_edit_native_fields((const uint8_t *)original.plaintext.data, original.plaintext.len, game, entries,
                                   payload_sha256, &edited, err) < 0)
        goto done;
    if (crsa_vm_reencode(&original, (const uint8_t *)edited.payload.data, edited.payload.len, &record, err) < 0) goto done;
    crsa_vm_digest(record.data, record.len, after_hex);

    rugp_json *row = rugp_json_new_object();
    rugp_json_obj_set(row, "volume", rugp_pj_copy(volume_name));
    rugp_json_obj_set(row, "block_offset", rugp_pj_copy(offset));
    rugp_pj_sub(block, "source_raw_key", &value, err);
    rugp_json_obj_set(row, "source_raw_key", rugp_pj_copy(value));
    rugp_json_obj_set(row, "record_before_sha256", rugp_json_new_str(before_hex));
    rugp_json_obj_set(row, "record_after_sha256", rugp_json_new_str(after_hex));
    rugp_json_obj_set(row, "record_before_bytes", rugp_json_new_int((int64_t)original.record.len));
    rugp_json_obj_set(row, "record_after_bytes", rugp_json_new_int((int64_t)record.len));
    for (size_t i = 0; i < edited.report->u.object.len; i++)
        rugp_json_obj_setn(row, edited.report->u.object.keys[i], edited.report->u.object.key_lens[i],
                           rugp_pj_copy(edited.report->u.object.values[i]));
    rugp_json_arr_push(s->reports, row);

    s->replacements = (rugp_ruo_replacement *)rugp_xrealloc(s->replacements,
                                                             (s->replacement_count + 1) * sizeof *s->replacements);
    s->records = (rugp_sb *)rugp_xrealloc(s->records, (s->replacement_count + 1) * sizeof *s->records);
    s->records[s->replacement_count] = record;
    rugp_sb_init(&record);
    s->replacements[s->replacement_count].key = key;
    key = (rugp_pyint)RUGP_PYINT_INIT;
    s->replacement_count++;
    for (size_t i = 0; i < s->replacement_count; i++) {
        s->replacements[i].record = (const uint8_t *)s->records[i].data;
        s->replacements[i].size = s->records[i].len;
    }
    status = 0;
done:
    rugp_pj_iter_free(&it);
    if (sum) rugp_json_free(sum);
    rugp_pyint_free(&key);
    rugp_crsa_record_free(&original);
    crsa_vm_edit_result_free(&edited);
    rugp_sb_free(&record);
    return status;
}

static int bcni_stats_unchanged(const bcni_state *s, rugp_err *err) {
    for (size_t i = 0; i < s->stat_count; i++) {
        rugp_stat_info info;
        if (rugp_stat_py(s->stats[i].path, &info, err) < 0) return -1;
        if (info.size != s->stats[i].size || info.mtime_ns != s->stats[i].mtime_ns)
            return rugp_fail(err, RUGP_E_VALUE, "source volume changed during build");
    }
    return 0;
}

static int bcni_verify_output(bcni_state *s, rugp_err *err) {
    uint64_t table_offset = 0;
    if (rugp_ruo_read_footer(s->output, 4, 0, &table_offset, &s->written, &s->written_count, err) < 0) return -1;
    rugp_sb output_bytes;
    rugp_sb_init(&output_bytes);
    if (rugp_read_file_py(s->output, &output_bytes, err) < 0) return -1;
    int status = -1;
    for (size_t i = 0; i < s->inherited_count; i++) {
        const rugp_ruo_redirect *old = &s->inherited[i];
        rugp_pyint source = RUGP_PYINT_INIT;
        rugp_pyint_set_i64(&source, old->source_raw_offset);
        int skip = bcni_key_known(s, &source);
        const rugp_ruo_redirect *now = skip ? NULL : bcni_route(s->written, s->written_count, &source);
        if (!skip && !now) {
            bcni_key_error(&source, err);
            rugp_pyint_free(&source);
            goto done;
        }
        rugp_pyint_free(&source);
        if (skip) continue;
        uint64_t start = rugp_rio_decode_extent_offset(old->ruo_raw_offset, 4);
        uint64_t end = start + rugp_rio_decode_extent_size(old->replacement_raw_size);
        size_t a0 = start < output_bytes.len ? (size_t)start : output_bytes.len;
        size_t a1 = end < output_bytes.len ? (size_t)end : output_bytes.len;
        size_t b0 = start < s->base_bytes.len ? (size_t)start : s->base_bytes.len;
        size_t b1 = end < s->base_bytes.len ? (size_t)end : s->base_bytes.len;
        if (a1 < a0) a1 = a0;
        if (b1 < b0) b1 = b0;
        int same = now->source_raw_offset == old->source_raw_offset && now->ruo_raw_offset == old->ruo_raw_offset &&
                   now->replacement_raw_size == old->replacement_raw_size && a1 - a0 == b1 - b0 &&
                   (a1 == a0 || memcmp(output_bytes.data + a0, s->base_bytes.data + b0, a1 - a0) == 0);
        if (!same) {
            rugp_fail(err, RUGP_E_VALUE, "unrelated inherited route changed");
            goto done;
        }
    }
    for (size_t i = 0; i < s->replacement_count; i++) {
        const rugp_ruo_redirect *route = bcni_route(s->written, s->written_count, &s->replacements[i].key);
        if (!route) {
            bcni_key_error(&s->replacements[i].key, err);
            goto done;
        }
        rugp_crsa_record actual;
        if (rugp_crsa_read_record(s->output, (int64_t)rugp_rio_decode_extent_offset(route->ruo_raw_offset, 4), &actual,
                                  err) < 0) {
            rugp_crsa_record_free(&actual);
            goto done;
        }
        int same = actual.record.len == s->records[i].len &&
                   memcmp(actual.record.data, s->records[i].data, s->records[i].len) == 0 &&
                   rugp_rio_decode_extent_size(route->replacement_raw_size) == actual.record.len;
        rugp_crsa_record_free(&actual);
        if (!same) {
            rugp_fail(err, RUGP_E_VALUE, "candidate RUO CRsa extent/readback mismatch");
            goto done;
        }
    }
    status = 0;
done:
    rugp_sb_free(&output_bytes);
    return status;
}

/* digest(json.dumps(spec, ensure_ascii=False, sort_keys=True).encode("utf-8")) */
static int bcni_spec_digest(const rugp_json *spec, char hex[65], rugp_err *err) {
    rugp_sb text;
    rugp_sb_init(&text);
    rugp_json_dump_opts opts = {0, 1, -1};
    rugp_json_dump(&text, spec, &opts);
    int status = rugp_py_utf8_encodable(text.data ? text.data : "", text.len, 0, err);
    if (status == 0) crsa_vm_digest(text.data ? text.data : "", text.len, hex);
    rugp_sb_free(&text);
    return status;
}

static rugp_json *bcni_validation(void) {
    static const char *const names[] = {"whole_input_hashes",
                                        "identity_reencode",
                                        "strict_all_checksums",
                                        "independent_plaintext_readback",
                                        "all_native_commands_read_back",
                                        "reviewed_storage_contracts_enforced",
                                        "non_target_pool_bytes_preserved",
                                        "source_messages_and_voices_preserved",
                                        "unrelated_inherited_routes_preserved",
                                        "installed",
                                        "runtime_tested"};
    rugp_json *validation = rugp_json_new_object();
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        rugp_json_obj_set(validation, names[i], rugp_json_new_bool(i < 9));
    return validation;
}

static int bcni_build(bcni_state *s, const rugp_json *spec, const char *source_arg, const char *output_arg,
                      const char *base_arg, rugp_err *err) {
    rugp_json *value, *unit;
    if (rugp_pj_get(spec, "schema", &value, err) < 0) return -1;
    if (!rugp_pj_eq_str(value, "photon-crsa-native-increment/v1"))
        return rugp_fail(err, RUGP_E_VALUE, "unsupported native increment schema");
    if (rugp_pj_get(spec, "game", &value, err) < 0) return -1;
    if (rugp_pj_eq_str(value, "pm"))
        return rugp_fail(err, RUGP_E_VALUE, "PM native increments require fixed-extent volume staging");
    if (rugp_pj_sub(spec, "unit_size", &unit, err) < 0) return -1;
    int unsupported = !rugp_json_eq_int(unit, 4);
    if (!unsupported) {
        if (rugp_pj_sub(spec, "game", &value, err) < 0) return -1;
        unsupported = !rugp_pj_eq_str(value, "pf");
    }
    if (unsupported) return rugp_fail(err, RUGP_E_VALUE, "unsupported Photon layout");
    int unit_is_float = unit->type == RUGP_JSON_FLOAT;

    char *display = rugp_path_display(source_arg);
    int status = rugp_resolve_py(display, 0, &s->source_dir, err);
    free(display);
    if (status < 0) return -1;
    display = rugp_path_display(output_arg);
    status = rugp_resolve_py(display, 0, &s->output, err);
    free(display);
    if (status < 0) return -1;
    int exists = rugp_exists_py(s->output, err);
    if (exists < 0) return -1;
    if (!exists) {
        char *report_path = rugp_strprintf("%s.json", s->output);
        exists = rugp_exists_py(report_path, err);
        free(report_path);
        if (exists < 0) return -1;
    }
    if (exists) return rugp_fail(err, RUGP_E_VALUE, "output and report must be new files");

    if (base_arg) {
        display = rugp_path_display(base_arg);
        status = rugp_resolve_py(display, 0, &s->base, err);
        free(display);
        if (status < 0 || rugp_read_file_py(s->base, &s->base_bytes, err) < 0) return -1;
        s->has_base_bytes = 1;
        char hex[65];
        crsa_vm_digest(s->base_bytes.data ? s->base_bytes.data : "", s->base_bytes.len, hex);
        if (rugp_pj_sub(spec, "base_ruo_sha256", &value, err) < 0 || crsa_vm_require_hash(hex, value, "inherited RUO", err) < 0)
            return -1;
        uint64_t table_offset = 0;
        if (rugp_ruo_read_footer(s->base, 4, unit_is_float, &table_offset, &s->inherited, &s->inherited_count, err) < 0)
            return -1;
    } else {
        if (rugp_pj_sub(spec, "base_ruo_sha256", &value, err) < 0) return -1;
        if (!rugp_pj_is_none(value)) return rugp_fail(err, RUGP_E_VALUE, "the reviewed increment requires its inherited RUO");
    }
    if (s->base && rugp_path_equal(s->output, s->base))
        return rugp_fail(err, RUGP_E_VALUE, "output must be distinct from the inherited RUO");

    if (bcni_volumes(s, spec, err) < 0) return -1;

    rugp_json *blocks;
    if (rugp_pj_sub(spec, "blocks", &blocks, err) < 0) return -1;
    rugp_pj_iter it;
    if (rugp_pj_iter_of(blocks, &it, err) < 0) return -1;
    s->reports = rugp_json_new_array();
    for (size_t i = 0; i < it.len; i++) {
        if (bcni_block(s, spec, it.items[i], err) < 0) {
            rugp_pj_iter_free(&it);
            return -1;
        }
    }
    rugp_pj_iter_free(&it);
    if (!s->replacement_count) return rugp_fail(err, RUGP_E_VALUE, "increment has no reviewed CRsa blocks");
    if (bcni_stats_unchanged(s, err) < 0) return -1;
    if (s->base) {
        rugp_sb again;
        rugp_sb_init(&again);
        if (rugp_read_file_py(s->base, &again, err) < 0) {
            rugp_sb_free(&again);
            return -1;
        }
        int same = again.len == s->base_bytes.len && (again.len == 0 || memcmp(again.data, s->base_bytes.data, again.len) == 0);
        rugp_sb_free(&again);
        if (!same) return rugp_fail(err, RUGP_E_VALUE, "inherited RUO changed during build");
    }
    if (rugp_ruo_build(s->output, 4, s->replacements, s->replacement_count, s->base, &s->report, err) < 0) return -1;
    if (bcni_verify_output(s, err) < 0) return -1;
    char hex[65];
    if (bcni_spec_digest(spec, hex, err) < 0) return -1;
    rugp_json_obj_set(s->report, "increment_sha256", rugp_json_new_str(hex));
    rugp_json_obj_set(s->report, "blocks", s->reports);
    s->reports = NULL;
    rugp_json_obj_set(s->report, "entry_count", rugp_json_new_int((int64_t)s->stable_id_count));
    rugp_json_obj_set(s->report, "native_increment_validation", bcni_validation());
    return 0;
}

int rugp_cmd_build_crsa_native_increment(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_STORE, "--spec", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--source-dir", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--base-ruo", NULL, 0, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--output", NULL, 1, NULL, NULL, NULL},
    };
    rugp_argparser parser = {RUGP_BCNI_PROG,
                             "Build a reviewed PF native-field CRsa increment as a cumulative candidate RUO.",
                             specs, sizeof specs / sizeof specs[0], NULL};
    int status = 0;
    if (rugp_args_parse(&parser, argc - 1, argv + 1, &status)) {
        rugp_args_free(&parser);
        return status;
    }
    rugp_arg_value *v = parser.values;
    rugp_err err = RUGP_ERR_INIT;
    rugp_sb text, out;
    rugp_sb_init(&text);
    rugp_sb_init(&out);
    rugp_json *spec = NULL;
    bcni_state state;
    memset(&state, 0, sizeof state);
    rugp_sb_init(&state.base_bytes);
    int exit_code = 1;
    char *spec_path = rugp_path_display(v[0].value);
    if (rugp_read_text_utf8_py(spec_path, &text, &err) < 0 ||
        rugp_json_parse(text.data ? text.data : "", text.len, &spec, &err) < 0 ||
        bcni_build(&state, spec, v[1].value, v[3].value, v[2].seen ? v[2].value : NULL, &err) < 0) {
        exit_code = rugp_uncaught(RUGP_BCNI_PROG, &err);
        goto done;
    }
    /* args.output.with_suffix(args.output.suffix + ".json") */
    char *display = rugp_path_display(v[3].value);
    char *report_path = rugp_strprintf("%s.json", display);
    free(display);
    rugp_json_dump_opts pretty = {0, 0, 2};
    rugp_json_dump(&out, state.report, &pretty);
    status = rugp_write_text_py(report_path, out.data ? out.data : "", out.len, &err);
    free(report_path);
    if (status < 0) {
        exit_code = rugp_uncaught(RUGP_BCNI_PROG, &err);
        goto done;
    }
    rugp_json *summary = rugp_json_new_object();
    rugp_json_obj_set(summary, "sha256", rugp_pj_copy(rugp_json_get(state.report, "file_sha256")));
    rugp_json_obj_set(summary, "routes", rugp_pj_copy(rugp_json_get(state.report, "redirect_count")));
    rugp_json_obj_set(summary, "blocks",
                      rugp_json_new_int((int64_t)rugp_json_get(state.report, "blocks")->u.array.len));
    rugp_json_obj_set(summary, "entries", rugp_pj_copy(rugp_json_get(state.report, "entry_count")));
    rugp_json_obj_set(summary, "validation", rugp_pj_copy(rugp_json_get(state.report, "native_increment_validation")));
    rugp_sb line;
    rugp_sb_init(&line);
    rugp_json_dump_opts compact = {1, 0, -1};
    rugp_json_dump(&line, summary, &compact);
    rugp_sb_putc(&line, '\n');
    rugp_io_write(RUGP_STDOUT, line.data, line.len);
    rugp_sb_free(&line);
    rugp_json_free(summary);
    exit_code = 0;
done:
    free(spec_path);
    if (spec) rugp_json_free(spec);
    bcni_free(&state);
    rugp_sb_free(&text);
    rugp_sb_free(&out);
    rugp_err_clear(&err);
    rugp_args_free(&parser);
    return exit_code;
}
