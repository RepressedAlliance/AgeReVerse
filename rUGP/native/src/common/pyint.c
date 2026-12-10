#include "../../include/rugp/pyint.h"
#include "../../include/rugp/utf.h"

#include <math.h>

void rugp_pyint_free(rugp_pyint *v) {
    free(v->mag);
    v->mag = NULL;
    v->n = 0;
    v->neg = 0;
    v->small = 0;
}

void rugp_pyint_set_i64(rugp_pyint *v, int64_t value) {
    rugp_pyint_free(v);
    v->small = value;
}

void rugp_pyint_copy(rugp_pyint *dst, const rugp_pyint *src) {
    rugp_pyint_free(dst);
    *dst = *src;
    if (src->mag) dst->mag = (uint32_t *)rugp_xmemdup(src->mag, src->n * sizeof(uint32_t));
}

/* Store sign + magnitude limbs (taking ownership), normalizing to small. */
static void rugp_pyint_set_mag(rugp_pyint *v, int neg, uint32_t *mag, size_t n) {
    while (n && mag[n - 1] == 0) n--;
    rugp_pyint_free(v);
    uint64_t low = 0;
    if (n <= 2) {
        if (n >= 1) low = mag[0];
        if (n == 2) low |= (uint64_t)mag[1] << 32;
        if (!neg && low <= (uint64_t)INT64_MAX) {
            v->small = (int64_t)low;
            free(mag);
            return;
        }
        if (neg && low <= (uint64_t)INT64_MAX + 1) {
            v->small = low == (uint64_t)INT64_MAX + 1 ? INT64_MIN : -(int64_t)low;
            free(mag);
            return;
        }
    }
    v->neg = neg;
    v->mag = mag;
    v->n = n;
}

static int rugp_pyint_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return 99;
}

static int rugp_pyint_isspace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

int rugp_pyint_parse(const char *text, size_t len, int base, rugp_pyint *out) {
    /* PyLong_FromUnicodeObject: _PyUnicode_TransformDecimalAndSpaceToASCII,
     * then PyLong_FromString, which must consume the whole buffer. */
    rugp_sb ascii;
    rugp_sb_init(&ascii);
    size_t i = 0;
    while (i < len) {
        uint32_t c = rugp_wtf8_next(text, len, &i);
        if (c == 0) {
            rugp_sb_free(&ascii);
            return -1;
        }
        if (c < 127) {
            rugp_sb_putc(&ascii, (char)c);
        } else if (rugp_uc_isspace(c)) {
            rugp_sb_putc(&ascii, ' ');
        } else {
            int d = rugp_uc_decimal(c);
            if (d < 0) {
                rugp_sb_free(&ascii);
                return -1;
            }
            rugp_sb_putc(&ascii, (char)('0' + d));
        }
    }
    rugp_sb_putc(&ascii, '\0');
    const char *s = ascii.data;
    int neg = 0, error_if_nonzero = 0;
    while (*s && rugp_pyint_isspace(*s)) s++;
    if (*s == '+') {
        s++;
    } else if (*s == '-') {
        s++;
        neg = 1;
    }
    if (base == 0) {
        if (s[0] != '0') base = 10;
        else if (s[1] == 'x' || s[1] == 'X') base = 16;
        else if (s[1] == 'o' || s[1] == 'O') base = 8;
        else if (s[1] == 'b' || s[1] == 'B') base = 2;
        else {
            error_if_nonzero = 1;
            base = 10;
        }
    }
    if (s[0] == '0' && ((base == 16 && (s[1] == 'x' || s[1] == 'X')) || (base == 8 && (s[1] == 'o' || s[1] == 'O')) ||
                        (base == 2 && (s[1] == 'b' || s[1] == 'B')))) {
        s += 2;
        if (*s == '_') s++;
    }
    /* long_from_string_base: validate, count digits. */
    const char *start = s;
    int ok = *start != '_';
    size_t digits = 0;
    char prev = 0;
    while (ok && (rugp_pyint_digit(*s) < base || *s == '_')) {
        if (*s == '_') {
            if (prev == '_') ok = 0;
        } else {
            digits++;
        }
        prev = *s;
        s++;
    }
    const char *end = s;
    if (ok && prev == '_') ok = 0;
    if (ok && start == end) ok = 0;
    if (ok) {
        while (*s && rugp_pyint_isspace(*s)) s++;
        if (*s != '\0') ok = 0;
    }
    if (ok && (base & (base - 1)) != 0 && digits > 4300) ok = 0;
    if (!ok) {
        rugp_sb_free(&ascii);
        return -1;
    }
    size_t cap = digits / 8 + 2, n = 0; /* at most 4 bits per digit (base <= 16) */
    uint32_t *mag = (uint32_t *)rugp_xcalloc(cap, sizeof(uint32_t));
    for (const char *p = start; p < end; p++) {
        if (*p == '_') continue;
        uint64_t carry = (uint64_t)rugp_pyint_digit(*p);
        for (size_t k = 0; k < n; k++) {
            uint64_t t = (uint64_t)mag[k] * (uint64_t)base + carry;
            mag[k] = (uint32_t)t;
            carry = t >> 32;
        }
        if (carry) mag[n++] = (uint32_t)carry;
    }
    rugp_sb_free(&ascii);
    rugp_pyint_set_mag(out, neg, mag, n);
    if (error_if_nonzero && !(out->mag == NULL && out->small == 0)) {
        rugp_pyint_free(out);
        return -1;
    }
    return 0;
}

int rugp_pyint_from_double(double value, rugp_pyint *out, rugp_err *err) {
    if (isnan(value)) return rugp_fail(err, RUGP_E_VALUE, "cannot convert float NaN to integer");
    if (isinf(value)) return rugp_fail(err, RUGP_E_OVERFLOW, "cannot convert float infinity to integer");
    double t = trunc(value);
    if (t > -9223372036854775808.0 && t < 9223372036854775808.0) {
        rugp_pyint_set_i64(out, (int64_t)t);
        return 0;
    }
    int exponent;
    double m = frexp(fabs(t), &exponent); /* fabs(t) = m * 2^exponent, exponent > 63 */
    uint64_t mantissa = (uint64_t)ldexp(m, 53);
    int shift = exponent - 53;
    size_t n = (size_t)(shift / 32) + 3;
    uint32_t *mag = (uint32_t *)rugp_xcalloc(n, sizeof(uint32_t));
    size_t word = (size_t)(shift / 32);
    int bits = shift % 32;
    uint64_t lo = mantissa << bits;
    uint64_t hi = bits ? mantissa >> (64 - bits) : 0;
    mag[word] = (uint32_t)lo;
    mag[word + 1] = (uint32_t)(lo >> 32);
    mag[word + 2] = (uint32_t)hi;
    rugp_pyint_set_mag(out, t < 0, mag, n);
    return 0;
}

int rugp_pyint_cmp(const rugp_pyint *a, const rugp_pyint *b) {
    if (!a->mag && !b->mag) return a->small < b->small ? -1 : (a->small > b->small ? 1 : 0);
    int sa = a->mag ? (a->neg ? -1 : 1) : 0, sb = b->mag ? (b->neg ? -1 : 1) : 0;
    if (!a->mag) return -sb; /* |b| beyond int64: b is below/above every small */
    if (!b->mag) return sa;
    if (sa != sb) return sa < sb ? -1 : 1;
    int mag_cmp = 0;
    if (a->n != b->n) {
        mag_cmp = a->n < b->n ? -1 : 1;
    } else {
        for (size_t k = a->n; k-- > 0;) {
            if (a->mag[k] != b->mag[k]) {
                mag_cmp = a->mag[k] < b->mag[k] ? -1 : 1;
                break;
            }
        }
    }
    return sa < 0 ? -mag_cmp : mag_cmp;
}

int rugp_pyint_cmp_i64(const rugp_pyint *a, int64_t b) {
    rugp_pyint t = RUGP_PYINT_INIT;
    t.small = b;
    return rugp_pyint_cmp(a, &t);
}

void rugp_pyint_format(rugp_sb *out, const rugp_pyint *v, int hex_upper) {
    if (!v->mag) {
        if (hex_upper) {
            uint64_t m = v->small < 0 ? 0 - (uint64_t)v->small : (uint64_t)v->small;
            rugp_sb_printf(out, "%s%llX", v->small < 0 ? "-" : "", (unsigned long long)m);
        } else {
            rugp_sb_printf(out, "%lld", (long long)v->small);
        }
        return;
    }
    if (v->neg) rugp_sb_putc(out, '-');
    if (hex_upper) {
        size_t k = v->n - 1;
        rugp_sb_printf(out, "%X", (unsigned)v->mag[k]);
        while (k-- > 0) rugp_sb_printf(out, "%08X", (unsigned)v->mag[k]);
        return;
    }
    uint32_t *work = (uint32_t *)rugp_xmemdup(v->mag, v->n * sizeof(uint32_t));
    size_t n = v->n, groups = 0;
    uint32_t *chunks = (uint32_t *)rugp_xmalloc((v->n * 10 / 9 + 2) * sizeof(uint32_t));
    while (n) {
        uint64_t rem = 0;
        for (size_t k = n; k-- > 0;) {
            uint64_t cur = (rem << 32) | work[k];
            work[k] = (uint32_t)(cur / 1000000000u);
            rem = cur % 1000000000u;
        }
        chunks[groups++] = (uint32_t)rem;
        while (n && work[n - 1] == 0) n--;
    }
    rugp_sb_printf(out, "%u", (unsigned)chunks[groups - 1]);
    for (size_t k = groups - 1; k-- > 0;) rugp_sb_printf(out, "%09u", (unsigned)chunks[k]);
    free(chunks);
    free(work);
}

char *rugp_pyint_to_cstr(const rugp_pyint *v) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_pyint_format(&sb, v, 0);
    return rugp_sb_take(&sb);
}

/* Sign and magnitude limbs of any value (a temporary copy for small values). */
static uint32_t *rugp_pyint_limbs(const rugp_pyint *v, int *neg, size_t *n, uint32_t small[2]) {
    if (v->mag) {
        *neg = v->neg;
        *n = v->n;
        return v->mag;
    }
    uint64_t m = v->small < 0 ? 0 - (uint64_t)v->small : (uint64_t)v->small;
    *neg = v->small < 0;
    small[0] = (uint32_t)m;
    small[1] = (uint32_t)(m >> 32);
    *n = small[1] ? 2 : (small[0] ? 1 : 0);
    return small;
}

static int rugp_pyint_mag_cmp(const uint32_t *a, size_t an, const uint32_t *b, size_t bn) {
    while (an && a[an - 1] == 0) an--;
    while (bn && b[bn - 1] == 0) bn--;
    if (an != bn) return an < bn ? -1 : 1;
    for (size_t k = an; k-- > 0;)
        if (a[k] != b[k]) return a[k] < b[k] ? -1 : 1;
    return 0;
}

void rugp_pyint_add(const rugp_pyint *a, const rugp_pyint *b, rugp_pyint *out) {
    if (!a->mag && !b->mag) {
        int64_t sum;
        if (!__builtin_add_overflow(a->small, b->small, &sum)) {
            rugp_pyint_set_i64(out, sum);
            return;
        }
    }
    uint32_t sa[2], sb[2];
    int an_neg, bn_neg;
    size_t an, bn;
    const uint32_t *am = rugp_pyint_limbs(a, &an_neg, &an, sa);
    const uint32_t *bm = rugp_pyint_limbs(b, &bn_neg, &bn, sb);
    size_t n = (an > bn ? an : bn) + 1;
    uint32_t *mag = (uint32_t *)rugp_xcalloc(n, sizeof(uint32_t));
    int neg;
    if (an_neg == bn_neg) {
        uint64_t carry = 0;
        for (size_t k = 0; k < n; k++) {
            uint64_t cur = carry + (k < an ? am[k] : 0) + (k < bn ? bm[k] : 0);
            mag[k] = (uint32_t)cur;
            carry = cur >> 32;
        }
        neg = an_neg;
    } else {
        const uint32_t *big = am, *little = bm;
        size_t bigs = an, littles = bn;
        neg = an_neg;
        if (rugp_pyint_mag_cmp(am, an, bm, bn) < 0) {
            big = bm;
            little = am;
            bigs = bn;
            littles = an;
            neg = bn_neg;
        }
        int64_t borrow = 0;
        for (size_t k = 0; k < bigs; k++) {
            int64_t cur = (int64_t)big[k] - (k < littles ? (int64_t)little[k] : 0) - borrow;
            borrow = cur < 0;
            mag[k] = (uint32_t)(cur + (borrow ? ((int64_t)1 << 32) : 0));
        }
    }
    rugp_pyint result = RUGP_PYINT_INIT;
    rugp_pyint_set_mag(&result, neg, mag, n);
    if (!result.mag && result.small == 0) result.neg = 0;
    rugp_pyint_free(out);
    *out = result;
}

uint32_t rugp_pyint_low_u32(const rugp_pyint *v) {
    if (!v->mag) return (uint32_t)(uint64_t)v->small;
    uint32_t low = v->n ? v->mag[0] : 0;
    return v->neg ? (uint32_t)(0u - low) : low;
}

int rugp_pyint_cmp_double(const rugp_pyint *v, double d) {
    if (isnan(d)) return 2;
    if (isinf(d)) return d > 0 ? -1 : 1;
    double whole = floor(d);
    rugp_pyint w = RUGP_PYINT_INIT;
    rugp_err err = RUGP_ERR_INIT;
    rugp_pyint_from_double(whole, &w, &err);
    rugp_err_clear(&err);
    int c = rugp_pyint_cmp(v, &w);
    rugp_pyint_free(&w);
    if (c != 0) return c;
    return whole < d ? -1 : 0;
}

