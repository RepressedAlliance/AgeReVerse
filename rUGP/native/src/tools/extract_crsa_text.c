/* extract-crsa-text: port of rUGP/tools/text/extract_crsa_text.py.
 * Extracts read-only CRsa text inventories from a portable RIO catalog. Inputs
 * are opened read-only; the local audit CSV may contain source text, the
 * portable template only identities and hashes.
 * OSError and CrsaTextExtractError print "extract_crsa_text: error: ..." and
 * exit 2; exceptions Python leaves uncaught exit 1 (see rugp_uncaught).
 */
#include "../../include/rugp/args.h"
#include "../../include/rugp/csv.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/io.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/sha256.h"
#include "../../include/rugp/utf.h"
#include "../rio/crsa.h"
#include "../rio/crsa_text.h"

#define RUGP_ECT_PROG "extract_crsa_text.py"
#define RUGP_ECT_TEXT_ERROR RUGP_E_CRSA_TEXT_EXTRACT

#ifdef _WIN32
#define RUGP_ECT_CRLF 1
#else
#define RUGP_ECT_CRLF 0
#endif

static const char *const rugp_ect_local_columns[] = {
    "stable_id",          "game_id",         "rio_file",       "logical_path",       "block_offset",
    "payload_offset",     "source_end",      "translation_offset", "identity_start", "identity_end",
    "slot_kind",          "extraction_evidence", "source_text", "source_text_visible", "existing_translation_text",
    "source_code_units",  "control_codes",   "source_field_sha256", "source_identity_sha256", "record_sha256",
    "payload_sha256"};
static const char *const rugp_ect_template_columns[] = {
    "stable_id",         "game_id",          "rio_file",       "logical_path",       "block_offset",
    "payload_offset",    "source_end",       "translation_offset", "identity_start", "identity_end",
    "slot_kind",         "extraction_evidence", "source_code_units", "control_codes", "source_field_sha256",
    "source_identity_sha256", "record_sha256", "payload_sha256", "target_text", "review_status"};

#define RUGP_ECT_NLOCAL (sizeof rugp_ect_local_columns / sizeof rugp_ect_local_columns[0])
#define RUGP_ECT_NTEMPLATE (sizeof rugp_ect_template_columns / sizeof rugp_ect_template_columns[0])

static int rugp_ect_fail(rugp_err *err, const char *format, ...) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(&sb, format, args);
    va_end(args);
    return rugp_fail_sb(err, RUGP_ECT_TEXT_ERROR, &sb);
}

static void rugp_ect_repr(rugp_sb *out, const char *text, size_t len) {
    rugp_py_repr_str(out, text, len);
}

/* GAME_ID_RE = [a-z0-9][a-z0-9-]*\Z */
static int rugp_ect_game_id_ok(const char *game_id) {
    if (!game_id[0]) return 0;
    for (size_t i = 0; game_id[i]; i++) {
        char c = game_id[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (i > 0 && c == '-');
        if (!ok) return 0;
    }
    return 1;
}

/* ---------- volume bindings ---------- */

typedef struct rugp_ect_volume {
    char *name;
    size_t name_len;
    char *path; /* str(Path(raw).resolve(strict=True)) */
} rugp_ect_volume;

typedef struct rugp_ect_volumes {
    rugp_ect_volume *items;
    size_t count;
} rugp_ect_volumes;

static void rugp_ect_volumes_free(rugp_ect_volumes *volumes) {
    for (size_t i = 0; i < volumes->count; i++) {
        free(volumes->items[i].name);
        free(volumes->items[i].path);
    }
    free(volumes->items);
    memset(volumes, 0, sizeof *volumes);
}

static const rugp_ect_volume *rugp_ect_volume_get(const rugp_ect_volumes *volumes, const char *name, size_t len) {
    for (size_t i = 0; i < volumes->count; i++)
        if (volumes->items[i].name_len == len && memcmp(volumes->items[i].name, name, len) == 0)
            return &volumes->items[i];
    return NULL;
}

static int rugp_ect_parse_volumes(const char *const *values, size_t count, rugp_ect_volumes *out, rugp_err *err) {
    memset(out, 0, sizeof *out);
    for (size_t i = 0; i < count; i++) {
        const char *value = values[i];
        const char *eq = strchr(value, '=');
        if (!eq) {
            rugp_sb text;
            rugp_sb_init(&text);
            rugp_ect_repr(&text, value, strlen(value));
            rugp_ect_fail(err, "--volume requires DECLARED_NAME=PATH, got %s", text.data);
            rugp_sb_free(&text);
            return -1;
        }
        size_t name_len = (size_t)(eq - value);
        const char *raw = eq + 1;
        if (!name_len || !raw[0] || rugp_ect_volume_get(out, value, name_len)) {
            rugp_sb text;
            rugp_sb_init(&text);
            rugp_ect_repr(&text, value, strlen(value));
            rugp_ect_fail(err, "invalid or duplicate volume binding: %s", text.data);
            rugp_sb_free(&text);
            return -1;
        }
        char *display = rugp_path_display(raw);
        char *resolved = NULL;
        int result = rugp_resolve_py(display, 1, &resolved, err);
        free(display);
        if (result < 0) return -1;
        int is_file = rugp_is_file_py(resolved, err);
        if (is_file < 0) {
            free(resolved);
            return -1;
        }
        if (!is_file) {
            rugp_ect_fail(err, "volume is not a file: %s", rugp_path_name(resolved));
            free(resolved);
            return -1;
        }
        out->items = (rugp_ect_volume *)rugp_xrealloc(out->items, (out->count + 1) * sizeof(rugp_ect_volume));
        rugp_ect_volume *volume = &out->items[out->count++];
        volume->name = (char *)rugp_xmemdup(value, name_len + 1);
        volume->name[name_len] = '\0';
        volume->name_len = name_len;
        volume->path = resolved;
    }
    if (!out->count) return rugp_ect_fail(err, "at least one --volume DECLARED_NAME=PATH is required");
    return 0;
}

/* ---------- seeds ---------- */

typedef struct rugp_ect_seed {
    int has_rio; /* 0 when row["rio_file"] was None (a short CSV row) */
    char *rio;
    size_t rio_len;
    rugp_pyint block;
    rugp_pyint *payloads;
    size_t npayloads;
    int used;
} rugp_ect_seed;

typedef struct rugp_ect_seeds {
    rugp_ect_seed *items;
    size_t count;
} rugp_ect_seeds;

static void rugp_ect_seeds_free(rugp_ect_seeds *seeds) {
    for (size_t i = 0; i < seeds->count; i++) {
        free(seeds->items[i].rio);
        rugp_pyint_free(&seeds->items[i].block);
        for (size_t k = 0; k < seeds->items[i].npayloads; k++) rugp_pyint_free(&seeds->items[i].payloads[k]);
        free(seeds->items[i].payloads);
    }
    free(seeds->items);
    memset(seeds, 0, sizeof *seeds);
}

/* _integer(value); value == NULL models None (AttributeError). */
static int rugp_ect_integer(const char *value, size_t len, rugp_pyint *out, rugp_err *err) {
    if (!value) return rugp_fail(err, RUGP_E_ATTRIBUTE, "'NoneType' object has no attribute 'lower'");
    int hex = len >= 2 && value[0] == '0' && (value[1] == 'x' || value[1] == 'X');
    rugp_sb text;
    rugp_sb_init(&text);
    if (rugp_pyint_parse(value, len, hex ? 16 : 10, out) < 0) {
        rugp_ect_repr(&text, value, len);
        rugp_ect_fail(err, "invalid integer %s", text.data);
        rugp_sb_free(&text);
        return -1;
    }
    if (rugp_pyint_cmp_i64(out, 0) < 0) {
        rugp_ect_repr(&text, value, len);
        rugp_ect_fail(err, "integer must be non-negative: %s", text.data);
        rugp_sb_free(&text);
        rugp_pyint_free(out);
        return -1;
    }
    return 0;
}

/* DictReader lookup: the last column with this name, None past the row end. */
static int rugp_ect_field(const rugp_csv_row *header, const rugp_csv_row *row, const char *name, const char **value,
                          size_t *len) {
    long index = -1;
    size_t n = strlen(name);
    for (size_t i = 0; i < header->count; i++)
        if (header->lens[i] == n && memcmp(header->fields[i], name, n) == 0) index = (long)i;
    if (index < 0) return -1;
    if ((size_t)index >= row->count) {
        *value = NULL;
        *len = 0;
    } else {
        *value = row->fields[index];
        *len = row->lens[index];
    }
    return 0;
}

static void rugp_ect_seed_add(rugp_ect_seeds *seeds, const char *rio, size_t rio_len, rugp_pyint *block,
                              rugp_pyint *payload) {
    rugp_ect_seed *seed = NULL;
    for (size_t i = 0; i < seeds->count && !seed; i++) {
        rugp_ect_seed *s = &seeds->items[i];
        int same_rio = rio ? (s->has_rio && s->rio_len == rio_len && memcmp(s->rio, rio, rio_len) == 0) : !s->has_rio;
        if (same_rio && rugp_pyint_cmp(&s->block, block) == 0) seed = s;
    }
    if (!seed) {
        seeds->items = (rugp_ect_seed *)rugp_xrealloc(seeds->items, (seeds->count + 1) * sizeof(rugp_ect_seed));
        seed = &seeds->items[seeds->count++];
        memset(seed, 0, sizeof *seed);
        seed->has_rio = rio != NULL;
        if (rio) {
            seed->rio = (char *)rugp_xmalloc(rio_len + 1);
            memcpy(seed->rio, rio, rio_len);
            seed->rio[rio_len] = '\0';
            seed->rio_len = rio_len;
        }
        seed->block = *block;
    } else {
        rugp_pyint_free(block);
    }
    for (size_t k = 0; k < seed->npayloads; k++) {
        if (rugp_pyint_cmp(&seed->payloads[k], payload) == 0) {
            rugp_pyint_free(payload);
            return;
        }
    }
    seed->payloads = (rugp_pyint *)rugp_xrealloc(seed->payloads, (seed->npayloads + 1) * sizeof(rugp_pyint));
    seed->payloads[seed->npayloads++] = *payload;
}

static int rugp_ect_pyint_cmp(const void *a, const void *b) {
    return rugp_pyint_cmp((const rugp_pyint *)a, (const rugp_pyint *)b);
}

static int rugp_ect_load_seeds(const char *path, rugp_ect_seeds *out, rugp_err *err) {
    memset(out, 0, sizeof *out);
    if (!path) return 0;
    rugp_sb raw;
    rugp_sb_init(&raw);
    if (rugp_read_file_py(path, &raw, err) < 0) {
        rugp_sb_free(&raw);
        rugp_sb message;
        rugp_sb_init(&message);
        rugp_sb_printf(&message, "cannot read seed CSV %s: %s", rugp_path_name(path), err->msg);
        return rugp_fail_sb(err, RUGP_ECT_TEXT_ERROR, &message);
    }
    rugp_csv_reader reader;
    rugp_csv_reader_open(&reader, (const uint8_t *)raw.data, raw.len);
    rugp_sb_free(&raw);
    rugp_csv_row header, row;
    memset(&header, 0, sizeof header);
    int got = rugp_csv_next_row(&reader, &header, err);
    int result = 0;
    if (got < 0) {
        result = -1;
        goto done;
    }
    {
        static const char *const required[3] = {"rio_file", "block_offset", "payload_offset"};
        for (int k = 0; k < 3; k++) {
            const char *value;
            size_t len;
            if (got == 0 || rugp_ect_field(&header, &header, required[k], &value, &len) < 0) {
                result = rugp_ect_fail(err, "seed CSV requires columns rio_file,block_offset,payload_offset");
                goto done;
            }
        }
    }
    for (long long number = 2;; number++) {
        int status;
        do {
            status = rugp_csv_next_row(&reader, &row, err);
            if (status == 1 && row.count == 0) rugp_csv_row_free(&row);
            else break;
        } while (1);
        if (status < 0) {
            result = -1;
            break;
        }
        if (status == 0) break;
        const char *block_text, *payload_text, *rio;
        size_t block_len, payload_len, rio_len;
        rugp_ect_field(&header, &row, "block_offset", &block_text, &block_len);
        rugp_ect_field(&header, &row, "payload_offset", &payload_text, &payload_len);
        rugp_ect_field(&header, &row, "rio_file", &rio, &rio_len);
        rugp_pyint block = RUGP_PYINT_INIT, payload = RUGP_PYINT_INIT;
        if (rugp_ect_integer(block_text, block_len, &block, err) < 0 ||
            rugp_ect_integer(payload_text, payload_len, &payload, err) < 0) {
            rugp_pyint_free(&block);
            if (err->kind == RUGP_ECT_TEXT_ERROR) {
                char *inner = err->msg;
                err->msg = NULL;
                rugp_ect_fail(err, "seed row %lld: %s", number, inner);
                free(inner);
            }
            rugp_csv_row_free(&row);
            result = -1;
            break;
        }
        rugp_ect_seed_add(out, rio, rio_len, &block, &payload);
        rugp_csv_row_free(&row);
    }
done:
    rugp_csv_row_free(&header);
    rugp_csv_reader_close(&reader);
    if (result < 0) {
        rugp_ect_seeds_free(out);
        return -1;
    }
    for (size_t i = 0; i < out->count; i++)
        qsort(out->items[i].payloads, out->items[i].npayloads, sizeof(rugp_pyint), rugp_ect_pyint_cmp);
    return 0;
}

/* ---------- CSV rows ---------- */

static void rugp_ect_visible(rugp_sb *out, const char *text, size_t len) {
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x20 && c != '\r' && c != '\n' && c != '\t') rugp_sb_printf(out, "<%02X>", (unsigned)c);
        else rugp_sb_putc(out, (char)c);
    }
}

typedef struct rugp_ect_row {
    const char *values[RUGP_ECT_NLOCAL + 2];
    size_t lens[RUGP_ECT_NLOCAL + 2];
} rugp_ect_row;

static void rugp_ect_set(rugp_ect_row *row, const char *const *columns, size_t ncolumns, const char *name,
                         const char *value, size_t len) {
    for (size_t i = 0; i < ncolumns; i++) {
        if (strcmp(columns[i], name) == 0) {
            row->values[i] = value;
            row->lens[i] = len;
            return;
        }
    }
}

/* ---------- build_rows ---------- */

typedef struct rugp_ect_node {
    const rugp_json *json;
    char *volume;
    size_t volume_len;
    rugp_pyint offset;
    rugp_pyint extent;
    char *logical;
    size_t logical_len;
} rugp_ect_node;

static void rugp_ect_str_default(rugp_sb *out, const rugp_json *node, const char *key) {
    const rugp_json *value = rugp_json_get(node, key);
    out->len = 0;
    if (value) rugp_py_str(out, value);
    if (!out->data) rugp_sb_put(out, "", 0);
}

static int rugp_ect_int_default(const rugp_json *node, const char *key, rugp_pyint *out, rugp_err *err) {
    const rugp_json *value = rugp_json_get(node, key);
    if (!value) {
        rugp_pyint_set_i64(out, -1);
        return 0;
    }
    return rugp_json_to_pyint(value, out, err);
}

static int rugp_ect_bytes_cmp(const char *a, size_t alen, const char *b, size_t blen) {
    size_t n = alen < blen ? alen : blen;
    int c = n ? memcmp(a, b, n) : 0;
    if (c) return c < 0 ? -1 : 1;
    return alen < blen ? -1 : alen > blen ? 1 : 0;
}

static int rugp_ect_node_cmp(const rugp_ect_node *a, const rugp_ect_node *b) {
    int c = rugp_ect_bytes_cmp(a->volume, a->volume_len, b->volume, b->volume_len);
    if (c) return c;
    c = rugp_pyint_cmp(&a->offset, &b->offset);
    if (c) return c;
    return rugp_ect_bytes_cmp(a->logical, a->logical_len, b->logical, b->logical_len);
}

/* list.sort is stable: insertion sort over the (small) node list. */
static void rugp_ect_sort_nodes(rugp_ect_node *nodes, size_t count) {
    for (size_t i = 1; i < count; i++) {
        rugp_ect_node item = nodes[i];
        size_t j = i;
        while (j > 0 && rugp_ect_node_cmp(&nodes[j - 1], &item) > 0) {
            nodes[j] = nodes[j - 1];
            j--;
        }
        nodes[j] = item;
    }
}

typedef struct rugp_ect_result {
    rugp_sb local_csv;
    rugp_sb template_csv;
    char **warnings;
    size_t warning_count;
    size_t slots;
    size_t records;
} rugp_ect_result;

static void rugp_ect_result_free(rugp_ect_result *r) {
    rugp_sb_free(&r->local_csv);
    rugp_sb_free(&r->template_csv);
    for (size_t i = 0; i < r->warning_count; i++) free(r->warnings[i]);
    free(r->warnings);
    memset(r, 0, sizeof *r);
}

static void rugp_ect_warn(rugp_ect_result *r, char *message) {
    r->warnings = (char **)rugp_xrealloc(r->warnings, (r->warning_count + 1) * sizeof(char *));
    r->warnings[r->warning_count++] = message;
}

typedef struct rugp_ect_ids {
    char **items;
    size_t count, cap;
} rugp_ect_ids;

static int rugp_ect_seed_key_cmp(const rugp_ect_seed *a, const rugp_ect_seed *b, int *type_error) {
    if (a->has_rio != b->has_rio) {
        *type_error = 1;
        return 0;
    }
    if (a->has_rio) {
        int c = rugp_ect_bytes_cmp(a->rio, a->rio_len, b->rio, b->rio_len);
        if (c) return c;
    }
    return rugp_pyint_cmp(&a->block, &b->block);
}

static int rugp_ect_process_node(const rugp_ect_node *node, const rugp_ect_volumes *volumes, const char *game_id,
                                 rugp_ect_seeds *seeds, rugp_ect_ids *ids, rugp_ect_result *r, rugp_err *err) {
    const rugp_ect_volume *volume = rugp_ect_volume_get(volumes, node->volume, node->volume_len);
    if (!volume) {
        rugp_sb text;
        rugp_sb_init(&text);
        rugp_ect_repr(&text, node->volume, node->volume_len);
        rugp_ect_fail(err, "missing --volume binding for %s", text.data);
        rugp_sb_free(&text);
        return -1;
    }
    int outside = rugp_pyint_cmp_i64(&node->offset, 0) < 0 || rugp_pyint_cmp_i64(&node->extent, 0) <= 0;
    if (!outside) {
        rugp_stat_info info;
        if (rugp_stat_py(volume->path, &info, err) < 0) return -1;
        outside = node->offset.mag || node->extent.mag ||
                  (uint64_t)node->offset.small + (uint64_t)node->extent.small > info.size;
    }
    if (outside) {
        rugp_sb offset, extent;
        rugp_sb_init(&offset);
        rugp_sb_init(&extent);
        rugp_pyint_format(&offset, &node->offset, 0);
        rugp_pyint_format(&extent, &node->extent, 0);
        rugp_sb message;
        rugp_sb_init(&message);
        rugp_sb_puts(&message, "catalog extent is outside ");
        rugp_sb_put(&message, node->volume, node->volume_len);
        rugp_sb_printf(&message, ": offset=%s extent=%s", offset.data, extent.data);
        rugp_sb_free(&offset);
        rugp_sb_free(&extent);
        return rugp_fail_sb(err, RUGP_ECT_TEXT_ERROR, &message);
    }
    int64_t block = node->offset.small, extent = node->extent.small;
    rugp_sb context;
    rugp_sb_init(&context);
    rugp_sb_put(&context, node->volume, node->volume_len);
    rugp_sb_printf(&context, "@0x%llX", (unsigned long long)block);
    rugp_crsa_record record;
    if (rugp_crsa_read_record(volume->path, block, &record, err) < 0) {
        if (err->kind == RUGP_E_OS || err->kind == RUGP_E_CRSA) {
            char *inner = err->msg;
            err->msg = NULL;
            rugp_ect_fail(err, "cannot decode CRsa %s: %s", context.data, inner);
            free(inner);
        }
        rugp_sb_free(&context);
        return -1;
    }
    if ((int64_t)record.record.len != extent) {
        rugp_ect_fail(err, "CRsa extent mismatch for %s: catalog=%lld decoded=%llu", context.data, (long long)extent,
                      (unsigned long long)record.record.len);
        rugp_crsa_record_free(&record);
        rugp_sb_free(&context);
        return -1;
    }
    rugp_ect_seed *seed = NULL;
    for (size_t i = 0; i < seeds->count && !seed; i++) {
        rugp_ect_seed *s = &seeds->items[i];
        if (s->has_rio && s->rio_len == node->volume_len && memcmp(s->rio, node->volume, node->volume_len) == 0 &&
            rugp_pyint_cmp(&s->block, &node->offset) == 0)
            seed = s;
    }
    if (seed) seed->used = 1;
    const uint8_t *plain = (const uint8_t *)record.plaintext.data;
    size_t plain_len = record.plaintext.len;
    rugp_text_report report;
    if (rugp_crsa_extract_text_slots(plain, plain_len, seed ? seed->payloads : NULL, seed ? seed->npayloads : 0,
                                     &report, err) < 0) {
        if (rugp_err_is_value_error(err->kind)) {
            char *inner = err->msg;
            err->msg = NULL;
            rugp_ect_fail(err, "text scan failed for %s: %s", context.data, inner);
            free(inner);
        }
        rugp_crsa_record_free(&record);
        rugp_sb_free(&context);
        return -1;
    }
    for (size_t i = 0; i < report.warning_count; i++)
        rugp_ect_warn(r, rugp_strprintf("%s:%s", context.data, report.warnings[i]));
    if (report.ambiguous_ascii_pairs)
        rugp_ect_warn(r, rugp_strprintf("%s:ambiguous_ascii_display_pairs=%llu", context.data,
                                        (unsigned long long)report.ambiguous_ascii_pairs));
    char record_sha[65], payload_sha[65];
    rugp_sha256_hex_upper(record.record.data, record.record.len, record_sha);
    rugp_sha256_hex_upper(plain, plain_len, payload_sha);
    int result = 0;
    for (size_t k = 0; k < report.count && result == 0; k++) {
        const rugp_text_slot *slot = &report.slots[k];
        if (!(slot->payload_offset <= slot->source_end && slot->source_end <= plain_len &&
              slot->identity_start <= slot->identity_end && slot->identity_end <= plain_len)) {
            result = rugp_fail(err, RUGP_E_ASSERT, "text extractor returned an out-of-range slot");
            break;
        }
        /* make_stable_id */
        if (!rugp_ect_game_id_ok(game_id)) {
            result = rugp_ect_fail(err, "--game-id must contain lowercase ASCII letters, digits, or hyphens");
            break;
        }
        int bad_name = node->volume_len == 0;
        for (size_t i = 0; i < node->volume_len && !bad_name; i++) {
            char c = node->volume[i];
            bad_name = c == '\r' || c == '\n' || c == ':' || c == '/' || c == '\\';
        }
        if (bad_name) {
            rugp_sb text;
            rugp_sb_init(&text);
            rugp_ect_repr(&text, node->volume, node->volume_len);
            result = rugp_ect_fail(err, "invalid declared RIO filename: %s", text.data);
            rugp_sb_free(&text);
            break;
        }
        rugp_sb stable;
        rugp_sb_init(&stable);
        rugp_sb_printf(&stable, "%s:static:", game_id);
        rugp_sb_put(&stable, node->volume, node->volume_len);
        rugp_sb_printf(&stable, ":%010lld:%08llu", (long long)block, (unsigned long long)slot->payload_offset);
        int duplicate = 0;
        for (size_t i = 0; i < ids->count && !duplicate; i++) duplicate = strcmp(ids->items[i], stable.data) == 0;
        if (duplicate) {
            result = rugp_ect_fail(err, "duplicate extracted stable_id: %s", stable.data);
            rugp_sb_free(&stable);
            break;
        }
        if (ids->count == ids->cap) {
            ids->cap = ids->cap ? ids->cap * 2 : 64;
            ids->items = (char **)rugp_xrealloc(ids->items, ids->cap * sizeof(char *));
        }
        ids->items[ids->count++] = rugp_xstrdup(stable.data);

        char block_text[32], payload_text[32], end_text[32], translation_text[32], start_text[32], stop_text[32],
            units_text[32];
        snprintf(block_text, sizeof block_text, "%lld", (long long)block);
        snprintf(payload_text, sizeof payload_text, "%llu", (unsigned long long)slot->payload_offset);
        snprintf(end_text, sizeof end_text, "%llu", (unsigned long long)slot->source_end);
        if (slot->has_translation_offset)
            snprintf(translation_text, sizeof translation_text, "%llu", (unsigned long long)slot->translation_offset);
        else translation_text[0] = '\0';
        snprintf(start_text, sizeof start_text, "%llu", (unsigned long long)slot->identity_start);
        snprintf(stop_text, sizeof stop_text, "%llu", (unsigned long long)slot->identity_end);
        size_t source_len = slot->source_end - slot->payload_offset;
        snprintf(units_text, sizeof units_text, "%llu", (unsigned long long)(source_len / 2));
        rugp_sb controls;
        rugp_sb_init(&controls);
        for (unsigned code = 0; code < 32; code++) {
            if (!(slot->control_codes & (1u << code))) continue;
            if (controls.len) rugp_sb_putc(&controls, ' ');
            rugp_sb_printf(&controls, "U+%04X", code);
        }
        char field_sha[65], identity_sha[65];
        rugp_sha256_hex_upper(plain + slot->payload_offset, source_len, field_sha);
        rugp_sha256_hex_upper(plain + slot->identity_start, slot->identity_end - slot->identity_start, identity_sha);
        rugp_sb source_text, visible, translation;
        rugp_sb_init(&source_text);
        rugp_sb_init(&visible);
        rugp_sb_init(&translation);
        rugp_utf16le_to_utf8(&source_text, plain + slot->source_off, slot->source_len);
        rugp_utf16le_to_utf8(&translation, plain + slot->translation_off, slot->translation_len);
        if (!source_text.data) rugp_sb_put(&source_text, "", 0);
        if (!translation.data) rugp_sb_put(&translation, "", 0);
        rugp_ect_visible(&visible, source_text.data, source_text.len);
        if (!visible.data) rugp_sb_put(&visible, "", 0);

        for (int which = 0; which < 2; which++) {
            const char *const *columns = which ? rugp_ect_template_columns : rugp_ect_local_columns;
            size_t ncolumns = which ? RUGP_ECT_NTEMPLATE : RUGP_ECT_NLOCAL;
            rugp_ect_row row;
            memset(&row, 0, sizeof row);
            rugp_ect_set(&row, columns, ncolumns, "stable_id", stable.data, stable.len);
            rugp_ect_set(&row, columns, ncolumns, "game_id", game_id, strlen(game_id));
            rugp_ect_set(&row, columns, ncolumns, "rio_file", node->volume, node->volume_len);
            rugp_ect_set(&row, columns, ncolumns, "logical_path", node->logical, node->logical_len);
            rugp_ect_set(&row, columns, ncolumns, "block_offset", block_text, strlen(block_text));
            rugp_ect_set(&row, columns, ncolumns, "payload_offset", payload_text, strlen(payload_text));
            rugp_ect_set(&row, columns, ncolumns, "source_end", end_text, strlen(end_text));
            rugp_ect_set(&row, columns, ncolumns, "translation_offset", translation_text, strlen(translation_text));
            rugp_ect_set(&row, columns, ncolumns, "identity_start", start_text, strlen(start_text));
            rugp_ect_set(&row, columns, ncolumns, "identity_end", stop_text, strlen(stop_text));
            rugp_ect_set(&row, columns, ncolumns, "slot_kind", slot->slot_kind, strlen(slot->slot_kind));
            rugp_ect_set(&row, columns, ncolumns, "extraction_evidence", slot->evidence, strlen(slot->evidence));
            rugp_ect_set(&row, columns, ncolumns, "source_code_units", units_text, strlen(units_text));
            rugp_ect_set(&row, columns, ncolumns, "control_codes", controls.data ? controls.data : "", controls.len);
            rugp_ect_set(&row, columns, ncolumns, "source_field_sha256", field_sha, 64);
            rugp_ect_set(&row, columns, ncolumns, "source_identity_sha256", identity_sha, 64);
            rugp_ect_set(&row, columns, ncolumns, "record_sha256", record_sha, 64);
            rugp_ect_set(&row, columns, ncolumns, "payload_sha256", payload_sha, 64);
            if (which == 0) {
                rugp_ect_set(&row, columns, ncolumns, "source_text", source_text.data, source_text.len);
                rugp_ect_set(&row, columns, ncolumns, "source_text_visible", visible.data, visible.len);
                rugp_ect_set(&row, columns, ncolumns, "existing_translation_text", translation.data, translation.len);
            } else {
                rugp_ect_set(&row, columns, ncolumns, "target_text", "", 0);
                rugp_ect_set(&row, columns, ncolumns, "review_status", "untranslated", 12);
            }
            rugp_csv_write_row(which ? &r->template_csv : &r->local_csv, row.values, row.lens, ncolumns);
        }
        r->slots++;
        rugp_sb_free(&controls);
        rugp_sb_free(&source_text);
        rugp_sb_free(&visible);
        rugp_sb_free(&translation);
        rugp_sb_free(&stable);
    }
    rugp_text_report_free(&report);
    rugp_crsa_record_free(&record);
    rugp_sb_free(&context);
    return result;
}

static int rugp_ect_build_rows(const rugp_json *inventory, const rugp_ect_volumes *volumes, const char *game_id,
                               rugp_ect_seeds *seeds, const rugp_pyint *limit, rugp_ect_result *r, rugp_err *err) {
    if (!rugp_ect_game_id_ok(game_id))
        return rugp_ect_fail(err, "--game-id must contain lowercase ASCII letters, digits, or hyphens");
    const rugp_json *all = rugp_json_get(inventory, "nodes");
    size_t total = all->u.array.len, count = 0;
    rugp_ect_node *nodes = (rugp_ect_node *)rugp_xcalloc(total ? total : 1, sizeof(rugp_ect_node));
    int result = 0;
    for (size_t i = 0; i < total; i++) {
        const rugp_json *node = all->u.array.items[i];
        if (!node || node->type != RUGP_JSON_OBJECT) {
            result = rugp_fail(err, RUGP_E_ATTRIBUTE, "'%s' object has no attribute 'get'", rugp_py_type_name(node));
            goto done;
        }
        if (rugp_json_is_str(rugp_json_get(node, "class"), "CRsa")) nodes[count++].json = node;
    }
    for (size_t i = 0; i < count; i++) {
        if (rugp_ect_int_default(nodes[i].json, "volume_offset", &nodes[i].offset, err) < 0 ||
            rugp_ect_int_default(nodes[i].json, "extent", &nodes[i].extent, err) < 0) {
            if (err->kind == RUGP_E_TYPE || err->kind == RUGP_E_VALUE)
                rugp_ect_fail(err, "CRsa catalog node has a non-integer offset or extent");
            result = -1;
            goto done;
        }
    }
    {
        rugp_sb text;
        rugp_sb_init(&text);
        for (size_t i = 0; i < count; i++) {
            rugp_ect_str_default(&text, nodes[i].json, "volume");
            nodes[i].volume_len = text.len;
            nodes[i].volume = (char *)rugp_xmemdup(text.data, text.len + 1);
            rugp_ect_str_default(&text, nodes[i].json, "logical_path");
            nodes[i].logical_len = text.len;
            nodes[i].logical = (char *)rugp_xmemdup(text.data, text.len + 1);
        }
        rugp_sb_free(&text);
    }
    rugp_ect_sort_nodes(nodes, count);
    size_t selected = count;
    if (limit && rugp_pyint_cmp_i64(limit, (int64_t)count) < 0) selected = (size_t)limit->small;
    if (!selected) {
        result = rugp_ect_fail(err, "inventory contains no selected CRsa nodes");
        goto done;
    }
    {
        rugp_ect_ids ids = {NULL, 0, 0};
        for (size_t i = 0; i < selected && result == 0; i++)
            result = rugp_ect_process_node(&nodes[i], volumes, game_id, seeds, &ids, r, err);
        for (size_t i = 0; i < ids.count; i++) free(ids.items[i]);
        free(ids.items);
    }
    if (result == 0) {
        rugp_ect_seed **unused = (rugp_ect_seed **)rugp_xmalloc((seeds->count ? seeds->count : 1) * sizeof(void *));
        size_t nunused = 0;
        for (size_t i = 0; i < seeds->count; i++)
            if (!seeds->items[i].used) unused[nunused++] = &seeds->items[i];
        int type_error = 0;
        for (size_t i = 1; i < nunused && !type_error; i++) {
            rugp_ect_seed *item = unused[i];
            size_t j = i;
            while (j > 0 && rugp_ect_seed_key_cmp(unused[j - 1], item, &type_error) > 0 && !type_error) {
                unused[j] = unused[j - 1];
                j--;
            }
            unused[j] = item;
        }
        if (type_error) {
            result = rugp_fail(err, RUGP_E_TYPE, "'<' not supported between instances of 'NoneType' and 'str'");
        } else if (nunused) {
            rugp_sb message;
            rugp_sb_init(&message);
            rugp_sb_puts(&message, "seed CSV contains records absent from the selected catalog: ");
            for (size_t i = 0; i < nunused && i < 10; i++) {
                if (i) rugp_sb_puts(&message, ", ");
                if (unused[i]->has_rio) rugp_sb_put(&message, unused[i]->rio, unused[i]->rio_len);
                else rugp_sb_puts(&message, "None");
                rugp_sb_puts(&message, "@0x");
                rugp_pyint_format(&message, &unused[i]->block, 1);
            }
            result = rugp_fail_sb(err, RUGP_ECT_TEXT_ERROR, &message);
        }
        free(unused);
    }
    r->records = selected;
done:
    for (size_t i = 0; i < total; i++) {
        rugp_pyint_free(&nodes[i].offset);
        rugp_pyint_free(&nodes[i].extent);
        free(nodes[i].volume);
        free(nodes[i].logical);
    }
    free(nodes);
    return result;
}

/* ---------- run ---------- */

typedef struct rugp_ect_options {
    const char *inventory;  /* display of --inventory */
    const char *const *volumes;
    size_t nvolumes;
    const char *game_id;
    const char *local;     /* display or NULL */
    const char *template_; /* display or NULL */
    const char *seeds;     /* display or NULL */
    const rugp_pyint *limit;
    const rugp_pyint *expect_slots;
    int fail_on_warning;
    int overwrite;
} rugp_ect_options;

static void rugp_ect_header(rugp_sb *out, const char *const *columns, size_t count) {
    size_t lens[32];
    for (size_t i = 0; i < count; i++) lens[i] = strlen(columns[i]);
    rugp_csv_write_row(out, columns, lens, count);
}

static int rugp_ect_load_inventory(const char *path, rugp_json **out, rugp_err *err) {
    rugp_sb text;
    rugp_sb_init(&text);
    int result = rugp_read_text_py(path, &text, err);
    if (result == 0) result = rugp_json_parse(text.data, text.len, out, err);
    rugp_sb_free(&text);
    if (result < 0) {
        if (err->kind == RUGP_E_OS || err->kind == RUGP_E_UNICODE_DECODE || err->kind == RUGP_E_JSON_DECODE) {
            char *inner = err->msg;
            err->msg = NULL;
            rugp_ect_fail(err, "cannot read inventory JSON %s: %s", rugp_path_name(path), inner);
            free(inner);
        }
        return -1;
    }
    const rugp_json *nodes = (*out)->type == RUGP_JSON_OBJECT ? rugp_json_get(*out, "nodes") : NULL;
    if ((*out)->type != RUGP_JSON_OBJECT || !nodes || nodes->type != RUGP_JSON_ARRAY) {
        rugp_json_free(*out);
        *out = NULL;
        return rugp_ect_fail(err, "inventory JSON has no nodes array");
    }
    const rugp_json *schema = rugp_json_get(*out, "schema");
    if (!rugp_json_is_str(schema, "muvluv-rugp-rio-inventory/v1")) {
        rugp_sb text2;
        rugp_sb_init(&text2);
        rugp_py_repr(&text2, schema);
        rugp_ect_fail(err, "unsupported inventory schema: %s", text2.data);
        rugp_sb_free(&text2);
        rugp_json_free(*out);
        *out = NULL;
        return -1;
    }
    return 0;
}

static int rugp_ect_run(const rugp_ect_options *o, rugp_sb *report_text, rugp_err *err) {
    char *inventory_path = NULL, *seed_path = NULL, *outputs[2] = {NULL, NULL};
    const char *output_args[2] = {o->local, o->template_};
    size_t noutputs = 0;
    rugp_ect_volumes volumes = {NULL, 0};
    rugp_ect_seeds seeds = {NULL, 0};
    rugp_json *inventory = NULL;
    rugp_ect_result r;
    memset(&r, 0, sizeof r);
    int result = -1;
    if (rugp_resolve_py(o->inventory, 1, &inventory_path, err) < 0) goto done;
    if (rugp_ect_parse_volumes(o->volumes, o->nvolumes, &volumes, err) < 0) goto done;
    if (o->seeds && rugp_resolve_py(o->seeds, 1, &seed_path, err) < 0) goto done;
    for (int i = 0; i < 2; i++) {
        if (!output_args[i]) continue;
        if (rugp_resolve_py(output_args[i], 0, &outputs[noutputs], err) < 0) goto done;
        noutputs++;
    }
    if (!noutputs) {
        rugp_ect_fail(err, "request --local-output, --template-output, or both");
        goto done;
    }
    if (noutputs == 2 && rugp_path_equal(outputs[0], outputs[1])) {
        rugp_ect_fail(err, "local and template outputs must be different files");
        goto done;
    }
    for (size_t i = 0; i < noutputs; i++) {
        int collision = rugp_path_equal(outputs[i], inventory_path) || (seed_path && rugp_path_equal(outputs[i], seed_path));
        for (size_t v = 0; v < volumes.count && !collision; v++) collision = rugp_path_equal(outputs[i], volumes.items[v].path);
        if (collision) {
            rugp_ect_fail(err, "an output must not overwrite an inventory, seed, or RIO input");
            goto done;
        }
    }
    {
        rugp_sb existing;
        rugp_sb_init(&existing);
        for (size_t i = 0; i < noutputs; i++) {
            int exists = rugp_exists_py(outputs[i], err);
            if (exists < 0) {
                rugp_sb_free(&existing);
                goto done;
            }
            if (exists) {
                if (existing.len) rugp_sb_puts(&existing, ", ");
                rugp_sb_puts(&existing, rugp_path_name(outputs[i]));
            }
        }
        if (existing.len && !o->overwrite) {
            rugp_ect_fail(err, "refusing to overwrite existing output without --force: %s", existing.data);
            rugp_sb_free(&existing);
            goto done;
        }
        rugp_sb_free(&existing);
    }
    if (rugp_ect_load_inventory(inventory_path, &inventory, err) < 0) goto done;
    if (rugp_ect_load_seeds(seed_path, &seeds, err) < 0) goto done;
    rugp_ect_header(&r.local_csv, rugp_ect_local_columns, RUGP_ECT_NLOCAL);
    rugp_ect_header(&r.template_csv, rugp_ect_template_columns, RUGP_ECT_NTEMPLATE);
    if (rugp_ect_build_rows(inventory, &volumes, o->game_id, &seeds, o->limit, &r, err) < 0) goto done;
    if (o->expect_slots && rugp_pyint_cmp_i64(o->expect_slots, (int64_t)r.slots) != 0) {
        rugp_sb expected;
        rugp_sb_init(&expected);
        rugp_pyint_format(&expected, o->expect_slots, 0);
        rugp_ect_fail(err, "slot count mismatch: expected %s, extracted %llu", expected.data,
                      (unsigned long long)r.slots);
        rugp_sb_free(&expected);
        goto done;
    }
    if (o->fail_on_warning && r.warning_count) {
        rugp_ect_fail(err, "extraction produced %llu warning(s): %s", (unsigned long long)r.warning_count,
                      r.warnings[0]);
        goto done;
    }
    for (int which = 0; which < 2; which++) {
        if (!output_args[which]) continue;
        char *target = NULL;
        if (rugp_resolve_py(output_args[which], 0, &target, err) < 0) goto done;
        rugp_sb *csv = which ? &r.template_csv : &r.local_csv;
        if (rugp_py_utf8_encodable(csv->data, csv->len, 0, err) < 0) {
            free(target);
            goto done;
        }
        rugp_sb bytes;
        rugp_sb_init(&bytes);
        if (which == 0) rugp_sb_put(&bytes, "\xEF\xBB\xBF", 3);
        rugp_sb_put(&bytes, csv->data, csv->len);
        int written = rugp_atomic_write_py(target, bytes.data, bytes.len, err);
        rugp_sb_free(&bytes);
        free(target);
        if (written < 0) goto done;
    }
    {
        rugp_json *report = rugp_json_new_object();
        rugp_json_obj_set(report, "status", rugp_json_new_str("PASS"));
        rugp_json_obj_set(report, "mode", rugp_json_new_str("read_only_inputs"));
        rugp_json_obj_set(report, "records", rugp_json_new_int((int64_t)r.records));
        rugp_json_obj_set(report, "slots", rugp_json_new_int((int64_t)r.slots));
        rugp_json_obj_set(report, "expected_slots",
                          o->expect_slots ? rugp_json_new_pyint(o->expect_slots) : rugp_json_new_null());
        rugp_json_obj_set(report, "fail_on_warning", rugp_json_new_bool(o->fail_on_warning));
        rugp_json *warnings = rugp_json_new_array();
        for (size_t i = 0; i < r.warning_count; i++) rugp_json_arr_push(warnings, rugp_json_new_str(r.warnings[i]));
        rugp_json_obj_set(report, "warnings", warnings);
        rugp_json_obj_set(report, "local_output",
                          o->local ? rugp_json_new_str(rugp_path_name(o->local)) : rugp_json_new_null());
        rugp_json_obj_set(report, "template_output",
                          o->template_ ? rugp_json_new_str(rugp_path_name(o->template_)) : rugp_json_new_null());
        rugp_json_dump_opts opts = {0, 1, -1};
        rugp_json_dump(report_text, report, &opts);
        rugp_json_free(report);
        rugp_sb_putc(report_text, '\n');
    }
    result = 0;
done:
    free(inventory_path);
    free(seed_path);
    free(outputs[0]);
    free(outputs[1]);
    rugp_ect_volumes_free(&volumes);
    rugp_ect_seeds_free(&seeds);
    rugp_json_free(inventory);
    rugp_ect_result_free(&r);
    return result;
}

int rugp_cmd_extract_crsa_text(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_STORE, "--inventory", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_APPEND, "--volume", "DECLARED_NAME=PATH", 0, NULL, NULL,
         "bind a catalog volume name to a local file; repeat as needed"},
        {RUGP_ARG_STORE, "--game-id", NULL, 1, NULL, NULL, "stable ID prefix, for example pf or pm"},
        {RUGP_ARG_STORE, "--local-output", NULL, 0, NULL, NULL, "local audit CSV including source text"},
        {RUGP_ARG_STORE, "--template-output", NULL, 0, NULL, NULL, "portable hash-only translation template CSV"},
        {RUGP_ARG_STORE, "--seeds", NULL, 0, NULL, NULL,
         "optional CSV with rio_file,block_offset,payload_offset source anchors"},
        {RUGP_ARG_STORE, "--limit", NULL, 0, "int", rugp_args_check_int, "maximum CRsa records to inspect"},
        {RUGP_ARG_STORE, "--expect-slots", NULL, 0, "int", rugp_args_check_int,
         "fail unless the extraction produces exactly this many text slots"},
        {RUGP_ARG_STORE_TRUE, "--fail-on-warning", NULL, 0, NULL, NULL,
         "fail before writing outputs if any structural warning is reported"},
        {RUGP_ARG_STORE_TRUE, "--force", NULL, 0, NULL, NULL,
         "replace existing output CSVs; never permits overwriting an input"},
    };
    rugp_argparser parser = {RUGP_ECT_PROG, "Extract read-only CRsa text inventories from a portable RIO catalog.",
                             specs, sizeof specs / sizeof specs[0], NULL};
    int status = 0;
    if (rugp_args_parse(&parser, argc - 1, argv + 1, &status)) {
        rugp_args_free(&parser);
        return status;
    }
    rugp_arg_value *v = parser.values;
    rugp_pyint limit = RUGP_PYINT_INIT, expect = RUGP_PYINT_INIT;
    if (v[6].seen) rugp_pyint_parse(v[6].value, strlen(v[6].value), 10, &limit);
    if (v[7].seen) rugp_pyint_parse(v[7].value, strlen(v[7].value), 10, &expect);
    int exit_code = -1;
    char *inventory = NULL, *local = NULL, *template_ = NULL, *seeds = NULL;
    if (v[6].seen && rugp_pyint_cmp_i64(&limit, 1) < 0) exit_code = rugp_args_error(&parser, "--limit must be positive");
    else if (v[7].seen && rugp_pyint_cmp_i64(&expect, 0) < 0)
        exit_code = rugp_args_error(&parser, "--expect-slots must be non-negative");
    else if (!v[3].seen && !v[4].seen)
        exit_code = rugp_args_error(&parser, "request --local-output, --template-output, or both");
    if (exit_code < 0) {
        inventory = rugp_path_display(v[0].value);
        local = v[3].seen ? rugp_path_display(v[3].value) : NULL;
        template_ = v[4].seen ? rugp_path_display(v[4].value) : NULL;
        seeds = v[5].seen ? rugp_path_display(v[5].value) : NULL;
        rugp_ect_options options = {inventory,  v[1].values, v[1].count, v[2].value,
                                    local,      template_,   seeds,      v[6].seen ? &limit : NULL,
                                    v[7].seen ? &expect : NULL, v[8].flag, v[9].flag};
        rugp_sb report;
        rugp_sb_init(&report);
        rugp_err err = RUGP_ERR_INIT;
        if (rugp_ect_run(&options, &report, &err) == 0) {
            rugp_err encode = RUGP_ERR_INIT;
            if (rugp_py_utf8_encodable(report.data, report.len, RUGP_ECT_CRLF, &encode) < 0) {
                exit_code = rugp_uncaught(RUGP_ECT_PROG, &encode);
            } else {
                rugp_io_write(RUGP_STDOUT, report.data, report.len);
                exit_code = 0;
            }
            rugp_err_clear(&encode);
        } else if (err.kind == RUGP_E_OS || err.kind == RUGP_ECT_TEXT_ERROR) {
            rugp_io_puts(RUGP_STDERR, "extract_crsa_text: error: ");
            rugp_io_write(RUGP_STDERR, err.msg, err.len);
            rugp_io_puts(RUGP_STDERR, "\n");
            exit_code = 2;
        } else {
            exit_code = rugp_uncaught(RUGP_ECT_PROG, &err);
        }
        rugp_err_clear(&err);
        rugp_sb_free(&report);
    }
    free(inventory);
    free(local);
    free(template_);
    free(seeds);
    rugp_pyint_free(&limit);
    rugp_pyint_free(&expect);
    rugp_args_free(&parser);
    return exit_code;
}
