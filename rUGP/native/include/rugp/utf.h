/* UTF-8 / UTF-16 conversion and the Python str semantics the tools rely on.
 *
 * rugp_ustr is a code-point string ({cp, len, cap}); it may contain lone
 * surrogates when they came from JSON "\ud800" escapes, exactly like a Python
 * str. Internally text is otherwise kept as UTF-8; lone surrogates are written
 * in the generalized 3-byte form (WTF-8) so byte order equals code-point order.
 *
 *   rugp_utf8_decode_py   strict UTF-8 decode; on failure the message equals
 *                         Python's UnicodeDecodeError text ("'utf-8' codec can't
 *                         decode byte 0xff in position 7: invalid start byte").
 *   rugp_utf16le_decode   strict UTF-16LE decode (odd length or unpaired
 *                         surrogate -> -1), like bytes.decode("utf-16le").
 *   rugp_utf16le_to_utf8  strict UTF-16LE -> UTF-8 appended to a builder (-1 when invalid).
 *   rugp_utf8_append      append one code point as (WTF-)UTF-8.
 *   rugp_wtf8_next        read one code point from (WTF-)UTF-8 text.
 *   rugp_ustr_utf16_units number of UTF-16 code units (len(s.encode("utf-16le"))//2).
 *
 * Unicode properties (tables generated from Python 3.12 / Unicode 15.0):
 *   rugp_uc_isprintable/isalpha/isspace, rugp_uc_decimal (-1 when not Nd),
 *   rugp_uc_upper/rugp_uc_lower (full mappings, up to 3 code points).
 * Python helpers: rugp_py_repr_str appends repr(s) for a UTF-8 string;
 * rugp_py_upper_utf8 / rugp_py_lower_utf8 append s.upper() / s.lower().
 * rugp_py_utf8_encodable(text, len, crlf, err) fails with Python's strict
 * UnicodeEncodeError text when the WTF-8 text holds a lone surrogate
 * ("'utf-8' codec can't encode character '\ud800' in position 5: surrogates
 * not allowed"); crlf = 1 counts positions after text-mode "\n" -> "\r\n".
 */
#ifndef RUGP_UTF_H
#define RUGP_UTF_H

#include "base.h"
#include "error.h"

typedef struct rugp_ustr {
    uint32_t *cp;
    size_t len;
    size_t cap;
} rugp_ustr;

void rugp_ustr_init(rugp_ustr *s);
void rugp_ustr_free(rugp_ustr *s);
void rugp_ustr_push(rugp_ustr *s, uint32_t cp);
void rugp_ustr_copy(rugp_ustr *dst, const rugp_ustr *src);
int rugp_ustr_equal(const rugp_ustr *a, const rugp_ustr *b);
size_t rugp_ustr_utf16_units(const rugp_ustr *s);
void rugp_ustr_to_utf8(rugp_sb *out, const rugp_ustr *s);
char *rugp_ustr_to_cstr(const rugp_ustr *s);

void rugp_utf8_append(rugp_sb *out, uint32_t cp);
uint32_t rugp_wtf8_next(const char *text, size_t len, size_t *index);
void rugp_wtf8_to_ustr(const char *text, size_t len, rugp_ustr *out);
int rugp_utf8_decode_py(const uint8_t *data, size_t len, rugp_ustr *out, rugp_err *err);
int rugp_utf8_validate_py(const uint8_t *data, size_t len, rugp_err *err);
int rugp_utf16le_decode(const uint8_t *data, size_t len, rugp_ustr *out);
int rugp_utf16le_valid(const uint8_t *data, size_t len);
int rugp_utf16le_to_utf8(rugp_sb *out, const uint8_t *data, size_t len);

int rugp_uc_isprintable(uint32_t cp);
int rugp_uc_isalpha(uint32_t cp);
int rugp_uc_isspace(uint32_t cp);
int rugp_uc_decimal(uint32_t cp);
size_t rugp_uc_upper(uint32_t cp, uint32_t out[3]);
size_t rugp_uc_lower(uint32_t cp, uint32_t out[3]);

void rugp_py_repr_str(rugp_sb *out, const char *utf8, size_t len);
void rugp_py_upper_utf8(rugp_sb *out, const char *utf8, size_t len);
void rugp_py_lower_utf8(rugp_sb *out, const char *utf8, size_t len);
int rugp_py_utf8_encodable(const char *text, size_t len, int crlf, rugp_err *err);

#endif
