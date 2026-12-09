#include "../../include/rugp/utf.h"
#include "unicode_tables.h"

void rugp_ustr_init(rugp_ustr *s) {
    s->cp = NULL;
    s->len = 0;
    s->cap = 0;
}

void rugp_ustr_free(rugp_ustr *s) {
    free(s->cp);
    rugp_ustr_init(s);
}

void rugp_ustr_push(rugp_ustr *s, uint32_t cp) {
    if (s->len == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 16;
        s->cp = (uint32_t *)rugp_xrealloc(s->cp, s->cap * sizeof(uint32_t));
    }
    s->cp[s->len++] = cp;
}

void rugp_ustr_copy(rugp_ustr *dst, const rugp_ustr *src) {
    rugp_ustr_init(dst);
    if (!src->len) return;
    dst->cp = (uint32_t *)rugp_xmemdup(src->cp, src->len * sizeof(uint32_t));
    dst->len = dst->cap = src->len;
}

int rugp_ustr_equal(const rugp_ustr *a, const rugp_ustr *b) {
    return a->len == b->len && (a->len == 0 || memcmp(a->cp, b->cp, a->len * sizeof(uint32_t)) == 0);
}

size_t rugp_ustr_utf16_units(const rugp_ustr *s) {
    size_t units = 0;
    for (size_t i = 0; i < s->len; i++) units += s->cp[i] > 0xFFFF ? 2 : 1;
    return units;
}

void rugp_utf8_append(rugp_sb *out, uint32_t cp) {
    char buf[4];
    size_t n;
    if (cp < 0x80) {
        buf[0] = (char)cp;
        n = 1;
    } else if (cp < 0x800) {
        buf[0] = (char)(0xC0 | (cp >> 6));
        buf[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp < 0x10000) {
        buf[0] = (char)(0xE0 | (cp >> 12));
        buf[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        buf[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        buf[0] = (char)(0xF0 | (cp >> 18));
        buf[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        buf[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        buf[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    rugp_sb_put(out, buf, n);
}

void rugp_ustr_to_utf8(rugp_sb *out, const rugp_ustr *s) {
    for (size_t i = 0; i < s->len; i++) rugp_utf8_append(out, s->cp[i]);
}

char *rugp_ustr_to_cstr(const rugp_ustr *s) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_ustr_to_utf8(&sb, s);
    return rugp_sb_take(&sb);
}

uint32_t rugp_wtf8_next(const char *text, size_t len, size_t *index) {
    const uint8_t *p = (const uint8_t *)text;
    size_t i = *index;
    uint32_t c = p[i];
    size_t need = 0;
    if (c < 0x80) {
        *index = i + 1;
        return c;
    } else if (c >= 0xF0) {
        c &= 0x07;
        need = 3;
    } else if (c >= 0xE0) {
        c &= 0x0F;
        need = 2;
    } else if (c >= 0xC0) {
        c &= 0x1F;
        need = 1;
    } else {
        *index = i + 1;
        return c; /* not produced by this program; keep moving */
    }
    i++;
    while (need-- && i < len) c = (c << 6) | (p[i++] & 0x3F);
    *index = i;
    return c;
}

void rugp_wtf8_to_ustr(const char *text, size_t len, rugp_ustr *out) {
    rugp_ustr_init(out);
    size_t i = 0;
    while (i < len) rugp_ustr_push(out, rugp_wtf8_next(text, len, &i));
}

static int rugp_utf8_error(rugp_err *err, const uint8_t *data, size_t start, size_t end, const char *reason) {
    if (end - start == 1)
        return rugp_fail(err, RUGP_E_UNICODE_DECODE,
                         "'utf-8' codec can't decode byte 0x%02x in position %llu: %s", data[start],
                         (unsigned long long)start, reason);
    return rugp_fail(err, RUGP_E_UNICODE_DECODE, "'utf-8' codec can't decode bytes in position %llu-%llu: %s",
                     (unsigned long long)start, (unsigned long long)(end - 1), reason);
}

#define RUGP_CONT(b) (((b) & 0xC0) == 0x80)

static int rugp_utf8_decode_impl(const uint8_t *s, size_t len, rugp_ustr *out, rugp_err *err) {
    size_t i = 0;
    while (i < len) {
        uint8_t ch = s[i];
        if (ch < 0x80) {
            if (out) rugp_ustr_push(out, ch);
            i++;
            continue;
        }
        size_t avail = len - i;
        if (ch < 0xC2) return rugp_utf8_error(err, s, i, i + 1, "invalid start byte");
        if (ch < 0xE0) {
            if (avail < 2) return rugp_utf8_error(err, s, i, len, "unexpected end of data");
            if (!RUGP_CONT(s[i + 1])) return rugp_utf8_error(err, s, i, i + 1, "invalid continuation byte");
            if (out) rugp_ustr_push(out, ((uint32_t)(ch & 0x1F) << 6) | (s[i + 1] & 0x3F));
            i += 2;
            continue;
        }
        if (ch < 0xF0) {
            int bad2 = 0;
            if (avail >= 2) {
                uint8_t c2 = s[i + 1];
                bad2 = !RUGP_CONT(c2) || (ch == 0xE0 && c2 < 0xA0) || (ch == 0xED && c2 >= 0xA0);
            }
            if (avail < 3) {
                if (avail >= 2 && bad2) return rugp_utf8_error(err, s, i, i + 1, "invalid continuation byte");
                return rugp_utf8_error(err, s, i, len, "unexpected end of data");
            }
            if (bad2) return rugp_utf8_error(err, s, i, i + 1, "invalid continuation byte");
            if (!RUGP_CONT(s[i + 2])) return rugp_utf8_error(err, s, i, i + 2, "invalid continuation byte");
            if (out)
                rugp_ustr_push(out, ((uint32_t)(ch & 0x0F) << 12) | ((uint32_t)(s[i + 1] & 0x3F) << 6) |
                                        (s[i + 2] & 0x3F));
            i += 3;
            continue;
        }
        if (ch < 0xF5) {
            int bad2 = 0, bad3 = 0;
            if (avail >= 2) {
                uint8_t c2 = s[i + 1];
                bad2 = !RUGP_CONT(c2) || (ch == 0xF0 && c2 < 0x90) || (ch == 0xF4 && c2 >= 0x90);
            }
            if (avail >= 3) bad3 = !RUGP_CONT(s[i + 2]);
            if (avail < 4) {
                if (avail >= 2 && bad2) return rugp_utf8_error(err, s, i, i + 1, "invalid continuation byte");
                if (avail >= 3 && bad3) return rugp_utf8_error(err, s, i, i + 2, "invalid continuation byte");
                return rugp_utf8_error(err, s, i, len, "unexpected end of data");
            }
            if (bad2) return rugp_utf8_error(err, s, i, i + 1, "invalid continuation byte");
            if (bad3) return rugp_utf8_error(err, s, i, i + 2, "invalid continuation byte");
            if (!RUGP_CONT(s[i + 3])) return rugp_utf8_error(err, s, i, i + 3, "invalid continuation byte");
            if (out)
                rugp_ustr_push(out, ((uint32_t)(ch & 0x07) << 18) | ((uint32_t)(s[i + 1] & 0x3F) << 12) |
                                        ((uint32_t)(s[i + 2] & 0x3F) << 6) | (s[i + 3] & 0x3F));
            i += 4;
            continue;
        }
        return rugp_utf8_error(err, s, i, i + 1, "invalid start byte");
    }
    return 0;
}

int rugp_utf8_decode_py(const uint8_t *data, size_t len, rugp_ustr *out, rugp_err *err) {
    rugp_ustr_init(out);
    if (rugp_utf8_decode_impl(data, len, out, err) < 0) {
        rugp_ustr_free(out);
        return -1;
    }
    return 0;
}

int rugp_utf8_validate_py(const uint8_t *data, size_t len, rugp_err *err) {
    return rugp_utf8_decode_impl(data, len, NULL, err);
}

static int rugp_utf16_impl(const uint8_t *data, size_t len, rugp_ustr *out) {
    if (len % 2) return -1;
    size_t n = len / 2;
    for (size_t i = 0; i < n; i++) {
        uint32_t u = rugp_le16(data + 2 * i);
        if (u >= 0xD800 && u <= 0xDBFF) {
            if (i + 1 >= n) return -1;
            uint32_t v = rugp_le16(data + 2 * (i + 1));
            if (v < 0xDC00 || v > 0xDFFF) return -1;
            if (out) rugp_ustr_push(out, 0x10000 + ((u - 0xD800) << 10) + (v - 0xDC00));
            i++;
        } else if (u >= 0xDC00 && u <= 0xDFFF) {
            return -1;
        } else if (out) {
            rugp_ustr_push(out, u);
        }
    }
    return 0;
}

int rugp_utf16le_decode(const uint8_t *data, size_t len, rugp_ustr *out) {
    rugp_ustr_init(out);
    if (rugp_utf16_impl(data, len, out) < 0) {
        rugp_ustr_free(out);
        return -1;
    }
    return 0;
}

int rugp_utf16le_valid(const uint8_t *data, size_t len) {
    return rugp_utf16_impl(data, len, NULL) == 0;
}

/* ---- properties ---- */

static int rugp_uc_in_ranges(const uint32_t (*ranges)[2], size_t count, uint32_t cp) {
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (cp < ranges[mid][0]) hi = mid;
        else if (cp > ranges[mid][1]) lo = mid + 1;
        else return 1;
    }
    return 0;
}

#define RUGP_COUNT(a) (sizeof(a) / sizeof((a)[0]))

int rugp_uc_isprintable(uint32_t cp) {
    return rugp_uc_in_ranges(rugp_uc_printable, RUGP_COUNT(rugp_uc_printable), cp);
}

int rugp_uc_isalpha(uint32_t cp) {
    return rugp_uc_in_ranges(rugp_uc_alpha, RUGP_COUNT(rugp_uc_alpha), cp);
}

int rugp_uc_isspace(uint32_t cp) {
    return rugp_uc_in_ranges(rugp_uc_space, RUGP_COUNT(rugp_uc_space), cp);
}

int rugp_uc_decimal(uint32_t cp) {
    for (size_t i = 0; i < RUGP_COUNT(rugp_uc_decimal_ranges); i++) {
        if (cp < rugp_uc_decimal_ranges[i][0]) break;
        if (cp <= rugp_uc_decimal_ranges[i][1]) return (int)((rugp_uc_decimal_ranges[i][2] + cp - rugp_uc_decimal_ranges[i][0]) % 10);
    }
    return -1;
}

static size_t rugp_uc_case(uint32_t cp, uint32_t out[3], const int32_t (*runs)[4], size_t nruns,
                           const uint32_t (*multi)[4], size_t nmulti) {
    for (size_t i = 0; i < nmulti; i++) {
        if (multi[i][0] == cp) {
            size_t n = 0;
            for (size_t k = 1; k <= 3 && multi[i][k]; k++) out[n++] = multi[i][k];
            return n;
        }
    }
    size_t lo = 0, hi = nruns;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        uint32_t first = (uint32_t)runs[mid][0], last = (uint32_t)runs[mid][1];
        if (cp < first) hi = mid;
        else if (cp > last) lo = mid + 1;
        else {
            if ((cp - first) % (uint32_t)runs[mid][2] == 0) {
                out[0] = (uint32_t)((int64_t)cp + runs[mid][3]);
                return 1;
            }
            break;
        }
    }
    out[0] = cp;
    return 1;
}

size_t rugp_uc_upper(uint32_t cp, uint32_t out[3]) {
    return rugp_uc_case(cp, out, rugp_uc_upper_runs, RUGP_COUNT(rugp_uc_upper_runs), rugp_uc_upper_multi,
                        RUGP_COUNT(rugp_uc_upper_multi));
}

size_t rugp_uc_lower(uint32_t cp, uint32_t out[3]) {
    return rugp_uc_case(cp, out, rugp_uc_lower_runs, RUGP_COUNT(rugp_uc_lower_runs), rugp_uc_lower_multi,
                        RUGP_COUNT(rugp_uc_lower_multi));
}

void rugp_py_upper_utf8(rugp_sb *out, const char *utf8, size_t len) {
    size_t i = 0;
    while (i < len) {
        uint32_t mapped[3];
        size_t n = rugp_uc_upper(rugp_wtf8_next(utf8, len, &i), mapped);
        for (size_t k = 0; k < n; k++) rugp_utf8_append(out, mapped[k]);
    }
}

void rugp_py_lower_utf8(rugp_sb *out, const char *utf8, size_t len) {
    size_t i = 0;
    while (i < len) {
        uint32_t mapped[3];
        size_t n = rugp_uc_lower(rugp_wtf8_next(utf8, len, &i), mapped);
        for (size_t k = 0; k < n; k++) rugp_utf8_append(out, mapped[k]);
    }
}

void rugp_py_repr_str(rugp_sb *out, const char *utf8, size_t len) {
    int has_single = 0, has_double = 0;
    for (size_t i = 0; i < len; i++) {
        if (utf8[i] == '\'') has_single = 1;
        if (utf8[i] == '"') has_double = 1;
    }
    char quote = (has_single && !has_double) ? '"' : '\'';
    rugp_sb_putc(out, quote);
    size_t i = 0;
    while (i < len) {
        uint32_t c = rugp_wtf8_next(utf8, len, &i);
        if (c == (uint32_t)quote || c == '\\') {
            rugp_sb_putc(out, '\\');
            rugp_sb_putc(out, (char)c);
        } else if (c == '\t') {
            rugp_sb_puts(out, "\\t");
        } else if (c == '\n') {
            rugp_sb_puts(out, "\\n");
        } else if (c == '\r') {
            rugp_sb_puts(out, "\\r");
        } else if (c < 0x20 || c == 0x7F) {
            rugp_sb_printf(out, "\\x%02x", (unsigned)c);
        } else if (c < 0x7F) {
            rugp_sb_putc(out, (char)c);
        } else if (rugp_uc_isprintable(c)) {
            rugp_utf8_append(out, c);
        } else if (c <= 0xFF) {
            rugp_sb_printf(out, "\\x%02x", (unsigned)c);
        } else if (c <= 0xFFFF) {
            rugp_sb_printf(out, "\\u%04x", (unsigned)c);
        } else {
            rugp_sb_printf(out, "\\U%08x", (unsigned)c);
        }
    }
    rugp_sb_putc(out, quote);
}

static int rugp_is_surrogate(uint32_t c) {
    return c >= 0xD800 && c <= 0xDFFF;
}

int rugp_py_utf8_encodable(const char *text, size_t len, int crlf, rugp_err *err) {
    size_t i = 0, pos = 0;
    while (i < len) {
        uint32_t c = rugp_wtf8_next(text, len, &i);
        if (rugp_is_surrogate(c)) {
            size_t end = pos + 1, j = i;
            while (j < len) {
                size_t k = j;
                if (!rugp_is_surrogate(rugp_wtf8_next(text, len, &k))) break;
                j = k;
                end++;
            }
            if (end == pos + 1)
                return rugp_fail(err, RUGP_E_UNICODE_ENCODE,
                                 "'utf-8' codec can't encode character '\\u%04x' in position %llu: surrogates not allowed",
                                 (unsigned)c, (unsigned long long)pos);
            return rugp_fail(err, RUGP_E_UNICODE_ENCODE,
                             "'utf-8' codec can't encode characters in position %llu-%llu: surrogates not allowed",
                             (unsigned long long)pos, (unsigned long long)(end - 1));
        }
        pos += (crlf && c == '\n') ? 2 : 1;
    }
    return 0;
}

int rugp_utf16le_to_utf8(rugp_sb *out, const uint8_t *data, size_t len) {
    if (!rugp_utf16le_valid(data, len)) return -1;
    rugp_sb_reserve(out, len + len / 2);
    for (size_t i = 0; i + 1 < len; i += 2) {
        uint32_t u = rugp_le16(data + i);
        if (u >= 0xD800 && u <= 0xDBFF) {
            u = 0x10000 + ((u - 0xD800) << 10) + (rugp_le16(data + i + 2) - 0xDC00u);
            i += 2;
        }
        rugp_utf8_append(out, u);
    }
    if (!out->data) rugp_sb_reserve(out, 0);
    out->data[out->len] = '\0';
    return 0;
}
