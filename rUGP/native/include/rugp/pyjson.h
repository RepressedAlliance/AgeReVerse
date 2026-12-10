/* Python operators on values loaded with rugp_json_parse, for tools whose
 * Python originals index, compare and add raw json.loads() values.
 *
 * Every helper reproduces the Python expression named next to it, including
 * the exception type and text when the value has the wrong type:
 *
 *   rugp_pj_sub(v, key, &out, err)     v[key] with a str key: KeyError repr(key)
 *                                      for a dict, TypeError for other types.
 *   rugp_pj_get(v, key, &out, err)     v.get(key): out = NULL when absent;
 *                                      AttributeError when v is not a dict.
 *   rugp_pj_eq(a, b)                   a == b (bool, int and float compare as
 *                                      numbers; list/dict compare by value).
 *   rugp_pj_same(a, b)                 the test behind `a in set/list/tuple`:
 *                                      == with json's shared NaN equal to itself.
 *   rugp_pj_eq_str(v, s)               v == "s".
 *   rugp_pj_hashable(v, err)           TypeError "unhashable type: 'list'".
 *   rugp_pj_iter(v, &it, err)          the items of `for x in v`: list items,
 *                                      dict keys and str characters (as new str
 *                                      values owned by it); TypeError otherwise.
 *                                      Release with rugp_pj_iter_free.
 *   rugp_pj_num(v, &num)               bool/int/float as a rugp_pynum (0), or -1.
 *   rugp_pj_add(a, b, &out, err)       a + b for numbers, str + str and
 *                                      list + list (a new value), TypeError text
 *                                      otherwise.
 *   rugp_pj_cmp_le_lt(a, b, strict, &result, err)
 *                                      a <= b (strict = 0) or a < b (strict = 1)
 *                                      for numbers and strings; TypeError
 *                                      "'<=' not supported between instances of
 *                                      'int' and 'str'" otherwise.
 *   rugp_pj_upper(v, &out, err)        v.upper(); AttributeError for non-str.
 *   rugp_pj_int_base0(v, &out, err)    int(v, 0); TypeError for non-str,
 *                                      ValueError "invalid literal ...".
 *   rugp_pj_is_none(v)                 v is None (an absent value is also None).
 *
 * rugp_pynum is a Python number: an exact int (rugp_pyint) or a float.
 * rugp_pynum_cmp returns -1/0/1, or 2 when unordered (NaN); rugp_pynum_add is
 * int + int exactly and float arithmetic otherwise.
 */
#ifndef RUGP_PYJSON_H
#define RUGP_PYJSON_H

#include "base.h"
#include "error.h"
#include "json.h"
#include "pyint.h"

typedef struct rugp_pynum {
    int is_float;
    rugp_pyint i;
    double f;
} rugp_pynum;

#define RUGP_PYNUM_INIT {0, RUGP_PYINT_INIT, 0.0}

typedef struct rugp_pj_iter {
    rugp_json **items;
    size_t len;
    rugp_json *owned; /* array holding created items, or NULL */
} rugp_pj_iter;

int rugp_pj_sub(const rugp_json *v, const char *key, rugp_json **out, rugp_err *err);
int rugp_pj_get(const rugp_json *v, const char *key, rugp_json **out, rugp_err *err);
int rugp_pj_eq(const rugp_json *a, const rugp_json *b);
int rugp_pj_same(const rugp_json *a, const rugp_json *b);
int rugp_pj_eq_str(const rugp_json *v, const char *text);
int rugp_pj_hashable(const rugp_json *v, rugp_err *err);
int rugp_pj_iter_of(const rugp_json *v, rugp_pj_iter *it, rugp_err *err);
void rugp_pj_iter_free(rugp_pj_iter *it);
int rugp_pj_num(const rugp_json *v, rugp_pynum *out);
int rugp_pj_add(const rugp_json *a, const rugp_json *b, rugp_json **out, rugp_err *err);
int rugp_pj_cmp_le_lt(const rugp_json *a, const rugp_json *b, int strict, int *result, rugp_err *err);
int rugp_pj_upper(const rugp_json *v, rugp_sb *out, rugp_err *err);
int rugp_pj_int_base0(const rugp_json *v, rugp_pyint *out, rugp_err *err);
int rugp_pj_is_none(const rugp_json *v);
rugp_json *rugp_pj_copy(const rugp_json *v);

void rugp_pynum_free(rugp_pynum *n);
void rugp_pynum_set_i64(rugp_pynum *n, int64_t value);
int rugp_pynum_cmp(const rugp_pynum *a, const rugp_pynum *b);
void rugp_pynum_add(const rugp_pynum *a, const rugp_pynum *b, rugp_pynum *out);
rugp_json *rugp_pynum_to_json(const rugp_pynum *n);

#endif
