/* Port of rUGP/formats/rio/crsa_vm_stream.py; see crsa_vm_stream.h. */
#ifndef RUGP_RIO_CRSA_VM_STREAM_C
#define RUGP_RIO_CRSA_VM_STREAM_C

#include <setjmp.h>

#include "crsa_vm_stream.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/path.h"
#include "crsa_vm_cp932.h"
#include "rio_class_name.c"
#include "../../include/rugp/utf.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

/* ---- arena and Python-shaped values ---- */

static void *crsa_vv_alloc(crsa_vv_arena *arena, size_t size) {
    size = (size + 15u) & ~(size_t)15u;
    if (!arena->head || arena->head->size - arena->head->used < size) {
        size_t block_size = size > ((size_t)1 << 20) ? size : ((size_t)1 << 20);
        crsa_vv_arena_block *block = (crsa_vv_arena_block *)rugp_xmalloc(sizeof *block + block_size + 16u);
        block->next = arena->head;
        block->size = block_size;
        /* keep data 16-byte aligned regardless of the header size */
        block->used = (16u - ((uintptr_t)block->data & 15u)) & 15u;
        arena->head = block;
    }
    void *pointer = arena->head->data + arena->head->used;
    arena->head->used += size;
    return pointer;
}

static void crsa_vv_arena_free(crsa_vv_arena *arena) {
    crsa_vv_arena_block *block = arena->head;
    while (block) {
        crsa_vv_arena_block *next = block->next;
        free(block);
        block = next;
    }
    arena->head = NULL;
}

static crsa_vv *crsa_vv_new(crsa_vv_arena *arena, crsa_vv_kind kind) {
    crsa_vv *value = (crsa_vv *)crsa_vv_alloc(arena, sizeof *value);
    memset(value, 0, sizeof *value);
    value->kind = kind;
    return value;
}

static crsa_vv *crsa_vv_int(crsa_vv_arena *arena, int64_t number) {
    crsa_vv *value = crsa_vv_new(arena, CRSA_VV_INT);
    value->u.num = number;
    return value;
}

static crsa_vv *crsa_vv_bool(crsa_vv_arena *arena, int truth) {
    crsa_vv *value = crsa_vv_new(arena, CRSA_VV_BOOL);
    value->u.num = truth ? 1 : 0;
    return value;
}

static crsa_vv *crsa_vv_strn(crsa_vv_arena *arena, const char *data, size_t len, int cp932) {
    crsa_vv *value = crsa_vv_new(arena, CRSA_VV_STR);
    char *copy = (char *)crsa_vv_alloc(arena, len + 1);
    if (len) memcpy(copy, data, len);
    copy[len] = '\0';
    value->cp932 = cp932;
    value->u.str.data = copy;
    value->u.str.len = len;
    return value;
}

static crsa_vv *crsa_vv_str(crsa_vv_arena *arena, const char *text) {
    return crsa_vv_strn(arena, text, strlen(text), 0);
}

static crsa_vv *crsa_vv_strf(crsa_vv_arena *arena, const char *format, ...) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(&sb, format, args);
    va_end(args);
    crsa_vv *value = crsa_vv_strn(arena, sb.data ? sb.data : "", sb.len, 0);
    rugp_sb_free(&sb);
    return value;
}

static void crsa_vv_grow(crsa_vv_arena *arena, crsa_vv *value, size_t item_size) {
    if (value->u.seq.count < value->u.seq.cap) return;
    size_t cap = value->u.seq.cap ? value->u.seq.cap * 2 : 4;
    void *items = crsa_vv_alloc(arena, cap * item_size);
    if (value->u.seq.count) memcpy(items, value->u.seq.items, value->u.seq.count * item_size);
    value->u.seq.items = items;
    value->u.seq.cap = cap;
}

static crsa_vv *crsa_vv_get(const crsa_vv *dict, const char *key) {
    if (!dict || dict->kind != CRSA_VV_DICT) return NULL;
    const crsa_vv_pair *pairs = (const crsa_vv_pair *)dict->u.seq.items;
    for (size_t i = 0; i < dict->u.seq.count; i++)
        if (strcmp(pairs[i].key, key) == 0) return pairs[i].value;
    return NULL;
}

/* dict[key] = value: replace in place or append, like a Python dict. */
static void crsa_vv_set(crsa_vv_arena *arena, crsa_vv *dict, const char *key, crsa_vv *value) {
    crsa_vv_pair *pairs = (crsa_vv_pair *)dict->u.seq.items;
    for (size_t i = 0; i < dict->u.seq.count; i++) {
        if (strcmp(pairs[i].key, key) == 0) {
            pairs[i].value = value;
            return;
        }
    }
    crsa_vv_grow(arena, dict, sizeof(crsa_vv_pair));
    pairs = (crsa_vv_pair *)dict->u.seq.items;
    pairs[dict->u.seq.count].key = key;
    pairs[dict->u.seq.count].value = value;
    dict->u.seq.count++;
}

static void crsa_vv_append(crsa_vv_arena *arena, crsa_vv *list, crsa_vv *item) {
    crsa_vv_grow(arena, list, sizeof(crsa_vv *));
    ((crsa_vv **)list->u.seq.items)[list->u.seq.count++] = item;
}

static crsa_vv *crsa_vv_item(const crsa_vv *list, size_t index) {
    return ((crsa_vv **)list->u.seq.items)[index];
}

/* dict(item): shallow copy, later key insertions into either do not show in the other. */
static crsa_vv *crsa_vv_dict_copy(crsa_vv_arena *arena, const crsa_vv *dict) {
    crsa_vv *copy = crsa_vv_new(arena, CRSA_VV_DICT);
    const crsa_vv_pair *pairs = (const crsa_vv_pair *)dict->u.seq.items;
    for (size_t i = 0; i < dict->u.seq.count; i++) crsa_vv_set(arena, copy, pairs[i].key, pairs[i].value);
    return copy;
}

static int crsa_vv_str_is(const crsa_vv *value, const char *text) {
    return value && value->kind == CRSA_VV_STR && !value->cp932 && value->u.str.len == strlen(text)
        && memcmp(value->u.str.data, text, value->u.str.len) == 0;
}

static int64_t crsa_vv_num(const crsa_vv *value) {
    return value ? value->u.num : 0;
}

/* ---- repr ---- */

static void crsa_vv_repr_cp932(rugp_sb *out, const crsa_vv *value) {
    /* Approximate: single-byte cp932 decodes exactly; double-byte characters become U+FFFD
     * (only reached when a VM stream error message prints a cached width-1 CString). */
    rugp_sb text;
    rugp_sb_init(&text);
    const uint8_t *data = (const uint8_t *)value->u.str.data;
    for (size_t i = 0; i < value->u.str.len; i++) {
        uint8_t c = data[i];
        if (c <= 0x80) rugp_utf8_append(&text, c);
        else if (c == 0xA0) rugp_utf8_append(&text, 0xF8F0);
        else if (c > 0xA0 && c <= 0xDF) rugp_utf8_append(&text, 0xFEC0u + c);
        else if (c >= 0xFD) rugp_utf8_append(&text, 0xF8F1u - 0xFDu + c);
        else {
            rugp_utf8_append(&text, 0xFFFD);
            i++;
        }
    }
    rugp_py_repr_str(out, text.data ? text.data : "", text.len);
    rugp_sb_free(&text);
}

static void crsa_vv_repr_inner(rugp_sb *out, const crsa_vv *value, const crsa_vv **stack, int depth) {
    if (!value) {
        rugp_sb_puts(out, "None");
        return;
    }
    for (int i = 0; i < depth; i++) {
        if (stack[i] == value) {
            rugp_sb_puts(out, value->kind == CRSA_VV_DICT ? "{...}" : value->kind == CRSA_VV_LIST ? "[...]" : "(...)");
            return;
        }
    }
    if (depth >= 64) {
        rugp_sb_puts(out, "...");
        return;
    }
    stack[depth] = value;
    switch (value->kind) {
    case CRSA_VV_NONE: rugp_sb_puts(out, "None"); break;
    case CRSA_VV_BOOL: rugp_sb_puts(out, value->u.num ? "True" : "False"); break;
    case CRSA_VV_INT: rugp_sb_printf(out, "%lld", (long long)value->u.num); break;
    case CRSA_VV_STR:
        if (value->cp932) crsa_vv_repr_cp932(out, value);
        else rugp_py_repr_str(out, value->u.str.data, value->u.str.len);
        break;
    case CRSA_VV_DICT: {
        const crsa_vv_pair *pairs = (const crsa_vv_pair *)value->u.seq.items;
        rugp_sb_putc(out, '{');
        for (size_t i = 0; i < value->u.seq.count; i++) {
            if (i) rugp_sb_puts(out, ", ");
            rugp_py_repr_str(out, pairs[i].key, strlen(pairs[i].key));
            rugp_sb_puts(out, ": ");
            crsa_vv_repr_inner(out, pairs[i].value, stack, depth + 1);
        }
        rugp_sb_putc(out, '}');
        break;
    }
    case CRSA_VV_LIST:
    case CRSA_VV_TUPLE: {
        rugp_sb_putc(out, value->kind == CRSA_VV_LIST ? '[' : '(');
        for (size_t i = 0; i < value->u.seq.count; i++) {
            if (i) rugp_sb_puts(out, ", ");
            crsa_vv_repr_inner(out, crsa_vv_item(value, i), stack, depth + 1);
        }
        if (value->kind == CRSA_VV_TUPLE && value->u.seq.count == 1) rugp_sb_putc(out, ',');
        rugp_sb_putc(out, value->kind == CRSA_VV_LIST ? ']' : ')');
        break;
    }
    }
}

void crsa_vv_repr(rugp_sb *out, const crsa_vv *value) {
    const crsa_vv *stack[64];
    crsa_vv_repr_inner(out, value, stack, 0);
}

static void crsa_bytes_repr(rugp_sb *out, const uint8_t *data, size_t size) {
    int has_single = 0, has_double = 0;
    for (size_t i = 0; i < size; i++) {
        if (data[i] == '\'') has_single = 1;
        if (data[i] == '"') has_double = 1;
    }
    char quote = (has_single && !has_double) ? '"' : '\'';
    rugp_sb_putc(out, 'b');
    rugp_sb_putc(out, quote);
    for (size_t i = 0; i < size; i++) {
        uint8_t c = data[i];
        if (c == (uint8_t)quote || c == '\\') {
            rugp_sb_putc(out, '\\');
            rugp_sb_putc(out, (char)c);
        } else if (c == '\t') rugp_sb_puts(out, "\\t");
        else if (c == '\n') rugp_sb_puts(out, "\\n");
        else if (c == '\r') rugp_sb_puts(out, "\\r");
        else if (c < 0x20 || c >= 0x7F) rugp_sb_printf(out, "\\x%02x", c);
        else rugp_sb_putc(out, (char)c);
    }
    rugp_sb_putc(out, quote);
}

/* ---- semantic comparison (crsa_vm_edit._semantic) ---- */

static int crsa_vv_position_key(const crsa_vv *dict, const char *key) {
    if (!strcmp(key, "start") || !strcmp(key, "end") || !strcmp(key, "body") || !strcmp(key, "reference_offset"))
        return 1;
    if (strcmp(key, "offset") != 0) return 0;
    int is_string = crsa_vv_get(dict, "text") && crsa_vv_get(dict, "width") && crsa_vv_get(dict, "role");
    if (is_string || crsa_vv_str_is(crsa_vv_get(dict, "kind"), "object")) return 1;
    if (crsa_vv_get(dict, "order") && crsa_vv_get(dict, "body")) return 1;
    if (dict->u.seq.count == 2 && crsa_vv_get(dict, "offset") && crsa_vv_get(dict, "size")) return 1;
    return 0;
}

static int crsa_vv_semantic_equal_depth(const crsa_vv *a, const crsa_vv *b, int depth) {
    if (depth > 20000) return 0;
    if (a == b) return 1;
    if (!a || !b) return 0;
    int a_seq = a->kind == CRSA_VV_LIST || a->kind == CRSA_VV_TUPLE;
    int b_seq = b->kind == CRSA_VV_LIST || b->kind == CRSA_VV_TUPLE;
    if (a_seq || b_seq) {
        if (!(a_seq && b_seq) || a->u.seq.count != b->u.seq.count) return 0;
        for (size_t i = 0; i < a->u.seq.count; i++)
            if (!crsa_vv_semantic_equal_depth(crsa_vv_item(a, i), crsa_vv_item(b, i), depth + 1)) return 0;
        return 1;
    }
    if (a->kind == CRSA_VV_DICT || b->kind == CRSA_VV_DICT) {
        if (a->kind != b->kind) return 0;
        const crsa_vv_pair *ap = (const crsa_vv_pair *)a->u.seq.items;
        const crsa_vv_pair *bp = (const crsa_vv_pair *)b->u.seq.items;
        size_t a_kept = 0, b_kept = 0;
        for (size_t i = 0; i < a->u.seq.count; i++) if (!crsa_vv_position_key(a, ap[i].key)) a_kept++;
        for (size_t i = 0; i < b->u.seq.count; i++) if (!crsa_vv_position_key(b, bp[i].key)) b_kept++;
        if (a_kept != b_kept) return 0;
        for (size_t i = 0; i < a->u.seq.count; i++) {
            if (crsa_vv_position_key(a, ap[i].key)) continue;
            size_t j = 0;
            while (j < b->u.seq.count && strcmp(bp[j].key, ap[i].key) != 0) j++;
            if (j == b->u.seq.count || crsa_vv_position_key(b, bp[j].key)) return 0;
            if (!crsa_vv_semantic_equal_depth(ap[i].value, bp[j].value, depth + 1)) return 0;
        }
        return 1;
    }
    if (a->kind == CRSA_VV_STR || b->kind == CRSA_VV_STR) {
        return a->kind == b->kind && a->cp932 == b->cp932 && a->u.str.len == b->u.str.len
            && memcmp(a->u.str.data, b->u.str.data, a->u.str.len) == 0;
    }
    if (a->kind == CRSA_VV_NONE || b->kind == CRSA_VV_NONE) return a->kind == b->kind;
    return a->u.num == b->u.num; /* int/bool compare numerically, as in Python */
}

int crsa_vv_semantic_equal(const crsa_vv *a, const crsa_vv *b) {
    return crsa_vv_semantic_equal_depth(a, b, 0);
}

int crsa_vm_depth_limit = 4000;

static int crsa_vv_semantic_walk(crsa_vv *value, int depth, rugp_err *err) {
    if (!value || value->visit == 2) return 0;
    if (value->visit == 1 || depth > 100000)
        return rugp_fail(err, RUGP_E_RECURSION, "maximum recursion depth exceeded");
    if (value->kind == CRSA_VV_DICT || value->kind == CRSA_VV_LIST || value->kind == CRSA_VV_TUPLE) {
        value->visit = 1;
        for (size_t i = 0; i < value->u.seq.count; i++) {
            crsa_vv *child = value->kind == CRSA_VV_DICT ? ((crsa_vv_pair *)value->u.seq.items)[i].value
                                                         : ((crsa_vv **)value->u.seq.items)[i];
            if (crsa_vv_semantic_walk(child, depth + 1, err) < 0) return -1;
        }
    }
    value->visit = 2;
    return 0;
}

int crsa_vv_semantic_check(crsa_vv *value, rugp_err *err) {
    return crsa_vv_semantic_walk(value, 0, err);
}

static int crsa_vm_name_compare(const void *left, const void *right) {
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

int crsa_vm_classes_equal(const crsa_vm_parsed *a, const crsa_vm_parsed *b) {
    /* Counter(names) equality is multiset equality: compare the sorted name lists. */
    if (a->info_count != b->info_count) return 0;
    size_t n = a->info_count;
    const char **left = (const char **)rugp_xmalloc((n ? n : 1) * sizeof *left);
    const char **right = (const char **)rugp_xmalloc((n ? n : 1) * sizeof *right);
    for (size_t i = 0; i < n; i++) {
        left[i] = a->infos[i].name;
        right[i] = b->infos[i].name;
    }
    qsort(left, n, sizeof *left, crsa_vm_name_compare);
    qsort(right, n, sizeof *right, crsa_vm_name_compare);
    int equal = 1;
    for (size_t i = 0; i < n && equal; i++) equal = strcmp(left[i], right[i]) == 0;
    free(left);
    free(right);
    return equal;
}

/* ---- runtime schema: rUGP/formats/rio/crsa_vm_schema.json ---- */

typedef struct crsa_vm_row {
    uint32_t va;
    const rugp_json *row;
} crsa_vm_row;

typedef struct crsa_vm_type {
    const char *name;
    size_t len;
    const rugp_json *row;
} crsa_vm_type;

struct crsa_vm_model {
    char *game;
    crsa_vm_row *rows; /* sorted by va */
    size_t row_count;
    crsa_vm_type *types;
    size_t type_count;
};

static rugp_json *crsa_vm_catalog;
static char *crsa_vm_catalog_path;
static crsa_vm_model *crsa_vm_models;
static size_t crsa_vm_model_count;

char *crsa_vm_schema_path(void) {
#ifdef _WIN32
    const wchar_t *env = _wgetenv(L"RUGP_CRSA_VM_SCHEMA");
    if (env && env[0]) return rugp_win_narrow(env, wcslen(env));
    wchar_t buffer[32768];
    DWORD n = GetModuleFileNameW(NULL, buffer, 32768);
    char *exe = rugp_win_narrow(buffer, n < 32768 ? n : 0);
    const char *relative = "..\\..\\formats\\rio\\crsa_vm_schema.json";
#else
    const char *env = getenv("RUGP_CRSA_VM_SCHEMA");
    if (env && env[0]) return rugp_xstrdup(env);
    char buffer[4096];
    ssize_t n = readlink("/proc/self/exe", buffer, sizeof buffer - 1);
    buffer[n > 0 ? n : 0] = '\0';
    char *exe = rugp_xstrdup(buffer);
    const char *relative = "../../formats/rio/crsa_vm_schema.json";
#endif
    char *dir = NULL, *name = NULL;
    rugp_path_split(exe, &dir, &name);
    char *path = rugp_path_join2(dir[0] ? dir : ".", relative);
    free(exe);
    free(dir);
    free(name);
    return path;
}

static int crsa_vm_schema_invalid(rugp_err *err, const char *game, const char *key, const char *problem) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_puts(&sb, "invalid CRsa VM schema ");
    rugp_py_repr_str(&sb, crsa_vm_catalog_path, strlen(crsa_vm_catalog_path));
    rugp_sb_printf(&sb, ": games.%s.descriptors.%s: %s", game, key, problem);
    return rugp_fail_sb(err, RUGP_E_VALUE, &sb);
}

static int crsa_vm_json_is_i64(const rugp_json *value) {
    return value && value->type == RUGP_JSON_INT && !value->u.integer.big;
}

/* The values C reads from a descriptor row must have the types the bundled file uses. */
static int crsa_vm_check_row(const char *game, const char *key, const rugp_json *row, rugp_err *err) {
    if (!row || row->type != RUGP_JSON_OBJECT) return crsa_vm_schema_invalid(err, game, key, "not an object");
    const rugp_json *name = rugp_json_get(row, "name");
    if (!name || name->type != RUGP_JSON_STRING) return crsa_vm_schema_invalid(err, game, key, "name is not a string");
    if (!crsa_vm_json_is_i64(rugp_json_get(row, "va"))) return crsa_vm_schema_invalid(err, game, key, "va is not an integer");
    static const char *const ints[] = {"flags", "schema", "fields"};
    for (int i = 0; i < 3; i++) {
        const rugp_json *value = rugp_json_get(row, ints[i]);
        if (value && !crsa_vm_json_is_i64(value)) {
            char *problem = rugp_strprintf("%s is not an integer", ints[i]);
            int result = crsa_vm_schema_invalid(err, game, key, problem);
            free(problem);
            return result;
        }
    }
    const rugp_json *members = rugp_json_get(row, "members");
    if (!members) return 0;
    if (members->type != RUGP_JSON_ARRAY) return crsa_vm_schema_invalid(err, game, key, "members is not a list");
    for (size_t i = 0; i < members->u.array.len; i++) {
        const rugp_json *member = members->u.array.items[i];
        if (!member || member->type != RUGP_JSON_OBJECT)
            return crsa_vm_schema_invalid(err, game, key, "a member is not an object");
        const rugp_json *member_name = rugp_json_get(member, "name");
        if (!member_name || member_name->type != RUGP_JSON_STRING || !crsa_vm_json_is_i64(rugp_json_get(member, "type")) ||
            !crsa_vm_json_is_i64(rugp_json_get(member, "offset")) || rugp_json_get(member, "value"))
            return crsa_vm_schema_invalid(err, game, key, "a member needs a string name, integer type and offset and no value");
        for (size_t k = 0; k < member->u.object.len; k++) {
            const rugp_json *value = member->u.object.values[k];
            if (!(value->type == RUGP_JSON_STRING || crsa_vm_json_is_i64(value) || value->type == RUGP_JSON_BOOL ||
                  value->type == RUGP_JSON_NULL))
                return crsa_vm_schema_invalid(err, game, key, "member values must be strings, integers, booleans or null");
        }
    }
    return 0;
}

static int crsa_vm_type_compare(const void *left, const void *right) {
    const crsa_vm_type *a = (const crsa_vm_type *)left, *b = (const crsa_vm_type *)right;
    size_t n = a->len < b->len ? a->len : b->len;
    int c = memcmp(a->name, b->name, n);
    return c ? c : (a->len < b->len ? -1 : (a->len > b->len ? 1 : 0));
}

static int crsa_vm_row_compare(const void *left, const void *right) {
    const crsa_vm_row *a = (const crsa_vm_row *)left, *b = (const crsa_vm_row *)right;
    return a->va < b->va ? -1 : (a->va > b->va ? 1 : 0);
}

/* NativeVmSchema(game): read once per process, validated like Python plus the type checks above. */
static int crsa_vm_load_model(const char *game, const crsa_vm_model **out, rugp_err *err) {
    for (size_t i = 0; i < crsa_vm_model_count; i++) {
        if (!strcmp(crsa_vm_models[i].game, game)) {
            *out = &crsa_vm_models[i];
            return 0;
        }
    }
    if (!crsa_vm_catalog) {
        char *path = crsa_vm_schema_path();
        rugp_sb text;
        rugp_sb_init(&text);
        rugp_err inner = RUGP_ERR_INIT;
        rugp_json *catalog = NULL;
        if (rugp_read_text_utf8_py(path, &text, &inner) < 0 || rugp_json_parse(text.data, text.len, &catalog, &inner) < 0) {
            rugp_sb sb;
            rugp_sb_init(&sb);
            rugp_sb_puts(&sb, "cannot load the CRsa VM schema ");
            rugp_py_repr_str(&sb, path, strlen(path));
            rugp_sb_printf(&sb, " (set RUGP_CRSA_VM_SCHEMA to its path): %s: ", rugp_err_kind_name(inner.kind));
            if (inner.msg) rugp_sb_put(&sb, inner.msg, inner.len);
            rugp_err_clear(&inner);
            rugp_sb_free(&text);
            free(path);
            return rugp_fail_sb(err, RUGP_E_OS, &sb);
        }
        rugp_sb_free(&text);
        if (catalog->type != RUGP_JSON_OBJECT) {
            rugp_json_free(catalog);
            rugp_fail(err, RUGP_E_VALUE, "invalid CRsa VM schema: the top level is not an object");
            free(path);
            return -1;
        }
        crsa_vm_catalog = catalog;
        crsa_vm_catalog_path = path;
    }
    const rugp_json *games = rugp_json_get(crsa_vm_catalog, "games");
    if (!games) return rugp_fail(err, RUGP_E_KEY, "'games'");
    if (games->type != RUGP_JSON_OBJECT)
        return rugp_fail(err, RUGP_E_VALUE, "invalid CRsa VM schema: games is not an object");
    if (!rugp_json_eq_int(rugp_json_get(crsa_vm_catalog, "format_version"), 1) || !rugp_json_get(games, game))
        return rugp_fail(err, RUGP_E_VALUE, "unsupported CRsa schema: %s", game);
    const rugp_json *metadata = rugp_json_get(games, game);
    if (metadata->type != RUGP_JSON_OBJECT)
        return rugp_fail(err, RUGP_E_VALUE, "invalid CRsa VM schema: games.%s is not an object", game);
    const rugp_json *descriptors = rugp_json_get(metadata, "descriptors");
    if (!descriptors) return rugp_fail(err, RUGP_E_KEY, "'descriptors'");
    const rugp_json *types = rugp_json_get(metadata, "types");
    if (descriptors->type != RUGP_JSON_OBJECT || (types && types->type != RUGP_JSON_OBJECT))
        return rugp_fail(err, RUGP_E_VALUE, "invalid CRsa VM schema: descriptors and types of %s must be objects", game);
    crsa_vm_model model;
    memset(&model, 0, sizeof model);
    model.rows = (crsa_vm_row *)rugp_xmalloc((descriptors->u.object.len + 1) * sizeof *model.rows);
    for (size_t i = 0; i < descriptors->u.object.len; i++) {
        const char *key = descriptors->u.object.keys[i];
        rugp_pyint va = RUGP_PYINT_INIT;
        if (rugp_pyint_parse(key, descriptors->u.object.key_lens[i], 10, &va) < 0) {
            rugp_sb repr;
            rugp_sb_init(&repr);
            rugp_py_repr_str(&repr, key, descriptors->u.object.key_lens[i]);
            rugp_fail(err, RUGP_E_VALUE, "invalid literal for int() with base 10: %s", repr.data);
            rugp_sb_free(&repr);
            free(model.rows);
            return -1;
        }
        int in_range = !va.mag && va.small >= 0 && va.small <= 0xFFFFFFFFLL;
        uint32_t value = (uint32_t)va.small;
        rugp_pyint_free(&va);
        if (!in_range || crsa_vm_check_row(game, key, descriptors->u.object.values[i], err) < 0) {
            if (!in_range) crsa_vm_schema_invalid(err, game, key, "the key is not a 32-bit address");
            free(model.rows);
            return -1;
        }
        size_t k = 0;
        while (k < model.row_count && model.rows[k].va != value) k++;
        if (k == model.row_count) model.row_count++;
        model.rows[k].va = value;
        model.rows[k].row = descriptors->u.object.values[i];
    }
    qsort(model.rows, model.row_count, sizeof *model.rows, crsa_vm_row_compare);
    size_t type_total = types ? types->u.object.len : 0;
    model.types = (crsa_vm_type *)rugp_xmalloc((type_total + 1) * sizeof *model.types);
    for (size_t i = 0; i < type_total; i++) {
        const rugp_json *va = types->u.object.values[i];
        const rugp_json *row = NULL;
        if (crsa_vm_json_is_i64(va) && va->u.integer.value >= 0 && va->u.integer.value <= 0xFFFFFFFFLL) {
            crsa_vm_row probe = {(uint32_t)va->u.integer.value, NULL};
            const crsa_vm_row *found =
                (const crsa_vm_row *)bsearch(&probe, model.rows, model.row_count, sizeof *model.rows, crsa_vm_row_compare);
            if (found) row = found->row;
        }
        if (!row) {
            rugp_sb repr;
            rugp_sb_init(&repr);
            rugp_py_repr(&repr, va);
            rugp_fail_sb(err, RUGP_E_KEY, &repr);
            free(model.rows);
            free(model.types);
            return -1;
        }
        model.types[i].name = types->u.object.keys[i];
        model.types[i].len = types->u.object.key_lens[i];
        model.types[i].row = row;
    }
    model.type_count = type_total;
    qsort(model.types, model.type_count, sizeof *model.types, crsa_vm_type_compare);
    model.game = rugp_xstrdup(game);
    crsa_vm_models = (crsa_vm_model *)rugp_xrealloc(crsa_vm_models, (crsa_vm_model_count + 1) * sizeof *crsa_vm_models);
    crsa_vm_models[crsa_vm_model_count] = model;
    *out = &crsa_vm_models[crsa_vm_model_count++];
    return 0;
}

static int64_t crsa_vm_row_int(const rugp_json *row, const char *key, int64_t fallback) {
    const rugp_json *value = rugp_json_get(row, key);
    return value ? value->u.integer.value : fallback;
}

static const char *crsa_vm_row_name(const rugp_json *row) {
    return rugp_json_get(row, "name")->u.string.data;
}

/* ---- stream ---- */

typedef struct crsa_vs {
    const uint8_t *data;
    size_t len;
    size_t pos;
    const crsa_vm_model *model;
    crsa_vv_arena *arena;
    crsa_vv **cache;
    size_t cache_count, cache_cap;
    int preloaded;
    crsa_vv *strings;
    crsa_vv *commands;
    crsa_vv *context;
    crsa_vm_command_info *infos;
    size_t info_count, info_cap;
    rugp_err *err;
    int depth, depth_limit;
    jmp_buf jump;
} crsa_vs;

static void crsa_vs_raise(crsa_vs *s, rugp_err_kind kind, char *message) {
    rugp_fail_owned(s->err, kind, message);
    longjmp(s->jump, 1);
}

/* VmStreamError(f'{self.pos:#x} {self.context}: {message}') */
static void crsa_vs_fail_sb(crsa_vs *s, rugp_sb *message) {
    char *text = rugp_strprintf("0x%llx %s: %s", (unsigned long long)s->pos, s->context->u.str.data,
                                message->data ? message->data : "");
    rugp_sb_free(message);
    crsa_vs_raise(s, RUGP_E_VM_STREAM, text);
}

static void crsa_vs_fail(crsa_vs *s, const char *format, ...) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(&sb, format, args);
    va_end(args);
    crsa_vs_fail_sb(s, &sb);
}

static void crsa_vs_fail_with_value(crsa_vs *s, const char *prefix, const crsa_vv *value, const char *suffix) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_puts(&sb, prefix);
    crsa_vv_repr(&sb, value);
    rugp_sb_puts(&sb, suffix);
    crsa_vs_fail_sb(s, &sb);
}

static void crsa_vs_enter(crsa_vs *s) {
    /* Python would raise RecursionError long before this; keep the C stack bounded. */
    if (++s->depth > s->depth_limit) crsa_vs_raise(s, RUGP_E_RECURSION, rugp_xstrdup("maximum recursion depth exceeded"));
}

static void crsa_vs_leave(crsa_vs *s) {
    s->depth--;
}

static const uint8_t *crsa_vs_take(crsa_vs *s, int64_t n) {
    if (n < 0 || (uint64_t)n > s->len - s->pos) crsa_vs_fail(s, "read beyond payload (%lld)", (long long)n);
    const uint8_t *p = s->data + s->pos;
    s->pos += (size_t)n;
    return p;
}

static uint32_t crsa_vs_u8(crsa_vs *s) { return crsa_vs_take(s, 1)[0]; }
static uint32_t crsa_vs_u16(crsa_vs *s) { return rugp_le16(crsa_vs_take(s, 2)); }
static uint32_t crsa_vs_u32(crsa_vs *s) { return rugp_le32(crsa_vs_take(s, 4)); }

static uint32_t crsa_vs_short(crsa_vs *s) {
    uint32_t n = crsa_vs_u8(s);
    return n == 255 ? crsa_vs_u16(s) : n;
}

static uint32_t crsa_vs_count(crsa_vs *s) {
    uint32_t n = crsa_vs_u16(s);
    return n == 65535 ? crsa_vs_u32(s) : n;
}

static void crsa_vs_hex(rugp_sb *out, const uint8_t *data, size_t size) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; i++) {
        rugp_sb_putc(out, digits[data[i] >> 4]);
        rugp_sb_putc(out, digits[data[i] & 15]);
    }
}

static crsa_vv *crsa_vs_take_hex(crsa_vs *s, int64_t n) {
    const uint8_t *p = crsa_vs_take(s, n);
    rugp_sb sb;
    rugp_sb_init(&sb);
    crsa_vs_hex(&sb, p, (size_t)n);
    crsa_vv *value = crsa_vv_strn(s->arena, sb.data ? sb.data : "", sb.len, 0);
    rugp_sb_free(&sb);
    return value;
}

static void crsa_vs_cache_push(crsa_vs *s, crsa_vv *item) {
    if (s->cache_count == s->cache_cap) {
        s->cache_cap = s->cache_cap ? s->cache_cap * 2 : 256;
        s->cache = (crsa_vv **)rugp_xrealloc(s->cache, s->cache_cap * sizeof *s->cache);
    }
    s->cache[s->cache_count++] = item;
}

static crsa_vv *crsa_vs_tag_dict(crsa_vs *s, const char *kind, crsa_vv *name, int64_t schema) {
    crsa_vv *item = crsa_vv_new(s->arena, CRSA_VV_DICT);
    crsa_vv_set(s->arena, item, "kind", crsa_vv_str(s->arena, kind));
    crsa_vv_set(s->arena, item, "name", name);
    crsa_vv_set(s->arena, item, "schema", crsa_vv_int(s->arena, schema));
    return item;
}

/* bytes.decode('ascii') or raise UnicodeDecodeError (not a VmStreamError). */
static crsa_vv *crsa_vs_ascii(crsa_vs *s, const uint8_t *data, size_t size) {
    for (size_t i = 0; i < size; i++) {
        if (data[i] >= 0x80)
            crsa_vs_raise(s, RUGP_E_UNICODE_DECODE,
                          rugp_strprintf("'ascii' codec can't decode byte 0x%02x in position %lld: ordinal not in range(128)",
                                         data[i], (long long)i));
    }
    return crsa_vv_strn(s->arena, (const char *)data, size, 0);
}

static crsa_vv *crsa_vs_tag(crsa_vs *s, const char *mode, int *is_class) {
    size_t start = s->pos;
    uint32_t word = crsa_vs_u16(s);
    (void)start;
    if (word == 65535) {
        const char *kind;
        crsa_vv *name;
        int64_t schema;
        if (!strcmp(mode, "mfc")) {
            schema = crsa_vs_u16(s);
            uint32_t length = crsa_vs_u16(s);
            const uint8_t *raw = crsa_vs_take(s, length);
            name = crsa_vs_ascii(s, raw, length);
            kind = "mfc_class";
        } else if (!strcmp(mode, "class")) {
            schema = crsa_vs_u16(s);
            uint32_t length = crsa_vs_short(s);
            const uint8_t *encoded = crsa_vs_take(s, length);
            rugp_sb sb;
            rugp_sb_init(&sb);
            rio_decode_class_name(encoded, length, &sb);
            name = crsa_vv_strn(s->arena, sb.data ? sb.data : "", sb.len, 0);
            rugp_sb_free(&sb);
            kind = "class";
        } else {
            schema = crsa_vs_u8(s);
            uint32_t length = crsa_vs_short(s);
            const uint8_t *encoded = crsa_vs_take(s, length);
            if (length < 2 || encoded[0] != '&' || encoded[1] != '-') {
                rugp_sb sb;
                rugp_sb_init(&sb);
                rugp_sb_puts(&sb, "unrecognized native type prefix ");
                crsa_bytes_repr(&sb, encoded, length);
                crsa_vs_fail_sb(s, &sb);
            }
            name = crsa_vs_ascii(s, encoded + 2, length - 2);
            kind = "type";
        }
        crsa_vv *item = crsa_vs_tag_dict(s, kind, name, schema);
        crsa_vs_cache_push(s, item);
        *is_class = 1;
        return item;
    }
    uint32_t tag = word == 0x7fff ? crsa_vs_u32(s) : ((word & 0x7fff) | ((word & 0x8000) ? 0x80000000u : 0));
    uint32_t index = tag & 0x7fffffffu;
    if (index >= s->cache_count)
        crsa_vs_fail(s, "cache index %lu >= %llu (0x%x)", (unsigned long)index, (unsigned long long)s->cache_count, word);
    crsa_vv *item = s->cache[index];
    int cls = (tag & 0x80000000u) != 0;
    const char *expected = cls ? (!strcmp(mode, "class") ? "class" : !strcmp(mode, "type") ? "type" : "mfc_class") : "object";
    if (!crsa_vv_str_is(crsa_vv_get(item, "kind"), expected)) {
        rugp_sb sb;
        rugp_sb_init(&sb);
        rugp_sb_printf(&sb, "cache kind %lu: ", (unsigned long)index);
        crsa_vv_repr(&sb, item);
        rugp_sb_printf(&sb, " expected %s", expected);
        crsa_vs_fail_sb(s, &sb);
    }
    *is_class = cls;
    return item;
}

static void crsa_vs_utf16_error(rugp_sb *out, const uint8_t *raw, size_t units) {
    for (size_t i = 0; i < units; i++) {
        uint32_t u = rugp_le16(raw + 2 * i);
        if (u < 0xD800 || u > 0xDFFF) continue;
        const char *reason;
        if (u >= 0xDC00) reason = "illegal encoding";
        else if (i + 1 == units) reason = "unexpected end of data";
        else {
            uint32_t next = rugp_le16(raw + 2 * i + 2);
            if (next >= 0xDC00 && next <= 0xDFFF) {
                i++;
                continue;
            }
            reason = "illegal UTF-16 surrogate";
        }
        rugp_sb_printf(out, "'utf-16-le' codec can't decode bytes in position %llu-%llu: %s",
                       (unsigned long long)(2 * i), (unsigned long long)(2 * i + 1), reason);
        return;
    }
}

/* Python bytes.decode('cp932') validity; appends the UnicodeDecodeError text on failure. */
static int crsa_vs_cp932_check(const uint8_t *raw, size_t size, rugp_sb *error) {
    for (size_t i = 0; i < size; i++) {
        uint8_t c = raw[i];
        int row;
        if (c >= 0x81 && c <= 0x9F) row = c - 0x81;
        else if (c >= 0xE0 && c <= 0xFC) row = 31 + c - 0xE0;
        else continue;
        if (i + 1 >= size) {
            rugp_sb_printf(error, "'cp932' codec can't decode byte 0x%02x in position %llu: incomplete multibyte sequence",
                           c, (unsigned long long)i);
            return 0;
        }
        uint8_t t = raw[i + 1];
        if (!(crsa_vm_cp932_pairs[row][t >> 3] & (1u << (t & 7)))) {
            rugp_sb_printf(error, "'cp932' codec can't decode byte 0x%02x in position %llu: illegal multibyte sequence",
                           c, (unsigned long long)i);
            return 0;
        }
        i++;
    }
    return 1;
}

static uint32_t crsa_vs_length(crsa_vs *s) {
    uint32_t n = crsa_vs_u8(s);
    if (n < 255) return n;
    n = crsa_vs_u16(s);
    if (n < 65535) return n;
    return crsa_vs_u32(s);
}

static crsa_vv *crsa_vs_string(crsa_vs *s, crsa_vv *role) {
    size_t start = s->pos;
    uint32_t units = crsa_vs_length(s);
    int width = 1;
    if (units == 65534) {
        width = 2;
        units = crsa_vs_length(s);
    }
    if (units > 0x1000000u) crsa_vs_fail(s, "oversized CString");
    size_t offset = s->pos;
    const uint8_t *raw = crsa_vs_take(s, (int64_t)units * width);
    crsa_vv *text;
    if (width == 2) {
        rugp_ustr decoded;
        rugp_ustr_init(&decoded);
        if (rugp_utf16le_decode(raw, (size_t)units * 2, &decoded) != 0) {
            rugp_ustr_free(&decoded);
            rugp_sb sb;
            rugp_sb_init(&sb);
            rugp_sb_puts(&sb, "invalid CString: ");
            crsa_vs_utf16_error(&sb, raw, units);
            crsa_vs_fail_sb(s, &sb);
        }
        rugp_sb utf8;
        rugp_sb_init(&utf8);
        rugp_ustr_to_utf8(&utf8, &decoded);
        text = crsa_vv_strn(s->arena, utf8.data ? utf8.data : "", utf8.len, 0);
        rugp_sb_free(&utf8);
        rugp_ustr_free(&decoded);
    } else {
        rugp_sb error;
        rugp_sb_init(&error);
        if (!crsa_vs_cp932_check(raw, units, &error)) {
            rugp_sb sb;
            rugp_sb_init(&sb);
            rugp_sb_printf(&sb, "invalid CString: %s", error.data);
            rugp_sb_free(&error);
            crsa_vs_fail_sb(s, &sb);
        }
        text = crsa_vv_strn(s->arena, (const char *)raw, units, 1);
    }
    crsa_vv *value = crsa_vv_new(s->arena, CRSA_VV_DICT);
    crsa_vv_set(s->arena, value, "offset", crsa_vv_int(s->arena, (int64_t)offset));
    crsa_vv_set(s->arena, value, "start", crsa_vv_int(s->arena, (int64_t)start));
    crsa_vv_set(s->arena, value, "end", crsa_vv_int(s->arena, (int64_t)s->pos));
    crsa_vv_set(s->arena, value, "text", text);
    crsa_vv_set(s->arena, value, "width", crsa_vv_int(s->arena, width));
    crsa_vv_set(s->arena, value, "role", role);
    crsa_vv_set(s->arena, value, "context", s->context);
    crsa_vv_append(s->arena, s->strings, value);
    return value;
}

static crsa_vv *crsa_vs_role(crsa_vs *s, const crsa_vv *base, const char *suffix) {
    return crsa_vv_strf(s->arena, "%s%s", base->u.str.data, suffix);
}

static crsa_vv *crsa_vs_inline(crsa_vs *s, crsa_vv *item);

static crsa_vv *crsa_vs_objref(crsa_vs *s, crsa_vv *role) {
    crsa_vs_enter(s);
    if (!s->preloaded) {
        s->preloaded = 1;
        uint32_t n = crsa_vs_short(s);
        if (n > 128) crsa_vs_fail(s, "ancestor preload %lu", (unsigned long)n);
        for (uint32_t i = 0; i < n; i++) {
            crsa_vv *ancestor = crsa_vv_new(s->arena, CRSA_VV_DICT);
            crsa_vv_set(s->arena, ancestor, "kind", crsa_vv_str(s->arena, "object"));
            crsa_vv_set(s->arena, ancestor, "name", crsa_vv_strf(s->arena, "ancestor_%lu", (unsigned long)i));
            crsa_vs_cache_push(s, ancestor);
        }
    }
    size_t start = s->pos;
    int is_class;
    crsa_vv *item = crsa_vs_tag(s, "class", &is_class);
    if (!is_class) {
        crsa_vv *copy = crsa_vv_dict_copy(s->arena, item);
        crsa_vv_set(s->arena, copy, "cached", crsa_vv_bool(s->arena, 1));
        crsa_vv_set(s->arena, copy, "reference_offset", crsa_vv_int(s->arena, (int64_t)start));
        crsa_vs_leave(s);
        return copy;
    }
    uint32_t flags = crsa_vs_u16(s);
    crsa_vv *result = crsa_vv_new(s->arena, CRSA_VV_DICT);
    crsa_vv_set(s->arena, result, "kind", crsa_vv_str(s->arena, "object"));
    crsa_vv_set(s->arena, result, "name", crsa_vv_get(item, "name"));
    crsa_vv_set(s->arena, result, "schema", crsa_vv_get(item, "schema"));
    crsa_vv_set(s->arena, result, "flags", crsa_vv_int(s->arena, flags));
    crsa_vv_set(s->arena, result, "offset", crsa_vv_int(s->arena, (int64_t)start));
    if (flags & 0x40) {
        crsa_vs_cache_push(s, result);
        crsa_vv_set(s->arena, result, "inline", crsa_vs_inline(s, item));
    } else {
        if ((flags & 0x108) == 0x108) {
            uint32_t key = crsa_vs_u32(s);
            uint32_t size = crsa_vs_u32(s);
            crsa_vv_set(s->arena, result, "key", crsa_vv_int(s->arena, key));
            crsa_vv_set(s->arena, result, "size", crsa_vv_int(s->arena, size));
        } else {
            crsa_vv_set(s->arena, result, "resource_name", crsa_vs_string(s, crsa_vs_role(s, role, ".resource_name")));
        }
        crsa_vv_set(s->arena, result, "parent", crsa_vs_objref(s, crsa_vs_role(s, role, ".parent")));
        uint32_t mode = flags & 3;
        if (mode == 0) crsa_vv_set(s->arena, result, "ordinal", crsa_vv_int(s->arena, crsa_vs_u8(s)));
        else if (mode == 1) crsa_vv_set(s->arena, result, "ordinal", crsa_vv_int(s->arena, crsa_vs_u32(s)));
        else crsa_vs_fail(s, "unsupported native reference mode %lu", (unsigned long)mode);
        crsa_vs_cache_push(s, result);
    }
    crsa_vv_set(s->arena, result, "end", crsa_vv_int(s->arena, (int64_t)s->pos));
    crsa_vs_leave(s);
    return result;
}

static crsa_vv *crsa_vs_object(crsa_vs *s) {
    int is_class;
    crsa_vv *item = crsa_vs_tag(s, "class", &is_class);
    if (!is_class) return item;
    crsa_vs_enter(s);
    crsa_vv *result = crsa_vv_new(s->arena, CRSA_VV_DICT);
    crsa_vv_set(s->arena, result, "kind", crsa_vv_str(s->arena, "object"));
    crsa_vv_set(s->arena, result, "name", crsa_vv_get(item, "name"));
    crsa_vv_set(s->arena, result, "schema", crsa_vv_get(item, "schema"));
    crsa_vs_cache_push(s, result);
    crsa_vv_set(s->arena, result, "value", crsa_vs_inline(s, item));
    crsa_vs_leave(s);
    return result;
}

static void crsa_vs_mfc_object(crsa_vs *s) {
    int is_class;
    crsa_vv *item = crsa_vs_tag(s, "mfc", &is_class);
    if (!is_class) return;
    crsa_vv *result = crsa_vv_new(s->arena, CRSA_VV_DICT);
    crsa_vv_set(s->arena, result, "kind", crsa_vv_str(s->arena, "object"));
    crsa_vv_set(s->arena, result, "name", crsa_vv_get(item, "name"));
    crsa_vv_set(s->arena, result, "schema", crsa_vv_get(item, "schema"));
    crsa_vs_cache_push(s, result);
    if (crsa_vv_str_is(crsa_vv_get(item, "name"), "CMN_Time_2G") && crsa_vv_num(crsa_vv_get(item, "schema")) == 0)
        crsa_vv_set(s->arena, result, "value", crsa_vv_int(s->arena, crsa_vs_u32(s)));
    else
        crsa_vs_fail_with_value(s, "unhandled MFC object ", item, "");
}

static int crsa_vs_name_in(const crsa_vv *name, const char *const *names) {
    for (size_t i = 0; names[i]; i++)
        if (crsa_vv_str_is(name, names[i])) return 1;
    return 0;
}

static crsa_vv *crsa_vs_inline(crsa_vs *s, crsa_vv *item) {
    static const char *const fades[] = {
        "CFadeData", "CFadeInvert", "CFadeCarten", "CFadeXsHRasterHOffset", "CFadeXsSqrRaster_HRasterV_VRasterH",
        "CFadeMulHorz", "CFadeMozaik", "CFadeNormal", "CFadeRatio", "CFadeShock", "CFadeHorzLine", "CFadeSdtRatio",
        "CFadeSdtMulQube", "CFadeStepRatio", "CFadeMergeBlack", "CFadeRSideCarten", "CFadeStretchAnti", "CFadeStretch",
        "CFadeSdtSpriteStretch", "CFadeOverStretchAnti", "CFadeTelevisionWipe", "CFadeXsRasterNoize",
        "CFadeXsCircleRaster", "CFadeXsSrcRotate", "CFadeQubeStretchAnti", NULL};
    static const char *const stretches[] = {
        "CFadeStretchAnti", "CFadeStretch", "CFadeSdtSpriteStretch", "CFadeOverStretchAnti", "CFadeQubeStretchAnti", NULL};
    crsa_vv *name = crsa_vv_get(item, "name");
    int64_t schema = crsa_vv_num(crsa_vv_get(item, "schema"));
    crsa_vv_arena *arena = s->arena;
    crsa_vv *result = crsa_vv_new(arena, CRSA_VV_DICT);
    crsa_vs_enter(s);
    if (crsa_vv_str_is(name, "CPostureMoment") && schema == 6) {
        crsa_vs_u8(s);
        uint32_t version = crsa_vs_u8(s);
        crsa_vs_u8(s);
        if (version != 11) crsa_vs_fail(s, "PostureMoment embedded version %lu", (unsigned long)version);
        uint32_t flags = crsa_vs_u32(s);
        crsa_vv *refs = crsa_vv_new(arena, CRSA_VV_LIST);
        for (int i = 0; i < 3; i++) crsa_vv_append(arena, refs, crsa_vs_objref(s, crsa_vv_str(arena, "posture.curve")));
        crsa_vs_take(s, 12 + 6 + 12);
        crsa_vv *text = crsa_vs_string(s, crsa_vv_str(arena, "posture.identifier"));
        uint32_t tail = crsa_vs_u32(s);
        crsa_vv_set(arena, result, "version", crsa_vv_int(arena, version));
        crsa_vv_set(arena, result, "flags", crsa_vv_int(arena, flags));
        crsa_vv_set(arena, result, "refs", refs);
        crsa_vv_set(arena, result, "text", text);
        crsa_vv_set(arena, result, "tail", crsa_vv_int(arena, tail));
    } else if (crsa_vv_str_is(name, "CMoveAcsOngen") && schema == 3) {
        crsa_vs_take(s, 12);
        int64_t records = 0;
        for (;;) {
            uint32_t kind = crsa_vs_u8(s);
            if (kind == 0x70) break;
            if (kind != 2 && kind != 3) crsa_vs_fail(s, "curve point type %lu", (unsigned long)kind);
            uint32_t options = crsa_vs_u8(s);
            crsa_vs_take(s, 4);
            uint32_t condition = kind == 3 ? (options & 1) : options;
            int64_t coordinates = condition ? 12 : 8;
            crsa_vs_take(s, coordinates);
            if (kind == 3) crsa_vs_take(s, (int64_t)crsa_vs_u16(s) * coordinates);
            if (kind == 2 || (options & 2)) crsa_vs_mfc_object(s);
            records++;
        }
        crsa_vs_take(s, 15);
        crsa_vv_set(arena, result, "curve_points", crsa_vv_int(arena, records));
    } else if (crsa_vs_name_in(name, fades) && schema == 12) {
        if (crsa_vv_str_is(name, "CFadeCarten")) crsa_vs_take(s, 6);
        uint32_t count = crsa_vs_u16(s);
        uint32_t mode = crsa_vs_u16(s);
        crsa_vv *refs = crsa_vv_new(arena, CRSA_VV_LIST);
        for (int i = 0; i < 3; i++) crsa_vv_append(arena, refs, crsa_vs_objref(s, crsa_vv_str(arena, "fade.resource")));
        crsa_vs_take(s, 24 + (int64_t)count * 4);
        if (name->u.str.len >= 7 && memcmp(name->u.str.data, "CFadeXs", 7) == 0) {
            crsa_vs_take(s, 6);
            crsa_vs_take(s, crsa_vv_str_is(name, "CFadeXsSrcRotate") ? 18 : 11);
        }
        if (crsa_vv_str_is(name, "CFadeXsRasterNoize")) crsa_vs_take(s, 6);
        if (crsa_vv_str_is(name, "CFadeXsCircleRaster")) crsa_vs_take(s, 4);
        if (crsa_vs_name_in(name, stretches)) crsa_vs_take(s, 17);
        if (crsa_vv_str_is(name, "CFadeOverStretchAnti")) crsa_vs_take(s, 8);
        if (crsa_vv_str_is(name, "CFadeQubeStretchAnti")) crsa_vs_take(s, 27);
        if (crsa_vv_str_is(name, "CFadeTelevisionWipe")) crsa_vs_take(s, 1);
        crsa_vv_set(arena, result, "count", crsa_vv_int(arena, count));
        crsa_vv_set(arena, result, "mode", crsa_vv_int(arena, mode));
        crsa_vv_set(arena, result, "refs", refs);
    } else if (crsa_vv_str_is(name, "CAcsPos") && schema == 2) {
        crsa_vv_set(arena, result, "position", crsa_vs_take_hex(s, 32));
    } else if (crsa_vv_str_is(name, "CDcAgesModelQsT") && schema == 2) {
        uint32_t version = crsa_vs_u8(s);
        if (version != 1) crsa_vs_fail(s, "model embedded version %lu", (unsigned long)version);
        uint32_t flags = crsa_vs_u32(s);
        crsa_vs_take(s, 12);
        crsa_vv *buffers = crsa_vv_new(arena, CRSA_VV_LIST);
        for (int i = 0; i < 2; i++) {
            uint32_t size = crsa_vs_u32(s);
            crsa_vv *buffer = crsa_vv_new(arena, CRSA_VV_DICT);
            crsa_vv_set(arena, buffer, "offset", crsa_vv_int(arena, (int64_t)s->pos));
            crsa_vv_set(arena, buffer, "size", crsa_vv_int(arena, size));
            crsa_vv_append(arena, buffers, buffer);
            crsa_vs_take(s, size);
        }
        uint32_t parts = crsa_vs_count(s);
        for (uint32_t i = 0; i < parts; i++) {
            crsa_vs_objref(s, crsa_vv_str(arena, "model.part.texture"));
            crsa_vs_take(s, 20);
        }
        crsa_vv *texture = crsa_vs_objref(s, crsa_vv_str(arena, "model.texture"));
        crsa_vs_take(s, 8);
        crsa_vv_set(arena, result, "version", crsa_vv_int(arena, version));
        crsa_vv_set(arena, result, "flags", crsa_vv_int(arena, flags));
        crsa_vv_set(arena, result, "buffers", buffers);
        crsa_vv_set(arena, result, "parts", crsa_vv_int(arena, parts));
        crsa_vv_set(arena, result, "texture", texture);
    } else {
        crsa_vs_fail_with_value(s, "inline CObject ", item, "");
    }
    crsa_vs_leave(s);
    return result;
}

static const rugp_json *crsa_vs_descriptor_or_null(const crsa_vm_model *model, uint32_t va) {
    crsa_vm_row probe = {va, NULL};
    const crsa_vm_row *found =
        (const crsa_vm_row *)bsearch(&probe, model->rows, model->row_count, sizeof *model->rows, crsa_vm_row_compare);
    return found ? found->row : NULL;
}

/* self.model.types.get(name) */
static const rugp_json *crsa_vs_type_row(const crsa_vm_model *model, const crsa_vv *name) {
    if (!name || name->kind != CRSA_VV_STR || name->cp932) return NULL;
    crsa_vm_type probe = {name->u.str.data, name->u.str.len, NULL};
    const crsa_vm_type *found =
        (const crsa_vm_type *)bsearch(&probe, model->types, model->type_count, sizeof *model->types, crsa_vm_type_compare);
    return found ? found->row : NULL;
}

static const rugp_json *crsa_vs_descriptor(crsa_vs *s, uint32_t va) {
    const rugp_json *row = crsa_vs_descriptor_or_null(s->model, va);
    if (!row) crsa_vs_raise(s, RUGP_E_VM_STREAM, rugp_strprintf("unknown native field descriptor: 0x%lx", (unsigned long)va));
    return row;
}

/* row['fields'] */
static int64_t crsa_vs_row_fields(crsa_vs *s, const rugp_json *row) {
    const rugp_json *fields = rugp_json_get(row, "fields");
    if (!fields) crsa_vs_raise(s, RUGP_E_KEY, rugp_xstrdup("'fields'"));
    return fields->u.integer.value;
}

/* A schema member value (str, int, bool or None) as a parse value. */
static crsa_vv *crsa_vv_from_json(crsa_vv_arena *arena, const rugp_json *value) {
    switch (value->type) {
    case RUGP_JSON_STRING: return crsa_vv_strn(arena, value->u.string.data, value->u.string.len, 0);
    case RUGP_JSON_INT: return crsa_vv_int(arena, value->u.integer.value);
    case RUGP_JSON_BOOL: return crsa_vv_bool(arena, value->u.boolean);
    default: return crsa_vv_new(arena, CRSA_VV_NONE);
    }
}

static crsa_vv *crsa_vs_type_identifier(crsa_vs *s) {
    uint32_t kind = crsa_vs_u16(s);
    if (kind == 0x2d6b || kind == 0x2f1a) {
        uint32_t schema = crsa_vs_u16(s);
        uint32_t length = crsa_vs_u16(s);
        const uint8_t *raw = crsa_vs_take(s, length);
        crsa_vv *name = crsa_vs_ascii(s, raw, length);
        crsa_vv *result = crsa_vv_new(s->arena, CRSA_VV_DICT);
        crsa_vv_set(s->arena, result, "name", name);
        crsa_vv_set(s->arena, result, "schema", crsa_vv_int(s->arena, schema));
        crsa_vv_set(s->arena, result, "scalar", crsa_vv_bool(s->arena, kind == 0x2f1a));
        return result;
    }
    if (kind == 0x369e || kind == 0x1e57) {
        int flag;
        crsa_vv *typ = crsa_vs_tag(s, kind == 0x369e ? "type" : "class", &flag);
        if (!flag) crsa_vs_fail(s, "type identifier points to object");
        return typ;
    }
    crsa_vs_fail(s, "unknown type identifier 0x%lx", (unsigned long)kind);
    return NULL;
}

static crsa_vv *crsa_vs_variant(crsa_vs *s, crsa_vv *role, int wide) {
    uint32_t tag = crsa_vs_u32(s);
    crsa_vv *result;
    if (tag == 4 && wide) {
        crsa_vv *typ = crsa_vs_type_identifier(s);
        crsa_vv *scalar = crsa_vv_get(typ, "scalar");
        if (!scalar || !crsa_vv_num(scalar)) crsa_vs_fail_with_value(s, "wide non-scalar ", typ, "");
        const rugp_json *row = crsa_vs_type_row(s->model, crsa_vv_get(typ, "name"));
        if (!row) crsa_vs_fail_with_value(s, "wide literal size ", typ, "");
        int64_t fields = crsa_vs_row_fields(s, row);
        if (!(0 < fields && fields <= 8)) crsa_vs_fail_with_value(s, "wide literal size ", typ, "");
        result = crsa_vv_new(s->arena, CRSA_VV_DICT);
        crsa_vv_set(s->arena, result, "type", crsa_vv_get(typ, "name"));
        crsa_vv_set(s->arena, result, "raw", crsa_vs_take_hex(s, fields));
        return result;
    }
    uint32_t mode = tag & 3;
    if (mode == 0) return crsa_vs_objref(s, role);
    if (mode == 1) return crsa_vs_string(s, role);
    if (mode == 2) {
        int64_t signed_tag = tag < 0x80000000u ? (int64_t)tag : (int64_t)tag - INT64_C(0x100000000);
        int64_t shifted = signed_tag >= 0 ? signed_tag / 4 : -((-signed_tag + 3) / 4);
        result = crsa_vv_new(s->arena, CRSA_VV_DICT);
        crsa_vv_set(s->arena, result, "integer", crsa_vv_int(s->arena, shifted));
        return result;
    }
    uint32_t subtype = crsa_vs_u32(s);
    if (subtype == 0x137) {
        result = crsa_vv_new(s->arena, CRSA_VV_DICT);
        crsa_vv_set(s->arena, result, "mode3", crsa_vv_int(s->arena, subtype));
        crsa_vv_set(s->arena, result, "value", crsa_vv_int(s->arena, crsa_vs_u32(s)));
        return result;
    }
    if (subtype == 0x138) {
        result = crsa_vv_new(s->arena, CRSA_VV_DICT);
        crsa_vv_set(s->arena, result, "mode3", crsa_vv_int(s->arena, subtype));
        return result;
    }
    crsa_vs_fail(s, "variant mode 3 subtype 0x%lx", (unsigned long)subtype);
    return NULL;
}

static crsa_vv *crsa_vs_native_object(crsa_vs *s, crsa_vv *role);

static crsa_vv *crsa_vs_field(crsa_vs *s, uint32_t typ, crsa_vv *role) {
    const rugp_json *row = crsa_vs_descriptor(s, typ);
    const char *row_name = crsa_vm_row_name(row);
    int64_t raw_flags = crsa_vm_row_int(row, "flags", crsa_vm_row_int(row, "schema", 0));
    uint32_t flags = (uint32_t)(raw_flags & 0x7fffffff);
    uint32_t kind = flags & 0x70000000u;
    if (kind >= 0x60000000u) return crsa_vs_objref(s, role);
    if (kind != 0x10000000u) crsa_vs_fail(s, "field kind 0x%lx %s", (unsigned long)flags, row_name);
    if (flags == 0x10000000u) return crsa_vs_string(s, role);
    if (flags == 0x11000000u || flags == 0x12000000u || flags == 0x13000000u) return crsa_vv_int(s->arena, crsa_vs_u8(s));
    if (flags == 0x14000000u || flags == 0x15000000u) return crsa_vv_int(s->arena, crsa_vs_u16(s));
    if (flags == 0x16000000u || flags == 0x17000000u || flags == 0x18000000u) return crsa_vv_int(s->arena, crsa_vs_u32(s));
    if (flags == 0x19000000u) return crsa_vs_take_hex(s, 8);
    if (flags == 0x1b000000u) return crsa_vs_variant(s, role, strcmp(row_name, "_CVmVar64") == 0);
    if (flags == 0x1c000000u) return crsa_vs_native_object(s, role);
    if (strcmp(row_name, "_VCOLOR") == 0 && flags == 0x1a000000u && crsa_vs_row_fields(s, row) == 4)
        return crsa_vv_int(s->arena, crsa_vs_u32(s));
    if (flags == 0x10500000u) return crsa_vs_object(s);
    if (flags != 0x10200000u && flags != 0x10400000u && flags != 0x1a000000u && flags != 0x1d000000u
        && flags != 0x1e000000u && crsa_vs_row_fields(s, row) <= 4096) {
        crsa_vv *result = crsa_vv_new(s->arena, CRSA_VV_DICT);
        crsa_vv_set(s->arena, result, "type", crsa_vv_str(s->arena, row_name));
        crsa_vv_set(s->arena, result, "raw", crsa_vs_take_hex(s, crsa_vs_row_fields(s, row)));
        return result;
    }
    crsa_vs_fail(s, "unhandled field %s 0x%lx", row_name, (unsigned long)flags);
    return NULL;
}

static crsa_vv *crsa_vs_native_object(crsa_vs *s, crsa_vv *role) {
    int is_new;
    crsa_vv *item = crsa_vs_tag(s, "type", &is_new);
    if (!is_new) return item;
    crsa_vv *name = crsa_vv_get(item, "name");
    const rugp_json *row = crsa_vs_type_row(s->model, name);
    if (!row) crsa_vs_fail(s, "unknown native type %s", name->u.str.data);
    crsa_vs_enter(s);
    crsa_vv *result = crsa_vv_new(s->arena, CRSA_VV_DICT);
    crsa_vv *fields = crsa_vv_new(s->arena, CRSA_VV_LIST);
    crsa_vv_set(s->arena, result, "kind", crsa_vv_str(s->arena, "object"));
    crsa_vv_set(s->arena, result, "name", name);
    crsa_vv_set(s->arena, result, "schema", crsa_vv_get(item, "schema"));
    crsa_vv_set(s->arena, result, "fields", fields);
    crsa_vs_cache_push(s, result);
    /* NativeVmSchema.fields(row['va']) */
    const rugp_json *described = crsa_vs_descriptor(s, (uint32_t)crsa_vm_row_int(row, "va", 0));
    if ((crsa_vm_row_int(described, "flags", 0) & 0x70000000) == 0x30000000) {
        const rugp_json *members = rugp_json_get(described, "members");
        if (!members)
            crsa_vs_raise(s, RUGP_E_VM_STREAM, rugp_strprintf("unresolved native members: %s", crsa_vm_row_name(described)));
        for (size_t i = 0; i < members->u.array.len; i++) {
            const rugp_json *member = members->u.array.items[i];
            const rugp_json *member_name = rugp_json_get(member, "name");
            /* f'{role}.{item["name"]}.{field["name"] or field["offset"]}' */
            rugp_sb label;
            rugp_sb_init(&label);
            if (member_name->u.string.len) rugp_sb_put(&label, member_name->u.string.data, member_name->u.string.len);
            else rugp_py_str(&label, rugp_json_get(member, "offset"));
            crsa_vv *field_role = crsa_vv_strf(s->arena, "%s.%s.%s", role->u.str.data, name->u.str.data,
                                               label.data ? label.data : "");
            rugp_sb_free(&label);
            crsa_vv *value = crsa_vs_field(s, (uint32_t)rugp_json_get(member, "type")->u.integer.value, field_role);
            crsa_vv *entry = crsa_vv_new(s->arena, CRSA_VV_DICT); /* dict(**field, value=value) */
            for (size_t k = 0; k < member->u.object.len; k++)
                crsa_vv_set(s->arena, entry, member->u.object.keys[k], crsa_vv_from_json(s->arena, member->u.object.values[k]));
            crsa_vv_set(s->arena, entry, "value", value);
            crsa_vv_append(s->arena, fields, entry);
        }
    }
    crsa_vs_leave(s);
    return result;
}

static crsa_vv *crsa_vs_bindings(crsa_vs *s) {
    crsa_vs_u16(s);
    uint32_t n = crsa_vs_count(s);
    if (n > 65535) crsa_vs_fail(s, "oversized binding array");
    crsa_vv *result = crsa_vv_new(s->arena, CRSA_VV_LIST);
    for (uint32_t i = 0; i < n; i++) {
        crsa_vv *typ = crsa_vs_type_identifier(s);
        uint32_t word = crsa_vs_u16(s);
        crsa_vv *descriptor;
        if (word == 0xffff) {
            uint32_t offset = crsa_vs_u32(s);
            descriptor = crsa_vv_new(s->arena, CRSA_VV_DICT);
            crsa_vv_set(s->arena, descriptor, "kind", crsa_vv_str(s->arena, "field"));
            crsa_vv_set(s->arena, descriptor, "name", crsa_vv_get(typ, "name"));
            crsa_vv_set(s->arena, descriptor, "offset", crsa_vv_int(s->arena, offset));
            crsa_vs_cache_push(s, descriptor);
        } else {
            uint32_t index = word == 0x7fff ? (crsa_vs_u32(s) & 0x7fffffffu) : (word & 0x7fffu);
            if (index >= s->cache_count || !crsa_vv_str_is(crsa_vv_get(s->cache[index], "kind"), "field"))
                crsa_vs_fail(s, "unknown field cache %lu", (unsigned long)index);
            descriptor = s->cache[index];
        }
        crsa_vv *type_name = crsa_vv_get(typ, "name");
        crsa_vv *role = crsa_vv_strf(s->arena, "generic.binding.%s.%lld", type_name->u.str.data,
                                     (long long)crsa_vv_num(crsa_vv_get(descriptor, "offset")));
        crsa_vv *value = crsa_vs_variant(s, role, 0);
        crsa_vv *binding = crsa_vv_new(s->arena, CRSA_VV_DICT);
        crsa_vv_set(s->arena, binding, "descriptor", descriptor);
        crsa_vv_set(s->arena, binding, "value", value);
        crsa_vv_append(s->arena, result, binding);
    }
    return result;
}

static crsa_vv *crsa_vs_call_argument_bindings(crsa_vs *s) {
    crsa_vv *result = crsa_vv_new(s->arena, CRSA_VV_LIST);
    uint32_t n = crsa_vs_short(s);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t flag = crsa_vs_u16(s);
        crsa_vv *role = crsa_vv_strf(s->arena, "call.binding.%lu", (unsigned long)i);
        crsa_vv *value = (flag & 0x8000) ? crsa_vs_string(s, role) : crsa_vs_objref(s, role);
        crsa_vv *pair = crsa_vv_new(s->arena, CRSA_VV_TUPLE);
        crsa_vv_append(s->arena, pair, crsa_vv_int(s->arena, flag));
        crsa_vv_append(s->arena, pair, value);
        crsa_vv_append(s->arena, result, pair);
    }
    return result;
}

static void crsa_vs_command(crsa_vs *s, uint32_t ordinal) {
    crsa_vv_arena *arena = s->arena;
    size_t start = s->pos;
    int is_new;
    crsa_vv *typ = crsa_vs_tag(s, "class", &is_new);
    crsa_vv *type_name = crsa_vv_get(typ, "name");
    if (!is_new || type_name->u.str.len < 3 || memcmp(type_name->u.str.data, "CVm", 3) != 0)
        crsa_vs_fail_with_value(s, "not a command type ", typ, "");
    if (crsa_vv_num(crsa_vv_get(typ, "schema")) != 21) crsa_vs_fail_with_value(s, "unsupported command schema ", typ, "");
    const char *name = type_name->u.str.data;
    s->context = crsa_vv_strf(arena, "command_%lu:%s", (unsigned long)ordinal, name);
    size_t body = s->pos;
    uint32_t target = crsa_vs_u32(s);
    uint32_t flags = crsa_vs_u32(s);
    crsa_vv *fields = crsa_vv_new(arena, CRSA_VV_DICT);
    crsa_vm_command_info info;
    memset(&info, 0, sizeof info);
    if (!strcmp(name, "CVmCall")) {
        crsa_vv_set(arena, fields, "script", crsa_vs_objref(s, crsa_vv_str(arena, "call.script")));
        uint32_t n = crsa_vs_u16(s);
        crsa_vv *arguments = crsa_vv_new(arena, CRSA_VV_LIST);
        for (uint32_t i = 0; i < n; i++)
            crsa_vv_append(arena, arguments, crsa_vs_variant(s, crsa_vv_strf(arena, "call.argument.%lu", (unsigned long)i), 1));
        crsa_vv_set(arena, fields, "arguments", arguments);
        crsa_vv_set(arena, fields, "bindings", crsa_vs_call_argument_bindings(s));
    } else if (!strcmp(name, "CVmJump") || !strcmp(name, "CVmLabel")) {
        crsa_vv_set(arena, fields, "target", crsa_vs_objref(s, crsa_vv_strf(arena, "%s.target", name)));
    } else if (!strcmp(name, "CVmRet")) {
    } else if (!strcmp(name, "CVmMsg3")) {
        uint32_t group = crsa_vs_u16(s);
        uint32_t index = crsa_vs_u16(s);
        uint32_t first = crsa_vs_u8(s);
        uint32_t second = crsa_vs_u8(s);
        crsa_vv *records = crsa_vv_new(arena, CRSA_VV_LIST);
        info.first_records = (crsa_vv **)crsa_vv_alloc(arena, (first ? first : 1) * sizeof(crsa_vv *));
        for (uint32_t i = 0; i < first; i++) {
            const uint8_t *raw = crsa_vs_take(s, 12);
            crsa_vv *record = crsa_vv_new(arena, CRSA_VV_TUPLE);
            for (int k = 0; k < 3; k++) crsa_vv_append(arena, record, crsa_vv_int(arena, rugp_le32(raw + 4 * k)));
            crsa_vv_append(arena, records, record);
            info.first_records[i] = record;
        }
        crsa_vv *voices = crsa_vv_new(arena, CRSA_VV_LIST);
        info.second_records = (uint16_t (*)[6])crsa_vv_alloc(arena, (second ? second : 1) * sizeof *info.second_records);
        for (uint32_t i = 0; i < second; i++) {
            const uint8_t *raw = crsa_vs_take(s, 10);
            crsa_vv *voice = crsa_vv_new(arena, CRSA_VV_TUPLE);
            for (int k = 0; k < 4; k++) {
                info.second_records[i][k] = rugp_le16(raw + 2 * k);
                crsa_vv_append(arena, voice, crsa_vv_int(arena, info.second_records[i][k]));
            }
            for (int k = 0; k < 2; k++) {
                info.second_records[i][4 + k] = raw[8 + k];
                crsa_vv_append(arena, voice, crsa_vv_int(arena, raw[8 + k]));
            }
            crsa_vv_append(arena, voices, voice);
        }
        crsa_vv_set(arena, fields, "group", crsa_vv_int(arena, group));
        crsa_vv_set(arena, fields, "index", crsa_vv_int(arena, index));
        crsa_vv_set(arena, fields, "first_records", records);
        crsa_vv_set(arena, fields, "second_records", voices);
        info.is_msg3 = 1;
        info.group = (uint16_t)group;
        info.index = (uint16_t)index;
        info.first_count = first;
        info.second_count = second;
    } else if (!strcmp(name, "CVmGenericMsg")) {
        crsa_vv_set(arena, fields, "receiver", crsa_vs_variant(s, crsa_vv_str(arena, "generic.receiver"), 0));
        crsa_vv_set(arena, fields, "operation", crsa_vs_native_object(s, crsa_vv_str(arena, "generic")));
        crsa_vv_set(arena, fields, "bindings", crsa_vs_bindings(s));
    } else if (!strcmp(name, "CVmFlagOp")) {
        crsa_vv *a = crsa_vs_variant(s, crsa_vv_str(arena, "flag.a"), 0);
        crsa_vv *b = crsa_vs_variant(s, crsa_vv_str(arena, "flag.b"), 0);
        crsa_vv_set(arena, fields, "a", a);
        crsa_vv_set(arena, fields, "b", b);
        crsa_vv_set(arena, fields, "jump", crsa_vs_objref(s, crsa_vv_str(arena, "flag.jump")));
        uint32_t operation = crsa_vs_u16(s);
        uint32_t mode = crsa_vs_u8(s);
        uint32_t flag_target = crsa_vs_u32(s);
        crsa_vv_set(arena, fields, "operation", crsa_vv_int(arena, operation));
        crsa_vv_set(arena, fields, "mode", crsa_vv_int(arena, mode));
        crsa_vv_set(arena, fields, "target", crsa_vv_int(arena, flag_target));
    } else if (!strcmp(name, "CVmSync")) {
        crsa_vv_set(arena, fields, "object", crsa_vs_objref(s, crsa_vv_str(arena, "sync.object")));
        uint32_t mode = crsa_vs_u8(s);
        uint32_t value = crsa_vs_u32(s);
        crsa_vv_set(arena, fields, "mode", crsa_vv_int(arena, mode));
        crsa_vv_set(arena, fields, "value", crsa_vv_int(arena, value));
    } else if (!strcmp(name, "CVmSound")) {
        crsa_vv_set(arena, fields, "object", crsa_vs_objref(s, crsa_vv_str(arena, "sound.object")));
        uint32_t kind = crsa_vs_u8(s);
        uint32_t options = crsa_vs_u8(s);
        crsa_vv_set(arena, fields, "kind", crsa_vv_int(arena, kind));
        crsa_vv_set(arena, fields, "options", crsa_vv_int(arena, options));
        crsa_vv *parameters = crsa_vv_new(arena, CRSA_VV_TUPLE);
        for (int i = 0; i < 3; i++) crsa_vv_append(arena, parameters, crsa_vv_int(arena, crsa_vs_u16(s)));
        crsa_vv_set(arena, fields, "parameters", parameters);
        if (kind == 2 || kind == 4) crsa_vv_set(arena, fields, "resource", crsa_vs_objref(s, crsa_vv_str(arena, "sound.resource")));
        if (options & 4) {
            if (options & 8) {
                crsa_vv_set(arena, fields, "position", crsa_vs_objref(s, crsa_vv_str(arena, "sound.position")));
            } else {
                crsa_vv *position = crsa_vv_new(arena, CRSA_VV_LIST);
                int n = (options & 0x10) ? 4 : 7;
                for (int i = 0; i < n; i++) crsa_vv_append(arena, position, crsa_vv_int(arena, crsa_vs_u16(s)));
                crsa_vv_set(arena, fields, "position", position);
            }
        }
    } else if (!strcmp(name, "CVmDirectionSync")) {
        uint32_t mode = crsa_vs_u32(s);
        crsa_vv_set(arena, fields, "mode", crsa_vv_int(arena, mode));
        crsa_vv *objects = crsa_vv_new(arena, CRSA_VV_LIST);
        uint32_t n = crsa_vs_u16(s);
        for (uint32_t i = 0; i < n; i++) crsa_vv_append(arena, objects, crsa_vs_objref(s, crsa_vv_str(arena, "direction.object")));
        crsa_vv_set(arena, fields, "objects", objects);
        if (mode & 0x8000) {
            crsa_vv_set(arena, fields, "value", crsa_vv_int(arena, crsa_vs_u32(s)));
            crsa_vv_set(arena, fields, "argument", crsa_vs_variant(s, crsa_vv_str(arena, "direction.argument"), 0));
        }
    } else if (!strcmp(name, "CVmBlt")) {
        crsa_vv_set(arena, fields, "fader", crsa_vs_object(s));
        uint32_t blt_flags = crsa_vs_u16(s);
        uint32_t kind = crsa_vs_u8(s);
        uint32_t options = crsa_vs_u8(s);
        crsa_vv_set(arena, fields, "flags", crsa_vv_int(arena, blt_flags));
        crsa_vv_set(arena, fields, "kind", crsa_vv_int(arena, kind));
        crsa_vv_set(arena, fields, "options", crsa_vv_int(arena, options));
        crsa_vv *arguments = crsa_vv_new(arena, CRSA_VV_LIST);
        for (int i = 0; i < 4; i++)
            crsa_vv_append(arena, arguments, crsa_vs_variant(s, crsa_vv_strf(arena, "blt.argument.%d", i), 0));
        crsa_vv_set(arena, fields, "arguments", arguments);
    } else {
        crsa_vs_fail(s, "unimplemented command %s", name);
    }
    crsa_vv *result = crsa_vv_new(arena, CRSA_VV_DICT);
    crsa_vv_set(arena, result, "order", crsa_vv_int(arena, ordinal));
    crsa_vv_set(arena, result, "offset", crsa_vv_int(arena, (int64_t)start));
    crsa_vv_set(arena, result, "body", crsa_vv_int(arena, (int64_t)body));
    crsa_vv_set(arena, result, "end", crsa_vv_int(arena, (int64_t)s->pos));
    crsa_vv_set(arena, result, "name", type_name);
    crsa_vv_set(arena, result, "schema", crsa_vv_get(typ, "schema"));
    crsa_vv_set(arena, result, "target", crsa_vv_int(arena, target));
    crsa_vv_set(arena, result, "flags", crsa_vv_int(arena, flags));
    crsa_vv_set(arena, result, "fields", fields);
    crsa_vv_append(arena, s->commands, result);
    info.name = name;
    info.target = target;
    info.flags = flags;
    info.offset = start;
    info.body = body;
    info.end = s->pos;
    if (s->info_count == s->info_cap) {
        s->info_cap = s->info_cap ? s->info_cap * 2 : 64;
        s->infos = (crsa_vm_command_info *)rugp_xrealloc(s->infos, s->info_cap * sizeof *s->infos);
    }
    s->infos[s->info_count++] = info;
}

static void crsa_vs_parse(crsa_vs *s, crsa_vm_parsed *out) {
    uint32_t archive_version = crsa_vs_u16(s);
    uint32_t archive_flags = crsa_vs_u16(s);
    if (archive_version != 48 || archive_flags != 1)
        crsa_vs_fail(s, "unsupported archive preamble %lu/%lu", (unsigned long)archive_version, (unsigned long)archive_flags);
    uint32_t sentinel = crsa_vs_u32(s);
    uint32_t version = crsa_vs_u32(s);
    uint32_t allocation = crsa_vs_u32(s);
    uint32_t count = crsa_vs_u32(s);
    if (sentinel != 0xffff0000u || version != 18)
        crsa_vs_fail(s, "unsupported header 0x%lx/%lu", (unsigned long)sentinel, (unsigned long)version);
    uint32_t metadata = crsa_vs_u32(s);
    for (uint32_t i = 0; i < count; i++) crsa_vs_command(s, i + 1);
    s->context = crsa_vv_str(s->arena, "pool");
    uint32_t units = crsa_vs_u32(s);
    size_t base = s->pos;
    crsa_vs_take(s, (int64_t)units * 2);
    size_t end = s->pos;
    s->context = crsa_vv_str(s->arena, "suffix");
    uint32_t references = crsa_vs_u16(s);
    for (uint32_t i = 0; i < references; i++) crsa_vs_objref(s, crsa_vv_str(s->arena, "suffix.reference"));
    size_t padding = s->len - s->pos;
    for (size_t i = s->pos; i < s->len; i++)
        if (s->data[i]) crsa_vs_fail(s, "nonzero trailing %llu bytes", (unsigned long long)padding);
    crsa_vs_take(s, (int64_t)padding);
    out->archive_version = archive_version;
    out->archive_flags = archive_flags;
    out->version = version;
    out->allocation = allocation;
    out->command_count = count;
    out->metadata = metadata;
    out->pool_base = base;
    out->pool_end = end;
    out->pool_units = units;
    out->suffix_refs = references;
    out->zero_padding = padding;
    out->cache_entries = s->cache_count;
}

int crsa_vm_parse(const uint8_t *payload, size_t size, const char *game, crsa_vm_parsed *out, rugp_err *err) {
    memset(out, 0, sizeof *out);
    const crsa_vm_model *model = NULL;
    if (crsa_vm_load_model(game, &model, err) < 0) return -1;
    crsa_vs *s = (crsa_vs *)rugp_xcalloc(1, sizeof *s);
    s->data = payload;
    s->len = size;
    s->model = model;
    s->arena = &out->arena;
    s->err = err;
    s->depth_limit = crsa_vm_depth_limit;
    s->strings = crsa_vv_new(s->arena, CRSA_VV_LIST);
    s->commands = crsa_vv_new(s->arena, CRSA_VV_LIST);
    s->context = crsa_vv_str(s->arena, "header");
    crsa_vv *null_item = crsa_vv_new(s->arena, CRSA_VV_DICT);
    crsa_vv_set(s->arena, null_item, "kind", crsa_vv_str(s->arena, "object"));
    crsa_vv_set(s->arena, null_item, "name", crsa_vv_str(s->arena, "null"));
    crsa_vv *root_item = crsa_vv_new(s->arena, CRSA_VV_DICT);
    crsa_vv_set(s->arena, root_item, "kind", crsa_vv_str(s->arena, "object"));
    crsa_vv_set(s->arena, root_item, "name", crsa_vv_str(s->arena, "root"));
    crsa_vs_cache_push(s, null_item);
    crsa_vs_cache_push(s, root_item);
    if (setjmp(s->jump)) {
        free(s->cache);
        free(s->infos);
        free(s);
        crsa_vv_arena_free(&out->arena);
        memset(out, 0, sizeof *out);
        return -1;
    }
    crsa_vs_parse(s, out);
    out->commands = s->commands;
    out->strings = s->strings;
    out->info_count = s->info_count;
    out->infos = (crsa_vm_command_info *)crsa_vv_alloc(&out->arena, (s->info_count ? s->info_count : 1) * sizeof *out->infos);
    if (s->info_count) memcpy(out->infos, s->infos, s->info_count * sizeof *out->infos);
    size_t messages = 0;
    for (size_t i = 0; i < s->info_count; i++) messages += s->infos[i].is_msg3;
    out->messages = (crsa_vm_message_command *)crsa_vv_alloc(&out->arena, (messages ? messages : 1) * sizeof *out->messages);
    out->message_count = 0;
    for (size_t i = 0; i < s->info_count; i++) {
        const crsa_vm_command_info *info = &out->infos[i];
        if (!info->is_msg3) continue;
        crsa_vm_message_command *command = &out->messages[out->message_count++];
        command->object_offset = info->offset;
        command->body_offset = info->body;
        command->end_offset = info->end;
        command->command_offset = info->target;
        command->flags = info->flags;
        command->string_group = info->group;
        command->string_index = info->index;
        command->first_count = info->first_count;
        command->second_count = info->second_count;
        command->first_records = (uint32_t (*)[3])crsa_vv_alloc(&out->arena, (info->first_count ? info->first_count : 1) * sizeof *command->first_records);
        for (size_t r = 0; r < info->first_count; r++)
            for (int k = 0; k < 3; k++)
                command->first_records[r][k] = (uint32_t)crsa_vv_item(info->first_records[r], (size_t)k)->u.num;
        command->second_records = info->second_records;
    }
    free(s->cache);
    free(s->infos);
    free(s);
    return 0;
}

void crsa_vm_parsed_free(crsa_vm_parsed *parsed) {
    crsa_vv_arena_free(&parsed->arena);
    memset(parsed, 0, sizeof *parsed);
}

#endif
