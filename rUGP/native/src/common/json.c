#include "../../include/rugp/json.h"
#include "../../include/rugp/utf.h"

#include <math.h>

/* ---------- construction ---------- */

static rugp_json *rugp_json_alloc(rugp_json_type type) {
    rugp_json *value = (rugp_json *)rugp_xcalloc(1, sizeof(rugp_json));
    value->type = type;
    return value;
}

rugp_json *rugp_json_new_null(void) {
    return rugp_json_alloc(RUGP_JSON_NULL);
}

rugp_json *rugp_json_new_bool(int value) {
    rugp_json *result = rugp_json_alloc(RUGP_JSON_BOOL);
    result->u.boolean = value ? 1 : 0;
    return result;
}

rugp_json *rugp_json_new_int(int64_t value) {
    rugp_json *result = rugp_json_alloc(RUGP_JSON_INT);
    result->u.integer.value = value;
    return result;
}

rugp_json *rugp_json_new_float(double value) {
    rugp_json *result = rugp_json_alloc(RUGP_JSON_FLOAT);
    result->u.number = value;
    return result;
}

rugp_json *rugp_json_new_strn(const char *utf8, size_t len) {
    rugp_json *result = rugp_json_alloc(RUGP_JSON_STRING);
    result->u.string.data = (char *)rugp_xmalloc(len + 1);
    if (len) memcpy(result->u.string.data, utf8, len);
    result->u.string.data[len] = '\0';
    result->u.string.len = len;
    return result;
}

rugp_json *rugp_json_new_str(const char *utf8) {
    return rugp_json_new_strn(utf8, strlen(utf8));
}

rugp_json *rugp_json_new_array(void) {
    return rugp_json_alloc(RUGP_JSON_ARRAY);
}

rugp_json *rugp_json_new_object(void) {
    return rugp_json_alloc(RUGP_JSON_OBJECT);
}

void rugp_json_arr_push(rugp_json *array, rugp_json *item) {
    if (array->u.array.len == array->u.array.cap) {
        array->u.array.cap = array->u.array.cap ? array->u.array.cap * 2 : 8;
        array->u.array.items =
            (rugp_json **)rugp_xrealloc(array->u.array.items, array->u.array.cap * sizeof(rugp_json *));
    }
    array->u.array.items[array->u.array.len++] = item;
}

static long rugp_json_find_key(const rugp_json *object, const char *key, size_t key_len) {
    for (size_t i = 0; i < object->u.object.len; i++) {
        if (object->u.object.key_lens[i] == key_len && memcmp(object->u.object.keys[i], key, key_len) == 0)
            return (long)i;
    }
    return -1;
}

void rugp_json_obj_setn(rugp_json *object, const char *key, size_t key_len, rugp_json *value) {
    long found = rugp_json_find_key(object, key, key_len);
    if (found >= 0) {
        rugp_json_free(object->u.object.values[found]);
        object->u.object.values[found] = value;
        return;
    }
    if (object->u.object.len == object->u.object.cap) {
        size_t cap = object->u.object.cap ? object->u.object.cap * 2 : 8;
        object->u.object.keys = (char **)rugp_xrealloc(object->u.object.keys, cap * sizeof(char *));
        object->u.object.key_lens = (size_t *)rugp_xrealloc(object->u.object.key_lens, cap * sizeof(size_t));
        object->u.object.values = (rugp_json **)rugp_xrealloc(object->u.object.values, cap * sizeof(rugp_json *));
        object->u.object.cap = cap;
    }
    char *copy = (char *)rugp_xmalloc(key_len + 1);
    if (key_len) memcpy(copy, key, key_len);
    copy[key_len] = '\0';
    size_t index = object->u.object.len++;
    object->u.object.keys[index] = copy;
    object->u.object.key_lens[index] = key_len;
    object->u.object.values[index] = value;
}

void rugp_json_obj_set(rugp_json *object, const char *key, rugp_json *value) {
    rugp_json_obj_setn(object, key, strlen(key), value);
}

rugp_json *rugp_json_get(const rugp_json *object, const char *key) {
    if (!object || object->type != RUGP_JSON_OBJECT) return NULL;
    long found = rugp_json_find_key(object, key, strlen(key));
    return found >= 0 ? object->u.object.values[found] : NULL;
}

void rugp_json_free(rugp_json *value) {
    if (!value) return;
    switch (value->type) {
    case RUGP_JSON_INT:
        free(value->u.integer.big);
        break;
    case RUGP_JSON_STRING:
        free(value->u.string.data);
        break;
    case RUGP_JSON_ARRAY:
        for (size_t i = 0; i < value->u.array.len; i++) rugp_json_free(value->u.array.items[i]);
        free(value->u.array.items);
        break;
    case RUGP_JSON_OBJECT:
        for (size_t i = 0; i < value->u.object.len; i++) {
            free(value->u.object.keys[i]);
            rugp_json_free(value->u.object.values[i]);
        }
        free(value->u.object.keys);
        free(value->u.object.key_lens);
        free(value->u.object.values);
        break;
    default:
        break;
    }
    free(value);
}

/* ---------- parsing (CPython _json.c scanner semantics) ---------- */

typedef struct rugp_json_parser {
    const char *s;
    size_t len;
    rugp_err *err;
    int depth;
} rugp_json_parser;

#define RUGP_JSON_STOP (-2)
/* CPython 3.12.10 json.loads raises RecursionError for the 2998th nested container (measured). */
#define RUGP_JSON_MAX_DEPTH 2997

static int rugp_json_errmsg(rugp_json_parser *p, const char *message, size_t byte_pos) {
    size_t pos = 0, line = 1, last_nl_pos = 0;
    int seen_nl = 0;
    for (size_t i = 0; i < byte_pos && i < p->len; i++) {
        unsigned char c = (unsigned char)p->s[i];
        if ((c & 0xC0) == 0x80) continue;
        if (c == '\n') {
            line++;
            last_nl_pos = pos;
            seen_nl = 1;
        }
        pos++;
    }
    size_t column = seen_nl ? pos - last_nl_pos : pos + 1;
    return rugp_fail(p->err, RUGP_E_JSON_DECODE, "%s: line %llu column %llu (char %llu)", message,
                     (unsigned long long)line, (unsigned long long)column, (unsigned long long)pos);
}

static int rugp_json_ws(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static int rugp_json_hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* end = index just after the opening quote. */
static int rugp_json_scanstring(rugp_json_parser *p, size_t end, rugp_sb *out, size_t *next_end) {
    size_t begin = end - 1;
    size_t len = p->len;
    const char *s = p->s;
    while (1) {
        size_t next = end;
        char c = 0;
        for (; next < len; next++) {
            c = s[next];
            if (c == '"' || c == '\\') break;
            if ((unsigned char)c <= 0x1F) return rugp_json_errmsg(p, "Invalid control character at", next);
        }
        if (next >= len || !(c == '"' || c == '\\'))
            return rugp_json_errmsg(p, "Unterminated string starting at", begin);
        if (next > end) rugp_sb_put(out, s + end, next - end);
        next++;
        if (c == '"') {
            end = next;
            break;
        }
        if (next == len) return rugp_json_errmsg(p, "Unterminated string starting at", begin);
        c = s[next];
        uint32_t cp;
        if (c != 'u') {
            end = next + 1;
            switch (c) {
            case '"': cp = '"'; break;
            case '\\': cp = '\\'; break;
            case '/': cp = '/'; break;
            case 'b': cp = '\b'; break;
            case 'f': cp = '\f'; break;
            case 'n': cp = '\n'; break;
            case 'r': cp = '\r'; break;
            case 't': cp = '\t'; break;
            default: return rugp_json_errmsg(p, "Invalid \\escape", end - 2);
            }
        } else {
            cp = 0;
            next++;
            end = next + 4;
            if (end >= len) return rugp_json_errmsg(p, "Invalid \\uXXXX escape", next - 1);
            for (; next < end; next++) {
                int digit = rugp_json_hex(s[next]);
                if (digit < 0) return rugp_json_errmsg(p, "Invalid \\uXXXX escape", end - 5);
                cp = (cp << 4) | (uint32_t)digit;
            }
            if (cp >= 0xD800 && cp <= 0xDBFF && end + 6 < len && s[next] == '\\' && s[next + 1] == 'u') {
                uint32_t c2 = 0;
                next += 2;
                end += 6;
                for (; next < end; next++) {
                    int digit = rugp_json_hex(s[next]);
                    if (digit < 0) return rugp_json_errmsg(p, "Invalid \\uXXXX escape", end - 5);
                    c2 = (c2 << 4) | (uint32_t)digit;
                }
                if (c2 >= 0xDC00 && c2 <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (c2 - 0xDC00);
                else end -= 6;
            }
        }
        rugp_utf8_append(out, cp);
    }
    *next_end = end;
    return 0;
}

static int rugp_json_scan_once(rugp_json_parser *p, size_t idx, rugp_json **out, size_t *next_idx);

static int rugp_json_stop(rugp_json_parser *p, size_t idx) {
    return rugp_json_errmsg(p, "Expecting value", idx);
}

static int rugp_json_number(rugp_json_parser *p, size_t start, rugp_json **out, size_t *next_idx) {
    const char *s = p->s;
    size_t len = p->len;
    if (len == 0) return rugp_json_stop(p, start);
    size_t end_idx = len - 1;
    size_t idx = start;
    int is_float = 0;
    if (s[idx] == '-') {
        idx++;
        if (idx > end_idx) return rugp_json_stop(p, start);
    }
    if (s[idx] >= '1' && s[idx] <= '9') {
        idx++;
        while (idx <= end_idx && s[idx] >= '0' && s[idx] <= '9') idx++;
    } else if (s[idx] == '0') {
        idx++;
    } else {
        return rugp_json_stop(p, start);
    }
    if (idx < end_idx && s[idx] == '.' && s[idx + 1] >= '0' && s[idx + 1] <= '9') {
        is_float = 1;
        idx += 2;
        while (idx <= end_idx && s[idx] >= '0' && s[idx] <= '9') idx++;
    }
    if (idx < end_idx && (s[idx] == 'e' || s[idx] == 'E')) {
        size_t e_start = idx;
        idx++;
        if (idx < end_idx && (s[idx] == '-' || s[idx] == '+')) idx++;
        while (idx <= end_idx && s[idx] >= '0' && s[idx] <= '9') idx++;
        if (s[idx - 1] >= '0' && s[idx - 1] <= '9') is_float = 1;
        else idx = e_start;
    }
    size_t n = idx - start;
    char *buf = (char *)rugp_xmalloc(n + 1);
    memcpy(buf, s + start, n);
    buf[n] = '\0';
    if (is_float) {
        *out = rugp_json_new_float(strtod(buf, NULL));
        free(buf);
    } else {
        const char *digits = buf[0] == '-' ? buf + 1 : buf;
        size_t ndigits = strlen(digits);
        if (ndigits > 4300) {
            free(buf);
            return rugp_fail(p->err, RUGP_E_VALUE,
                             "Exceeds the limit (4300 digits) for integer string conversion: value has %llu digits; "
                             "use sys.set_int_max_str_digits() to increase the limit",
                             (unsigned long long)ndigits);
        }
        int negative = buf[0] == '-';
        uint64_t magnitude = 0;
        int overflow = 0;
        for (size_t i = 0; i < ndigits; i++) {
            unsigned d = (unsigned)(digits[i] - '0');
            if (magnitude > (UINT64_MAX - d) / 10) {
                overflow = 1;
                break;
            }
            magnitude = magnitude * 10 + d;
        }
        if (!overflow && (negative ? magnitude > (uint64_t)INT64_MAX + 1 : magnitude > (uint64_t)INT64_MAX))
            overflow = 1;
        rugp_json *value = rugp_json_alloc(RUGP_JSON_INT);
        if (overflow) {
            value->u.integer.value = negative ? INT64_MIN : INT64_MAX;
            value->u.integer.big = buf;
        } else {
            value->u.integer.value = negative ? (int64_t)(0 - magnitude) : (int64_t)magnitude;
            if (negative && magnitude == (uint64_t)INT64_MAX + 1) value->u.integer.value = INT64_MIN;
            free(buf);
        }
        *out = value;
    }
    *next_idx = idx;
    return 0;
}

static int rugp_json_object(rugp_json_parser *p, size_t idx, rugp_json **out, size_t *next_idx) {
    const char *s = p->s;
    size_t len = p->len;
    rugp_json *object = rugp_json_new_object();
    while (idx < len && rugp_json_ws(s[idx])) idx++;
    if (idx >= len || s[idx] != '}') {
        while (1) {
            if (idx >= len || s[idx] != '"') {
                rugp_json_free(object);
                return rugp_json_errmsg(p, "Expecting property name enclosed in double quotes", idx);
            }
            rugp_sb key;
            rugp_sb_init(&key);
            size_t next;
            if (rugp_json_scanstring(p, idx + 1, &key, &next) < 0) {
                rugp_sb_free(&key);
                rugp_json_free(object);
                return -1;
            }
            idx = next;
            while (idx < len && rugp_json_ws(s[idx])) idx++;
            if (idx >= len || s[idx] != ':') {
                rugp_sb_free(&key);
                rugp_json_free(object);
                return rugp_json_errmsg(p, "Expecting ':' delimiter", idx);
            }
            idx++;
            while (idx < len && rugp_json_ws(s[idx])) idx++;
            rugp_json *value = NULL;
            if (rugp_json_scan_once(p, idx, &value, &next) < 0) {
                rugp_sb_free(&key);
                rugp_json_free(object);
                return -1;
            }
            rugp_json_obj_setn(object, key.data ? key.data : "", key.len, value);
            rugp_sb_free(&key);
            idx = next;
            while (idx < len && rugp_json_ws(s[idx])) idx++;
            if (idx < len && s[idx] == '}') break;
            if (idx >= len || s[idx] != ',') {
                rugp_json_free(object);
                return rugp_json_errmsg(p, "Expecting ',' delimiter", idx);
            }
            idx++;
            while (idx < len && rugp_json_ws(s[idx])) idx++;
        }
    }
    *next_idx = idx + 1;
    *out = object;
    return 0;
}

static int rugp_json_array(rugp_json_parser *p, size_t idx, rugp_json **out, size_t *next_idx) {
    const char *s = p->s;
    size_t len = p->len;
    rugp_json *array = rugp_json_new_array();
    while (idx < len && rugp_json_ws(s[idx])) idx++;
    if (idx >= len || s[idx] != ']') {
        while (1) {
            rugp_json *value = NULL;
            size_t next;
            if (rugp_json_scan_once(p, idx, &value, &next) < 0) {
                rugp_json_free(array);
                return -1;
            }
            rugp_json_arr_push(array, value);
            idx = next;
            while (idx < len && rugp_json_ws(s[idx])) idx++;
            if (idx < len && s[idx] == ']') break;
            if (idx >= len || s[idx] != ',') {
                rugp_json_free(array);
                return rugp_json_errmsg(p, "Expecting ',' delimiter", idx);
            }
            idx++;
            while (idx < len && rugp_json_ws(s[idx])) idx++;
        }
    }
    *next_idx = idx + 1;
    *out = array;
    return 0;
}

static int rugp_json_literal(const rugp_json_parser *p, size_t idx, const char *word) {
    size_t n = strlen(word);
    return idx + n - 1 < p->len && memcmp(p->s + idx, word, n) == 0;
}

static int rugp_json_scan_once(rugp_json_parser *p, size_t idx, rugp_json **out, size_t *next_idx) {
    if (idx >= p->len) return rugp_json_stop(p, idx);
    int result;
    switch (p->s[idx]) {
    case '"': {
        rugp_sb text;
        rugp_sb_init(&text);
        if (rugp_json_scanstring(p, idx + 1, &text, next_idx) < 0) {
            rugp_sb_free(&text);
            return -1;
        }
        *out = rugp_json_new_strn(text.data ? text.data : "", text.len);
        rugp_sb_free(&text);
        return 0;
    }
    case '{':
    case '[':
        if (++p->depth > RUGP_JSON_MAX_DEPTH) {
            return rugp_fail(p->err, RUGP_E_RECURSION, "maximum recursion depth exceeded while decoding a JSON %s from a unicode string",
                             p->s[idx] == '{' ? "object" : "array");
        }
        result = p->s[idx] == '{' ? rugp_json_object(p, idx + 1, out, next_idx)
                                  : rugp_json_array(p, idx + 1, out, next_idx);
        p->depth--;
        return result;
    case 'n':
        if (rugp_json_literal(p, idx, "null")) {
            *out = rugp_json_new_null();
            *next_idx = idx + 4;
            return 0;
        }
        break;
    case 't':
        if (rugp_json_literal(p, idx, "true")) {
            *out = rugp_json_new_bool(1);
            *next_idx = idx + 4;
            return 0;
        }
        break;
    case 'f':
        if (rugp_json_literal(p, idx, "false")) {
            *out = rugp_json_new_bool(0);
            *next_idx = idx + 5;
            return 0;
        }
        break;
    case 'N':
        if (rugp_json_literal(p, idx, "NaN")) {
            *out = rugp_json_new_float(NAN);
            *next_idx = idx + 3;
            return 0;
        }
        break;
    case 'I':
        if (rugp_json_literal(p, idx, "Infinity")) {
            *out = rugp_json_new_float(INFINITY);
            *next_idx = idx + 8;
            return 0;
        }
        break;
    case '-':
        if (rugp_json_literal(p, idx, "-Infinity")) {
            *out = rugp_json_new_float(-INFINITY);
            *next_idx = idx + 9;
            return 0;
        }
        break;
    default:
        break;
    }
    return rugp_json_number(p, idx, out, next_idx);
}

int rugp_json_parse(const char *text, size_t len, rugp_json **out, rugp_err *err) {
    rugp_json_parser p = {text, len, err, 0};
    *out = NULL;
    if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        return rugp_json_errmsg(&p, "Unexpected UTF-8 BOM (decode using utf-8-sig)", 0);
    size_t idx = 0;
    while (idx < len && rugp_json_ws(text[idx])) idx++;
    rugp_json *value = NULL;
    size_t end;
    if (rugp_json_scan_once(&p, idx, &value, &end) < 0) return -1;
    while (end < len && rugp_json_ws(text[end])) end++;
    if (end != len) {
        rugp_json_free(value);
        return rugp_json_errmsg(&p, "Extra data", end);
    }
    *out = value;
    return 0;
}

/* ---------- Python float repr ---------- */

void rugp_py_float_repr(rugp_sb *out, double value) {
    if (isnan(value)) {
        rugp_sb_puts(out, "nan");
        return;
    }
    if (isinf(value)) {
        rugp_sb_puts(out, value < 0 ? "-inf" : "inf");
        return;
    }
    char buf[64];
    int precision;
    for (precision = 1; precision <= 17; precision++) {
        snprintf(buf, sizeof buf, "%.*e", precision - 1, value);
        if (strtod(buf, NULL) == value) break;
    }
    /* buf: [-]d[.ddd]e[+-]xx */
    const char *q = buf;
    int negative = 0;
    if (*q == '-') {
        negative = 1;
        q++;
    }
    char digits[32];
    size_t ndigits = 0;
    while (*q && *q != 'e') {
        if (*q >= '0' && *q <= '9') digits[ndigits++] = *q;
        q++;
    }
    int exponent = atoi(q + 1);
    while (ndigits > 1 && digits[ndigits - 1] == '0') ndigits--;
    digits[ndigits] = '\0';
    int decpt = exponent + 1;
    if (negative) rugp_sb_putc(out, '-');
    if (decpt <= -4 || decpt > 16) {
        rugp_sb_putc(out, digits[0]);
        if (ndigits > 1) {
            rugp_sb_putc(out, '.');
            rugp_sb_put(out, digits + 1, ndigits - 1);
        }
        int e = decpt - 1;
        rugp_sb_printf(out, "e%c%02d", e < 0 ? '-' : '+', e < 0 ? -e : e);
    } else if (decpt <= 0) {
        rugp_sb_puts(out, "0.");
        for (int i = 0; i < -decpt; i++) rugp_sb_putc(out, '0');
        rugp_sb_put(out, digits, ndigits);
    } else if ((size_t)decpt >= ndigits) {
        rugp_sb_put(out, digits, ndigits);
        for (size_t i = ndigits; i < (size_t)decpt; i++) rugp_sb_putc(out, '0');
        rugp_sb_puts(out, ".0");
    } else {
        rugp_sb_put(out, digits, (size_t)decpt);
        rugp_sb_putc(out, '.');
        rugp_sb_put(out, digits + decpt, ndigits - (size_t)decpt);
    }
}

/* ---------- dumping ---------- */

void rugp_json_dump_string(rugp_sb *out, const char *utf8, size_t len, int ensure_ascii) {
    rugp_sb_putc(out, '"');
    size_t i = 0;
    while (i < len) {
        unsigned char b = (unsigned char)utf8[i];
        if (b >= 0x80 && !ensure_ascii) {
            size_t start = i;
            rugp_wtf8_next(utf8, len, &i);
            rugp_sb_put(out, utf8 + start, i - start);
            continue;
        }
        uint32_t c = rugp_wtf8_next(utf8, len, &i);
        switch (c) {
        case '"': rugp_sb_puts(out, "\\\""); break;
        case '\\': rugp_sb_puts(out, "\\\\"); break;
        case '\n': rugp_sb_puts(out, "\\n"); break;
        case '\r': rugp_sb_puts(out, "\\r"); break;
        case '\t': rugp_sb_puts(out, "\\t"); break;
        case '\b': rugp_sb_puts(out, "\\b"); break;
        case '\f': rugp_sb_puts(out, "\\f"); break;
        default:
            if (c < 0x20) {
                rugp_sb_printf(out, "\\u%04x", (unsigned)c);
            } else if (c < 0x7F || (c == 0x7F && !ensure_ascii)) {
                rugp_sb_putc(out, (char)c);
            } else if (c < 0x10000) {
                rugp_sb_printf(out, "\\u%04x", (unsigned)c);
            } else {
                uint32_t v = c - 0x10000;
                rugp_sb_printf(out, "\\u%04x\\u%04x", (unsigned)(0xD800 | (v >> 10)), (unsigned)(0xDC00 | (v & 0x3FF)));
            }
        }
    }
    rugp_sb_putc(out, '"');
}

static void rugp_json_newline(rugp_sb *out, int indent, int level) {
    rugp_sb_putc(out, '\n');
    for (int i = 0; i < indent * level; i++) rugp_sb_putc(out, ' ');
}

static int rugp_json_key_cmp(const char *a, size_t alen, const char *b, size_t blen) {
    size_t n = alen < blen ? alen : blen;
    int c = n ? memcmp(a, b, n) : 0;
    if (c) return c;
    return alen < blen ? -1 : (alen > blen ? 1 : 0);
}

static void rugp_json_dump_level(rugp_sb *out, const rugp_json *value, const rugp_json_dump_opts *opts, int level) {
    switch (value->type) {
    case RUGP_JSON_NULL:
        rugp_sb_puts(out, "null");
        break;
    case RUGP_JSON_BOOL:
        rugp_sb_puts(out, value->u.boolean ? "true" : "false");
        break;
    case RUGP_JSON_INT:
        if (value->u.integer.big) rugp_sb_puts(out, value->u.integer.big);
        else rugp_sb_printf(out, "%lld", (long long)value->u.integer.value);
        break;
    case RUGP_JSON_FLOAT:
        if (isnan(value->u.number)) rugp_sb_puts(out, "NaN");
        else if (isinf(value->u.number)) rugp_sb_puts(out, value->u.number < 0 ? "-Infinity" : "Infinity");
        else rugp_py_float_repr(out, value->u.number);
        break;
    case RUGP_JSON_STRING:
        rugp_json_dump_string(out, value->u.string.data, value->u.string.len, opts->ensure_ascii);
        break;
    case RUGP_JSON_ARRAY:
        if (!value->u.array.len) {
            rugp_sb_puts(out, "[]");
            break;
        }
        rugp_sb_putc(out, '[');
        for (size_t i = 0; i < value->u.array.len; i++) {
            if (opts->indent >= 0) {
                if (i) rugp_sb_putc(out, ',');
                rugp_json_newline(out, opts->indent, level + 1);
            } else if (i) {
                rugp_sb_puts(out, ", ");
            }
            rugp_json_dump_level(out, value->u.array.items[i], opts, level + 1);
        }
        if (opts->indent >= 0) rugp_json_newline(out, opts->indent, level);
        rugp_sb_putc(out, ']');
        break;
    case RUGP_JSON_OBJECT: {
        size_t n = value->u.object.len;
        if (!n) {
            rugp_sb_puts(out, "{}");
            break;
        }
        size_t *order = (size_t *)rugp_xmalloc(n * sizeof(size_t));
        for (size_t i = 0; i < n; i++) order[i] = i;
        if (opts->sort_keys) {
            for (size_t i = 1; i < n; i++) { /* insertion sort: stable, objects are small */
                size_t current = order[i];
                size_t j = i;
                while (j > 0 && rugp_json_key_cmp(value->u.object.keys[order[j - 1]], value->u.object.key_lens[order[j - 1]],
                                                  value->u.object.keys[current], value->u.object.key_lens[current]) > 0) {
                    order[j] = order[j - 1];
                    j--;
                }
                order[j] = current;
            }
        }
        rugp_sb_putc(out, '{');
        for (size_t k = 0; k < n; k++) {
            size_t i = order[k];
            if (opts->indent >= 0) {
                if (k) rugp_sb_putc(out, ',');
                rugp_json_newline(out, opts->indent, level + 1);
            } else if (k) {
                rugp_sb_puts(out, ", ");
            }
            rugp_json_dump_string(out, value->u.object.keys[i], value->u.object.key_lens[i], opts->ensure_ascii);
            rugp_sb_puts(out, ": ");
            rugp_json_dump_level(out, value->u.object.values[i], opts, level + 1);
        }
        if (opts->indent >= 0) rugp_json_newline(out, opts->indent, level);
        rugp_sb_putc(out, '}');
        free(order);
        break;
    }
    }
}

void rugp_json_dump(rugp_sb *out, const rugp_json *value, const rugp_json_dump_opts *opts) {
    rugp_json_dump_level(out, value, opts, 0);
}

/* ---------- Python semantics helpers ---------- */

int rugp_json_is_str(const rugp_json *value, const char *text) {
    size_t n = strlen(text);
    return value && value->type == RUGP_JSON_STRING && value->u.string.len == n && memcmp(value->u.string.data, text, n) == 0;
}

int rugp_json_truthy(const rugp_json *value) {
    if (!value) return 0;
    switch (value->type) {
    case RUGP_JSON_NULL: return 0;
    case RUGP_JSON_BOOL: return value->u.boolean;
    case RUGP_JSON_INT: return value->u.integer.big != NULL || value->u.integer.value != 0;
    case RUGP_JSON_FLOAT: return value->u.number != 0.0;
    case RUGP_JSON_STRING: return value->u.string.len != 0;
    case RUGP_JSON_ARRAY: return value->u.array.len != 0;
    case RUGP_JSON_OBJECT: return value->u.object.len != 0;
    }
    return 0;
}

int rugp_json_eq_int(const rugp_json *value, int64_t n) {
    if (!value) return 0;
    switch (value->type) {
    case RUGP_JSON_BOOL: return (int64_t)value->u.boolean == n;
    case RUGP_JSON_INT: return !value->u.integer.big && value->u.integer.value == n;
    case RUGP_JSON_FLOAT: {
        double f = value->u.number;
        if (!(f == f) || isinf(f) || f != floor(f)) return 0;
        if (f < -9223372036854775808.0 || f >= 9223372036854775808.0) return 0;
        return (int64_t)f == n;
    }
    default: return 0;
    }
}

const char *rugp_py_type_name(const rugp_json *value) {
    if (!value) return "NoneType";
    switch (value->type) {
    case RUGP_JSON_NULL: return "NoneType";
    case RUGP_JSON_BOOL: return "bool";
    case RUGP_JSON_INT: return "int";
    case RUGP_JSON_FLOAT: return "float";
    case RUGP_JSON_STRING: return "str";
    case RUGP_JSON_ARRAY: return "list";
    case RUGP_JSON_OBJECT: return "dict";
    }
    return "object";
}

void rugp_py_repr(rugp_sb *out, const rugp_json *value) {
    if (!value) {
        rugp_sb_puts(out, "None");
        return;
    }
    switch (value->type) {
    case RUGP_JSON_NULL: rugp_sb_puts(out, "None"); break;
    case RUGP_JSON_BOOL: rugp_sb_puts(out, value->u.boolean ? "True" : "False"); break;
    case RUGP_JSON_INT:
        if (value->u.integer.big) rugp_sb_puts(out, value->u.integer.big);
        else rugp_sb_printf(out, "%lld", (long long)value->u.integer.value);
        break;
    case RUGP_JSON_FLOAT: rugp_py_float_repr(out, value->u.number); break;
    case RUGP_JSON_STRING: rugp_py_repr_str(out, value->u.string.data, value->u.string.len); break;
    case RUGP_JSON_ARRAY:
        rugp_sb_putc(out, '[');
        for (size_t i = 0; i < value->u.array.len; i++) {
            if (i) rugp_sb_puts(out, ", ");
            rugp_py_repr(out, value->u.array.items[i]);
        }
        rugp_sb_putc(out, ']');
        break;
    case RUGP_JSON_OBJECT:
        rugp_sb_putc(out, '{');
        for (size_t i = 0; i < value->u.object.len; i++) {
            if (i) rugp_sb_puts(out, ", ");
            rugp_py_repr_str(out, value->u.object.keys[i], value->u.object.key_lens[i]);
            rugp_sb_puts(out, ": ");
            rugp_py_repr(out, value->u.object.values[i]);
        }
        rugp_sb_putc(out, '}');
        break;
    }
}

void rugp_py_str(rugp_sb *out, const rugp_json *value) {
    if (value && value->type == RUGP_JSON_STRING) rugp_sb_put(out, value->u.string.data, value->u.string.len);
    else rugp_py_repr(out, value);
}

int rugp_json_to_pyint(const rugp_json *value, rugp_pyint *out, rugp_err *err) {
    rugp_pyint_free(out);
    switch (value ? value->type : RUGP_JSON_NULL) {
    case RUGP_JSON_BOOL:
        out->small = value->u.boolean;
        return 0;
    case RUGP_JSON_INT:
        if (!value->u.integer.big) {
            out->small = value->u.integer.value;
            return 0;
        }
        if (rugp_pyint_parse(value->u.integer.big, strlen(value->u.integer.big), 10, out) == 0) return 0;
        return rugp_fail(err, RUGP_E_VALUE, "invalid integer digits");
    case RUGP_JSON_FLOAT:
        return rugp_pyint_from_double(value->u.number, out, err);
    case RUGP_JSON_STRING:
        if (rugp_pyint_parse(value->u.string.data, value->u.string.len, 10, out) == 0) return 0;
        {
            rugp_sb repr;
            rugp_sb_init(&repr);
            rugp_py_repr_str(&repr, value->u.string.data, value->u.string.len);
            int result = rugp_fail(err, RUGP_E_VALUE, "invalid literal for int() with base 10: %s", repr.data);
            rugp_sb_free(&repr);
            return result;
        }
    default:
        return rugp_fail(err, RUGP_E_TYPE,
                         "int() argument must be a string, a bytes-like object or a real number, not '%s'",
                         rugp_py_type_name(value));
    }
}

rugp_json *rugp_json_new_pyint(const rugp_pyint *value) {
    rugp_json *result = rugp_json_new_int(value->mag ? (value->neg ? INT64_MIN : INT64_MAX) : value->small);
    if (value->mag) result->u.integer.big = rugp_pyint_to_cstr(value);
    return result;
}
