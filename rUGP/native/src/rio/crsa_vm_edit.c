/* Port of rUGP/formats/rio/crsa_vm_edit.py; see crsa_vm_edit.h. */
#ifndef RUGP_RIO_CRSA_VM_EDIT_C
#define RUGP_RIO_CRSA_VM_EDIT_C

#include "crsa_vm_edit.h"
#include "crypto.h"
#include "crsa_vm_fields.h"
#include "crsa_vm_stream.h"
#include "../../include/rugp/pyjson.h"
#include "../../include/rugp/sha256.h"
#include "../../include/rugp/utf.h"
#include "../../include/rugp/fileio.h"

#include <errno.h>

/* ---------- hashes and text ---------- */

void crsa_vm_digest(const void *data, size_t size, char hex[65]) {
    rugp_sha256_hex_upper(data, size, hex);
}

void crsa_vm_u16_digest(const uint16_t *units, size_t n, char hex[65]) {
    uint8_t *raw = (uint8_t *)rugp_xmalloc(n * 2 + 1);
    for (size_t i = 0; i < n; i++) {
        raw[2 * i] = (uint8_t)units[i];
        raw[2 * i + 1] = (uint8_t)(units[i] >> 8);
    }
    rugp_sha256_hex_upper(raw, n * 2, hex);
    free(raw);
}

int crsa_vm_require_hash(const char *actual, const rugp_json *expected, const char *label, rugp_err *err) {
    rugp_sb upper;
    rugp_sb_init(&upper);
    if (rugp_pj_upper(expected, &upper, err) < 0) {
        rugp_sb_free(&upper);
        return -1;
    }
    int same = upper.len == strlen(actual) && (upper.len == 0 || memcmp(upper.data, actual, upper.len) == 0);
    rugp_sb_free(&upper);
    if (!same) return rugp_fail(err, RUGP_E_VALUE, "%s: source hash changed", label);
    return 0;
}

int crsa_vm_utf16_encode(const char *text, size_t len, uint16_t **units, size_t *n, rugp_err *err) {
    uint16_t *out = (uint16_t *)rugp_xmalloc((len + 1) * 2 * sizeof *out);
    size_t count = 0, i = 0, position = 0;
    while (i < len) {
        uint32_t c = rugp_wtf8_next(text, len, &i);
        if (c >= 0xD800 && c <= 0xDFFF) {
            free(out);
            return rugp_fail(err, RUGP_E_UNICODE_ENCODE,
                             "'utf-16-le' codec can't encode character '\\u%04x' in position %llu: surrogates not allowed",
                             (unsigned)c, (unsigned long long)position);
        }
        if (c >= 0x10000) {
            out[count++] = (uint16_t)(0xD800 | ((c - 0x10000) >> 10));
            out[count++] = (uint16_t)(0xDC00 | ((c - 0x10000) & 0x3FF));
        } else {
            out[count++] = (uint16_t)c;
        }
        position++;
    }
    *units = out;
    *n = count;
    return 0;
}

static int ce_units_equal(const uint16_t *a, size_t an, const uint16_t *b, size_t bn) {
    return an == bn && (an == 0 || memcmp(a, b, an * sizeof *a) == 0);
}

/* str.isprintable() and not str.isspace() for one str value */
static int ce_str_visible(const rugp_json *text) {
    size_t i = 0, len = text->u.string.len;
    int printable = 1, space = len > 0;
    while (i < len) {
        uint32_t c = rugp_wtf8_next(text->u.string.data, len, &i);
        if (!rugp_uc_isprintable(c)) printable = 0;
        if (!rugp_uc_isspace(c)) space = 0;
    }
    return printable && !space;
}

static int ce_str_contains(const rugp_json *text, const char *needle, size_t n) {
    for (size_t i = 0; i + n <= text->u.string.len; i++)
        if (memcmp(text->u.string.data + i, needle, n) == 0) return 1;
    return 0;
}

/* visible_target(text): the UTF-16 code units of the reviewed target. */
static int ce_visible_target(const rugp_json *text, uint16_t **units, size_t *n, rugp_err *err) {
    static const char nul[1] = {0};
    static const char joiner[3] = {(char)0xE2, (char)0x81, (char)0xA0};
    const char *invalid = "target requires visible text and no embedded NUL";
    *units = NULL;
    *n = 0;
    rugp_json_type type = text ? text->type : RUGP_JSON_NULL;
    if (type == RUGP_JSON_STRING) {
        if (ce_str_contains(text, nul, 1) || ce_str_contains(text, joiner, 3)) return rugp_fail(err, RUGP_E_VALUE, "%s", invalid);
        int any = 0;
        size_t i = 0, len = text->u.string.len;
        while (i < len && !any) {
            uint32_t c = rugp_wtf8_next(text->u.string.data, len, &i);
            any = rugp_uc_isprintable(c) && !rugp_uc_isspace(c);
        }
        if (!any) return rugp_fail(err, RUGP_E_VALUE, "%s", invalid);
        return crsa_vm_utf16_encode(text->u.string.data, len, units, n, err);
    }
    if (type != RUGP_JSON_ARRAY && type != RUGP_JSON_OBJECT)
        return rugp_fail(err, RUGP_E_TYPE, "argument of type '%s' is not iterable", rugp_py_type_name(text));
    /* `in` and iteration over a list (items) or a dict (keys), then .encode */
    rugp_pj_iter it;
    rugp_pj_iter_of(text, &it, err);
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < it.len; i++) {
            const rugp_json *item = it.items[i];
            if (item && item->type == RUGP_JSON_STRING &&
                ((pass == 0 && item->u.string.len == 1 && item->u.string.data[0] == 0) ||
                 (pass == 1 && item->u.string.len == 3 && memcmp(item->u.string.data, joiner, 3) == 0))) {
                rugp_pj_iter_free(&it);
                return rugp_fail(err, RUGP_E_VALUE, "%s", invalid);
            }
        }
    }
    int any = 0;
    for (size_t i = 0; i < it.len && !any; i++) {
        const rugp_json *item = it.items[i];
        if (!item || item->type != RUGP_JSON_STRING) {
            int result = rugp_fail(err, RUGP_E_ATTRIBUTE, "'%s' object has no attribute 'isprintable'", rugp_py_type_name(item));
            rugp_pj_iter_free(&it);
            return result;
        }
        any = ce_str_visible(item);
    }
    rugp_pj_iter_free(&it);
    if (!any) return rugp_fail(err, RUGP_E_VALUE, "%s", invalid);
    return rugp_fail(err, RUGP_E_ATTRIBUTE, "'%s' object has no attribute 'encode'", rugp_py_type_name(text));
}

/* ---------- editor state ---------- */

typedef struct ce_write {
    size_t start, end;
} ce_write;

typedef struct ce_change {
    size_t message_order;
    int language, field;
    uint32_t index;
} ce_change;

typedef struct ce_target {
    size_t message_order;
    int language, role;
    uint16_t *units;
    size_t n;
} ce_target;

typedef struct ce_span {
    uint64_t index, units;
} ce_span;

typedef struct ce_prefix_edit {
    uint64_t offset;
    uint32_t value;
} ce_prefix_edit;

typedef struct ce_seen {
    const rugp_json *action, *order;
} ce_seen;

typedef struct ce_ctx {
    const uint8_t *payload;
    size_t size;
    crsa_vm_parsed parsed;
    crsa_vm_inventory inv;
    size_t *message_order_of; /* native order - 1 -> message order (0: not CVmMsg3) */
    const uint8_t *original_pool;
    size_t original_len;
    rugp_sb pool;
    ce_change *changes;
    size_t nchanges;
    ce_target *targets;
    size_t ntargets;
    ce_write *writes;
    size_t nwrites;
    ce_prefix_edit *prefix;
    size_t nprefix;
    ce_span *spans;
    size_t nspans;
    uint64_t *claimed;
    size_t nclaimed;
    const rugp_json **ids;
    size_t nids;
    ce_seen *seen;
    size_t nseen;
    rugp_json *actions;
    rugp_err *err;
} ce_ctx;

#define CE_PUSH(array, count, item)                                                    \
    do {                                                                               \
        (array) = rugp_xrealloc((array), ((count) + 1) * sizeof *(array));             \
        (array)[(count)++] = (item);                                                   \
    } while (0)

static int ce_is_claimed(const ce_ctx *c, uint64_t offset) {
    for (size_t i = 0; i < c->nclaimed; i++)
        if (c->claimed[i] == offset) return 1;
    return 0;
}

static void ce_claim(ce_ctx *c, uint64_t offset) {
    if (!ce_is_claimed(c, offset)) CE_PUSH(c->claimed, c->nclaimed, offset);
}

static const crsa_vm_field_ref *ce_ref(const crsa_vm_inventory *inv, size_t order, int language, int role) {
    const crsa_vm_field_ref *found = NULL;
    for (size_t i = 0; i < inv->ref_count; i++) {
        const crsa_vm_field_ref *ref = &inv->refs[i];
        if (ref->command_order == order && ref->language == language && ref->role == role) found = ref;
    }
    return found;
}

static const crsa_vm_annotation *ce_annotation(const crsa_vm_inventory *inv, size_t order, int language) {
    const crsa_vm_annotation *found = NULL;
    for (size_t i = 0; i < inv->annotation_count; i++)
        if (inv->annotations[i].command_order == order && inv->annotations[i].language == language)
            found = &inv->annotations[i];
    return found;
}

/* annotations.get((order, language)) with a json language value */
static int ce_annotation_json(const ce_ctx *c, size_t order, const rugp_json *language, const crsa_vm_annotation **out) {
    *out = NULL;
    if (rugp_pj_hashable(language, c->err) < 0) return -1;
    for (int lang = 0; lang < 2; lang++) {
        if (!rugp_json_eq_int(language, lang)) continue;
        *out = ce_annotation(&c->inv, order, lang);
    }
    return 0;
}

static int ce_eq_json_int(const rugp_json *value, int64_t n) {
    return rugp_json_eq_int(value, n);
}

/* ---------- the nested helpers of edit_native_fields ---------- */

static int ce_index_edit(ce_ctx *c, size_t message_order, int language, int field, uint64_t new_index) {
    for (size_t i = 0; i < c->nchanges; i++)
        if (c->changes[i].message_order == message_order && c->changes[i].language == language && c->changes[i].field == field)
            return rugp_fail(c->err, RUGP_E_VALUE, "duplicate native field target");
    if (new_index > 0xFFFFFFFFu) return rugp_fail(c->err, RUGP_E_STRUCT, "'I' format requires 0 <= number <= 4294967295");
    const crsa_vm_message_command *command = &c->parsed.messages[message_order - 1];
    uint64_t offset = command->body_offset + 14 + (uint64_t)language * 12 + (uint64_t)field * 4;
    ce_prefix_edit edit = {offset, (uint32_t)new_index};
    CE_PUSH(c->prefix, c->nprefix, edit);
    ce_change change = {message_order, language, field, (uint32_t)new_index};
    CE_PUSH(c->changes, c->nchanges, change);
    return 0;
}

static int ce_overlaps(const ce_ctx *c, size_t start, size_t end) {
    for (size_t i = 0; i < c->nwrites; i++)
        if (!(end <= c->writes[i].start || start >= c->writes[i].end)) return 1;
    return 0;
}

static rugp_json *ce_placement(const char *kind, uint64_t index, uint64_t capacity, uint64_t target) {
    rugp_json *row = rugp_json_new_object();
    rugp_json_obj_set(row, "kind", rugp_json_new_str(kind));
    rugp_json_obj_set(row, "index", rugp_json_new_int((int64_t)index));
    rugp_json_obj_set(row, "capacity_units", rugp_json_new_int((int64_t)capacity));
    rugp_json_obj_set(row, "target_units", rugp_json_new_int((int64_t)target));
    return row;
}

static int ce_write_fixed(ce_ctx *c, uint64_t index, uint64_t capacity, const rugp_json *text, const char *placement,
                          rugp_json **out) {
    uint16_t *units;
    size_t n;
    *out = NULL;
    if (ce_visible_target(text, &units, &n, c->err) < 0) return -1;
    if (n > capacity) {
        free(units);
        return rugp_fail(c->err, RUGP_E_VALUE, "target exceeds native pool slot capacity");
    }
    uint64_t start = index * 2, end = start + (capacity + 1) * 2;
    if (!(start < end && end <= c->original_len)) {
        free(units);
        return rugp_fail(c->err, RUGP_E_VALUE, "fixed pool storage is outside the original pool");
    }
    if (ce_overlaps(c, (size_t)start, (size_t)end)) {
        free(units);
        return rugp_fail(c->err, RUGP_E_VALUE, "overlapping reviewed pool storage");
    }
    uint8_t *pool = (uint8_t *)c->pool.data;
    memset(pool + start, 0, (size_t)(end - start));
    for (size_t i = 0; i < n; i++) {
        pool[start + 2 * i] = (uint8_t)units[i];
        pool[start + 2 * i + 1] = (uint8_t)(units[i] >> 8);
    }
    free(units);
    ce_write write = {(size_t)start, (size_t)end};
    CE_PUSH(c->writes, c->nwrites, write);
    *out = ce_placement(placement, index, capacity, n);
    return 0;
}

static int ce_clear_fixed(ce_ctx *c, uint64_t index, uint64_t capacity) {
    uint64_t start = index * 2, end = start + (capacity + 1) * 2;
    if (!(start < end && end <= c->original_len))
        return rugp_fail(c->err, RUGP_E_VALUE, "cleared pool storage is outside the original pool");
    if (ce_overlaps(c, (size_t)start, (size_t)end)) return rugp_fail(c->err, RUGP_E_VALUE, "overlapping reviewed pool storage");
    memset(c->pool.data + start, 0, (size_t)(end - start));
    ce_write write = {(size_t)start, (size_t)end};
    CE_PUSH(c->writes, c->nwrites, write);
    return 0;
}

static int ce_write_append(ce_ctx *c, const rugp_json *text, rugp_json **out) {
    uint16_t *units;
    size_t n;
    *out = NULL;
    if (ce_visible_target(text, &units, &n, c->err) < 0) return -1;
    uint64_t index = c->pool.len / 2;
    size_t start = c->pool.len;
    for (size_t i = 0; i < n; i++) {
        rugp_sb_putc(&c->pool, (char)(uint8_t)units[i]);
        rugp_sb_putc(&c->pool, (char)(uint8_t)(units[i] >> 8));
    }
    rugp_sb_putc(&c->pool, '\0');
    rugp_sb_putc(&c->pool, '\0');
    free(units);
    ce_write write = {start, c->pool.len};
    CE_PUSH(c->writes, c->nwrites, write);
    *out = ce_placement("explicit_append", index, n, n);
    return 0;
}

/* returns 0 with *out NULL when no zero run fits (Python None) */
static int ce_allocate_zero_run(ce_ctx *c, const rugp_json *text, rugp_json **out) {
    uint16_t *units;
    size_t n;
    *out = NULL;
    if (ce_visible_target(text, &units, &n, c->err) < 0) return -1;
    free(units);
    uint64_t required = n + 1;
    ce_span *best = NULL;
    for (size_t i = 0; i < c->nspans; i++) {
        ce_span *span = &c->spans[i];
        if (span->units < required) continue;
        if (!best || span->units < best->units || (span->units == best->units && span->index < best->index)) best = span;
    }
    if (!best) return 0;
    uint64_t index = best->index;
    best->index += required;
    best->units -= required;
    return ce_write_fixed(c, index, required - 1, text, "unused_zero_run", out);
}

/* set(storage) == {names...} for a dict */
static int ce_keys_are(const rugp_json *storage, const char *const *names, size_t count) {
    if (storage->u.object.len != count) return 0;
    for (size_t i = 0; i < count; i++)
        if (!rugp_json_get(storage, names[i])) return 0;
    return 1;
}

static int ce_explicit_storage(ce_ctx *c, const rugp_json *entry, const rugp_json *text, rugp_json **out) {
    *out = NULL;
    const rugp_json *storage = rugp_json_get(entry, "storage");
    if (!rugp_json_truthy(storage))
        return rugp_fail(c->err, RUGP_E_VALUE, "target has no native pool storage; explicit storage contract required");
    rugp_json *kind = NULL;
    if (rugp_pj_get(storage, "kind", &kind, c->err) < 0) return -1;
    if (rugp_pj_eq_str(kind, "append")) {
        static const char *const names[] = {"kind"};
        if (!ce_keys_are(storage, names, 1)) return rugp_fail(c->err, RUGP_E_VALUE, "unexpected append storage fields");
        return ce_write_append(c, text, out);
    }
    if (!rugp_pj_eq_str(kind, "reuse_unclaimed_cell"))
        return rugp_fail(c->err, RUGP_E_VALUE, "unsupported native pool storage contract");
    static const char *const names[] = {"kind", "index", "sha256", "capacity_units"};
    if (!ce_keys_are(storage, names, 4)) return rugp_fail(c->err, RUGP_E_VALUE, "incomplete unclaimed-cell storage contract");
    const rugp_json *wanted = rugp_json_get(storage, "index");
    if (rugp_pj_hashable(wanted, c->err) < 0) return -1;
    const crsa_vm_cell *cell = NULL;
    for (size_t i = 0; i < c->inv.unclaimed_count && !cell; i++)
        if (ce_eq_json_int(wanted, (int64_t)c->inv.unclaimed[i]->index)) cell = c->inv.unclaimed[i];
    if (!cell || ce_is_claimed(c, cell->offset))
        return rugp_fail(c->err, RUGP_E_VALUE, "reviewed orphan cell is no longer unclaimed");
    uint64_t capacity = cell->text_len;
    if (!ce_eq_json_int(rugp_json_get(storage, "capacity_units"), (int64_t)capacity))
        return rugp_fail(c->err, RUGP_E_VALUE, "reviewed orphan cell capacity changed");
    char hex[65];
    crsa_vm_u16_digest(cell->text, cell->text_len, hex);
    if (crsa_vm_require_hash(hex, rugp_json_get(storage, "sha256"), "reviewed orphan cell", c->err) < 0) return -1;
    ce_claim(c, cell->offset);
    return ce_write_fixed(c, cell->index, capacity, text, "reviewed_unclaimed_cell", out);
}

static int ce_text_hash_check(ce_ctx *c, const crsa_vm_field_ref *ref, const rugp_json *entry, const char *key,
                              const char *label) {
    char hex[65];
    crsa_vm_u16_digest(ref->text, ref->text_len, hex);
    rugp_json *expected;
    if (rugp_pj_sub(entry, key, &expected, c->err) < 0) return -1;
    return crsa_vm_require_hash(hex, expected, label, c->err);
}

static int ce_bind_message(ce_ctx *c, size_t order, const rugp_json *entry, const crsa_vm_field_ref **source,
                           const crsa_vm_field_ref **display) {
    *source = ce_ref(&c->inv, order, 0, 0);
    *display = ce_ref(&c->inv, order, 1, 0);
    if (ce_text_hash_check(c, *source, entry, "source_message_sha256", "source message") < 0) return -1;
    if (ce_text_hash_check(c, *display, entry, "display_message_sha256", "display message") < 0) return -1;
    rugp_json *value;
    if (rugp_pj_sub(entry, "source_message_index", &value, c->err) < 0) return -1;
    int changed = !ce_eq_json_int(value, (*source)->index);
    if (!changed) {
        if (rugp_pj_sub(entry, "display_message_index", &value, c->err) < 0) return -1;
        changed = !ce_eq_json_int(value, (*display)->index);
    }
    if (changed) return rugp_fail(c->err, RUGP_E_VALUE, "message index binding changed");
    return 0;
}

static int ce_bind_annotation(ce_ctx *c, size_t order, const rugp_json *expected, const crsa_vm_annotation **out) {
    *out = NULL;
    rugp_json *language, *value;
    if (rugp_pj_sub(expected, "language", &language, c->err) < 0) return -1;
    const crsa_vm_annotation *annotation;
    if (ce_annotation_json(c, order, language, &annotation) < 0) return -1;
    if (!annotation) return rugp_fail(c->err, RUGP_E_VALUE, "annotation has no structurally recovered owner");
    char hex[65];
    crsa_vm_u16_digest(annotation->cell->text, annotation->cell->text_len, hex);
    if (rugp_pj_sub(expected, "sha256", &value, c->err) < 0) return -1;
    if (crsa_vm_require_hash(hex, value, "annotation", c->err) < 0) return -1;
    int changed = 0;
    if (rugp_pj_sub(expected, "native_index", &value, c->err) < 0) return -1;
    changed = !ce_eq_json_int(value, annotation->native_index);
    if (!changed) {
        if (rugp_pj_sub(expected, "cell_offset", &value, c->err) < 0) return -1;
        changed = !ce_eq_json_int(value, (int64_t)annotation->cell->offset);
    }
    if (!changed) {
        if (rugp_pj_sub(expected, "index_field_offset", &value, c->err) < 0) return -1;
        changed = !ce_eq_json_int(value, (int64_t)annotation->index_field_offset);
    }
    if (!changed) {
        if (rugp_pj_sub(expected, "binding", &value, c->err) < 0) return -1;
        changed = !rugp_pj_eq_str(value, annotation->binding);
    }
    if (changed) return rugp_fail(c->err, RUGP_E_VALUE, "annotation ownership binding changed");
    rugp_sb prefix;
    rugp_sb_init(&prefix);
    rugp_sb_printf(&prefix, "command_%llu:language_", (unsigned long long)order);
    rugp_py_str(&prefix, language);
    rugp_sb_puts(&prefix, ":annotation:");
    int conflict = 0;
    for (size_t i = 0; i < c->inv.issue_count && !conflict; i++) {
        const char *issue = c->inv.issues[i];
        conflict = strncmp(issue, prefix.data, prefix.len) == 0 && strstr(issue, "conflicts") != NULL;
    }
    rugp_sb_free(&prefix);
    if (conflict) return rugp_fail(c->err, RUGP_E_VALUE, "conflicting annotation ownership");
    *out = annotation;
    return 0;
}

static void ce_set_target(ce_ctx *c, size_t message_order, int language, int role, const uint16_t *units, size_t n) {
    for (size_t i = 0; i < c->ntargets; i++) {
        ce_target *t = &c->targets[i];
        if (t->message_order == message_order && t->language == language && t->role == role) {
            free(t->units);
            t->units = (uint16_t *)rugp_xmemdup(units, (n ? n : 1) * sizeof *units);
            t->n = n;
            return;
        }
    }
    ce_target t = {message_order, language, role, (uint16_t *)rugp_xmemdup(units, (n ? n : 1) * sizeof *units), n};
    CE_PUSH(c->targets, c->ntargets, t);
}

static int ce_set_target_json(ce_ctx *c, size_t message_order, int language, int role, const rugp_json *text) {
    uint16_t *units;
    size_t n;
    if (crsa_vm_utf16_encode(text->u.string.data, text->u.string.len, &units, &n, c->err) < 0) return -1;
    ce_set_target(c, message_order, language, role, units, n);
    free(units);
    return 0;
}

/* parse_annotation(text) on code units; keys contained in the display text */
static int ce_pairs_in(const uint16_t *text, const crsa_vm_annotation_pair *pairs, ptrdiff_t count,
                       const crsa_vm_field_ref *display) {
    for (ptrdiff_t k = 0; k < count; k++)
        if (!crsa_vm_u16_contains(display->text, display->text_len, text + pairs[k].key_start, pairs[k].key_len)) return 0;
    return 1;
}

/* ---------- one reviewed entry ---------- */

static int ce_entry(ce_ctx *c, const rugp_json *entry) {
    rugp_json *value, *value2;
    if (rugp_pj_get(entry, "status", &value, c->err) < 0) return -1;
    int resolved = rugp_pj_eq_str(value, "reviewed");
    if (resolved) {
        if (rugp_pj_get(entry, "review_status", &value, c->err) < 0) return -1;
        resolved = rugp_pj_eq_str(value, "keep") || rugp_pj_eq_str(value, "revise");
    }
    if (!resolved) return rugp_fail(c->err, RUGP_E_VALUE, "native writer requires resolved, reviewed entries");
    rugp_json *stable_id;
    if (rugp_pj_sub(entry, "stable_id", &stable_id, c->err) < 0) return -1;
    if (rugp_pj_hashable(stable_id, c->err) < 0) return -1;
    for (size_t i = 0; i < c->nids; i++)
        if (rugp_pj_same(c->ids[i], stable_id)) return rugp_fail(c->err, RUGP_E_VALUE, "duplicate stable ID");
    CE_PUSH(c->ids, c->nids, stable_id);
    rugp_json *action, *order_value;
    if (rugp_pj_sub(entry, "action", &action, c->err) < 0) return -1;
    if (rugp_pj_sub(entry, "command_order", &order_value, c->err) < 0) return -1;
    rugp_json *one = rugp_json_new_int(1), *count = rugp_json_new_int((int64_t)c->parsed.info_count);
    int inside = 0;
    int status = rugp_pj_cmp_le_lt(one, order_value, 0, &inside, c->err);
    if (status == 0 && inside) status = rugp_pj_cmp_le_lt(order_value, count, 0, &inside, c->err);
    rugp_json_free(one);
    rugp_json_free(count);
    if (status < 0) return -1;
    if (!inside) return rugp_fail(c->err, RUGP_E_VALUE, "command order outside stream");
    if (order_value->type == RUGP_JSON_FLOAT)
        return rugp_fail(c->err, RUGP_E_TYPE, "list indices must be integers or slices, not float");
    size_t order = order_value->type == RUGP_JSON_BOOL ? (size_t)order_value->u.boolean : (size_t)order_value->u.integer.value;
    const crsa_vm_command_info *command = &c->parsed.infos[order - 1];
    if (rugp_pj_sub(entry, "command_target", &value, c->err) < 0) return -1;
    if (!ce_eq_json_int(value, command->target)) return rugp_fail(c->err, RUGP_E_VALUE, "native command target changed");
    if (rugp_pj_hashable(action, c->err) < 0) return -1;
    for (size_t i = 0; i < c->nseen; i++)
        if (rugp_pj_same(c->seen[i].action, action) && rugp_pj_same(c->seen[i].order, order_value))
            return rugp_fail(c->err, RUGP_E_VALUE, "duplicate action on native command");
    ce_seen seen = {action, order_value};
    CE_PUSH(c->seen, c->nseen, seen);

    int replace = rugp_pj_eq_str(action, "replace_display_message");
    int display_annotation = rugp_pj_eq_str(action, "set_display_annotation");
    int repair = rugp_pj_eq_str(action, "repair_source_annotation");
    if (!(replace || display_annotation || repair)) {
        rugp_sb sb;
        rugp_sb_init(&sb);
        rugp_sb_puts(&sb, "unsupported native edit action: ");
        rugp_py_str(&sb, action);
        return rugp_fail_sb(c->err, RUGP_E_VALUE, &sb);
    }
    if (!command->is_msg3) return rugp_fail(c->err, RUGP_E_VALUE, "not a message command");
    size_t message_order = c->message_order_of[order - 1];
    const crsa_vm_field_ref *source, *display;
    if (ce_bind_message(c, message_order, entry, &source, &display) < 0) return -1;
    rugp_json *placement = NULL;
    if (replace) {
        rugp_json *target;
        if (rugp_pj_sub(entry, "target_text", &target, c->err) < 0) return -1;
        uint16_t *raw;
        size_t n;
        if (ce_visible_target(target, &raw, &n, c->err) < 0) return -1;
        /* [c for c in target if ord(c) < 32] != [c for c in display.text if ord(c) < 32] */
        size_t i = 0, j = 0;
        int same = 1;
        for (;;) {
            while (i < n && raw[i] >= 32) i++;
            while (j < display->text_len && display->text[j] >= 32) j++;
            if (i == n || j == display->text_len) {
                same = i == n && j == display->text_len;
                break;
            }
            if (raw[i] != display->text[j]) {
                same = 0;
                break;
            }
            i++;
            j++;
        }
        if (!same) {
            free(raw);
            return rugp_fail(c->err, RUGP_E_VALUE, "display control sequence changed");
        }
        const crsa_vv *display_record = command->first_records[1];
        const crsa_vv *const *items = (const crsa_vv *const *)display_record->u.seq.items;
        if (items[1]->u.num != 0 || items[2]->u.num != 0) {
            free(raw);
            return rugp_fail(c->err, RUGP_E_VALUE, "message replacement with auxiliaries needs an explicit combined contract");
        }
        const crsa_vm_cell *cell = display->cell;
        if (!cell || display->error || !display->at_cell_start) {
            free(raw);
            return rugp_fail(c->err, RUGP_E_VALUE, "display message has no complete native slot");
        }
        uint64_t capacity = cell->text_len;
        free(raw);
        if (n <= capacity) {
            if (ce_write_fixed(c, cell->index, capacity, target, "native_display_message_slot", &placement) < 0) return -1;
        } else {
            if (ce_allocate_zero_run(c, target, &placement) < 0) return -1;
            if (!placement && ce_explicit_storage(c, entry, target, &placement) < 0) return -1;
            int64_t index = rugp_json_get(placement, "index")->u.integer.value;
            if (ce_index_edit(c, message_order, 1, 0, (uint64_t)index) < 0) {
                rugp_json_free(placement);
                return -1;
            }
        }
        if (ce_set_target_json(c, message_order, 1, 0, target) < 0) {
            rugp_json_free(placement);
            return -1;
        }
    } else if (repair) {
        if (rugp_pj_sub(entry, "annotation_source", &value, c->err) < 0) return -1;
        const crsa_vm_annotation *annotation;
        if (ce_bind_annotation(c, message_order, value, &annotation) < 0) return -1;
        int all = 1;
        for (size_t k = 0; k < annotation->entry_count; k++) all = all && annotation->keys_in_message[k];
        if (annotation->language != 0 || !all)
            return rugp_fail(c->err, RUGP_E_VALUE, "source annotation keys do not bind to the source message");
        if (ce_index_edit(c, message_order, 0, 1, annotation->cell->index) < 0) return -1;
        ce_set_target(c, message_order, 0, 1, annotation->cell->text, annotation->cell->text_len);
    } else {
        rugp_json *sources;
        if (rugp_pj_sub(entry, "annotation_sources", &sources, c->err) < 0) return -1;
        if (!rugp_json_truthy(sources))
            return rugp_fail(c->err, RUGP_E_VALUE, "display annotation needs a source provenance binding");
        rugp_pj_iter it;
        if (rugp_pj_iter_of(sources, &it, c->err) < 0) return -1;
        for (size_t k = 0; k < it.len; k++) {
            const crsa_vm_annotation *ignored;
            if (ce_bind_annotation(c, message_order, it.items[k], &ignored) < 0) {
                rugp_pj_iter_free(&it);
                return -1;
            }
        }
        rugp_pj_iter_free(&it);
        const crsa_vv *display_record = command->first_records[1];
        int64_t current_aux = ((const crsa_vv *const *)display_record->u.seq.items)[1]->u.num;
        if (rugp_pj_sub(entry, "display_annotation_index", &value, c->err) < 0) return -1;
        if (!ce_eq_json_int(value, current_aux)) return rugp_fail(c->err, RUGP_E_VALUE, "display annotation index changed");
        if (current_aux) {
            if (rugp_pj_sub(entry, "annotation_sources", &sources, c->err) < 0) return -1;
            if (rugp_pj_iter_of(sources, &it, c->err) < 0) return -1;
            int any = 0;
            for (size_t k = 0; k < it.len && !any; k++) {
                if (rugp_pj_sub(it.items[k], "language", &value2, c->err) < 0) {
                    rugp_pj_iter_free(&it);
                    return -1;
                }
                any = ce_eq_json_int(value2, 1);
            }
            rugp_pj_iter_free(&it);
            if (!any) return rugp_fail(c->err, RUGP_E_VALUE, "existing display annotation must be explicitly reviewed");
        }
        rugp_json *target;
        if (rugp_pj_sub(entry, "target_text", &target, c->err) < 0) return -1;
        uint16_t *raw;
        size_t n;
        if (ce_visible_target(target, &raw, &n, c->err) < 0) return -1;
        crsa_vm_annotation_pair *pairs = NULL;
        ptrdiff_t pair_count = crsa_vm_parse_annotation(raw, n, &pairs);
        if (pair_count <= 0 || !ce_pairs_in(raw, pairs, pair_count, display)) {
            free(pairs);
            free(raw);
            return rugp_fail(c->err, RUGP_E_VALUE, "annotation key absent from current display message");
        }
        for (ptrdiff_t a = 0; a < pair_count; a++) {
            for (ptrdiff_t b = a + 1; b < pair_count; b++) {
                if (ce_units_equal(raw + pairs[a].key_start, pairs[a].key_len, raw + pairs[b].key_start, pairs[b].key_len)) {
                    free(pairs);
                    free(raw);
                    return rugp_fail(c->err, RUGP_E_VALUE, "duplicate annotation keys");
                }
            }
        }
        free(pairs);
        const crsa_vm_annotation *destination = ce_annotation(&c->inv, message_order, 1);
        const crsa_vm_cell *destination_cell = destination ? destination->cell : NULL;
        if (!destination_cell) {
            const crsa_vm_cell *display_cell = display->cell;
            const crsa_vm_cell *neighbor = display_cell ? crsa_vm_cell_at(&c->inv, display_cell->end) : NULL;
            crsa_vm_annotation_pair *neighbor_pairs = NULL;
            ptrdiff_t neighbor_count = neighbor ? crsa_vm_parse_annotation(neighbor->text, neighbor->text_len, &neighbor_pairs) : -1;
            if (neighbor_count > 0 && !ce_is_claimed(c, neighbor->offset) &&
                ce_pairs_in(neighbor->text, neighbor_pairs, neighbor_count, display))
                destination_cell = neighbor;
            free(neighbor_pairs);
        }
        if (destination_cell) {
            uint64_t capacity = destination_cell->text_len;
            if (n <= capacity) {
                ce_claim(c, destination_cell->offset);
                if (ce_write_fixed(c, destination_cell->index, capacity, target, "native_display_annotation_slot", &placement) < 0) {
                    free(raw);
                    return -1;
                }
            } else {
                ce_claim(c, destination_cell->offset);
                if (ce_clear_fixed(c, destination_cell->index, capacity) < 0) {
                    free(raw);
                    return -1;
                }
            }
        }
        free(raw);
        if (!placement && ce_allocate_zero_run(c, target, &placement) < 0) return -1;
        if (!placement && ce_explicit_storage(c, entry, target, &placement) < 0) return -1;
        int64_t index = rugp_json_get(placement, "index")->u.integer.value;
        if (ce_index_edit(c, message_order, 1, 1, (uint64_t)index) < 0 || ce_set_target_json(c, message_order, 1, 1, target) < 0) {
            rugp_json_free(placement);
            return -1;
        }
    }
    rugp_json *report = rugp_json_new_object();
    rugp_json_obj_set(report, "stable_id", rugp_pj_copy(stable_id));
    rugp_json_obj_set(report, "action", rugp_pj_copy(action));
    rugp_json_obj_set(report, "command_order", rugp_pj_copy(order_value));
    if (placement) rugp_json_obj_set(report, "storage", placement);
    rugp_json_arr_push(c->actions, report);
    return 0;
}

/* ---------- edit_native_fields ---------- */

static int ce_prefix_compare(const void *left, const void *right) {
    const ce_prefix_edit *a = (const ce_prefix_edit *)left, *b = (const ce_prefix_edit *)right;
    return a->offset < b->offset ? -1 : (a->offset > b->offset ? 1 : 0);
}

static int ce_ref_text_equal(const crsa_vm_field_ref *ref, const uint16_t *units, size_t n) {
    return ref->has_text && ce_units_equal(ref->text, ref->text_len, units, n);
}

static int ce_finish(ce_ctx *c, const rugp_json *game, crsa_vm_edit_result *result) {
    rugp_err *err = c->err;
    uint64_t base = c->inv.base;
    if (c->pool.len / 2 > 0xFFFFFFFFu) return rugp_fail(err, RUGP_E_VALUE, "native pool exceeds 32-bit code-unit length");
    /* _splice(payload[:base - 4], prefix_edits) */
    rugp_sb out;
    rugp_sb_init(&out);
    rugp_sb_put(&out, c->payload, (size_t)(base - 4));
    qsort(c->prefix, c->nprefix, sizeof *c->prefix, ce_prefix_compare);
    uint64_t cursor = 0;
    for (size_t i = 0; i < c->nprefix; i++) {
        uint64_t start = c->prefix[i].offset, end = start + 4;
        if (!(cursor <= start && end <= base - 4)) {
            rugp_sb_free(&out);
            return rugp_fail(err, RUGP_E_VALUE, "overlapping or out-of-range native edits");
        }
        rugp_put_le32((uint8_t *)out.data + start, c->prefix[i].value);
        cursor = end;
    }
    size_t prefix_len = out.len;
    uint8_t count[4];
    rugp_put_le32(count, (uint32_t)(c->pool.len / 2));
    rugp_sb_put(&out, count, 4);
    rugp_sb_put(&out, c->pool.data, c->pool.len);
    rugp_sb_put(&out, c->payload + c->inv.end, c->size - (size_t)c->inv.end);

    crsa_vm_parsed after;
    if (crsa_vm_parse((const uint8_t *)out.data, out.len, game->u.string.data, &after, err) < 0) {
        rugp_sb_free(&out);
        return -1;
    }
    const crsa_vm_parsed *before = &c->parsed;
    const char *changed_key = NULL;
    if (before->version != after.version) changed_key = "version";
    else if (before->allocation != after.allocation) changed_key = "allocation";
    else if (before->metadata != after.metadata) changed_key = "metadata";
    else if (before->command_count != after.command_count) changed_key = "command_count";
    else if (!crsa_vm_classes_equal(before, &after)) changed_key = "classes";
    else if (before->cache_entries != after.cache_entries) changed_key = "cache_entries";
    else if (before->suffix_refs != after.suffix_refs) changed_key = "suffix_refs";
    else if (before->zero_padding != after.zero_padding) changed_key = "zero_padding";
    int failed = 0;
    if (changed_key) {
        rugp_fail(err, RUGP_E_VALUE, "native metadata changed: %s", changed_key);
        failed = 1;
    }
    if (!failed && crsa_vv_semantic_check(c->parsed.commands, err) < 0) failed = 1;
    if (!failed) {
        /* expected_commands[...]["fields"]["first_records"][language][field] = index */
        for (size_t i = 0; i < c->nchanges; i++) {
            const ce_change *change = &c->changes[i];
            size_t native = 0;
            while (c->message_order_of[native] != change->message_order) native++;
            crsa_vv *record = c->parsed.infos[native].first_records[change->language];
            ((crsa_vv **)record->u.seq.items)[change->field]->u.num = change->index;
        }
        if (crsa_vv_semantic_check(after.commands, err) < 0) failed = 1;
    }
    if (!failed && !crsa_vv_semantic_equal(c->parsed.commands, after.commands)) {
        rugp_fail(err, RUGP_E_VALUE, "non-target native command semantics changed");
        failed = 1;
    }
    if (!failed && !crsa_vv_semantic_equal(c->parsed.strings, after.strings)) {
        rugp_fail(err, RUGP_E_VALUE, "non-target CString changed");
        failed = 1;
    }
    if (!failed) {
        size_t tail = c->size - (size_t)c->inv.end;
        if (out.len - after.pool_end != tail || memcmp(out.data + after.pool_end, c->payload + c->inv.end, tail) != 0) {
            rugp_fail(err, RUGP_E_VALUE, "native suffix changed");
            failed = 1;
        }
    }
    if (!failed) {
        const uint8_t *now = (const uint8_t *)out.data + after.pool_base;
        size_t available = out.len - (size_t)after.pool_base;
        size_t n = c->original_len < available ? c->original_len : available;
        unsigned char *allowed = (unsigned char *)rugp_xcalloc(c->original_len + 1, 1);
        for (size_t i = 0; i < c->nwrites; i++)
            for (size_t k = c->writes[i].start; k < c->writes[i].end && k < c->original_len; k++) allowed[k] = 1;
        for (size_t k = 0; k < n && !failed; k++)
            if (c->original_pool[k] != now[k] && !allowed[k]) failed = 1;
        free(allowed);
        if (failed) rugp_fail(err, RUGP_E_VALUE, "unreviewed original pool byte changed");
    }
    crsa_vm_inventory fresh;
    memset(&fresh, 0, sizeof fresh);
    if (!failed && crsa_vm_inventory_build((const uint8_t *)out.data, out.len, after.messages, after.message_count,
                                           after.pool_base, &fresh, err) < 0)
        failed = 1;
    if (!failed) {
        const crsa_vm_inventory *old = &c->inv;
        for (size_t i = 0; i < old->ref_count && !failed; i++) {
            const crsa_vm_field_ref *before_ref = &old->refs[i];
            /* refs is a dict: only the last reference with this identity counts */
            if (ce_ref(old, before_ref->command_order, before_ref->language, before_ref->role) != before_ref) continue;
            const crsa_vm_field_ref *now = ce_ref(&fresh, before_ref->command_order, before_ref->language, before_ref->role);
            const ce_change *change = NULL;
            for (size_t k = 0; k < c->nchanges; k++)
                if (c->changes[k].message_order == before_ref->command_order && c->changes[k].language == before_ref->language &&
                    c->changes[k].field == before_ref->role)
                    change = &c->changes[k];
            const ce_target *target = NULL;
            for (size_t k = 0; k < c->ntargets; k++)
                if (c->targets[k].message_order == before_ref->command_order && c->targets[k].language == before_ref->language &&
                    c->targets[k].role == before_ref->role)
                    target = &c->targets[k];
            if (target) {
                uint32_t expected_index = change ? change->index : before_ref->index;
                if (!now || now->index != expected_index || !ce_ref_text_equal(now, target->units, target->n)) {
                    rugp_fail(err, RUGP_E_VALUE, "reviewed pool reference did not receive its target");
                    failed = 1;
                }
            } else if (!change) {
                int same = now && now->index == before_ref->index && now->has_text == before_ref->has_text &&
                           (!now->has_text || ce_units_equal(now->text, now->text_len, before_ref->text, before_ref->text_len));
                if (!same) {
                    rugp_fail(err, RUGP_E_VALUE, "unrelated pool reference changed");
                    failed = 1;
                }
            }
        }
    }
    if (!failed) {
        /* set(new_refs) == set(refs) | set(target_ref_text) */
        int same = 1;
        for (size_t i = 0; i < fresh.ref_count && same; i++) {
            const crsa_vm_field_ref *ref = &fresh.refs[i];
            int known = ce_ref(&c->inv, ref->command_order, ref->language, ref->role) != NULL;
            for (size_t k = 0; k < c->ntargets && !known; k++)
                known = c->targets[k].message_order == ref->command_order && c->targets[k].language == ref->language &&
                        c->targets[k].role == ref->role;
            same = known;
        }
        for (size_t i = 0; i < c->inv.ref_count && same; i++) {
            const crsa_vm_field_ref *ref = &c->inv.refs[i];
            same = ce_ref(&fresh, ref->command_order, ref->language, ref->role) != NULL;
        }
        for (size_t k = 0; k < c->ntargets && same; k++)
            same = ce_ref(&fresh, c->targets[k].message_order, c->targets[k].language, c->targets[k].role) != NULL;
        if (!same) {
            rugp_fail(err, RUGP_E_VALUE, "unexpected pool reference identity changed");
            failed = 1;
        }
    }
    for (size_t i = 0; i < c->nchanges && !failed; i++) {
        const ce_change *change = &c->changes[i];
        const crsa_vm_field_ref *ref = ce_ref(&fresh, change->message_order, change->language, change->field);
        if (ref->error || !ref->at_cell_start) {
            rugp_fail(err, RUGP_E_VALUE, "edited reference does not point to a complete pool cell");
            failed = 1;
            break;
        }
        if (change->field == 1) {
            const crsa_vm_annotation *ann = NULL;
            for (size_t k = 0; k < fresh.annotation_count && !ann; k++)
                if (fresh.annotations[k].command_order == change->message_order && fresh.annotations[k].language == change->language)
                    ann = &fresh.annotations[k];
            if (!ann) {
                rugp_fail(err, RUGP_E_STOP_ITERATION, "");
                failed = 1;
                break;
            }
            int all = 1;
            for (size_t k = 0; k < ann->entry_count; k++) all = all && ann->keys_in_message[k];
            if (strcmp(ann->binding, "exact_native_reference") != 0 || !all) {
                rugp_fail(err, RUGP_E_VALUE, "edited annotation did not bind exactly");
                failed = 1;
            }
        }
    }
    for (size_t k = 0; k < c->ntargets && !failed; k++) {
        const ce_target *target = &c->targets[k];
        const crsa_vm_field_ref *ref = ce_ref(&fresh, target->message_order, target->language, target->role);
        if (!ce_ref_text_equal(ref, target->units, target->n)) {
            rugp_fail(err, RUGP_E_VALUE, "reviewed target text changed during native readback");
            failed = 1;
        }
    }
    crsa_vm_inventory_free(&fresh);
    crsa_vm_parsed_free(&after);
    if (failed) {
        rugp_sb_free(&out);
        return -1;
    }

    int64_t changed_indices = 0;
    for (size_t i = 0; i < c->nchanges; i++) {
        const ce_change *change = &c->changes[i];
        if (c->parsed.messages[change->message_order - 1].first_records[change->language][change->field] != change->index)
            changed_indices++;
    }
    rugp_json *placements = rugp_json_new_object();
    for (size_t i = 0; i < c->actions->u.array.len; i++) {
        const rugp_json *storage = rugp_json_get(c->actions->u.array.items[i], "storage");
        if (!storage) continue;
        const rugp_json *kind = rugp_json_get(storage, "kind");
        const rugp_json *seen = rugp_json_get(placements, kind->u.string.data);
        rugp_json_obj_set(placements, kind->u.string.data, rugp_json_new_int(seen ? seen->u.integer.value + 1 : 1));
    }
    char before_hex[65], after_hex[65];
    crsa_vm_digest(c->payload, c->size, before_hex);
    crsa_vm_digest(out.data, out.len, after_hex);
    uint64_t new_units = c->pool.len / 2;
    rugp_json *report = rugp_json_new_object();
    rugp_json_obj_set(report, "before_sha256", rugp_json_new_str(before_hex));
    rugp_json_obj_set(report, "after_sha256", rugp_json_new_str(after_hex));
    rugp_json_obj_set(report, "commands", rugp_json_new_int(c->parsed.command_count));
    rugp_json_obj_set(report, "actions", c->actions);
    c->actions = NULL;
    rugp_json_obj_set(report, "changed_indices", rugp_json_new_int(changed_indices));
    rugp_json_obj_set(report, "changed_cstrings", rugp_json_new_int(0));
    rugp_json_obj_set(report, "old_pool_units", rugp_json_new_int(c->inv.declared_units));
    rugp_json_obj_set(report, "new_pool_units", rugp_json_new_int((int64_t)new_units));
    rugp_json_obj_set(report, "appended_pool_units", rugp_json_new_int((int64_t)new_units - (int64_t)c->inv.declared_units));
    rugp_json_obj_set(report, "storage_placements", placements);
    rugp_json_obj_set(report, "serialized_prefix_delta", rugp_json_new_int((int64_t)prefix_len - (int64_t)(base - 4)));
    rugp_json *validation = rugp_json_new_object();
    rugp_json_obj_set(validation, "full_native_readback", rugp_json_new_bool(1));
    rugp_json_obj_set(validation, "non_target_command_semantics_preserved", rugp_json_new_bool(1));
    rugp_json_obj_set(validation, "only_reviewed_pool_storage_changed", rugp_json_new_bool(1));
    rugp_json_obj_set(validation, "pool_size_preserved", rugp_json_new_bool(c->pool.len == c->original_len));
    rugp_json_obj_set(validation, "all_source_messages_preserved", rugp_json_new_bool(1));
    rugp_json_obj_set(validation, "suffix_and_voices_preserved", rugp_json_new_bool(1));
    rugp_json_obj_set(validation, "edited_annotation_keys_bound", rugp_json_new_bool(1));
    rugp_json_obj_set(report, "validation", validation);
    result->payload = out;
    result->report = report;
    return 0;
}

static void ce_free(ce_ctx *c) {
    crsa_vm_parsed_free(&c->parsed);
    crsa_vm_inventory_free(&c->inv);
    free(c->message_order_of);
    rugp_sb_free(&c->pool);
    free(c->changes);
    for (size_t i = 0; i < c->ntargets; i++) free(c->targets[i].units);
    free(c->targets);
    free(c->writes);
    free(c->prefix);
    free(c->spans);
    free(c->claimed);
    free(c->ids);
    free(c->seen);
    if (c->actions) rugp_json_free(c->actions);
}

int crsa_vm_edit_native_fields(const uint8_t *payload, size_t size, const rugp_json *game, const rugp_json *entries,
                               const rugp_json *expected_sha256, crsa_vm_edit_result *result, rugp_err *err) {
    memset(result, 0, sizeof *result);
    rugp_sb_init(&result->payload);
    char hex[65];
    crsa_vm_digest(payload, size, hex);
    if (crsa_vm_require_hash(hex, expected_sha256, "CRsa payload", err) < 0) return -1;
    if (rugp_pj_hashable(game, err) < 0) return -1;
    if (!(rugp_pj_eq_str(game, "pf") || rugp_pj_eq_str(game, "pm")))
        return rugp_fail(err, RUGP_E_VALUE, "unsupported native game");
    if (!rugp_json_truthy(entries)) return rugp_fail(err, RUGP_E_VALUE, "no reviewed native edits");

    ce_ctx c;
    memset(&c, 0, sizeof c);
    c.payload = payload;
    c.size = size;
    c.err = err;
    rugp_sb_init(&c.pool);
    if (crsa_vm_parse(payload, size, game->u.string.data, &c.parsed, err) < 0) return -1;
    if (crsa_vm_inventory_build(payload, size, c.parsed.messages, c.parsed.message_count, c.parsed.pool_base, &c.inv, err) < 0) {
        crsa_vm_parsed_free(&c.parsed);
        return -1;
    }
    int status = 0;
    for (size_t i = 0; i < c.inv.ref_count && !status; i++)
        if (c.inv.refs[i].role == 0 && c.inv.refs[i].error)
            status = rugp_fail(err, RUGP_E_VALUE, "invalid primary reference in input");
    for (size_t i = 0; i < c.parsed.message_count && !status; i++)
        if (c.parsed.messages[i].first_count != 2)
            status = rugp_fail(err, RUGP_E_VALUE, "writer requires exactly two message languages");
    if (status) {
        ce_free(&c);
        return -1;
    }
    c.message_order_of = (size_t *)rugp_xcalloc(c.parsed.info_count + 1, sizeof *c.message_order_of);
    for (size_t i = 0, m = 0; i < c.parsed.info_count; i++)
        if (c.parsed.infos[i].is_msg3) c.message_order_of[i] = ++m;
    c.original_pool = payload + c.inv.base;
    c.original_len = (size_t)(c.inv.end - c.inv.base);
    rugp_sb_put(&c.pool, c.original_pool, c.original_len);
    for (size_t i = 0; i < c.inv.ref_count; i++)
        if (c.inv.refs[i].cell) ce_claim(&c, c.inv.refs[i].cell->offset);
    for (size_t i = 0; i < c.inv.annotation_count; i++) ce_claim(&c, c.inv.annotations[i].cell->offset);
    for (size_t i = 0; i < c.inv.cell_count; i++) {
        const crsa_vm_cell *cell = &c.inv.cells[i];
        int available = cell->text_len == 0 && !ce_is_claimed(&c, cell->offset) && cell->index != 0;
        if (!available) continue;
        if (c.nspans && c.spans[c.nspans - 1].index + c.spans[c.nspans - 1].units == cell->index) {
            c.spans[c.nspans - 1].units++;
        } else {
            ce_span span = {cell->index, 1};
            CE_PUSH(c.spans, c.nspans, span);
        }
    }
    c.actions = rugp_json_new_array();
    rugp_pj_iter it;
    if (rugp_pj_iter_of(entries, &it, err) < 0) {
        ce_free(&c);
        return -1;
    }
    for (size_t i = 0; i < it.len && !status; i++) status = ce_entry(&c, it.items[i]);
    if (!status) status = ce_finish(&c, game, result);
    rugp_pj_iter_free(&it);
    ce_free(&c);
    return status;
}

/* ---------- record steps of the writeback tools ---------- */

int crsa_vm_read_record_at(const char *path, const rugp_json *offset, rugp_crsa_record *record, rugp_err *err) {
    memset(record, 0, sizeof *record);
    rugp_sb_init(&record->plaintext);
    rugp_sb_init(&record->record);
    int64_t position = 0;
    int problem = 0;
    if (offset && offset->type == RUGP_JSON_BOOL) position = offset->u.boolean ? 1 : 0;
    else if (offset && offset->type == RUGP_JSON_INT && !offset->u.integer.big) position = offset->u.integer.value;
    else problem = 1;
    if (problem || position < 0) {
        /* `with path.open("rb") as stream: stream.seek(offset)` */
        FILE *file = rugp_fopen(path, "rb");
        if (!file) return rugp_oserror_errno(err, errno, path);
        fclose(file);
        if (!problem) return rugp_oserror_errno(err, EINVAL, NULL);
        if (offset && offset->type == RUGP_JSON_INT)
            return rugp_fail(err, RUGP_E_VALUE, "cannot fit 'int' into an offset-sized integer");
        return rugp_fail(err, RUGP_E_TYPE, "'%s' object cannot be interpreted as an integer", rugp_py_type_name(offset));
    }
    return rugp_crsa_read_record(path, position, record, err);
}

int crsa_vm_identity_check(const rugp_crsa_record *record, rugp_err *err) {
    rugp_sb encrypted;
    rugp_sb_init(&encrypted);
    const uint8_t *template_header = (const uint8_t *)record->record.data + RUGP_CRSA_HEADER_SIZE;
    if (rugp_crsa_encode_encrypted((const uint8_t *)record->plaintext.data, record->plaintext.len, RUGP_RIO_KEY,
                                   template_header, &encrypted, err) < 0) {
        rugp_sb_free(&encrypted);
        return -1;
    }
    int same = RUGP_CRSA_HEADER_SIZE + encrypted.len == record->record.len &&
               memcmp(record->record.data + RUGP_CRSA_HEADER_SIZE, encrypted.data, encrypted.len) == 0;
    rugp_sb_free(&encrypted);
    if (!same) return rugp_fail(err, RUGP_E_VALUE, "identity reencode mismatch");
    return 0;
}

int crsa_vm_reencode(const rugp_crsa_record *record, const uint8_t *payload, size_t size, rugp_sb *out, rugp_err *err) {
    rugp_sb encrypted, plain, compatible;
    rugp_sb_init(&encrypted);
    rugp_sb_init(&plain);
    rugp_sb_init(&compatible);
    int status = -1;
    size_t consumed = 0;
    const uint8_t *template_header = (const uint8_t *)record->record.data + RUGP_CRSA_HEADER_SIZE;
    if (rugp_crsa_encode_encrypted(payload, size, RUGP_RIO_KEY, template_header, &encrypted, err) < 0) goto done;
    if (rugp_crsa_decode_encrypted((const uint8_t *)encrypted.data, encrypted.len, RUGP_RIO_KEY, &plain, &consumed, err) < 0)
        goto done;
    if (plain.len != size || (size && memcmp(plain.data, payload, size) != 0) || consumed != encrypted.len) {
        rugp_fail(err, RUGP_E_VALUE, "strict encrypted readback mismatch");
        goto done;
    }
    if (rugp_rio_decode_encrypted_block((const uint8_t *)encrypted.data, encrypted.len, RUGP_RIO_KEY, &compatible,
                                        &consumed, err) < 0)
        goto done;
    if (compatible.len != size || (size && memcmp(compatible.data, payload, size) != 0)) {
        rugp_fail(err, RUGP_E_VALUE, "independent compatible readback mismatch");
        goto done;
    }
    rugp_sb_init(out);
    rugp_sb_put(out, record->header, RUGP_CRSA_HEADER_SIZE);
    rugp_sb_put(out, encrypted.data, encrypted.len);
    status = 0;
done:
    rugp_sb_free(&encrypted);
    rugp_sb_free(&plain);
    rugp_sb_free(&compatible);
    return status;
}

void crsa_vm_edit_result_free(crsa_vm_edit_result *result) {
    rugp_sb_free(&result->payload);
    if (result->report) rugp_json_free(result->report);
    result->report = NULL;
}

#endif
