/* build-crsa-native-volume-patch: port of
 * rUGP/tools/text/build_crsa_native_volume_patch.py.
 * Stages reviewed fixed-extent CRsa edits in new copies of hash-locked RIO
 * volumes (a temporary directory beside the output, renamed into place at the
 * end). Inputs are never written. The Python tool catches nothing, so every
 * failure is an uncaught exception: exit 1 with one internal-error line.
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

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#define RUGP_BCNV_PROG "build_crsa_native_volume_patch.py"
#define RUGP_BCNV_REPORT_NAME "crsa-native-volume-stage.json"
#define RUGP_BCNV_CHUNK ((uint64_t)8 * 1024 * 1024)

typedef struct bcnv_item {
    const rugp_json *offset; /* the block_offset json value (int or bool) */
    int64_t position;
    rugp_sb before, after;
    size_t order;
} bcnv_item;

typedef struct bcnv_volume {
    const rugp_json *name;
    const rugp_json *expected;
    char *path; /* resolved */
    uint64_t size;
    int64_t mtime_ns;
    bcnv_item *items;
    size_t item_count;
} bcnv_volume;

typedef struct bcnv_state {
    char *source_dir, *output_dir, *temp, *stage_root;
    bcnv_volume *volumes;
    size_t volume_count;
    rugp_pyint *keys;
    size_t key_count;
    const rugp_json **stable_ids;
    size_t stable_id_count;
    rugp_json *reports;
    rugp_json *report;
} bcnv_state;

static void bcnv_free(bcnv_state *s) {
    free(s->source_dir);
    free(s->output_dir);
    free(s->temp);
    free(s->stage_root);
    for (size_t i = 0; i < s->volume_count; i++) {
        free(s->volumes[i].path);
        for (size_t k = 0; k < s->volumes[i].item_count; k++) {
            rugp_sb_free(&s->volumes[i].items[k].before);
            rugp_sb_free(&s->volumes[i].items[k].after);
        }
        free(s->volumes[i].items);
    }
    free(s->volumes);
    for (size_t i = 0; i < s->key_count; i++) rugp_pyint_free(&s->keys[i]);
    free(s->keys);
    free(s->stable_ids);
    if (s->reports) rugp_json_free(s->reports);
    if (s->report) rugp_json_free(s->report);
}

static char *bcnv_parent(const char *path) {
    char *head = NULL, *tail = NULL;
    rugp_path_split(path, &head, &tail);
    free(tail);
    return head;
}

/* `ancestor in path.parents` for resolved paths */
static int bcnv_is_parent(const char *ancestor, const char *path) {
    char *current = rugp_xstrdup(path);
    int found = 0;
    for (;;) {
        char *parent = bcnv_parent(current);
        int stuck = strcmp(parent, current) == 0;
        free(current);
        current = parent;
        if (stuck) break;
        if (rugp_path_equal(current, ancestor)) {
            found = 1;
            break;
        }
    }
    free(current);
    return found;
}

static int bcnv_validate_locations(bcnv_state *s, const char *source_arg, const char *output_arg, rugp_err *err) {
    char *display = rugp_path_display(source_arg);
    int status = rugp_resolve_py(display, 1, &s->source_dir, err);
    free(display);
    if (status < 0) return -1;
    display = rugp_path_display(output_arg);
    status = rugp_resolve_py(display, 0, &s->output_dir, err);
    free(display);
    if (status < 0) return -1;
    int is_dir = rugp_is_dir_py(s->source_dir, err);
    if (is_dir < 0) return -1;
    if (!is_dir) return rugp_fail(err, RUGP_E_VALUE, "source directory is not a directory");
    int exists = rugp_exists_py(s->output_dir, err);
    if (exists < 0) return -1;
    if (exists) return rugp_fail(err, RUGP_E_VALUE, "output directory must be new");
    char *parent = bcnv_parent(s->output_dir);
    is_dir = rugp_is_dir_py(parent, err);
    free(parent);
    if (is_dir < 0) return -1;
    if (!is_dir) return rugp_fail(err, RUGP_E_VALUE, "output parent directory must already exist");
    if (rugp_path_equal(s->output_dir, s->source_dir) || bcnv_is_parent(s->source_dir, s->output_dir) ||
        bcnv_is_parent(s->output_dir, s->source_dir))
        return rugp_fail(err, RUGP_E_VALUE, "output directory must be separate from the source tree");
    return 0;
}

/* Path(name).name != name for a json value (TypeError for a non-str). */
static int bcnv_not_basename(const rugp_json *name, int *result, rugp_err *err) {
    if (name->type != RUGP_JSON_STRING)
        return rugp_fail(err, RUGP_E_TYPE,
                         "argument should be a str or an os.PathLike object where __fspath__ returns a str, not '%s'",
                         rugp_py_type_name(name));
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

static int bcnv_volumes(bcnv_state *s, const rugp_json *spec, rugp_err *err) {
    rugp_json *list;
    if (rugp_pj_get(spec, "volumes", &list, err) < 0) return -1;
    rugp_json *empty = NULL;
    if (!list) list = empty = rugp_json_new_array();
    rugp_pj_iter it;
    if (rugp_pj_iter_of(list, &it, err) < 0) {
        if (empty) rugp_json_free(empty);
        return -1;
    }
    int status = -1;
    uint64_t logical_cursor = 0;
    rugp_json *blank = rugp_json_new_str("");
    for (size_t i = 0; i < it.len; i++) {
        const rugp_json *expected = it.items[i];
        rugp_json *name, *value;
        if (rugp_pj_get(expected, "name", &name, err) < 0) goto done;
        int bad = !rugp_json_truthy(name);
        if (!bad && bcnv_not_basename(name, &bad, err) < 0) goto done;
        if (!bad) bad = rugp_pj_eq_str(name, RUGP_BCNV_REPORT_NAME);
        for (size_t k = 0; k < s->volume_count && !bad; k++) bad = rugp_pj_same(s->volumes[k].name, name);
        if (bad) {
            rugp_fail(err, RUGP_E_VALUE, "volume names must be unique basenames");
            goto done;
        }
        if (rugp_pj_get(expected, "logical_offset", &value, err) < 0) goto done;
        if (!value || !rugp_json_eq_int(value, (int64_t)logical_cursor)) {
            rugp_fail(err, RUGP_E_VALUE, "volume logical offsets must be contiguous and ordered");
            goto done;
        }
        if (memchr(name->u.string.data, 0, name->u.string.len)) {
            rugp_fail(err, RUGP_E_VALUE, "lstat: embedded null character in path");
            goto done;
        }
        char *joined = rugp_path_join2(s->source_dir, name->u.string.data);
        char *path = NULL;
        int resolved = rugp_resolve_py(joined, 1, &path, err);
        free(joined);
        if (resolved < 0) goto done;
        char *parent = bcnv_parent(path);
        int escaped = !rugp_path_equal(parent, s->source_dir);
        free(parent);
        if (escaped) {
            free(path);
            rugp_fail(err, RUGP_E_VALUE, "source volume escaped the source directory");
            goto done;
        }
        rugp_stat_info info;
        if (rugp_stat_py(path, &info, err) < 0 || rugp_pj_get(expected, "bytes", &value, err) < 0) {
            free(path);
            goto done;
        }
        if (!value || !rugp_json_eq_int(value, (int64_t)info.size)) {
            free(path);
            rugp_fail(err, RUGP_E_VALUE, "source volume extent changed");
            goto done;
        }
        char hex[65];
        if (rugp_hash_file_py(path, hex, 1, err) < 0 || rugp_pj_get(expected, "sha256", &value, err) < 0) {
            free(path);
            goto done;
        }
        if (crsa_vm_require_hash(hex, value ? value : blank, "source volume", err) < 0) {
            free(path);
            goto done;
        }
        s->volumes = (bcnv_volume *)rugp_xrealloc(s->volumes, (s->volume_count + 1) * sizeof *s->volumes);
        bcnv_volume *volume = &s->volumes[s->volume_count++];
        memset(volume, 0, sizeof *volume);
        volume->name = name;
        volume->expected = expected;
        volume->path = path;
        volume->size = info.size;
        volume->mtime_ns = info.mtime_ns;
        logical_cursor += info.size;
    }
    if (!s->volume_count) {
        rugp_fail(err, RUGP_E_VALUE, "increment has no source volumes");
        goto done;
    }
    status = 0;
done:
    rugp_json_free(blank);
    rugp_pj_iter_free(&it);
    if (empty) rugp_json_free(empty);
    return status;
}

static int bcnv_key_known(const bcnv_state *s, const rugp_pyint *key) {
    for (size_t i = 0; i < s->key_count; i++)
        if (rugp_pyint_cmp(&s->keys[i], key) == 0) return 1;
    return 0;
}

/* Python value of a numeric json value as a rugp_json result of a + n */
static int bcnv_add_int(const rugp_json *value, int64_t n, rugp_json **out, rugp_err *err) {
    rugp_json *right = rugp_json_new_int(n);
    int status = rugp_pj_add(value, right, out, err);
    rugp_json_free(right);
    return status;
}

static int bcnv_block(bcnv_state *s, const rugp_json *spec, const rugp_json *block, size_t order, rugp_err *err) {
    rugp_json *value, *volume_name, *logical, *offset, *sum = NULL, *end = NULL;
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
    if (rugp_pj_get(block, "volume", &volume_name, err) < 0 || rugp_pj_hashable(volume_name, err) < 0) goto done;
    bcnv_volume *volume = NULL;
    for (size_t i = 0; i < s->volume_count && !volume; i++)
        if (volume_name && rugp_pj_same(s->volumes[i].name, volume_name)) volume = &s->volumes[i];
    if (!volume) {
        rugp_fail(err, RUGP_E_VALUE, "CRsa block refers to an unknown volume");
        goto done;
    }
    if (rugp_pj_sub(block, "source_raw_key", &value, err) < 0 || rugp_pj_int_base0(value, &key, err) < 0) goto done;
    if (bcnv_key_known(s, &key)) {
        rugp_fail(err, RUGP_E_VALUE, "duplicate CRsa route key");
        goto done;
    }
    s->keys = (rugp_pyint *)rugp_xrealloc(s->keys, (s->key_count + 1) * sizeof *s->keys);
    s->keys[s->key_count] = (rugp_pyint)RUGP_PYINT_INIT;
    rugp_pyint_copy(&s->keys[s->key_count++], &key);
    if (rugp_pj_sub(block, "block_offset", &offset, err) < 0) goto done;
    uint64_t physical = rugp_rio_decode_extent_offset(rugp_pyint_low_u32(&key), 4);
    if (rugp_pj_sub(volume->expected, "logical_offset", &logical, err) < 0 || rugp_pj_add(logical, offset, &sum, err) < 0)
        goto done;
    if (!rugp_json_eq_int(sum, (int64_t)physical)) {
        rugp_fail(err, RUGP_E_VALUE, "CRsa physical extent does not match its logical route");
        goto done;
    }
    if (crsa_vm_read_record_at(volume->path, offset, &original, err) < 0) goto done;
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
    if (record.len != original.record.len) {
        rugp_fail(err, RUGP_E_VALUE, "volume staging supports fixed-extent CRsa records only");
        goto done;
    }
    /* end = block_offset + len(record); block_offset < 0 or end > volume["bytes"] */
    int64_t position = offset->type == RUGP_JSON_BOOL ? (offset->u.boolean ? 1 : 0) : offset->u.integer.value;
    rugp_json *bytes;
    if (bcnv_add_int(offset, (int64_t)record.len, &end, err) < 0) goto done;
    int outside = position < 0;
    if (!outside) {
        if (rugp_pj_sub(volume->expected, "bytes", &bytes, err) < 0) goto done;
        int le = 0;
        if (rugp_pj_cmp_le_lt(end, bytes, 0, &le, err) < 0) goto done;
        outside = !le;
    }
    if (outside) {
        rugp_fail(err, RUGP_E_VALUE, "CRsa record is outside its source volume");
        goto done;
    }
    crsa_vm_digest(record.data, record.len, after_hex);
    volume->items = (bcnv_item *)rugp_xrealloc(volume->items, (volume->item_count + 1) * sizeof *volume->items);
    bcnv_item *item = &volume->items[volume->item_count++];
    item->offset = offset;
    item->position = position;
    item->before = original.record;
    rugp_sb_init(&original.record);
    item->after = record;
    rugp_sb_init(&record);
    item->order = order;

    rugp_json *row = rugp_json_new_object();
    rugp_json_obj_set(row, "volume", rugp_pj_copy(volume_name));
    rugp_json_obj_set(row, "block_offset", rugp_pj_copy(offset));
    rugp_pj_sub(block, "source_raw_key", &value, err);
    rugp_json_obj_set(row, "source_raw_key", rugp_pj_copy(value));
    rugp_json_obj_set(row, "record_before_sha256", rugp_json_new_str(before_hex));
    rugp_json_obj_set(row, "record_after_sha256", rugp_json_new_str(after_hex));
    rugp_json_obj_set(row, "record_before_bytes", rugp_json_new_int((int64_t)item->before.len));
    rugp_json_obj_set(row, "record_after_bytes", rugp_json_new_int((int64_t)item->after.len));
    for (size_t i = 0; i < edited.report->u.object.len; i++)
        rugp_json_obj_setn(row, edited.report->u.object.keys[i], edited.report->u.object.key_lens[i],
                           rugp_pj_copy(edited.report->u.object.values[i]));
    rugp_json_arr_push(s->reports, row);
    status = 0;
done:
    rugp_pj_iter_free(&it);
    if (sum) rugp_json_free(sum);
    if (end) rugp_json_free(end);
    rugp_pyint_free(&key);
    rugp_crsa_record_free(&original);
    crsa_vm_edit_result_free(&edited);
    rugp_sb_free(&record);
    return status;
}

static int bcnv_item_compare(const void *left, const void *right) {
    const bcnv_item *a = (const bcnv_item *)left, *b = (const bcnv_item *)right;
    if (a->position != b->position) return a->position < b->position ? -1 : 1;
    return a->order < b->order ? -1 : (a->order > b->order ? 1 : 0); /* list.sort is stable */
}

static int bcnv_stats_unchanged(const bcnv_state *s, const char *message, rugp_err *err) {
    for (size_t i = 0; i < s->volume_count; i++) {
        /* input_stats is keyed by Path: names that differ only in case share one entry */
        int seen = 0;
        for (size_t k = 0; k < i && !seen; k++) seen = rugp_path_equal(s->volumes[k].path, s->volumes[i].path);
        if (seen) continue;
        rugp_stat_info info;
        if (rugp_stat_py(s->volumes[i].path, &info, err) < 0) return -1;
        if (info.size != s->volumes[i].size || info.mtime_ns != s->volumes[i].mtime_ns)
            return rugp_fail(err, RUGP_E_VALUE, "%s", message);
    }
    return 0;
}

/* _verify_non_target_bytes(source, staged, ranges, size) */
static int bcnv_verify_non_target(const bcnv_volume *volume, const char *destination, const rugp_json *size_value,
                                  rugp_err *err) {
    FILE *before = rugp_fopen(volume->path, "rb");
    if (!before) return rugp_oserror_errno(err, errno, volume->path);
    FILE *after = rugp_fopen(destination, "rb");
    if (!after) {
        int e = errno;
        fclose(before);
        return rugp_oserror_errno(err, e, destination);
    }
    uint8_t *left = (uint8_t *)rugp_xmalloc((size_t)RUGP_BCNV_CHUNK);
    uint8_t *right = (uint8_t *)rugp_xmalloc((size_t)RUGP_BCNV_CHUNK);
    const char *label = rugp_path_name(volume->path);
    int status = 0;
    uint64_t cursor = 0;
    int float_size = size_value->type == RUGP_JSON_FLOAT;
    for (size_t i = 0; i <= volume->item_count && status == 0; i++) {
        int last = i == volume->item_count;
        uint64_t start = last ? volume->size : (uint64_t)volume->items[i].position;
        uint64_t remaining = start - cursor;
        rugp_fseek64(before, (int64_t)cursor);
        rugp_fseek64(after, (int64_t)cursor);
        while (remaining) {
            if (last && float_size && remaining < RUGP_BCNV_CHUNK) {
                /* min(CHUNK_SIZE, remaining) is then a float: stream.read(float) */
                status = rugp_fail(err, RUGP_E_TYPE, "argument should be integer or None, not 'float'");
                break;
            }
            size_t count = (size_t)(remaining < RUGP_BCNV_CHUNK ? remaining : RUGP_BCNV_CHUNK);
            size_t got_left = fread(left, 1, count, before);
            size_t got_right = fread(right, 1, count, after);
            if (got_left != got_right || memcmp(left, right, got_left) != 0) {
                status = rugp_fail(err, RUGP_E_VALUE, "non-target volume bytes changed: %s", label);
                break;
            }
            remaining -= count;
        }
        if (!last) cursor = (uint64_t)volume->items[i].position + volume->items[i].before.len;
    }
    free(left);
    free(right);
    fclose(before);
    fclose(after);
    return status;
}

static int bcnv_patch(const bcnv_volume *volume, const char *destination, rugp_err *err) {
    FILE *stream = rugp_fopen(destination, "r+b");
    if (!stream) return rugp_oserror_errno(err, errno, destination);
    int status = 0;
    for (size_t i = 0; i < volume->item_count && status == 0; i++) {
        const bcnv_item *item = &volume->items[i];
        uint8_t *current = (uint8_t *)rugp_xmalloc(item->before.len + 1);
        rugp_fseek64(stream, item->position);
        size_t got = fread(current, 1, item->before.len, stream);
        int same = got == item->before.len && memcmp(current, item->before.data, got) == 0;
        free(current);
        if (!same) {
            status = rugp_fail(err, RUGP_E_VALUE, "staged CRsa source bytes changed before write");
            break;
        }
        rugp_fseek64(stream, item->position);
        if (fwrite(item->after.data, 1, item->after.len, stream) != item->after.len)
            status = rugp_oserror_errno(err, errno, NULL);
    }
    if (status == 0 && fflush(stream) != 0) status = rugp_oserror_errno(err, errno, NULL);
#ifdef _WIN32
    if (status == 0 && _commit(_fileno(stream)) != 0) status = rugp_oserror_errno(err, errno, NULL);
#else
    if (status == 0 && fsync(fileno(stream)) != 0) status = rugp_oserror_errno(err, errno, NULL);
#endif
    fclose(stream);
    return status;
}

static int bcnv_stage_volume(bcnv_state *s, bcnv_volume *volume, rugp_json *rows, rugp_err *err) {
    rugp_json *bytes, *sha256;
    if (!volume->item_count) {
        if (rugp_pj_sub(volume->expected, "bytes", &bytes, err) < 0 || rugp_pj_sub(volume->expected, "sha256", &sha256, err) < 0)
            return -1;
        rugp_json *row = rugp_json_new_object();
        rugp_json_obj_set(row, "name", rugp_pj_copy(volume->name));
        rugp_json_obj_set(row, "bytes", rugp_pj_copy(bytes));
        rugp_json_obj_set(row, "source_sha256", rugp_pj_copy(sha256));
        rugp_json_obj_set(row, "staged", rugp_json_new_bool(0));
        rugp_json_obj_set(row, "staged_sha256", rugp_json_new_null());
        rugp_json_obj_set(row, "block_count", rugp_json_new_int(0));
        rugp_json_arr_push(rows, row);
        return 0;
    }
    char *destination = rugp_path_join2(s->stage_root, volume->name->u.string.data);
    int status = -1;
    if (rugp_copyfile_py(volume->path, destination, err) < 0) goto done;
    if (bcnv_patch(volume, destination, err) < 0) goto done;
    rugp_stat_info info;
    if (rugp_stat_py(destination, &info, err) < 0 || rugp_pj_sub(volume->expected, "bytes", &bytes, err) < 0) goto done;
    if (!rugp_json_eq_int(bytes, (int64_t)info.size)) {
        rugp_fail(err, RUGP_E_VALUE, "staged volume extent changed");
        goto done;
    }
    if (bcnv_verify_non_target(volume, destination, bytes, err) < 0) goto done;
    for (size_t i = 0; i < volume->item_count; i++) {
        rugp_crsa_record actual;
        if (crsa_vm_read_record_at(destination, volume->items[i].offset, &actual, err) < 0) {
            rugp_crsa_record_free(&actual);
            goto done;
        }
        int same = actual.record.len == volume->items[i].after.len &&
                   memcmp(actual.record.data, volume->items[i].after.data, actual.record.len) == 0;
        rugp_crsa_record_free(&actual);
        if (!same) {
            rugp_fail(err, RUGP_E_VALUE, "staged CRsa record/readback mismatch");
            goto done;
        }
    }
    char hex[65];
    if (rugp_pj_sub(volume->expected, "sha256", &sha256, err) < 0 || rugp_hash_file_py(destination, hex, 1, err) < 0)
        goto done;
    rugp_json *row = rugp_json_new_object();
    rugp_json_obj_set(row, "name", rugp_pj_copy(volume->name));
    rugp_json_obj_set(row, "bytes", rugp_pj_copy(bytes));
    rugp_json_obj_set(row, "source_sha256", rugp_pj_copy(sha256));
    rugp_json_obj_set(row, "staged", rugp_json_new_bool(1));
    rugp_json_obj_set(row, "staged_sha256", rugp_json_new_str(hex));
    rugp_json_obj_set(row, "block_count", rugp_json_new_int((int64_t)volume->item_count));
    rugp_json_arr_push(rows, row);
    status = 0;
done:
    free(destination);
    return status;
}

static rugp_json *bcnv_validation(void) {
    static const char *const names[] = {"whole_input_hashes",
                                        "identity_reencode",
                                        "strict_all_checksums",
                                        "independent_plaintext_readback",
                                        "all_native_commands_read_back",
                                        "reviewed_storage_contracts_enforced",
                                        "fixed_record_extents",
                                        "whole_output_hashes",
                                        "non_target_volume_bytes_preserved",
                                        "source_messages_and_voices_preserved",
                                        "output_contains_only_modified_volumes",
                                        "installed",
                                        "runtime_tested"};
    rugp_json *validation = rugp_json_new_object();
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        rugp_json_obj_set(validation, names[i], rugp_json_new_bool(i < 11));
    return validation;
}

/* The body of `with tempfile.TemporaryDirectory(...) as temp:` */
static int bcnv_stage(bcnv_state *s, const rugp_json *spec, rugp_err *err) {
    s->stage_root = rugp_path_join2(s->temp, rugp_path_name(s->output_dir));
    if (rugp_mkdir_py(s->stage_root, err) < 0) return -1;
    rugp_json *rows = rugp_json_new_array();
    for (size_t i = 0; i < s->volume_count; i++) {
        if (bcnv_stage_volume(s, &s->volumes[i], rows, err) < 0) {
            rugp_json_free(rows);
            return -1;
        }
    }
    if (bcnv_stats_unchanged(s, "source volume changed during staging", err) < 0) {
        rugp_json_free(rows);
        return -1;
    }
    rugp_json *game;
    if (rugp_pj_sub(spec, "game", &game, err) < 0) {
        rugp_json_free(rows);
        return -1;
    }
    rugp_sb text;
    rugp_sb_init(&text);
    rugp_json_dump_opts sorted = {0, 1, -1};
    rugp_json_dump(&text, spec, &sorted);
    if (rugp_py_utf8_encodable(text.data ? text.data : "", text.len, 0, err) < 0) {
        rugp_sb_free(&text);
        rugp_json_free(rows);
        return -1;
    }
    char hex[65];
    crsa_vm_digest(text.data ? text.data : "", text.len, hex);
    rugp_sb_free(&text);
    int64_t modified = 0;
    for (size_t i = 0; i < rows->u.array.len; i++)
        modified += rugp_json_get(rows->u.array.items[i], "staged")->u.boolean ? 1 : 0;
    size_t block_count = s->reports->u.array.len;
    rugp_json *report = rugp_json_new_object();
    rugp_json_obj_set(report, "schema", rugp_json_new_str("photon-crsa-native-volume-stage/v1"));
    rugp_json_obj_set(report, "game", rugp_pj_copy(game));
    rugp_json_obj_set(report, "transport", rugp_json_new_str("fixed_extent_volume_stage"));
    rugp_json_obj_set(report, "increment_sha256", rugp_json_new_str(hex));
    rugp_json_obj_set(report, "volumes", rows);
    rugp_json_obj_set(report, "blocks", s->reports);
    s->reports = NULL;
    rugp_json_obj_set(report, "block_count", rugp_json_new_int((int64_t)block_count));
    rugp_json_obj_set(report, "entry_count", rugp_json_new_int((int64_t)s->stable_id_count));
    rugp_json_obj_set(report, "modified_volume_count", rugp_json_new_int(modified));
    rugp_json_obj_set(report, "native_increment_validation", bcnv_validation());
    s->report = report;
    rugp_sb out;
    rugp_sb_init(&out);
    rugp_json_dump_opts pretty = {0, 0, 2};
    rugp_json_dump(&out, report, &pretty);
    rugp_sb_putc(&out, '\n');
    char *report_path = rugp_path_join2(s->stage_root, RUGP_BCNV_REPORT_NAME);
    int status = rugp_write_text_py(report_path, out.data, out.len, err);
    free(report_path);
    rugp_sb_free(&out);
    if (status < 0) return -1;
    return rugp_rename_py(s->stage_root, s->output_dir, err);
}

static int bcnv_build(bcnv_state *s, const rugp_json *spec, const char *source_arg, const char *output_arg, rugp_err *err) {
    rugp_json *value;
    if (rugp_pj_get(spec, "schema", &value, err) < 0) return -1;
    if (!rugp_pj_eq_str(value, "photon-crsa-native-increment/v1"))
        return rugp_fail(err, RUGP_E_VALUE, "unsupported native increment schema");
    if (rugp_pj_get(spec, "unit_size", &value, err) < 0) return -1;
    int unsupported = !value || !rugp_json_eq_int(value, 4);
    if (!unsupported) {
        if (rugp_pj_get(spec, "game", &value, err) < 0) return -1;
        unsupported = !(rugp_pj_eq_str(value, "pf") || rugp_pj_eq_str(value, "pm"));
    }
    if (unsupported) return rugp_fail(err, RUGP_E_VALUE, "unsupported Photon layout");
    if (rugp_pj_get(spec, "base_ruo_sha256", &value, err) < 0) return -1;
    if (!rugp_pj_is_none(value))
        return rugp_fail(err, RUGP_E_VALUE, "volume staging requires clean-volume inputs without an inherited RUO");
    if (bcnv_validate_locations(s, source_arg, output_arg, err) < 0) return -1;
    if (bcnv_volumes(s, spec, err) < 0) return -1;

    rugp_json *blocks, *empty = NULL;
    if (rugp_pj_get(spec, "blocks", &blocks, err) < 0) return -1;
    if (!blocks) blocks = empty = rugp_json_new_array();
    rugp_pj_iter it;
    int status = rugp_pj_iter_of(blocks, &it, err);
    s->reports = rugp_json_new_array();
    for (size_t i = 0; status == 0 && i < it.len; i++) status = bcnv_block(s, spec, it.items[i], i, err);
    rugp_pj_iter_free(&it);
    if (empty) rugp_json_free(empty);
    if (status < 0) return -1;
    if (!s->reports->u.array.len) return rugp_fail(err, RUGP_E_VALUE, "increment has no reviewed CRsa blocks");

    for (size_t i = 0; i < s->volume_count; i++) {
        bcnv_volume *volume = &s->volumes[i];
        qsort(volume->items, volume->item_count, sizeof *volume->items, bcnv_item_compare);
        uint64_t previous_end = 0;
        for (size_t k = 0; k < volume->item_count; k++) {
            if ((uint64_t)volume->items[k].position < previous_end) {
                rugp_sb sb;
                rugp_sb_init(&sb);
                rugp_sb_puts(&sb, "overlapping CRsa record extents: ");
                rugp_sb_put(&sb, volume->name->u.string.data, volume->name->u.string.len);
                return rugp_fail_sb(err, RUGP_E_VALUE, &sb);
            }
            previous_end = (uint64_t)volume->items[k].position + volume->items[k].before.len;
        }
    }
    if (bcnv_stats_unchanged(s, "source volume changed during build", err) < 0) return -1;

    char *parent = bcnv_parent(s->output_dir);
    char *prefix = rugp_strprintf(".%s-", rugp_path_name(s->output_dir));
    status = rugp_mkdtemp_py(parent, prefix, &s->temp, err);
    free(parent);
    free(prefix);
    if (status < 0) return -1;
    status = bcnv_stage(s, spec, err);
    rugp_rmtree_quiet(s->temp);
    return status;
}

int rugp_cmd_build_crsa_native_volume_patch(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_STORE, "--spec", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--source-dir", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--output-dir", NULL, 1, NULL, NULL, NULL},
    };
    rugp_argparser parser = {RUGP_BCNV_PROG, "Stage reviewed fixed-extent CRsa edits in new RIO volume copies.", specs,
                             sizeof specs / sizeof specs[0], NULL};
    int status = 0;
    if (rugp_args_parse(&parser, argc - 1, argv + 1, &status)) {
        rugp_args_free(&parser);
        return status;
    }
    rugp_arg_value *v = parser.values;
    rugp_err err = RUGP_ERR_INIT;
    rugp_sb text;
    rugp_sb_init(&text);
    rugp_json *spec = NULL;
    bcnv_state state;
    memset(&state, 0, sizeof state);
    int exit_code = 1;
    char *spec_path = rugp_path_display(v[0].value);
    if (rugp_read_text_utf8_py(spec_path, &text, &err) < 0 ||
        rugp_json_parse(text.data ? text.data : "", text.len, &spec, &err) < 0 ||
        bcnv_build(&state, spec, v[1].value, v[2].value, &err) < 0) {
        exit_code = rugp_uncaught(RUGP_BCNV_PROG, &err);
    } else {
        rugp_json *summary = rugp_json_new_object();
        rugp_json_obj_set(summary, "blocks", rugp_pj_copy(rugp_json_get(state.report, "block_count")));
        rugp_json_obj_set(summary, "entries", rugp_pj_copy(rugp_json_get(state.report, "entry_count")));
        rugp_json_obj_set(summary, "staged_volumes", rugp_pj_copy(rugp_json_get(state.report, "modified_volume_count")));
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
    }
    free(spec_path);
    if (spec) rugp_json_free(spec);
    bcnv_free(&state);
    rugp_sb_free(&text);
    rugp_err_clear(&err);
    rugp_args_free(&parser);
    return exit_code;
}
