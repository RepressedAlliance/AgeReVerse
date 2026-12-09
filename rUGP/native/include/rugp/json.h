/* JSON value model with Python json-module semantics.
 *
 * Value model (rugp_json):
 *   NULL, BOOL (u.boolean), INT (u.integer: int64 value; big != NULL holds the
 *   exact decimal digits when the value does not fit int64), FLOAT (u.number),
 *   STRING (u.string: UTF-8 bytes, WTF-8 for lone surrogates, may contain NUL),
 *   ARRAY (u.array.items[len]), OBJECT (u.object keys/values in insertion order;
 *   a duplicate key replaces the value but keeps the first position, as a dict).
 *
 * Parsing: rugp_json_parse(text, len, &value, err) decodes text that is already
 * str-like UTF-8 (read via rugp_read_text_py). Errors reproduce Python's
 * JSONDecodeError text ("Expecting value: line 1 column 1 (char 0)"), with
 * character positions counted in code points; also NaN/Infinity literals, the
 * leading U+FEFF rejection, the 4300-digit int limit (a ValueError) and the
 * RecursionError CPython 3.12 raises for the 2998th nested array/object.
 *
 * Dumping: rugp_json_dump(out, value, &opts) reproduces json.dumps with
 *   opts.ensure_ascii (0/1), opts.sort_keys (code-point order), opts.indent
 *   (-1 = None: separators ", " and ": "; n >= 0: newline + n spaces per level,
 *   separators "," and ": "). Floats use Python float repr; NaN/Infinity as Python.
 *
 * Builders: rugp_json_new_* create values; rugp_json_obj_set takes ownership and
 * replaces an existing key in place; rugp_json_arr_push appends. rugp_json_free
 * releases a tree. rugp_json_get(obj, key) is dict.get (NULL when absent or when
 * obj is not an object).
 *
 * Python helpers: rugp_py_repr (repr of a loaded value), rugp_py_str (str()),
 * rugp_json_truthy (bool()), rugp_json_eq_int (value == n), rugp_py_type_name
 * ("dict", "list", "str", "int", "float", "bool", "NoneType"),
 * rugp_py_float_repr. rugp_json_to_pyint is Python int(value) (TypeError,
 * ValueError or OverflowError like int()); rugp_json_new_pyint builds an INT.
 */
#ifndef RUGP_JSON_H
#define RUGP_JSON_H

#include "base.h"
#include "error.h"
#include "pyint.h"

typedef enum rugp_json_type {
    RUGP_JSON_NULL,
    RUGP_JSON_BOOL,
    RUGP_JSON_INT,
    RUGP_JSON_FLOAT,
    RUGP_JSON_STRING,
    RUGP_JSON_ARRAY,
    RUGP_JSON_OBJECT
} rugp_json_type;

typedef struct rugp_json rugp_json;

struct rugp_json {
    rugp_json_type type;
    union {
        int boolean;
        struct {
            int64_t value;
            char *big;
        } integer;
        double number;
        struct {
            char *data;
            size_t len;
        } string;
        struct {
            rugp_json **items;
            size_t len;
            size_t cap;
        } array;
        struct {
            char **keys;
            size_t *key_lens;
            rugp_json **values;
            size_t len;
            size_t cap;
        } object;
    } u;
};

typedef struct rugp_json_dump_opts {
    int ensure_ascii;
    int sort_keys;
    int indent;
} rugp_json_dump_opts;

int rugp_json_parse(const char *text, size_t len, rugp_json **out, rugp_err *err);
void rugp_json_dump(rugp_sb *out, const rugp_json *value, const rugp_json_dump_opts *opts);
void rugp_json_dump_string(rugp_sb *out, const char *utf8, size_t len, int ensure_ascii);
void rugp_json_free(rugp_json *value);

rugp_json *rugp_json_new_null(void);
rugp_json *rugp_json_new_bool(int value);
rugp_json *rugp_json_new_int(int64_t value);
rugp_json *rugp_json_new_float(double value);
rugp_json *rugp_json_new_str(const char *utf8);
rugp_json *rugp_json_new_strn(const char *utf8, size_t len);
rugp_json *rugp_json_new_array(void);
rugp_json *rugp_json_new_object(void);
void rugp_json_arr_push(rugp_json *array, rugp_json *item);
void rugp_json_obj_set(rugp_json *object, const char *key, rugp_json *value);
void rugp_json_obj_setn(rugp_json *object, const char *key, size_t key_len, rugp_json *value);
rugp_json *rugp_json_get(const rugp_json *object, const char *key);

int rugp_json_is_str(const rugp_json *value, const char *text);
int rugp_json_truthy(const rugp_json *value);
int rugp_json_eq_int(const rugp_json *value, int64_t n);
const char *rugp_py_type_name(const rugp_json *value);
void rugp_py_repr(rugp_sb *out, const rugp_json *value);
void rugp_py_str(rugp_sb *out, const rugp_json *value);
void rugp_py_float_repr(rugp_sb *out, double value);
int rugp_json_to_pyint(const rugp_json *value, rugp_pyint *out, rugp_err *err);
rugp_json *rugp_json_new_pyint(const rugp_pyint *value);

#endif
