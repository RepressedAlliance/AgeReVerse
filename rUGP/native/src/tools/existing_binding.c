/* existing-binding: port of authenticate_existing_binding() from the former
 * rUGP/tools/images/existing_binding.py (see rUGP/docs/existing-runtime-binding.md).
 *
 * The Python caller is rUGP.tools.images.integrate_bundle.authenticate_existing_binding,
 * a thin wrapper that talks to this subcommand over stdin/stdout:
 *
 *   stdin   {"identity": <identity>, "root": "<str(root)>", "pins": {<game>: {...}}}
 *           "pins" is a test hook: each entry replaces one pinned BETA012 profile
 *           ({"sha256": str, "table_offset": int, "count": int}), as the old tests
 *           did with unittest.mock.patch.dict.
 *   exit 0  stdout holds the returned dict as one json.dumps() line.
 *   exit 1  the function raised: stderr holds {"type": <class>, "args": [...]} and
 *           the wrapper raises type(*args). A bytes argument (UnicodeDecodeError's
 *           object) is sent as {"hex": "..."}. The arguments rebuild exactly the
 *           exception text Python showed; OSError gets (errno, strerror, filename)
 *           or (None, strerror, filename, winerror), so the subclass also matches.
 *   exit 2  unusable request or arguments (no Python counterpart).
 *
 * Every step follows the Python evaluation order, including the TypeError,
 * KeyError, AttributeError and IndexError texts raised for wrongly typed JSON.
 * JSON values follow json.loads semantics: bool equals 0/1, int and float compare
 * exactly, and every NaN is json's one shared NaN object (equal to itself inside
 * containers and `in`, but not under a direct ==).
 */
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/io.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/pyint.h"
#include "../../include/rugp/sha256.h"
#include "../../include/rugp/utf.h"

#include <errno.h>
#include <math.h>

#ifdef _WIN32
#define RUGP_EB_PATH_TYPE "WindowsPath"
#else
#define RUGP_EB_PATH_TYPE "PosixPath"
#endif

#define RUGP_EB_ROW_SIZE 88

typedef struct rugp_eb_pin {
    char *game;
    size_t game_len;
    char *sha256;
    size_t sha_len;
    int64_t table_offset;
    int64_t count;
} rugp_eb_pin;

typedef struct rugp_eb {
    char *root;               /* str(Path(root)) */
    rugp_eb_pin *pins;        /* BETA012 after the test override */
    size_t npins;
    rugp_json *pool;          /* temporaries freed at the end */
    rugp_sb **blobs;          /* file contents freed at the end */
    size_t nblobs;
    const char *exc_type;     /* raised exception */
    rugp_json *exc_args;
} rugp_eb;

static rugp_json rugp_eb_none_value = {.type = RUGP_JSON_NULL};
static rugp_json rugp_eb_empty_dict = {.type = RUGP_JSON_OBJECT, .u.object = {NULL, NULL, NULL, 0, 0}};
static rugp_json rugp_eb_empty_str = {.type = RUGP_JSON_STRING, .u.string = {(char *)"", 0}};
#define RUGP_EB_NONE (&rugp_eb_none_value)

/* ---------- raising ---------- */

static int rugp_eb_raise(rugp_eb *c, const char *type, rugp_json *args) {
    c->exc_type = type;
    rugp_json_free(c->exc_args);
    c->exc_args = args;
    return -1;
}

static int rugp_eb_raise_msg(rugp_eb *c, const char *type, const char *format, ...) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(&sb, format, args);
    va_end(args);
    rugp_json *list = rugp_json_new_array();
    rugp_json_arr_push(list, rugp_json_new_strn(sb.data ? sb.data : "", sb.len));
    rugp_sb_free(&sb);
    return rugp_eb_raise(c, type, list);
}

static int rugp_eb_key_error(rugp_eb *c, rugp_json *key) {
    rugp_json *list = rugp_json_new_array();
    rugp_json_arr_push(list, key);
    return rugp_eb_raise(c, "KeyError", list);
}

#define RUGP_EB_TRY(x)                                                                                                 \
    do {                                                                                                               \
        if ((x) < 0) return -1;                                                                                        \
    } while (0)

#define RUGP_EB_REQUIRE(c, cond, message)                                                                              \
    do {                                                                                                               \
        if (!(cond)) return rugp_eb_raise_msg((c), "ExistingBindingError", "%s", (message));                        \
    } while (0)

static const char *rugp_eb_tn(const rugp_json *v) {
    return rugp_py_type_name(v);
}

static rugp_json *rugp_eb_keep(rugp_eb *c, rugp_json *v) {
    rugp_json_arr_push(c->pool, v);
    return v;
}

/* ---------- Python operators on JSON values ---------- */

static int rugp_eb_is_str(const rugp_json *v, const char *text) {
    return rugp_json_is_str(v, text);
}

static int rugp_eb_str_eq(const rugp_json *v, const char *data, size_t len) {
    return v->type == RUGP_JSON_STRING && v->u.string.len == len && memcmp(v->u.string.data, data, len) == 0;
}

static int rugp_eb_is_number(const rugp_json *v) {
    return v->type == RUGP_JSON_BOOL || v->type == RUGP_JSON_INT || v->type == RUGP_JSON_FLOAT;
}

static int rugp_eb_is_nan(const rugp_json *v) {
    return v->type == RUGP_JSON_FLOAT && isnan(v->u.number);
}

/* Exact int == float: only an integral finite float can equal an int. */
static int rugp_eb_int_eq_float(const rugp_json *integer, double f) {
    if (!isfinite(f) || f != floor(f)) return 0;
    rugp_pyint a = RUGP_PYINT_INIT, b = RUGP_PYINT_INIT;
    rugp_err err = RUGP_ERR_INIT;
    int equal = rugp_json_to_pyint(integer, &a, &err) == 0 && rugp_pyint_from_double(f, &b, &err) == 0 &&
                rugp_pyint_cmp(&a, &b) == 0;
    rugp_err_clear(&err);
    rugp_pyint_free(&a);
    rugp_pyint_free(&b);
    return equal;
}

static int rugp_eb_num_eq(const rugp_json *a, const rugp_json *b) {
    int af = a->type == RUGP_JSON_FLOAT, bf = b->type == RUGP_JSON_FLOAT;
    if (af && bf) return a->u.number == b->u.number;
    if (af) return rugp_eb_int_eq_float(b, a->u.number);
    if (bf) return rugp_eb_int_eq_float(a, b->u.number);
    rugp_pyint x = RUGP_PYINT_INIT, y = RUGP_PYINT_INIT;
    rugp_err err = RUGP_ERR_INIT;
    int equal = rugp_json_to_pyint(a, &x, &err) == 0 && rugp_json_to_pyint(b, &y, &err) == 0 && rugp_pyint_cmp(&x, &y) == 0;
    rugp_err_clear(&err);
    rugp_pyint_free(&x);
    rugp_pyint_free(&y);
    return equal;
}

static int rugp_eb_same(const rugp_json *a, const rugp_json *b);

/* a == b */
static int rugp_eb_eq(const rugp_json *a, const rugp_json *b) {
    if (rugp_eb_is_number(a) && rugp_eb_is_number(b)) return rugp_eb_num_eq(a, b);
    if (a->type != b->type) return 0;
    switch (a->type) {
    case RUGP_JSON_NULL: return 1;
    case RUGP_JSON_STRING: return rugp_eb_str_eq(b, a->u.string.data, a->u.string.len);
    case RUGP_JSON_ARRAY:
        if (a->u.array.len != b->u.array.len) return 0;
        for (size_t i = 0; i < a->u.array.len; i++)
            if (!rugp_eb_same(a->u.array.items[i], b->u.array.items[i])) return 0;
        return 1;
    case RUGP_JSON_OBJECT:
        if (a->u.object.len != b->u.object.len) return 0;
        for (size_t i = 0; i < a->u.object.len; i++) {
            long k = rugp_json_find_key(b, a->u.object.keys[i], a->u.object.key_lens[i]);
            if (k < 0 || !rugp_eb_same(a->u.object.values[i], b->u.object.values[k])) return 0;
        }
        return 1;
    default: return 0;
    }
}

/* PyObject_RichCompareBool: identity first (json's NaN is one shared object). */
static int rugp_eb_same(const rugp_json *a, const rugp_json *b) {
    if (rugp_eb_is_nan(a) && rugp_eb_is_nan(b)) return 1;
    return rugp_eb_eq(a, b);
}

/* v[key] with a str key */
static int rugp_eb_subn(rugp_eb *c, const rugp_json *v, const char *key, size_t len, const rugp_json **out) {
    switch (v->type) {
    case RUGP_JSON_OBJECT: {
        long k = rugp_json_find_key(v, key, len);
        if (k < 0) return rugp_eb_key_error(c, rugp_json_new_strn(key, len));
        *out = v->u.object.values[k];
        return 0;
    }
    case RUGP_JSON_ARRAY: return rugp_eb_raise_msg(c, "TypeError", "list indices must be integers or slices, not str");
    case RUGP_JSON_STRING: return rugp_eb_raise_msg(c, "TypeError", "string indices must be integers, not 'str'");
    default: return rugp_eb_raise_msg(c, "TypeError", "'%s' object is not subscriptable", rugp_eb_tn(v));
    }
}

static int rugp_eb_sub(rugp_eb *c, const rugp_json *v, const char *key, const rugp_json **out) {
    return rugp_eb_subn(c, v, key, strlen(key), out);
}

/* v[index] with a small non-negative int index */
static int rugp_eb_index(rugp_eb *c, const rugp_json *v, size_t index, const rugp_json **out) {
    switch (v->type) {
    case RUGP_JSON_ARRAY:
        if (index >= v->u.array.len) return rugp_eb_raise_msg(c, "IndexError", "list index out of range");
        *out = v->u.array.items[index];
        return 0;
    case RUGP_JSON_STRING: {
        size_t i = 0, n = 0;
        while (i < v->u.string.len) {
            size_t start = i;
            rugp_wtf8_next(v->u.string.data, v->u.string.len, &i);
            if (n++ == index) {
                *out = rugp_eb_keep(c, rugp_json_new_strn(v->u.string.data + start, i - start));
                return 0;
            }
        }
        return rugp_eb_raise_msg(c, "IndexError", "string index out of range");
    }
    case RUGP_JSON_OBJECT: return rugp_eb_key_error(c, rugp_json_new_int((int64_t)index));
    default: return rugp_eb_raise_msg(c, "TypeError", "'%s' object is not subscriptable", rugp_eb_tn(v));
    }
}

static int rugp_eb_no_attr(rugp_eb *c, const rugp_json *v, const char *name) {
    return rugp_eb_raise_msg(c, "AttributeError", "'%s' object has no attribute '%s'", rugp_eb_tn(v), name);
}

/* v.get(key, fallback) */
static int rugp_eb_get(rugp_eb *c, const rugp_json *v, const char *key, const rugp_json *fallback,
                       const rugp_json **out) {
    if (v->type != RUGP_JSON_OBJECT) return rugp_eb_no_attr(c, v, "get");
    const rugp_json *found = rugp_json_get(v, key);
    *out = found ? found : fallback;
    return 0;
}

/* v.lower() */
static int rugp_eb_lower(rugp_eb *c, const rugp_json *v, const rugp_json **out) {
    if (v->type != RUGP_JSON_STRING) return rugp_eb_no_attr(c, v, "lower");
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_py_lower_utf8(&sb, v->u.string.data, v->u.string.len);
    *out = rugp_eb_keep(c, rugp_json_new_strn(sb.data ? sb.data : "", sb.len));
    rugp_sb_free(&sb);
    return 0;
}

static size_t rugp_eb_cp_len(const char *s, size_t len) {
    size_t i = 0, n = 0;
    while (i < len) {
        rugp_wtf8_next(s, len, &i);
        n++;
    }
    return n;
}

/* len(v) */
static int rugp_eb_len(rugp_eb *c, const rugp_json *v, size_t *out) {
    switch (v->type) {
    case RUGP_JSON_STRING: *out = rugp_eb_cp_len(v->u.string.data, v->u.string.len); return 0;
    case RUGP_JSON_ARRAY: *out = v->u.array.len; return 0;
    case RUGP_JSON_OBJECT: *out = v->u.object.len; return 0;
    default: return rugp_eb_raise_msg(c, "TypeError", "object of type '%s' has no len()", rugp_eb_tn(v));
    }
}

/* The values `for x in v` yields; *items is a heap array (values owned by v or the pool). */
static int rugp_eb_iter(rugp_eb *c, const rugp_json *v, const rugp_json ***items, size_t *count) {
    *items = NULL;
    *count = 0;
    switch (v->type) {
    case RUGP_JSON_ARRAY:
        *count = v->u.array.len;
        *items = (const rugp_json **)rugp_xmalloc((*count ? *count : 1) * sizeof(rugp_json *));
        for (size_t i = 0; i < *count; i++) (*items)[i] = v->u.array.items[i];
        return 0;
    case RUGP_JSON_OBJECT:
        *count = v->u.object.len;
        *items = (const rugp_json **)rugp_xmalloc((*count ? *count : 1) * sizeof(rugp_json *));
        for (size_t i = 0; i < *count; i++)
            (*items)[i] = rugp_eb_keep(c, rugp_json_new_strn(v->u.object.keys[i], v->u.object.key_lens[i]));
        return 0;
    case RUGP_JSON_STRING: {
        size_t n = rugp_eb_cp_len(v->u.string.data, v->u.string.len), i = 0;
        *items = (const rugp_json **)rugp_xmalloc((n ? n : 1) * sizeof(rugp_json *));
        while (i < v->u.string.len) {
            size_t start = i;
            rugp_wtf8_next(v->u.string.data, v->u.string.len, &i);
            (*items)[(*count)++] = rugp_eb_keep(c, rugp_json_new_strn(v->u.string.data + start, i - start));
        }
        return 0;
    }
    default: return rugp_eb_raise_msg(c, "TypeError", "'%s' object is not iterable", rugp_eb_tn(v));
    }
}

static int rugp_eb_unhashable(rugp_eb *c, const rugp_json *v) {
    if (v->type == RUGP_JSON_ARRAY || v->type == RUGP_JSON_OBJECT)
        return rugp_eb_raise_msg(c, "TypeError", "unhashable type: '%s'", rugp_eb_tn(v));
    return 0;
}

/* item in container */
static int rugp_eb_contains(rugp_eb *c, const rugp_json *container, const rugp_json *item, int *out) {
    *out = 0;
    switch (container->type) {
    case RUGP_JSON_OBJECT:
        RUGP_EB_TRY(rugp_eb_unhashable(c, item));
        *out = item->type == RUGP_JSON_STRING &&
               rugp_json_find_key(container, item->u.string.data, item->u.string.len) >= 0;
        return 0;
    case RUGP_JSON_ARRAY:
        for (size_t i = 0; i < container->u.array.len && !*out; i++) *out = rugp_eb_same(container->u.array.items[i], item);
        return 0;
    case RUGP_JSON_STRING: {
        if (item->type != RUGP_JSON_STRING)
            return rugp_eb_raise_msg(c, "TypeError", "'in <string>' requires string as left operand, not %s",
                                     rugp_eb_tn(item));
        const char *hay = container->u.string.data, *needle = item->u.string.data;
        size_t hlen = container->u.string.len, nlen = item->u.string.len;
        for (size_t i = 0; i + nlen <= hlen && !*out; i++) *out = memcmp(hay + i, needle, nlen) == 0;
        return 0;
    }
    default: return rugp_eb_raise_msg(c, "TypeError", "argument of type '%s' is not iterable", rugp_eb_tn(container));
    }
}

/* json value == exact integer (int128 covers table_offset + index * 88). */
static int rugp_eb_eq_i128(const rugp_json *v, __int128 n) {
    if (n >= INT64_MIN && n <= INT64_MAX) return rugp_json_eq_int(v, (int64_t)n);
    if (v->type == RUGP_JSON_FLOAT) {
        double f = v->u.number;
        if (!isfinite(f) || f != floor(f) || fabs(f) >= 1.7e38) return 0;
        return (__int128)f == n;
    }
    if (v->type != RUGP_JSON_INT || !v->u.integer.big) return 0;
    char digits[48];
    size_t k = sizeof digits;
    digits[--k] = '\0';
    unsigned __int128 m = n < 0 ? (unsigned __int128)(-(n + 1)) + 1 : (unsigned __int128)n;
    do {
        digits[--k] = (char)('0' + (int)(m % 10));
        m /= 10;
    } while (m);
    if (n < 0) digits[--k] = '-';
    return strcmp(v->u.integer.big, digits + k) == 0;
}

/* ---------- field validators ---------- */

static int rugp_eb_hex_field(rugp_eb *c, const rugp_json *v, size_t digits, int upper, char *out, const char *message) {
    int ok = v->type == RUGP_JSON_STRING && v->u.string.len == digits;
    for (size_t i = 0; ok && i < digits; i++) {
        char ch = v->u.string.data[i];
        ok = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
    }
    RUGP_EB_REQUIRE(c, ok, message);
    for (size_t i = 0; i < digits; i++) {
        char ch = v->u.string.data[i];
        if (upper && ch >= 'a' && ch <= 'f') ch = (char)(ch - 32);
        if (!upper && ch >= 'A' && ch <= 'F') ch = (char)(ch + 32);
        out[i] = ch;
    }
    out[digits] = '\0';
    return 0;
}

static int rugp_eb_sha(rugp_eb *c, const rugp_json *v, char out[65]) {
    return rugp_eb_hex_field(c, v, 64, 0, out, "invalid SHA-256 field");
}

static int rugp_eb_fnv(rugp_eb *c, const rugp_json *v, char out[17]) {
    return rugp_eb_hex_field(c, v, 16, 1, out, "invalid FNV-1a64 field");
}

/* f"{value:010d}" */
static int rugp_eb_format_010d(rugp_eb *c, const rugp_json *v, rugp_sb *out) {
    switch (v->type) {
    case RUGP_JSON_BOOL:
    case RUGP_JSON_INT: {
        rugp_pyint n = RUGP_PYINT_INIT;
        rugp_err err = RUGP_ERR_INIT;
        rugp_json_to_pyint(v, &n, &err);
        rugp_err_clear(&err);
        rugp_sb digits;
        rugp_sb_init(&digits);
        rugp_pyint_format(&digits, &n, 0);
        rugp_pyint_free(&n);
        const char *d = digits.data;
        size_t len = digits.len;
        if (d[0] == '-') {
            rugp_sb_putc(out, '-');
            d++;
            len--;
            for (size_t i = len; i < 9; i++) rugp_sb_putc(out, '0');
        } else {
            for (size_t i = len; i < 10; i++) rugp_sb_putc(out, '0');
        }
        rugp_sb_put(out, d, len);
        rugp_sb_free(&digits);
        return 0;
    }
    case RUGP_JSON_FLOAT:
    case RUGP_JSON_STRING:
        return rugp_eb_raise_msg(c, "ValueError", "Unknown format code 'd' for object of type '%s'", rugp_eb_tn(v));
    default:
        return rugp_eb_raise_msg(c, "TypeError", "unsupported format string passed to %s.__format__", rugp_eb_tn(v));
    }
}

/* re.fullmatch(r"G(\d+)", value): 1 with the digit group, 0 for no match. */
static int rugp_eb_group_id(rugp_eb *c, const rugp_json *v, int *matched, const char **digits, size_t *len) {
    *matched = 0;
    if (v->type != RUGP_JSON_STRING)
        return rugp_eb_raise_msg(c, "TypeError", "expected string or bytes-like object, got '%s'", rugp_eb_tn(v));
    const char *s = v->u.string.data;
    size_t n = v->u.string.len, i = 1;
    if (n < 2 || s[0] != 'G') return 0;
    while (i < n)
        if (rugp_uc_decimal(rugp_wtf8_next(s, n, &i)) < 0) return 0;
    *matched = 1;
    *digits = s + 1;
    *len = n - 1;
    return 0;
}

/* int(text) for a string of Unicode decimal digits. */
static int rugp_eb_int_of_digits(rugp_eb *c, const char *s, size_t len, const rugp_json **out) {
    size_t count = rugp_eb_cp_len(s, len);
    if (count > 4300)
        return rugp_eb_raise_msg(c, "ValueError",
                                 "Exceeds the limit (4300 digits) for integer string conversion: value has %llu "
                                 "digits; use sys.set_int_max_str_digits() to increase the limit",
                                 (unsigned long long)count);
    rugp_pyint n = RUGP_PYINT_INIT;
    if (rugp_pyint_parse(s, len, 10, &n) < 0) return rugp_eb_raise_msg(c, "ValueError", "invalid literal for int()");
    *out = rugp_eb_keep(c, rugp_json_new_pyint(&n));
    rugp_pyint_free(&n);
    return 0;
}

/* ---------- OSError ---------- */

static int rugp_eb_os_error(rugp_eb *c, int is_win, unsigned long code, const char *filename) {
    rugp_json *args = rugp_json_new_array();
    rugp_sb text;
    rugp_sb_init(&text);
    if (is_win) {
        rugp_win_message(&text, code);
        rugp_json_arr_push(args, rugp_json_new_null());
    } else {
        rugp_sb_puts(&text, code ? strerror((int)code) : "Error");
        rugp_json_arr_push(args, rugp_json_new_int((int64_t)code));
    }
    rugp_json_arr_push(args, rugp_json_new_strn(text.data ? text.data : "", text.len));
    rugp_json_arr_push(args, rugp_json_new_str(filename));
    if (is_win) rugp_json_arr_push(args, rugp_json_new_int((int64_t)code));
    rugp_sb_free(&text);
    return rugp_eb_raise(c, "OSError", args);
}

static int rugp_eb_stat(rugp_eb *c, const char *path, rugp_stat_info *info) {
#ifdef _WIN32
    DWORD code = 0;
    if (rugp_win_stat(path, info, &code) < 0) return rugp_eb_os_error(c, 1, code, path);
#else
    struct stat st;
    if (stat(path, &st) != 0) return rugp_eb_os_error(c, 0, (unsigned long)errno, path);
    rugp_posix_info(&st, info);
#endif
    return 0;
}

/* (root / spec["path"]).resolve(strict=True) */
static int rugp_eb_resolve(rugp_eb *c, const rugp_json *path, char **out) {
    if (path->type != RUGP_JSON_STRING)
        return rugp_eb_raise_msg(c, "TypeError", "unsupported operand type(s) for /: '" RUGP_EB_PATH_TYPE "' and '%s'",
                                 rugp_eb_tn(path));
    if (memchr(path->u.string.data, '\0', path->u.string.len)) {
#ifdef _WIN32
        return rugp_eb_raise_msg(c, "OSError", "_getfinalpathname: embedded null character in path");
#else
        return rugp_eb_raise_msg(c, "ValueError", "lstat: embedded null character in path");
#endif
    }
    char *joined = rugp_path_join2(c->root, path->u.string.data);
    char *display = rugp_path_display(joined);
    free(joined);
    rugp_os_failure failure = {0, 0, NULL};
    char *real = NULL;
    int status = rugp_realpath(display, 1, &real, &failure);
    free(display);
    if (status < 0) {
        int loop = failure.is_win ? failure.code == 1921 : 0;
#ifndef _WIN32
        if (!failure.is_win && failure.code == ELOOP) loop = 1;
#endif
        if (loop) {
            rugp_sb sb;
            rugp_sb_init(&sb);
            rugp_sb_puts(&sb, "Symlink loop from ");
            rugp_py_repr_str(&sb, failure.filename, strlen(failure.filename));
            rugp_eb_raise_msg(c, "RuntimeError", "%s", sb.data);
            rugp_sb_free(&sb);
        } else {
            rugp_eb_os_error(c, failure.is_win, failure.code, failure.filename);
        }
        free(failure.filename);
        return -1;
    }
    *out = rugp_path_display(real);
    free(real);
    return 0;
}

/* _file(spec, root): content-locked evidence or DLL bytes. */
static int rugp_eb_file(rugp_eb *c, const rugp_json *spec, const rugp_sb **out) {
    const rugp_json *v;
    char *path = NULL, expected[65];
    RUGP_EB_TRY(rugp_eb_sub(c, spec, "path", &v));
    RUGP_EB_TRY(rugp_eb_resolve(c, v, &path));
    rugp_stat_info before, after;
    int status = rugp_eb_stat(c, path, &before);
    if (status == 0) status = rugp_eb_sub(c, spec, "sha256", &v);
    if (status == 0) status = rugp_eb_sha(c, v, expected);
    rugp_sb data;
    rugp_sb_init(&data);
    if (status == 0) {
        FILE *file = rugp_fopen(path, "rb");
        if (!file) {
            status = rugp_eb_os_error(c, 0, (unsigned long)errno, path);
        } else {
            char buffer[65536];
            size_t n;
            while ((n = fread(buffer, 1, sizeof buffer, file)) > 0) rugp_sb_put(&data, buffer, n);
            int failed = ferror(file);
            int saved = errno;
            fclose(file);
            if (failed) status = rugp_eb_os_error(c, 0, (unsigned long)(saved ? saved : EIO), path);
        }
    }
    if (status == 0) status = rugp_eb_stat(c, path, &after);
    free(path);
    if (status == 0 && !rugp_stat_identity_equal(&before, &after))
        status = rugp_eb_raise_msg(c, "ExistingBindingError", "evidence changed while reading");
    if (status == 0) {
        char actual[65];
        rugp_sha256_hex_lower(data.data ? data.data : "", data.len, actual);
        if (strcmp(actual, expected) != 0)
            status = rugp_eb_raise_msg(c, "ExistingBindingError", "locked evidence/DLL SHA-256 differs");
    }
    if (status < 0) {
        rugp_sb_free(&data);
        return -1;
    }
    if (!data.data) rugp_sb_put(&data, "", 0);
    rugp_sb *kept = (rugp_sb *)rugp_xmalloc(sizeof *kept);
    *kept = data;
    c->blobs = (rugp_sb **)rugp_xrealloc(c->blobs, (c->nblobs + 1) * sizeof(rugp_sb *));
    c->blobs[c->nblobs++] = kept;
    *out = kept;
    return 0;
}

/* ---------- json.loads(bytes) ---------- */

/* UnicodeDecodeError(encoding, object, start, end, reason) with the decoded bytes. */
static int rugp_eb_decode_error(rugp_eb *c, const char *encoding, const uint8_t *object, size_t len, size_t start,
                                size_t end, const char *reason) {
    rugp_json *args = rugp_json_new_array();
    rugp_json_arr_push(args, rugp_json_new_str(encoding));
    rugp_sb hex;
    rugp_sb_init(&hex);
    rugp_sb_put(&hex, "", 0);
    for (size_t i = 0; i < len; i++) rugp_sb_printf(&hex, "%02x", object[i]);
    rugp_json *bytes = rugp_json_new_object();
    rugp_json_obj_set(bytes, "hex", rugp_json_new_strn(hex.data, hex.len));
    rugp_sb_free(&hex);
    rugp_json_arr_push(args, bytes);
    rugp_json_arr_push(args, rugp_json_new_int((int64_t)start));
    rugp_json_arr_push(args, rugp_json_new_int((int64_t)end));
    rugp_json_arr_push(args, rugp_json_new_str(reason));
    return rugp_eb_raise(c, "UnicodeDecodeError", args);
}

#define RUGP_EB_CONT(b) (((b) & 0xC0) == 0x80)

/* bytes.decode("utf-8", "surrogatepass"): valid input is copied unchanged (encoded
 * surrogates stay in their 3-byte form, which is how this code keeps lone surrogates). */
static int rugp_eb_utf8_surrogatepass(rugp_eb *c, const uint8_t *s, size_t len, rugp_sb *out) {
    size_t i = 0;
    while (i < len) {
        uint8_t ch = s[i];
        size_t avail = len - i, bad = 0;
        const char *reason = "invalid continuation byte";
        if (ch < 0x80) {
            i++;
            continue;
        }
        if (ch < 0xC2) {
            bad = 1;
            reason = "invalid start byte";
        } else if (ch < 0xE0) {
            if (avail < 2) bad = len - i, reason = "unexpected end of data";
            else if (!RUGP_EB_CONT(s[i + 1])) bad = 1;
            else i += 2;
        } else if (ch < 0xF0) {
            int second_ok = avail >= 2 && RUGP_EB_CONT(s[i + 1]) && !(ch == 0xE0 && s[i + 1] < 0xA0) &&
                            !(ch == 0xED && s[i + 1] >= 0xA0);
            if (avail >= 2 && !second_ok) bad = 1;
            else if (avail < 3) bad = len - i, reason = "unexpected end of data";
            else if (!RUGP_EB_CONT(s[i + 2])) bad = 2;
            else i += 3;
        } else if (ch < 0xF5) {
            int second_ok = avail >= 2 && RUGP_EB_CONT(s[i + 1]) && !(ch == 0xF0 && s[i + 1] < 0x90) &&
                            !(ch == 0xF4 && s[i + 1] >= 0x90);
            if (avail >= 2 && !second_ok) bad = 1;
            else if (avail >= 3 && !RUGP_EB_CONT(s[i + 2])) bad = 2;
            else if (avail < 4) bad = len - i, reason = "unexpected end of data";
            else if (!RUGP_EB_CONT(s[i + 3])) bad = 3;
            else i += 4;
        } else {
            bad = 1;
            reason = "invalid start byte";
        }
        if (!bad) continue;
        /* surrogatepass: a complete ED A0..BF 80..BF is accepted as one surrogate. */
        if (avail >= 3 && ch == 0xED && s[i + 1] >= 0xA0 && s[i + 1] <= 0xBF && RUGP_EB_CONT(s[i + 2])) {
            i += 3;
            continue;
        }
        return rugp_eb_decode_error(c, "utf-8", s, len, i, i + bad, reason);
    }
    rugp_sb_put(out, s, len);
    return 0;
}

/* UTF-16 / UTF-32 with surrogatepass; positions count from the start of `s`
 * (including a BOM the codec consumed, as CPython reports them). */
static int rugp_eb_utf16_32(rugp_eb *c, const uint8_t *s, size_t len, size_t start, int width, int big_endian,
                            rugp_sb *out) {
    const char *name = width == 2 ? (big_endian ? "utf-16-be" : "utf-16-le") : (big_endian ? "utf-32-be" : "utf-32-le");
    size_t i = start;
    while (len - i >= (size_t)width) {
        uint32_t u = 0;
        for (int k = 0; k < width; k++) u |= (uint32_t)s[i + (size_t)(big_endian ? width - 1 - k : k)] << (8 * k);
        if (width == 2 && u >= 0xD800 && u <= 0xDBFF && len - i >= 4) {
            uint32_t v = big_endian ? ((uint32_t)s[i + 2] << 8) | s[i + 3] : ((uint32_t)s[i + 3] << 8) | s[i + 2];
            if (v >= 0xDC00 && v <= 0xDFFF) {
                rugp_utf8_append(out, 0x10000 + ((u - 0xD800) << 10) + (v - 0xDC00));
                i += 4;
                continue;
            }
        }
        if (u > 0x10FFFF) return rugp_eb_decode_error(c, name, s, len, i, i + 4, "code point not in range(0x110000)");
        rugp_utf8_append(out, u);
        i += (size_t)width;
    }
    if (i != len) return rugp_eb_decode_error(c, name, s, len, i, len, "truncated data");
    return 0;
}

/* The parser error as Python raised it: JSONDecodeError(msg, doc, pos) rebuilt from
 * "msg: line L column C (char P)", or the ValueError / RecursionError text. Sets
 * *pos to P (SIZE_MAX when the error has no position). */
static int rugp_eb_json_error(rugp_eb *c, const rugp_err *err, const char *doc, size_t len, size_t *pos) {
    *pos = SIZE_MAX;
    if (err->kind == RUGP_E_JSON_DECODE) {
        const char *at = NULL;
        for (const char *p = err->msg; (p = strstr(p, ": line ")) != NULL; p++) at = p;
        const char *chr = at ? strstr(at, "(char ") : NULL;
        if (chr) {
            *pos = (size_t)strtoull(chr + 6, NULL, 10);
            rugp_json *args = rugp_json_new_array();
            rugp_json_arr_push(args, rugp_json_new_strn(err->msg, (size_t)(at - err->msg)));
            rugp_json_arr_push(args, rugp_json_new_strn(doc, len));
            rugp_json_arr_push(args, rugp_json_new_int((int64_t)*pos));
            return rugp_eb_raise(c, "JSONDecodeError", args);
        }
    }
    const char *type = err->kind == RUGP_E_RECURSION ? "RecursionError" : "ValueError";
    return rugp_eb_raise_msg(c, type, "%s", err->msg ? err->msg : "");
}

/* json.loads runs below _json_bytes's lru_cache wrapper, which costs CPython 3.12
 * three C recursion levels: the 2995th nested array/object raises RecursionError
 * (the shared parser stops at the 2998th, the limit for a direct json.loads call).
 * Returns the byte offset of the first bracket that opens level 2995, or SIZE_MAX. */
#define RUGP_EB_JSON_DEPTH 2994

static size_t rugp_eb_too_deep(const char *s, size_t n) {
    size_t depth = 0;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        if (ch == '"') {
            for (i++; i < n && s[i] != '"'; i++)
                if (s[i] == '\\') i++;
        } else if (ch == '[' || ch == '{') {
            if (++depth > RUGP_EB_JSON_DEPTH) return i;
        } else if ((ch == ']' || ch == '}') && depth) {
            depth--;
        }
    }
    return SIZE_MAX;
}

static int rugp_eb_json_text(rugp_eb *c, const char *text, size_t len, const rugp_json **out) {
    rugp_json *value = NULL;
    rugp_err err = RUGP_ERR_INIT;
    size_t deep = rugp_eb_too_deep(text, len), pos;
    if (deep != SIZE_MAX) {
        /* Python reaches that bracket unless an earlier error stops it. Parse the text
         * before it plus "[]": an error at or before the bracket is Python's error. */
        rugp_sb probe;
        rugp_sb_init(&probe);
        rugp_sb_put(&probe, text, deep);
        rugp_sb_puts(&probe, "[]");
        int failed = rugp_json_parse(probe.data, probe.len, &value, &err) < 0;
        rugp_sb_free(&probe);
        rugp_json_free(value);
        value = NULL;
        if (failed) {
            rugp_eb_json_error(c, &err, text, len, &pos);
            rugp_err_clear(&err);
            if (pos == SIZE_MAX || pos <= rugp_eb_cp_len(text, deep)) return -1;
        }
        return rugp_eb_raise_msg(c, "RecursionError",
                                 "maximum recursion depth exceeded while decoding a JSON %s from a unicode string",
                                 text[deep] == '{' ? "object" : "array");
    }
    if (rugp_json_parse(text, len, &value, &err) < 0) {
        rugp_eb_json_error(c, &err, text, len, &pos);
        rugp_err_clear(&err);
        return -1;
    }
    *out = rugp_eb_keep(c, value);
    return 0;
}

/* _json_bytes(data) = json.loads(data): json.detect_encoding, then decode with
 * "surrogatepass". Only json.loads(str) names a BOM; a decoded leading U+FEFF is
 * simply not a JSON value. */
static int rugp_eb_json_bytes(rugp_eb *c, const rugp_sb *blob, const rugp_json **out) {
    const uint8_t *b = (const uint8_t *)blob->data;
    size_t n = blob->len;
    rugp_sb text;
    rugp_sb_init(&text);
    int status;
    if (n >= 4 && ((b[0] == 0 && b[1] == 0 && b[2] == 0xFE && b[3] == 0xFF) ||
                   (b[0] == 0xFF && b[1] == 0xFE && b[2] == 0 && b[3] == 0)))
        status = rugp_eb_utf16_32(c, b, n, 4, 4, b[0] == 0, &text);
    else if (n >= 2 && ((b[0] == 0xFE && b[1] == 0xFF) || (b[0] == 0xFF && b[1] == 0xFE)))
        status = rugp_eb_utf16_32(c, b, n, 2, 2, b[0] == 0xFE, &text);
    else if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF)
        status = rugp_eb_utf8_surrogatepass(c, b + 3, n - 3, &text);
    else if (n >= 4 && !b[0])
        status = rugp_eb_utf16_32(c, b, n, 0, b[1] ? 2 : 4, 1, &text);
    else if (n >= 4 && !b[1])
        status = rugp_eb_utf16_32(c, b, n, 0, (b[2] || b[3]) ? 2 : 4, 0, &text);
    else if (n == 2 && !b[0])
        status = rugp_eb_utf16_32(c, b, n, 0, 2, 1, &text);
    else if (n == 2 && !b[1])
        status = rugp_eb_utf16_32(c, b, n, 0, 2, 0, &text);
    else
        status = rugp_eb_utf8_surrogatepass(c, b, n, &text);
    if (status == 0) {
        if (!text.data) rugp_sb_put(&text, "", 0);
        if (text.len >= 3 && memcmp(text.data, "\xEF\xBB\xBF", 3) == 0) {
            rugp_json *args = rugp_json_new_array();
            rugp_json_arr_push(args, rugp_json_new_str("Expecting value"));
            rugp_json_arr_push(args, rugp_json_new_strn(text.data, text.len));
            rugp_json_arr_push(args, rugp_json_new_int(0));
            status = rugp_eb_raise(c, "JSONDecodeError", args);
        } else {
            status = rugp_eb_json_text(c, text.data, text.len, out);
        }
    }
    rugp_sb_free(&text);
    return status;
}

/* ---------- _pointer and _evidence ---------- */

static int rugp_eb_pointer(rugp_eb *c, const rugp_json *document, const rugp_json *pointer, const rugp_json **out) {
    int ok = pointer->type == RUGP_JSON_STRING && (pointer->u.string.len == 0 || pointer->u.string.data[0] == '/');
    RUGP_EB_REQUIRE(c, ok, "invalid exact JSON evidence pointer");
    const char *s = pointer->u.string.data;
    size_t len = pointer->u.string.len;
    if (len == 0) {
        *out = document;
        return 0;
    }
    size_t pos = 1;
    for (;;) {
        size_t end = pos;
        while (end < len && s[end] != '/') end++;
        rugp_sb key;
        rugp_sb_init(&key);
        rugp_sb_put(&key, "", 0);
        /* part.replace("~1", "/").replace("~0", "~") */
        rugp_sb step;
        rugp_sb_init(&step);
        rugp_sb_put(&step, "", 0);
        for (size_t i = pos; i < end; i++) {
            if (s[i] == '~' && i + 1 < end && s[i + 1] == '1') {
                rugp_sb_putc(&step, '/');
                i++;
            } else {
                rugp_sb_putc(&step, s[i]);
            }
        }
        for (size_t i = 0; i < step.len; i++) {
            if (step.data[i] == '~' && i + 1 < step.len && step.data[i + 1] == '0') {
                rugp_sb_putc(&key, '~');
                i++;
            } else {
                rugp_sb_putc(&key, step.data[i]);
            }
        }
        rugp_sb_free(&step);
        int absent = 0, status = 0;
        if (document->type == RUGP_JSON_ARRAY) {
            int decimal = key.len > 0;
            size_t i = 0, digits = 0;
            while (decimal && i < key.len) {
                decimal = rugp_uc_decimal(rugp_wtf8_next(key.data, key.len, &i)) >= 0;
                digits++;
            }
            if (!decimal) {
                status = rugp_eb_raise_msg(c, "ExistingBindingError", "evidence array pointer is invalid");
            } else if (digits > 4300) {
                status = rugp_eb_int_of_digits(c, key.data, key.len, &document);
            } else {
                rugp_pyint index = RUGP_PYINT_INIT;
                rugp_pyint_parse(key.data, key.len, 10, &index);
                if (index.mag || index.small < 0 || (uint64_t)index.small >= document->u.array.len) absent = 1;
                else document = document->u.array.items[index.small];
                rugp_pyint_free(&index);
            }
        } else if (document->type == RUGP_JSON_OBJECT) {
            long k = rugp_json_find_key(document, key.data, key.len);
            if (k < 0) absent = 1;
            else document = document->u.object.values[k];
        } else {
            absent = 1; /* TypeError: not subscriptable by str */
        }
        rugp_sb_free(&key);
        RUGP_EB_TRY(status);
        RUGP_EB_REQUIRE(c, !absent, "exact evidence pointer is absent");
        if (end >= len) break;
        pos = end + 1;
    }
    *out = document;
    return 0;
}

static int rugp_eb_evidence(rugp_eb *c, const rugp_json *spec, const rugp_json **out) {
    const rugp_sb *blob;
    const rugp_json *document, *pointer;
    RUGP_EB_TRY(rugp_eb_file(c, spec, &blob));
    RUGP_EB_TRY(rugp_eb_json_bytes(c, blob, &document));
    RUGP_EB_TRY(rugp_eb_sub(c, spec, "pointer", &pointer));
    return rugp_eb_pointer(c, document, pointer, out);
}

/* ---------- _row ---------- */

typedef struct rugp_eb_row {
    const rugp_json *payload_bytes; /* an int */
    char fnv[17];
    const rugp_json *size;          /* a list of two ints */
    char png[65];
    char rgba[65];
} rugp_eb_row;

static int rugp_eb_u32_positive(const rugp_json *v) {
    return v->type == RUGP_JSON_INT && !v->u.integer.big && v->u.integer.value > 0 && v->u.integer.value <= 0xFFFFFFFFLL;
}

static int rugp_eb_row_of(rugp_eb *c, const rugp_json *value, rugp_eb_row *row) {
    const rugp_json *v, *size;
    RUGP_EB_TRY(rugp_eb_sub(c, value, "payload_bytes", &v));
    RUGP_EB_REQUIRE(c, rugp_eb_u32_positive(v), "invalid baseline payload size");
    RUGP_EB_TRY(rugp_eb_sub(c, value, "size", &size));
    int ok = size->type == RUGP_JSON_ARRAY && size->u.array.len == 2;
    for (size_t i = 0; ok && i < 2; i++) ok = rugp_eb_u32_positive(size->u.array.items[i]);
    RUGP_EB_REQUIRE(c, ok, "invalid baseline geometry");
    row->payload_bytes = v;
    row->size = size;
    RUGP_EB_TRY(rugp_eb_sub(c, value, "payload_fnv1a64", &v));
    RUGP_EB_TRY(rugp_eb_fnv(c, v, row->fnv));
    RUGP_EB_TRY(rugp_eb_sub(c, value, "png_sha256", &v));
    RUGP_EB_TRY(rugp_eb_sha(c, v, row->png));
    RUGP_EB_TRY(rugp_eb_sub(c, value, "rgba_sha256", &v));
    return rugp_eb_sha(c, v, row->rgba);
}

static int rugp_eb_row_equal(const rugp_eb_row *a, const rugp_eb_row *b) {
    return rugp_eb_eq(a->payload_bytes, b->payload_bytes) && strcmp(a->fnv, b->fnv) == 0 &&
           rugp_eb_eq(a->size, b->size) && strcmp(a->png, b->png) == 0 && strcmp(a->rgba, b->rgba) == 0;
}

/* ---------- _runtime ---------- */

static int rugp_eb_runtime(rugp_eb *c, const rugp_json *row, const rugp_json *identity) {
    const rugp_json *game, *payload, *v, *w;
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "game", &game));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "payload", &payload));
    RUGP_EB_TRY(rugp_eb_sub(c, row, "game", &v));
    RUGP_EB_TRY(rugp_eb_lower(c, v, &v));
    RUGP_EB_REQUIRE(c, rugp_eb_eq(v, game), "runtime evidence belongs to another game");
    static const char *const role_keys[2] = {"CUSTOM_TRANSLATION_RECORD", "OFFICIAL_TRANSLATION_TARGET"};
    static const char *const role_values[2] = {
        "primary for rewritten/custom archive paths",
        "direct recovery when the game reaches the immutable official Translation target"};
    RUGP_EB_TRY(rugp_eb_get(c, row, "identity_source", RUGP_EB_NONE, &v));
    RUGP_EB_TRY(rugp_eb_unhashable(c, v));
    int role = rugp_eb_is_str(v, role_keys[0]) ? 0 : rugp_eb_is_str(v, role_keys[1]) ? 1 : -1;
    int ok = role >= 0;
    if (ok) {
        RUGP_EB_TRY(rugp_eb_get(c, row, "fallback_role", RUGP_EB_NONE, &v));
        ok = rugp_eb_is_str(v, role_values[role]);
    }
    RUGP_EB_REQUIRE(c, ok, "runtime evidence is not an established exclusive Translation identity");
    const rugp_json *runtime, *source, *codec;
    RUGP_EB_TRY(rugp_eb_sub(c, row, "runtime_identity", &runtime));
    /* runtime.get("codec", row.get("codec", row.get("source", {}).get("native_record_codec"))) */
    if (runtime->type != RUGP_JSON_OBJECT) return rugp_eb_no_attr(c, runtime, "get");
    RUGP_EB_TRY(rugp_eb_get(c, row, "source", &rugp_eb_empty_dict, &source));
    RUGP_EB_TRY(rugp_eb_get(c, source, "native_record_codec", RUGP_EB_NONE, &v));
    RUGP_EB_TRY(rugp_eb_get(c, row, "codec", v, &v));
    RUGP_EB_TRY(rugp_eb_get(c, runtime, "codec", v, &codec));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "codec", &v));
    if (codec->type == RUGP_JSON_NULL)
        RUGP_EB_REQUIRE(c, rugp_eb_is_str(v, "historical-native-runtime-payload"),
                        "historical evidence has no typed runtime codec; review format is not a payload codec");
    else
        RUGP_EB_REQUIRE(c, rugp_eb_eq(v, codec), "runtime codec differs from typed historical evidence");
    RUGP_EB_TRY(rugp_eb_sub(c, runtime, "payload_bytes", &v));
    RUGP_EB_TRY(rugp_eb_sub(c, payload, "bytes", &w));
    ok = rugp_eb_eq(v, w);
    if (ok) {
        char a[17], b[17];
        RUGP_EB_TRY(rugp_eb_sub(c, runtime, "payload_fnv1a64", &v));
        RUGP_EB_TRY(rugp_eb_fnv(c, v, a));
        RUGP_EB_TRY(rugp_eb_sub(c, payload, "fnv1a64", &v));
        RUGP_EB_TRY(rugp_eb_fnv(c, v, b));
        ok = strcmp(a, b) == 0;
    }
    if (ok) {
        char a[65], b[65];
        RUGP_EB_TRY(rugp_eb_sub(c, runtime, "payload_sha256", &v));
        RUGP_EB_TRY(rugp_eb_sha(c, v, a));
        RUGP_EB_TRY(rugp_eb_sub(c, payload, "sha256", &v));
        RUGP_EB_TRY(rugp_eb_sha(c, v, b));
        ok = strcmp(a, b) == 0;
    }
    RUGP_EB_REQUIRE(c, ok, "declared runtime payload SHA/size/FNV differs from historical identity");
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "source_asset_id", &v));
    RUGP_EB_TRY(rugp_eb_sub(c, row, "aliases", &w));
    RUGP_EB_TRY(rugp_eb_contains(c, w, v, &ok));
    RUGP_EB_REQUIRE(c, ok, "source alias is not declared by runtime evidence");
    const rugp_json *geometry, *target, *size, *width, *height;
    RUGP_EB_TRY(rugp_eb_sub(c, row, "geometry", &geometry));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "target", &target));
    RUGP_EB_TRY(rugp_eb_sub(c, target, "size", &size));
    RUGP_EB_TRY(rugp_eb_index(c, size, 0, &width));
    RUGP_EB_TRY(rugp_eb_index(c, size, 1, &height));
    ok = geometry->type == RUGP_JSON_OBJECT && geometry->u.object.len == 2;
    if (ok) {
        const rugp_json *gw = rugp_json_get(geometry, "width"), *gh = rugp_json_get(geometry, "height");
        ok = gw && gh && rugp_eb_same(gw, width) && rugp_eb_same(gh, height);
    }
    RUGP_EB_REQUIRE(c, ok, "runtime geometry differs from the established target");
    RUGP_EB_TRY(rugp_eb_sub(c, row, "sidecar", &v));
    RUGP_EB_TRY(rugp_eb_sub(c, v, "path", &v));
    if (v->type != RUGP_JSON_STRING) return rugp_eb_no_attr(c, v, "replace");
    rugp_sb sidecar;
    rugp_sb_init(&sidecar);
    static const char prefix[] = "PhotonR2Assets/v6/";
    rugp_sb replaced;
    rugp_sb_init(&replaced);
    rugp_sb_put(&replaced, "", 0);
    for (size_t i = 0; i < v->u.string.len; i++) rugp_sb_putc(&replaced, v->u.string.data[i] == '\\' ? '/' : v->u.string.data[i]);
    if (replaced.len < sizeof prefix - 1 || memcmp(replaced.data, prefix, sizeof prefix - 1) != 0)
        rugp_sb_puts(&sidecar, prefix);
    rugp_sb_put(&sidecar, replaced.data, replaced.len);
    rugp_sb_free(&replaced);
    int status = rugp_eb_sub(c, target, "path", &v);
    ok = status == 0 && rugp_eb_str_eq(v, sidecar.data, sidecar.len);
    rugp_sb_free(&sidecar);
    RUGP_EB_TRY(status);
    RUGP_EB_REQUIRE(c, ok, "runtime evidence identifies another sidecar target");
    return 0;
}

/* ---------- _selection ---------- */

static int rugp_eb_selection(rugp_eb *c, const rugp_json *spec, const rugp_json *identity) {
    const rugp_json *selected, *game, *target, *payload, *item, *kind, *v, *w;
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "selected_id", &selected));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "game", &game));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "target", &v));
    RUGP_EB_TRY(rugp_eb_sub(c, v, "path", &target));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "payload", &payload));
    RUGP_EB_TRY(rugp_eb_evidence(c, spec, &item));
    RUGP_EB_TRY(rugp_eb_sub(c, spec, "kind", &kind));
    int ok, matched;
    const char *digits;
    size_t ndigits;
    if (rugp_eb_is_str(kind, "followup-binding")) {
        RUGP_EB_TRY(rugp_eb_group_id(c, selected, &matched, &digits, &ndigits));
        ok = matched;
        if (ok) {
            const rugp_json *group, *number;
            if (item->type != RUGP_JSON_OBJECT) return rugp_eb_no_attr(c, item, "get");
            RUGP_EB_TRY(rugp_eb_get(c, item, "group_id", RUGP_EB_NONE, &group));
            RUGP_EB_TRY(rugp_eb_get(c, item, "selected_group_id", group, &group));
            RUGP_EB_TRY(rugp_eb_int_of_digits(c, digits, ndigits, &number));
            ok = rugp_eb_eq(group, number);
        }
        RUGP_EB_REQUIRE(c, ok, "followup evidence selects another stable ID");
        const rugp_json *key;
        size_t n;
        RUGP_EB_TRY(rugp_eb_sub(c, item, "key", &key));
        RUGP_EB_TRY(rugp_eb_len(c, key, &n));
        ok = n == 3;
        if (ok) {
            RUGP_EB_TRY(rugp_eb_index(c, key, 0, &v));
            RUGP_EB_TRY(rugp_eb_lower(c, v, &v));
            ok = rugp_eb_eq(v, game);
        }
        if (ok) {
            RUGP_EB_TRY(rugp_eb_index(c, key, 1, &v));
            RUGP_EB_TRY(rugp_eb_sub(c, payload, "bytes", &w));
            ok = rugp_eb_eq(v, w);
        }
        if (ok) {
            char a[17], b[17];
            RUGP_EB_TRY(rugp_eb_index(c, key, 2, &v));
            RUGP_EB_TRY(rugp_eb_fnv(c, v, a));
            RUGP_EB_TRY(rugp_eb_sub(c, payload, "fnv1a64", &v));
            RUGP_EB_TRY(rugp_eb_fnv(c, v, b));
            ok = strcmp(a, b) == 0;
        }
        RUGP_EB_REQUIRE(c, ok, "followup evidence identifies another target");
        RUGP_EB_TRY(rugp_eb_get(c, item, "route", &rugp_eb_empty_str, &v));
        RUGP_EB_TRY(rugp_eb_lower(c, v, &v));
        int shared = 0, special = 0;
        rugp_json word = {.type = RUGP_JSON_STRING, .u.string = {(char *)"shared", 6}};
        RUGP_EB_TRY(rugp_eb_contains(c, v, &word, &shared));
        word.u.string.data = (char *)"special";
        word.u.string.len = 7;
        if (!shared) RUGP_EB_TRY(rugp_eb_contains(c, v, &word, &special));
        RUGP_EB_REQUIRE(c, !shared && !special, "followup route cannot use an ordinary exclusive binding exception");
    } else if (rugp_eb_is_str(kind, "existing-route-update")) {
        RUGP_EB_TRY(rugp_eb_group_id(c, selected, &matched, &digits, &ndigits));
        ok = matched;
        if (ok) {
            const rugp_json *number;
            RUGP_EB_TRY(rugp_eb_int_of_digits(c, digits, ndigits, &number));
            RUGP_EB_TRY(rugp_eb_sub(c, item, "group_ids", &v));
            RUGP_EB_TRY(rugp_eb_contains(c, v, number, &ok));
        }
        RUGP_EB_REQUIRE(c, ok, "existing route evidence does not select this stable ID");
        RUGP_EB_TRY(rugp_eb_sub(c, item, "row", &v));
        RUGP_EB_TRY(rugp_eb_runtime(c, v, identity));
    } else if (rugp_eb_is_str(kind, "static-plan-route")) {
        const rugp_json *a, *b, *t;
        RUGP_EB_TRY(rugp_eb_sub(c, item, "selected_id", &a));
        RUGP_EB_TRY(rugp_eb_sub(c, item, "game", &b));
        RUGP_EB_TRY(rugp_eb_lower(c, b, &b));
        RUGP_EB_TRY(rugp_eb_sub(c, item, "target", &t));
        ok = rugp_eb_same(a, selected) && rugp_eb_same(b, game) && rugp_eb_same(t, target);
        RUGP_EB_REQUIRE(c, ok, "static plan selects another stable ID/target");
    } else if (rugp_eb_is_str(kind, "v8-file")) {
        RUGP_EB_TRY(rugp_eb_sub(c, item, "ids", &v));
        RUGP_EB_TRY(rugp_eb_contains(c, v, selected, &ok));
        if (ok) {
            const rugp_json *b, *p;
            RUGP_EB_TRY(rugp_eb_sub(c, item, "game", &b));
            RUGP_EB_TRY(rugp_eb_lower(c, b, &b));
            RUGP_EB_TRY(rugp_eb_sub(c, item, "path", &p));
            ok = rugp_eb_same(b, game) && rugp_eb_same(p, target);
        }
        RUGP_EB_REQUIRE(c, ok, "v8 manifest selects another stable ID/target");
    } else {
        return rugp_eb_raise_msg(c, "ExistingBindingError", "unsupported historical selection evidence kind");
    }
    return 0;
}

/* ---------- authenticate_existing_binding ---------- */

/* One `"key": value` item of the result dict; `out` starts with "{". */
static void rugp_eb_field(rugp_sb *out, const char *key, const rugp_json *value) {
    static const rugp_json_dump_opts opts = {1, 0, -1};
    if (out->len > 1) rugp_sb_puts(out, ", ");
    rugp_json_dump_string(out, key, strlen(key), 1);
    rugp_sb_puts(out, ": ");
    rugp_json_dump(out, value, &opts);
}

static int rugp_eb_authenticate(rugp_eb *c, const rugp_json *identity, rugp_sb *result) {
    const rugp_json *v, *w, *game, *codec, *source_id, *payload, *target, *baseline;
    RUGP_EB_TRY(rugp_eb_get(c, identity, "origin", RUGP_EB_NONE, &v));
    int ok = rugp_eb_is_str(v, "existing-runtime-binding");
    if (ok) {
        RUGP_EB_TRY(rugp_eb_get(c, identity, "integration", RUGP_EB_NONE, &v));
        ok = rugp_eb_is_str(v, "existing");
    }
    if (ok) {
        RUGP_EB_TRY(rugp_eb_get(c, identity, "transport", RUGP_EB_NONE, &v));
        ok = rugp_eb_is_str(v, "ordinary");
    }
    if (ok) {
        RUGP_EB_TRY(rugp_eb_get(c, identity, "language", RUGP_EB_NONE, &v));
        rugp_json *language = rugp_eb_keep(c, rugp_json_new_object());
        rugp_json_obj_set(language, "mode", rugp_json_new_str("translation"));
        rugp_json_obj_set(language, "exclusive", rugp_json_new_bool(1));
        ok = rugp_eb_eq(v, language);
    }
    RUGP_EB_REQUIRE(c, ok, "existing binding reuse is only for existing ordinary exclusive Translation targets");
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "game", &game));
    RUGP_EB_TRY(rugp_eb_unhashable(c, game));
    const rugp_eb_pin *pin = NULL;
    for (size_t i = 0; i < c->npins && !pin; i++)
        if (rugp_eb_str_eq(game, c->pins[i].game, c->pins[i].game_len)) pin = &c->pins[i];
    ok = pin != NULL;
    if (ok) {
        RUGP_EB_TRY(rugp_eb_sub(c, identity, "selected_id", &v));
        ok = rugp_json_truthy(v);
    }
    RUGP_EB_REQUIRE(c, ok, "invalid game or selected stable ID");
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "codec", &codec));
    ok = rugp_eb_is_str(codec, "Cr6Ti") || rugp_eb_is_str(codec, "CRip008") || rugp_eb_is_str(codec, "CBg2d/Cr6Ti") ||
         rugp_eb_is_str(codec, "historical-native-runtime-payload");
    RUGP_EB_REQUIRE(c, ok, "unsupported established payload codec");
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "source_asset_id", &source_id));
    ok = source_id->type == RUGP_JSON_STRING && source_id->u.string.len > game->u.string.len &&
         memcmp(source_id->u.string.data, game->u.string.data, game->u.string.len) == 0 &&
         source_id->u.string.data[game->u.string.len] == ':';
    RUGP_EB_REQUIRE(c, ok, "source alias belongs to another game");
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "payload", &payload));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "target", &target));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "baseline", &baseline));

    /* wanted_path = f'PhotonR2Assets/v6/sidecars/{game.upper()}/{payload["bytes"]:010d}_{_fnv(...)}.png' */
    rugp_sb wanted;
    rugp_sb_init(&wanted);
    rugp_sb_puts(&wanted, "PhotonR2Assets/v6/sidecars/");
    rugp_py_upper_utf8(&wanted, game->u.string.data, game->u.string.len);
    rugp_sb_putc(&wanted, '/');
    char fnv[17], sha[65];
    int status = rugp_eb_sub(c, payload, "bytes", &v);
    if (status == 0) status = rugp_eb_format_010d(c, v, &wanted);
    if (status == 0) status = rugp_eb_sub(c, payload, "fnv1a64", &v);
    if (status == 0) status = rugp_eb_fnv(c, v, fnv);
    if (status == 0) {
        rugp_sb_printf(&wanted, "_%s.png", fnv);
        status = rugp_eb_sub(c, target, "path", &v);
    }
    ok = status == 0 && rugp_eb_str_eq(v, wanted.data, wanted.len);
    rugp_sb_free(&wanted);
    RUGP_EB_TRY(status);
    RUGP_EB_REQUIRE(c, ok, "target path differs from declared runtime identity");
    RUGP_EB_TRY(rugp_eb_sub(c, payload, "sha256", &v));
    RUGP_EB_TRY(rugp_eb_sha(c, v, sha));
    RUGP_EB_TRY(rugp_eb_sub(c, baseline, "build", &v));
    RUGP_EB_TRY(rugp_eb_sub(c, baseline, "game_table", &w));
    RUGP_EB_REQUIRE(c, rugp_eb_eq(v, w) && rugp_eb_eq(w, game), "baseline must be the game's own ordinary table");

    const rugp_json *dll_spec;
    RUGP_EB_TRY(rugp_eb_sub(c, baseline, "dll", &dll_spec));
    RUGP_EB_TRY(rugp_eb_sub(c, dll_spec, "sha256", &v));
    RUGP_EB_TRY(rugp_eb_sha(c, v, sha));
    RUGP_EB_REQUIRE(c, strlen(pin->sha256) == pin->sha_len && strcmp(sha, pin->sha256) == 0,
                    "DLL is not the pinned actual BETA012 baseline");
    const rugp_sb *dll, *locations;
    RUGP_EB_TRY(rugp_eb_file(c, dll_spec, &dll));
    RUGP_EB_TRY(rugp_eb_sub(c, baseline, "table_locations", &v));
    RUGP_EB_TRY(rugp_eb_file(c, v, &locations));
    const rugp_json *document, *tables, **items;
    size_t count;
    RUGP_EB_TRY(rugp_eb_json_bytes(c, locations, &document));
    RUGP_EB_TRY(rugp_eb_sub(c, document, "tables", &tables));
    RUGP_EB_TRY(rugp_eb_iter(c, tables, &items, &count));
    const rugp_json *table = NULL;
    size_t selected_tables = 0;
    status = 0;
    for (size_t i = 0; i < count && status == 0; i++) {
        status = rugp_eb_sub(c, items[i], "build", &v);
        if (status == 0) status = rugp_eb_sub(c, items[i], "game_table", &w);
        if (status == 0 && rugp_eb_eq(v, w) && rugp_eb_eq(w, game)) {
            if (!selected_tables++) table = items[i];
        }
    }
    free(items);
    RUGP_EB_TRY(status);
    RUGP_EB_REQUIRE(c, selected_tables == 1, "baseline table location is absent or ambiguous");

    const rugp_json *rows;
    RUGP_EB_TRY(rugp_eb_sub(c, table, "dll_sha256", &v));
    RUGP_EB_TRY(rugp_eb_sha(c, v, sha));
    ok = strcmp(sha, pin->sha256) == 0 && strlen(pin->sha256) == pin->sha_len;
    if (ok) {
        RUGP_EB_TRY(rugp_eb_sub(c, table, "table_offset", &v));
        ok = rugp_json_eq_int(v, pin->table_offset);
    }
    if (ok) {
        RUGP_EB_TRY(rugp_eb_sub(c, table, "count", &v));
        ok = rugp_json_eq_int(v, pin->count);
        if (ok) {
            size_t n;
            RUGP_EB_TRY(rugp_eb_sub(c, table, "rows", &rows));
            RUGP_EB_TRY(rugp_eb_len(c, rows, &n));
            ok = pin->count >= 0 && (uint64_t)pin->count == n;
        }
    }
    RUGP_EB_REQUIRE(c, ok, "baseline location profile differs");
    RUGP_EB_TRY(rugp_eb_sub(c, table, "rows", &rows));
    RUGP_EB_TRY(rugp_eb_iter(c, rows, &items, &count));
    const rugp_json **offsets = (const rugp_json **)rugp_xmalloc((count ? count : 1) * sizeof(rugp_json *));
    status = 0;
    for (size_t i = 0; i < count && status == 0; i++) status = rugp_eb_sub(c, items[i], "offset", &offsets[i]);
    ok = status == 0 && (uint64_t)(pin->count > 0 ? pin->count : 0) == count;
    for (size_t i = 0; ok && i < count; i++)
        ok = rugp_eb_eq_i128(offsets[i], (__int128)pin->table_offset + (__int128)i * RUGP_EB_ROW_SIZE);
    free(offsets);
    if (status < 0) {
        free(items);
        return -1;
    }
    if (!ok) free(items);
    RUGP_EB_REQUIRE(c, ok, "baseline table row layout is not the confirmed 88-byte layout");

    const rugp_json *offset, *match = NULL;
    size_t matches = 0;
    status = rugp_eb_sub(c, baseline, "row_offset", &offset);
    for (size_t i = 0; i < count && status == 0; i++) {
        status = rugp_eb_sub(c, items[i], "offset", &v);
        if (status == 0 && rugp_eb_eq(v, offset) && !matches++) match = items[i];
    }
    free(items);
    RUGP_EB_TRY(status);
    RUGP_EB_REQUIRE(c, matches == 1, "declared baseline row offset is absent or misaligned");
    rugp_eb_row expected, declared;
    RUGP_EB_TRY(rugp_eb_sub(c, baseline, "row", &v));
    RUGP_EB_TRY(rugp_eb_row_of(c, v, &expected));
    RUGP_EB_TRY(rugp_eb_row_of(c, match, &declared));
    RUGP_EB_REQUIRE(c, rugp_eb_row_equal(&declared, &expected),
                    "baseline row declaration differs from locked location evidence");
    /* 0 <= offset and offset + ROW.size <= len(dll); then ROW.unpack_from(dll, offset) */
    int64_t at = -1;
    if (offset->type == RUGP_JSON_FLOAT) {
        double f = offset->u.number;
        ok = f >= 0 && f + RUGP_EB_ROW_SIZE <= (double)dll->len;
    } else {
        ok = offset->type == RUGP_JSON_BOOL || (offset->type == RUGP_JSON_INT && !offset->u.integer.big);
        if (ok) at = offset->type == RUGP_JSON_BOOL ? offset->u.boolean : offset->u.integer.value;
        ok = ok && at >= 0 && (uint64_t)at + RUGP_EB_ROW_SIZE <= dll->len;
    }
    RUGP_EB_REQUIRE(c, ok, "baseline row is outside DLL");
    if (offset->type == RUGP_JSON_FLOAT)
        return rugp_eb_raise_msg(c, "TypeError", "'float' object cannot be interpreted as an integer");
    const uint8_t *raw = (const uint8_t *)dll->data + at;
    uint32_t n = rugp_le32(raw), width = rugp_le32(raw + 16), height = rugp_le32(raw + 20);
    uint64_t fnv_value = (uint64_t)rugp_le32(raw + 8) | ((uint64_t)rugp_le32(raw + 12) << 32);
    rugp_json *size = rugp_eb_keep(c, rugp_json_new_array());
    rugp_json_arr_push(size, rugp_json_new_int(width));
    rugp_json_arr_push(size, rugp_json_new_int(height));
    rugp_eb_row actual;
    actual.payload_bytes = rugp_eb_keep(c, rugp_json_new_int(n));
    actual.size = size;
    snprintf(actual.fnv, sizeof actual.fnv, "%016llX", (unsigned long long)fnv_value);
    for (int i = 0; i < 32; i++) {
        snprintf(actual.png + 2 * i, 3, "%02x", raw[24 + i]);
        snprintf(actual.rgba + 2 * i, 3, "%02x", raw[56 + i]);
    }
    RUGP_EB_REQUIRE(c, rugp_eb_row_equal(&actual, &expected),
                    "actual DLL ordinary row differs from declared size/FNV/geometry/old hashes");
    RUGP_EB_TRY(rugp_eb_sub(c, payload, "bytes", &v));
    ok = rugp_json_eq_int(v, n);
    if (ok) {
        RUGP_EB_TRY(rugp_eb_sub(c, payload, "fnv1a64", &v));
        RUGP_EB_TRY(rugp_eb_fnv(c, v, fnv));
        ok = strcmp(actual.fnv, fnv) == 0;
    }
    if (ok) {
        RUGP_EB_TRY(rugp_eb_sub(c, target, "size", &v));
        ok = rugp_eb_eq(size, v);
    }
    RUGP_EB_REQUIRE(c, ok, "runtime identity differs from actual BETA012 table row");
    const rugp_json *runtime;
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "runtime_evidence", &v));
    RUGP_EB_TRY(rugp_eb_evidence(c, v, &runtime));
    RUGP_EB_TRY(rugp_eb_runtime(c, runtime, identity));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "selection_evidence", &v));
    RUGP_EB_TRY(rugp_eb_selection(c, v, identity));

    /* return dict(...) in the Python key order */
    char runtime_sha[65], selection_sha[65];
    RUGP_EB_TRY(rugp_eb_sub(c, payload, "sha256", &v));
    RUGP_EB_TRY(rugp_eb_sha(c, v, sha));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "runtime_evidence", &v));
    RUGP_EB_TRY(rugp_eb_sub(c, v, "sha256", &v));
    RUGP_EB_TRY(rugp_eb_sha(c, v, runtime_sha));
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "selection_evidence", &v));
    RUGP_EB_TRY(rugp_eb_sub(c, v, "sha256", &v));
    RUGP_EB_TRY(rugp_eb_sha(c, v, selection_sha));
    const rugp_json *selected, *review;
    RUGP_EB_TRY(rugp_eb_sub(c, identity, "selected_id", &selected));
    RUGP_EB_TRY(rugp_eb_get(c, identity, "declared_review_format", RUGP_EB_NONE, &review));
    rugp_json *row = rugp_eb_keep(c, rugp_json_new_object());
    rugp_json_obj_set(row, "payload_bytes", rugp_json_new_int(n));
    rugp_json_obj_set(row, "payload_fnv1a64", rugp_json_new_str(actual.fnv));
    rugp_json *size_copy = rugp_json_new_array();
    rugp_json_arr_push(size_copy, rugp_json_new_int(width));
    rugp_json_arr_push(size_copy, rugp_json_new_int(height));
    rugp_json_obj_set(row, "size", size_copy);
    rugp_json_obj_set(row, "png_sha256", rugp_json_new_str(actual.png));
    rugp_json_obj_set(row, "rgba_sha256", rugp_json_new_str(actual.rgba));
    rugp_json *no = rugp_eb_keep(c, rugp_json_new_bool(0));
    rugp_sb_putc(result, '{');
    rugp_eb_field(result, "origin", rugp_eb_keep(c, rugp_json_new_str("existing-runtime-binding")));
    rugp_eb_field(result, "game", game);
    rugp_eb_field(result, "selected_id", selected);
    rugp_eb_field(result, "source_asset_id", source_id);
    rugp_eb_field(result, "target", target);
    rugp_eb_field(result, "payload", RUGP_EB_NONE);
    rugp_eb_field(result, "payload_bytes_available", no);
    rugp_eb_field(result, "runtime_payload_rehashed", no);
    rugp_eb_field(result, "runtime_codec_verified",
                  rugp_eb_keep(c, rugp_json_new_bool(!rugp_eb_is_str(codec, "historical-native-runtime-payload"))));
    rugp_eb_field(result, "declared_review_format", review);
    rugp_eb_field(result, "declared_runtime_payload_sha256", rugp_eb_keep(c, rugp_json_new_str(sha)));
    rugp_eb_field(result, "baseline_dll_sha256", rugp_eb_keep(c, rugp_json_new_strn(pin->sha256, pin->sha_len)));
    rugp_eb_field(result, "baseline_row_offset", offset);
    rugp_eb_field(result, "baseline_row", row);
    rugp_eb_field(result, "runtime_evidence_sha256", rugp_eb_keep(c, rugp_json_new_str(runtime_sha)));
    rugp_eb_field(result, "selection_evidence_sha256", rugp_eb_keep(c, rugp_json_new_str(selection_sha)));
    rugp_eb_field(result, "verified_scope",
                  rugp_eb_keep(c, rugp_json_new_str("actual BETA012 ordinary row and declared established "
                                                     "runtime/selection binding")));
    rugp_eb_field(result, "source_alias_payload_equivalence_asserted", no);
    rugp_eb_field(result, "historical_approval_content_hash_claim", no);
    rugp_eb_field(result, "native_display_verified", no);
    rugp_sb_putc(result, '}');
    return 0;
}

/* ---------- request handling ---------- */

static const rugp_eb_pin rugp_eb_beta012[2] = {
    {(char *)"pf", 2, (char *)"e7f3b5d1d3e6b63cbd2e69ca408c820fbbe5644de4a371b49626f6ef1a06a9ec", 64, 313152, 1197},
    {(char *)"pm", 2, (char *)"f3eeea147cfc746eb57db51b9370e8051aaffeae5044237342f5035a780217b3", 64, 388296, 1596},
};

static int rugp_eb_small_int(const rugp_json *v, int64_t *out) {
    if (!v || v->type != RUGP_JSON_INT || v->u.integer.big) return 0;
    *out = v->u.integer.value;
    return 1;
}

/* Applies the request's "pins" like patch.dict(BETA012, pins); returns 0, or -1 when malformed. */
static int rugp_eb_load_pins(rugp_eb *c, const rugp_json *pins) {
    c->npins = 2;
    c->pins = (rugp_eb_pin *)rugp_xmalloc(sizeof rugp_eb_beta012);
    memcpy(c->pins, rugp_eb_beta012, sizeof rugp_eb_beta012);
    if (!pins || pins->type == RUGP_JSON_NULL) return 0;
    if (pins->type != RUGP_JSON_OBJECT) return -1;
    for (size_t i = 0; i < pins->u.object.len; i++) {
        const rugp_json *entry = pins->u.object.values[i], *sha = rugp_json_get(entry, "sha256");
        rugp_eb_pin pin;
        if (!sha || sha->type != RUGP_JSON_STRING || !rugp_eb_small_int(rugp_json_get(entry, "table_offset"), &pin.table_offset) ||
            !rugp_eb_small_int(rugp_json_get(entry, "count"), &pin.count))
            return -1;
        pin.game = pins->u.object.keys[i];
        pin.game_len = pins->u.object.key_lens[i];
        pin.sha256 = sha->u.string.data;
        pin.sha_len = sha->u.string.len;
        size_t k = 0;
        while (k < c->npins && !(c->pins[k].game_len == pin.game_len && memcmp(c->pins[k].game, pin.game, pin.game_len) == 0)) k++;
        if (k == c->npins) c->pins = (rugp_eb_pin *)rugp_xrealloc(c->pins, ++c->npins * sizeof(rugp_eb_pin));
        c->pins[k] = pin;
    }
    return 0;
}

/* Runs one request (the JSON text read from stdin); returns the exit status and
 * fills out/err with exactly what the command writes to stdout/stderr. */
static int rugp_existing_binding_request(const char *text, size_t len, rugp_sb *out, rugp_sb *err_out) {
    rugp_json *request = NULL;
    rugp_err err = RUGP_ERR_INIT;
    if (rugp_json_parse(text, len, &request, &err) < 0) {
        rugp_sb_printf(err_out, "existing_binding: error: unreadable request: %s\n", err.msg ? err.msg : "");
        rugp_err_clear(&err);
        return 2;
    }
    const rugp_json *identity = rugp_json_get(request, "identity"), *root = rugp_json_get(request, "root");
    rugp_eb c;
    memset(&c, 0, sizeof c);
    c.pool = rugp_json_new_array();
    int status = 2;
    if (!identity || !root || root->type != RUGP_JSON_STRING || memchr(root->u.string.data, 0, root->u.string.len) ||
        rugp_eb_load_pins(&c, rugp_json_get(request, "pins")) < 0) {
        rugp_sb_puts(err_out, "existing_binding: error: the request needs \"identity\", a string \"root\" and valid \"pins\"\n");
    } else {
        c.root = rugp_path_display(root->u.string.data);
        rugp_sb result;
        rugp_sb_init(&result);
        if (rugp_eb_authenticate(&c, identity, &result) == 0) {
            rugp_sb_put(out, result.data, result.len);
            rugp_sb_putc(out, '\n');
            status = 0;
        } else {
            static const rugp_json_dump_opts opts = {1, 0, -1};
            rugp_sb_puts(err_out, "{\"type\": ");
            rugp_json_dump_string(err_out, c.exc_type, strlen(c.exc_type), 1);
            rugp_sb_puts(err_out, ", \"args\": ");
            rugp_json_dump(err_out, c.exc_args, &opts);
            rugp_sb_puts(err_out, "}\n");
            status = 1;
        }
        rugp_sb_free(&result);
        free(c.root);
    }
    for (size_t i = 0; i < c.nblobs; i++) {
        rugp_sb_free(c.blobs[i]);
        free(c.blobs[i]);
    }
    free(c.blobs);
    free(c.pins);
    rugp_json_free(c.exc_args);
    rugp_json_free(c.pool);
    rugp_json_free(request);
    return status;
}

int rugp_cmd_existing_binding(int argc, char **argv) {
    if (argc == 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        rugp_io_puts(RUGP_STDOUT,
                     "usage: rugp-tools existing-binding < request.json\n\n"
                     "Authenticate an established exclusive Translation binding (see\n"
                     "rUGP/docs/existing-runtime-binding.md). The request is\n"
                     "{\"identity\": {...}, \"root\": \"<dir>\"}; the result dict is printed as JSON.\n"
                     "On failure the exit status is 1 and stderr holds {\"type\": ..., \"args\": [...]}.\n");
        return 0;
    }
    if (argc != 1) {
        rugp_io_puts(RUGP_STDERR, "usage: rugp-tools existing-binding < request.json\n");
        return 2;
    }
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    rugp_sb input, out, err;
    rugp_sb_init(&input);
    rugp_sb_init(&out);
    rugp_sb_init(&err);
    char buffer[65536];
    size_t n;
    while ((n = fread(buffer, 1, sizeof buffer, stdin)) > 0) rugp_sb_put(&input, buffer, n);
    int status = rugp_existing_binding_request(input.data ? input.data : "", input.len, &out, &err);
    if (out.len) rugp_io_write(RUGP_STDOUT, out.data, out.len);
    if (err.len) rugp_io_write(RUGP_STDERR, err.data, err.len);
    rugp_sb_free(&input);
    rugp_sb_free(&out);
    rugp_sb_free(&err);
    return status;
}
