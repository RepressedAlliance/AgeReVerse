/* Python int values and int() conversions.
 *
 * rugp_pyint holds any Python int exactly: `small` when the value fits int64
 * (mag == NULL), otherwise sign `neg` plus a little-endian base-2^32 magnitude
 * mag[n]. Values are always normalized (small whenever they fit), so two equal
 * ints have equal representations. Initialize with RUGP_PYINT_INIT and release
 * with rugp_pyint_free.
 *
 * rugp_pyint_parse(text, len, base, &out) accepts exactly the strings that
 * Python's int(text, base) accepts for base 0, 2, 8, 10 or 16: Unicode
 * whitespace around the number, Unicode decimal digits, an optional sign,
 * 0x/0o/0b prefixes, single underscores between digits, the base-0 rule against
 * leading zeros and the 4300-digit limit for decimal strings. It returns 0, or
 * -1 for any ValueError (the callers never show int()'s own message).
 * rugp_pyint_from_double is int(float): ValueError for NaN, OverflowError for
 * infinities ("cannot convert float NaN/infinity to integer").
 * rugp_pyint_cmp / rugp_pyint_cmp_i64 return -1, 0 or 1. rugp_pyint_format
 * appends str(v) (hex_upper = 0) or format(v, "X") (hex_upper = 1).
 * rugp_pyint_add(a, b, &out) is a + b (out may alias a or b).
 * rugp_pyint_low_u32(v) is v & 0xFFFFFFFF (two's complement, as Python's &).
 * rugp_pyint_cmp_double(v, d) compares int with float exactly as Python does:
 * -1, 0 or 1, or 2 when d is NaN (every ordering and == are then False).
 */
#ifndef RUGP_PYINT_H
#define RUGP_PYINT_H

#include "base.h"
#include "error.h"

typedef struct rugp_pyint {
    int64_t small;
    int neg;
    uint32_t *mag;
    size_t n;
} rugp_pyint;

#define RUGP_PYINT_INIT {0, 0, NULL, 0}

void rugp_pyint_free(rugp_pyint *v);
void rugp_pyint_set_i64(rugp_pyint *v, int64_t value);
void rugp_pyint_copy(rugp_pyint *dst, const rugp_pyint *src);
int rugp_pyint_parse(const char *text, size_t len, int base, rugp_pyint *out);
int rugp_pyint_from_double(double value, rugp_pyint *out, rugp_err *err);
int rugp_pyint_cmp(const rugp_pyint *a, const rugp_pyint *b);
int rugp_pyint_cmp_i64(const rugp_pyint *a, int64_t b);
void rugp_pyint_format(rugp_sb *out, const rugp_pyint *v, int hex_upper);
char *rugp_pyint_to_cstr(const rugp_pyint *v);
void rugp_pyint_add(const rugp_pyint *a, const rugp_pyint *b, rugp_pyint *out);
uint32_t rugp_pyint_low_u32(const rugp_pyint *v);
int rugp_pyint_cmp_double(const rugp_pyint *v, double d);

#endif
