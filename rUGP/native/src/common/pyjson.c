#include "../../include/rugp/pyjson.h"
#include "../../include/rugp/utf.h"

#include <math.h>

/* ---------- numbers ---------- */

void rugp_pynum_free(rugp_pynum *n) {
    rugp_pyint_free(&n->i);
    n->is_float = 0;
    n->f = 0.0;
}

void rugp_pynum_set_i64(rugp_pynum *n, int64_t value) {
    rugp_pynum_free(n);
    rugp_pyint_set_i64(&n->i, value);
}

int rugp_pj_num(const rugp_json *v, rugp_pynum *out) {
    rugp_pynum_free(out);
    if (!v) return -1;
    switch (v->type) {
    case RUGP_JSON_BOOL:
        rugp_pyint_set_i64(&out->i, v->u.boolean ? 1 : 0);
        return 0;
    case RUGP_JSON_INT:
        if (v->u.integer.big) {
            if (rugp_pyint_parse(v->u.integer.big, strlen(v->u.integer.big), 10, &out->i) < 0) return -1;
        } else {
            rugp_pyint_set_i64(&out->i, v->u.integer.value);
        }
        return 0;
    case RUGP_JSON_FLOAT:
        out->is_float = 1;
        out->f = v->u.number;
        return 0;
    default:
        return -1;
    }
}

/* int -> float as Python's float(int); values beyond double range become inf
 * (Python would raise OverflowError there; no tool input reaches that). */
static double rugp_pynum_as_double(const rugp_pynum *n) {
    if (n->is_float) return n->f;
    if (!n->i.mag) return (double)n->i.small;
    double value = 0.0;
    for (size_t k = n->i.n; k-- > 0;) value = value * 4294967296.0 + (double)n->i.mag[k];
    return n->i.neg ? -value : value;
}

int rugp_pynum_cmp(const rugp_pynum *a, const rugp_pynum *b) {
    if (!a->is_float && !b->is_float) return rugp_pyint_cmp(&a->i, &b->i);
    if (a->is_float && b->is_float) {
        if (isnan(a->f) || isnan(b->f)) return 2;
        return a->f < b->f ? -1 : (a->f > b->f ? 1 : 0);
    }
    if (!a->is_float) return rugp_pyint_cmp_double(&a->i, b->f);
    int c = rugp_pyint_cmp_double(&b->i, a->f);
    return c == 2 ? 2 : -c;
}

void rugp_pynum_add(const rugp_pynum *a, const rugp_pynum *b, rugp_pynum *out) {
    if (!a->is_float && !b->is_float) {
        rugp_pyint sum = RUGP_PYINT_INIT;
        rugp_pyint_add(&a->i, &b->i, &sum);
        rugp_pynum_free(out);
        out->i = sum;
        return;
    }
    double value = rugp_pynum_as_double(a) + rugp_pynum_as_double(b);
    rugp_pynum_free(out);
    out->is_float = 1;
    out->f = value;
}

rugp_json *rugp_pynum_to_json(const rugp_pynum *n) {
    if (n->is_float) return rugp_json_new_float(n->f);
    return rugp_json_new_pyint(&n->i);
}

/* ---------- equality and hashing ---------- */

int rugp_pj_is_none(const rugp_json *v) {
    return !v || v->type == RUGP_JSON_NULL;
}

static int rugp_pj_is_num(const rugp_json *v) {
    return v && (v->type == RUGP_JSON_BOOL || v->type == RUGP_JSON_INT || v->type == RUGP_JSON_FLOAT);
}

/* json.loads returns one shared NaN object, so `x in container` and
 * comparisons inside lists and dicts (identity first) treat NaN as equal to
 * itself; a top-level `==` does not. */
static int rugp_pj_eq_impl(const rugp_json *a, const rugp_json *b, int nan_same) {
    if (rugp_pj_is_none(a) || rugp_pj_is_none(b)) return rugp_pj_is_none(a) && rugp_pj_is_none(b);
    if (nan_same && a->type == RUGP_JSON_FLOAT && b->type == RUGP_JSON_FLOAT && isnan(a->u.number) && isnan(b->u.number))
        return 1;
    if (rugp_pj_is_num(a) || rugp_pj_is_num(b)) {
        if (!(rugp_pj_is_num(a) && rugp_pj_is_num(b))) return 0;
        rugp_pynum x = RUGP_PYNUM_INIT, y = RUGP_PYNUM_INIT;
        rugp_pj_num(a, &x);
        rugp_pj_num(b, &y);
        int equal = rugp_pynum_cmp(&x, &y) == 0;
        rugp_pynum_free(&x);
        rugp_pynum_free(&y);
        return equal;
    }
    if (a->type != b->type) return 0;
    switch (a->type) {
    case RUGP_JSON_STRING:
        return a->u.string.len == b->u.string.len &&
               (a->u.string.len == 0 || memcmp(a->u.string.data, b->u.string.data, a->u.string.len) == 0);
    case RUGP_JSON_ARRAY:
        if (a->u.array.len != b->u.array.len) return 0;
        for (size_t i = 0; i < a->u.array.len; i++)
            if (!rugp_pj_eq_impl(a->u.array.items[i], b->u.array.items[i], 1)) return 0;
        return 1;
    case RUGP_JSON_OBJECT:
        if (a->u.object.len != b->u.object.len) return 0;
        for (size_t i = 0; i < a->u.object.len; i++) {
            size_t j = 0;
            while (j < b->u.object.len && !(b->u.object.key_lens[j] == a->u.object.key_lens[i] &&
                                            memcmp(b->u.object.keys[j], a->u.object.keys[i], a->u.object.key_lens[i]) == 0))
                j++;
            if (j == b->u.object.len || !rugp_pj_eq_impl(a->u.object.values[i], b->u.object.values[j], 1)) return 0;
        }
        return 1;
    default:
        return 0;
    }
}

int rugp_pj_eq(const rugp_json *a, const rugp_json *b) {
    return rugp_pj_eq_impl(a, b, 0);
}

int rugp_pj_same(const rugp_json *a, const rugp_json *b) {
    return rugp_pj_eq_impl(a, b, 1);
}

int rugp_pj_eq_str(const rugp_json *v, const char *text) {
    return rugp_json_is_str(v, text);
}

int rugp_pj_hashable(const rugp_json *v, rugp_err *err) {
    if (v && (v->type == RUGP_JSON_ARRAY || v->type == RUGP_JSON_OBJECT))
        return rugp_fail(err, RUGP_E_TYPE, "unhashable type: '%s'", rugp_py_type_name(v));
    return 0;
}

/* ---------- subscription ---------- */

static int rugp_pj_key_error(rugp_err *err, const char *key) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_py_repr_str(&sb, key, strlen(key));
    return rugp_fail_owned(err, RUGP_E_KEY, rugp_sb_take(&sb));
}

int rugp_pj_sub(const rugp_json *v, const char *key, rugp_json **out, rugp_err *err) {
    *out = NULL;
    switch (v ? v->type : RUGP_JSON_NULL) {
    case RUGP_JSON_OBJECT:
        *out = rugp_json_get(v, key);
        if (*out) return 0;
        return rugp_pj_key_error(err, key);
    case RUGP_JSON_ARRAY:
        return rugp_fail(err, RUGP_E_TYPE, "list indices must be integers or slices, not str");
    case RUGP_JSON_STRING:
        return rugp_fail(err, RUGP_E_TYPE, "string indices must be integers, not 'str'");
    default:
        return rugp_fail(err, RUGP_E_TYPE, "'%s' object is not subscriptable", rugp_py_type_name(v));
    }
}

int rugp_pj_get(const rugp_json *v, const char *key, rugp_json **out, rugp_err *err) {
    *out = NULL;
    if (!v || v->type != RUGP_JSON_OBJECT)
        return rugp_fail(err, RUGP_E_ATTRIBUTE, "'%s' object has no attribute 'get'", rugp_py_type_name(v));
    *out = rugp_json_get(v, key);
    return 0;
}

/* ---------- iteration ---------- */

int rugp_pj_iter_of(const rugp_json *v, rugp_pj_iter *it, rugp_err *err) {
    memset(it, 0, sizeof *it);
    switch (v ? v->type : RUGP_JSON_NULL) {
    case RUGP_JSON_ARRAY:
        it->items = v->u.array.items;
        it->len = v->u.array.len;
        return 0;
    case RUGP_JSON_OBJECT:
        it->owned = rugp_json_new_array();
        for (size_t i = 0; i < v->u.object.len; i++)
            rugp_json_arr_push(it->owned, rugp_json_new_strn(v->u.object.keys[i], v->u.object.key_lens[i]));
        break;
    case RUGP_JSON_STRING: {
        it->owned = rugp_json_new_array();
        size_t i = 0, len = v->u.string.len;
        while (i < len) {
            size_t start = i;
            rugp_wtf8_next(v->u.string.data, len, &i);
            rugp_json_arr_push(it->owned, rugp_json_new_strn(v->u.string.data + start, i - start));
        }
        break;
    }
    default:
        return rugp_fail(err, RUGP_E_TYPE, "'%s' object is not iterable", rugp_py_type_name(v));
    }
    it->items = it->owned->u.array.items;
    it->len = it->owned->u.array.len;
    return 0;
}

void rugp_pj_iter_free(rugp_pj_iter *it) {
    if (it->owned) rugp_json_free(it->owned);
    memset(it, 0, sizeof *it);
}

/* ---------- arithmetic and ordering ---------- */

rugp_json *rugp_pj_copy(const rugp_json *v) {
    if (!v) return rugp_json_new_null();
    switch (v->type) {
    case RUGP_JSON_NULL: return rugp_json_new_null();
    case RUGP_JSON_BOOL: return rugp_json_new_bool(v->u.boolean);
    case RUGP_JSON_INT: {
        rugp_json *copy = rugp_json_new_int(v->u.integer.value);
        if (v->u.integer.big) copy->u.integer.big = rugp_xstrdup(v->u.integer.big);
        return copy;
    }
    case RUGP_JSON_FLOAT: return rugp_json_new_float(v->u.number);
    case RUGP_JSON_STRING: return rugp_json_new_strn(v->u.string.data, v->u.string.len);
    case RUGP_JSON_ARRAY: {
        rugp_json *copy = rugp_json_new_array();
        for (size_t i = 0; i < v->u.array.len; i++) rugp_json_arr_push(copy, rugp_pj_copy(v->u.array.items[i]));
        return copy;
    }
    case RUGP_JSON_OBJECT: {
        rugp_json *copy = rugp_json_new_object();
        for (size_t i = 0; i < v->u.object.len; i++)
            rugp_json_obj_setn(copy, v->u.object.keys[i], v->u.object.key_lens[i], rugp_pj_copy(v->u.object.values[i]));
        return copy;
    }
    }
    return rugp_json_new_null();
}

int rugp_pj_add(const rugp_json *a, const rugp_json *b, rugp_json **out, rugp_err *err) {
    *out = NULL;
    if (rugp_pj_is_num(a) && rugp_pj_is_num(b)) {
        rugp_pynum x = RUGP_PYNUM_INIT, y = RUGP_PYNUM_INIT, sum = RUGP_PYNUM_INIT;
        rugp_pj_num(a, &x);
        rugp_pj_num(b, &y);
        rugp_pynum_add(&x, &y, &sum);
        *out = rugp_pynum_to_json(&sum);
        rugp_pynum_free(&x);
        rugp_pynum_free(&y);
        rugp_pynum_free(&sum);
        return 0;
    }
    rugp_json_type at = a ? a->type : RUGP_JSON_NULL, bt = b ? b->type : RUGP_JSON_NULL;
    if (at == RUGP_JSON_STRING) {
        if (bt != RUGP_JSON_STRING)
            return rugp_fail(err, RUGP_E_TYPE, "can only concatenate str (not \"%s\") to str", rugp_py_type_name(b));
        rugp_sb sb;
        rugp_sb_init(&sb);
        rugp_sb_put(&sb, a->u.string.data, a->u.string.len);
        rugp_sb_put(&sb, b->u.string.data, b->u.string.len);
        *out = rugp_json_new_strn(sb.data ? sb.data : "", sb.len);
        rugp_sb_free(&sb);
        return 0;
    }
    if (at == RUGP_JSON_ARRAY) {
        if (bt != RUGP_JSON_ARRAY)
            return rugp_fail(err, RUGP_E_TYPE, "can only concatenate list (not \"%s\") to list", rugp_py_type_name(b));
        rugp_json *joined = rugp_json_new_array();
        for (size_t i = 0; i < a->u.array.len; i++) rugp_json_arr_push(joined, rugp_pj_copy(a->u.array.items[i]));
        for (size_t i = 0; i < b->u.array.len; i++) rugp_json_arr_push(joined, rugp_pj_copy(b->u.array.items[i]));
        *out = joined;
        return 0;
    }
    return rugp_fail(err, RUGP_E_TYPE, "unsupported operand type(s) for +: '%s' and '%s'", rugp_py_type_name(a),
                     rugp_py_type_name(b));
}

static int rugp_pj_str_cmp(const rugp_json *a, const rugp_json *b) {
    /* WTF-8 byte order is code-point order. */
    size_t n = a->u.string.len < b->u.string.len ? a->u.string.len : b->u.string.len;
    int c = n ? memcmp(a->u.string.data, b->u.string.data, n) : 0;
    if (c) return c < 0 ? -1 : 1;
    return a->u.string.len < b->u.string.len ? -1 : (a->u.string.len > b->u.string.len ? 1 : 0);
}

int rugp_pj_cmp_le_lt(const rugp_json *a, const rugp_json *b, int strict, int *result, rugp_err *err) {
    *result = 0;
    if (rugp_pj_is_num(a) && rugp_pj_is_num(b)) {
        rugp_pynum x = RUGP_PYNUM_INIT, y = RUGP_PYNUM_INIT;
        rugp_pj_num(a, &x);
        rugp_pj_num(b, &y);
        int c = rugp_pynum_cmp(&x, &y);
        rugp_pynum_free(&x);
        rugp_pynum_free(&y);
        *result = c != 2 && (strict ? c < 0 : c <= 0);
        return 0;
    }
    if (a && b && a->type == RUGP_JSON_STRING && b->type == RUGP_JSON_STRING) {
        int c = rugp_pj_str_cmp(a, b);
        *result = strict ? c < 0 : c <= 0;
        return 0;
    }
    if (a && b && a->type == RUGP_JSON_ARRAY && b->type == RUGP_JSON_ARRAY) {
        /* Lexicographic list ordering; not reached by the tools' inputs except
         * through mistyped values, where Python compares the first unequal items. */
        size_t n = a->u.array.len < b->u.array.len ? a->u.array.len : b->u.array.len;
        for (size_t i = 0; i < n; i++) {
            if (rugp_pj_eq(a->u.array.items[i], b->u.array.items[i])) continue;
            return rugp_pj_cmp_le_lt(a->u.array.items[i], b->u.array.items[i], 1, result, err);
        }
        *result = strict ? a->u.array.len < b->u.array.len : a->u.array.len <= b->u.array.len;
        return 0;
    }
    return rugp_fail(err, RUGP_E_TYPE, "'%s' not supported between instances of '%s' and '%s'", strict ? "<" : "<=",
                     rugp_py_type_name(a), rugp_py_type_name(b));
}

/* ---------- str methods ---------- */

int rugp_pj_upper(const rugp_json *v, rugp_sb *out, rugp_err *err) {
    if (!v || v->type != RUGP_JSON_STRING)
        return rugp_fail(err, RUGP_E_ATTRIBUTE, "'%s' object has no attribute 'upper'", rugp_py_type_name(v));
    rugp_py_upper_utf8(out, v->u.string.data, v->u.string.len);
    return 0;
}

int rugp_pj_int_base0(const rugp_json *v, rugp_pyint *out, rugp_err *err) {
    if (!v || v->type != RUGP_JSON_STRING)
        return rugp_fail(err, RUGP_E_TYPE, "int() can't convert non-string with explicit base");
    if (rugp_pyint_parse(v->u.string.data, v->u.string.len, 0, out) == 0) return 0;
    rugp_sb repr;
    rugp_sb_init(&repr);
    rugp_py_repr_str(&repr, v->u.string.data, v->u.string.len);
    int result = rugp_fail(err, RUGP_E_VALUE, "invalid literal for int() with base 0: %s", repr.data);
    rugp_sb_free(&repr);
    return result;
}
