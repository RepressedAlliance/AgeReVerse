/*
 * This C file ports the rUGP object-directory decoding used by build_inventory()
 * from rUGP/tools/catalog/rio_inventory.py, which is itself a Python port of:
 *   GARbro/ArcFormats/rUGP/ArcRIO.cs
 *   https://github.com/morkt/GARbro/blob/b09ee4570ccb1daf6ac56710ee8934dc0b8baeb0/ArcFormats/rUGP/ArcRIO.cs
 *
 * Copyright (C) 2016 by morkt
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to
 * deal in the Software without restriction, including without limitation the
 * rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
 * sell copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 */
#ifndef RUGP_RIO_INVENTORY_C
#define RUGP_RIO_INVENTORY_C

#include "rio_inventory.h"
#include "rio_class_name.c"
#include "rio_inventory_tables.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/utf.h"

#define RIO_INV_ICI_KEY 0xB29D5A0Cu
#define RIO_INV_RIO_KEY 0x7E6B8CE2u
#define RIO_INV_ICI_SIGNATURE 0x673CE92Au
#define RIO_INV_ENCRYPTED_SIGNATURE 0x1EDB927Cu
#define RIO_INV_RIO_SIGNATURE 0x596E32CDu
#define RIO_INV_OBJECT_SIGNATURE 0x29F6CBA4u
#define RIO_INV_MAX_ICI_FILE_BYTES (128ULL * 1024 * 1024)
#define RIO_INV_MAX_CHUNK_BYTES (128ULL * 1024 * 1024)
#define RIO_INV_MAX_CLASS_LIST_DEPTH 40
/* sys.getrecursionlimit() of CPython 3.12; a call that would make the frame
 * count exceed it raises RecursionError. */
#define RIO_INV_RECURSION_LIMIT 1000
#define RIO_INV_COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* ---------- Python text decoders ---------- */

/* bytes.decode("cp932", "replace") */
static void rio_inv_cp932(const uint8_t *data, size_t len, rugp_sb *out) {
    for (size_t i = 0; i < len;) {
        uint8_t b = data[i];
        int row = b >= 0x81 && b <= 0x9F ? b - 0x81 : (b >= 0xE0 && b <= 0xFC ? b - 0xE0 + 31 : -1);
        if (row < 0) {
            rugp_utf8_append(out, rio_cp932_single[b]);
            i++;
            continue;
        }
        if (i + 1 < len) {
            uint8_t trail = data[i + 1];
            if (trail >= 0x40 && trail <= 0xFC && rio_cp932_pairs[row][trail - 0x40]) {
                rugp_utf8_append(out, rio_cp932_pairs[row][trail - 0x40]);
                i += 2;
                continue;
            }
        }
        rugp_utf8_append(out, 0xFFFD);
        i++;
    }
}

/* bytes.decode("utf-16le", "replace") for an even number of bytes */
static void rio_inv_utf16(const uint8_t *data, size_t len, rugp_sb *out) {
    for (size_t i = 0; i + 1 < len;) {
        uint32_t unit = (uint32_t)data[i] | ((uint32_t)data[i + 1] << 8);
        if (unit >= 0xD800 && unit <= 0xDBFF && i + 3 < len) {
            uint32_t low = (uint32_t)data[i + 2] | ((uint32_t)data[i + 3] << 8);
            if (low >= 0xDC00 && low <= 0xDFFF) {
                rugp_utf8_append(out, 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00));
                i += 4;
                continue;
            }
        }
        rugp_utf8_append(out, unit >= 0xD800 && unit <= 0xDFFF ? 0xFFFD : unit);
        i += 2;
    }
}

/* bytes.decode("ascii", "replace") */
static void rio_inv_ascii(const uint8_t *data, size_t len, rugp_sb *out) {
    for (size_t i = 0; i < len; i++) rugp_utf8_append(out, data[i] < 0x80 ? data[i] : 0xFFFD);
}

static int rio_inv_str_eq(const rugp_sb *a, const char *b) {
    size_t n = strlen(b);
    return a->len == n && (n == 0 || memcmp(a->data, b, n) == 0);
}

static int rio_inv_sb_eq(const rugp_sb *a, const rugp_sb *b) {
    return a->len == b->len && (a->len == 0 || memcmp(a->data, b->data, a->len) == 0);
}

static void rio_inv_sb_set(rugp_sb *dst, const char *data, size_t len) {
    dst->len = 0;
    rugp_sb_put(dst, data ? data : "", len);
}

/* str.casefold() of a (WTF-)UTF-8 string */
static void rio_inv_casefold(const char *text, size_t len, rugp_sb *out) {
    size_t index = 0;
    while (index < len) {
        uint32_t cp = rugp_wtf8_next(text, len, &index);
        size_t lo = 0, hi = RIO_INV_COUNT(rio_casefold_special);
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (rio_casefold_special[mid].code < cp) lo = mid + 1;
            else hi = mid;
        }
        if (lo < RIO_INV_COUNT(rio_casefold_special) && rio_casefold_special[lo].code == cp) {
            for (uint8_t k = 0; k < rio_casefold_special[lo].count; k++)
                rugp_utf8_append(out, rio_casefold_special[lo].folded[k]);
            continue;
        }
        uint32_t lower[3];
        size_t count = rugp_uc_lower(cp, lower);
        for (size_t k = 0; k < count; k++) rugp_utf8_append(out, lower[k]);
    }
}

/* _normal_name: value.replace("\\", "/").rsplit("/", 1)[-1].casefold() */
static void rio_inv_normal_name(const char *text, size_t len, rugp_sb *out) {
    size_t start = 0;
    for (size_t i = 0; i < len; i++)
        if (text[i] == '/' || text[i] == '\\') start = i + 1;
    out->len = 0;
    rio_inv_casefold(text + start, len - start, out);
}

/* ---------- Reader ---------- */

typedef struct rio_inv_reader {
    const uint8_t *data;
    size_t len;
    size_t pos;
} rio_inv_reader;

static int rio_inv_take(rio_inv_reader *r, uint64_t count, const uint8_t **out, rugp_err *err) {
    if (count > (uint64_t)(r->len - r->pos))
        return rugp_fail(err, RUGP_E_EOF, "unexpected EOF at %llu: needed %llu bytes, have %llu",
                         (unsigned long long)r->pos, (unsigned long long)count,
                         (unsigned long long)(r->len - r->pos));
    *out = r->data + r->pos;
    r->pos += (size_t)count;
    return 0;
}

static int rio_inv_u8(rio_inv_reader *r, uint32_t *out, rugp_err *err) {
    const uint8_t *p;
    if (rio_inv_take(r, 1, &p, err) < 0) return -1;
    *out = p[0];
    return 0;
}

static int rio_inv_u16(rio_inv_reader *r, uint32_t *out, rugp_err *err) {
    const uint8_t *p;
    if (rio_inv_take(r, 2, &p, err) < 0) return -1;
    *out = (uint32_t)p[0] | ((uint32_t)p[1] << 8);
    return 0;
}

static int rio_inv_u32(rio_inv_reader *r, uint32_t *out, rugp_err *err) {
    const uint8_t *p;
    if (rio_inv_take(r, 4, &p, err) < 0) return -1;
    *out = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    return 0;
}

static int rio_inv_i32(rio_inv_reader *r, int32_t *out, rugp_err *err) {
    uint32_t value;
    if (rio_inv_u32(r, &value, err) < 0) return -1;
    *out = (int32_t)value;
    return 0;
}

static int rio_inv_i64(rio_inv_reader *r, int64_t *out, rugp_err *err) {
    const uint8_t *p;
    if (rio_inv_take(r, 8, &p, err) < 0) return -1;
    uint64_t value = 0;
    for (int i = 7; i >= 0; i--) value = (value << 8) | p[i];
    *out = (int64_t)value;
    return 0;
}

static int rio_inv_skip(rio_inv_reader *r, uint64_t count, rugp_err *err) {
    const uint8_t *p;
    return rio_inv_take(r, count, &p, err);
}

/* Reader.seek(reader.pos - 2): always inside the input here. */
static void rio_inv_unread2(rio_inv_reader *r) {
    r->pos -= 2;
}

/* Reader.string(); out may be NULL when the value is discarded. */
static int rio_inv_string(rio_inv_reader *r, rugp_sb *out, rugp_err *err) {
    uint32_t length;
    const uint8_t *p;
    if (rio_inv_u8(r, &length, err) < 0) return -1;
    if (length < 0xFF) {
        if (rio_inv_take(r, length, &p, err) < 0) return -1;
        if (out) rio_inv_cp932(p, length, out);
        return 0;
    }
    uint32_t length2;
    if (rio_inv_u16(r, &length2, err) < 0) return -1;
    if (length2 == 0xFFFE) {
        uint32_t chars;
        if (rio_inv_u8(r, &chars, err) < 0) return -1;
        if (chars == 0xFF && rio_inv_u16(r, &chars, err) < 0) return -1;
        if (rio_inv_take(r, (uint64_t)chars * 2, &p, err) < 0) return -1;
        if (out) rio_inv_utf16(p, (size_t)chars * 2, out);
        return 0;
    }
    if (length2 < 0xFFFF) {
        if (rio_inv_take(r, length2, &p, err) < 0) return -1;
        if (out) rio_inv_cp932(p, length2, out);
        return 0;
    }
    int32_t length4;
    if (rio_inv_i32(r, &length4, err) < 0) return -1;
    if (length4 < 0) return rugp_fail(err, RUGP_E_VALUE, "negative string length: %d", (int)length4);
    if (rio_inv_take(r, (uint64_t)length4, &p, err) < 0) return -1;
    if (out) rio_inv_cp932(p, (size_t)length4, out);
    return 0;
}

static int rio_inv_count(rio_inv_reader *r, int64_t *out, rugp_err *err) {
    uint32_t count;
    if (rio_inv_u16(r, &count, err) < 0) return -1;
    if (count != 0xFFFF) {
        *out = count;
        return 0;
    }
    int32_t wide;
    if (rio_inv_i32(r, &wide, err) < 0) return -1;
    if (wide < 0) return rugp_fail(err, RUGP_E_VALUE, "negative collection count: %d", (int)wide);
    *out = wide;
    return 0;
}

static int rio_inv_short_count(rio_inv_reader *r, uint32_t *out, rugp_err *err) {
    if (rio_inv_u8(r, out, err) < 0) return -1;
    if (*out == 0xFF) return rio_inv_u16(r, out, err);
    return 0;
}

/* ---------- encrypted streams ---------- */

/* decoded_size_from_header */
static int rio_inv_decoded_size(const uint8_t *header, uint32_t *size, rugp_err *err) {
    uint32_t size1 = ((uint32_t)header[0] | ((uint32_t)header[1] << 8) | ((uint32_t)header[2] << 16) |
                      ((uint32_t)header[3] << 24)) ^ 0xC92E568Bu;
    uint32_t size2 = ((uint32_t)header[4] | ((uint32_t)header[5] << 8) | ((uint32_t)header[6] << 16) |
                      ((uint32_t)header[7] << 24)) ^ 0xC92E568Fu;
    size2 >>= 3;
    size1 = ~size1;
    if (size1 != size2)
        return rugp_fail(err, RUGP_E_VALUE, "invalid encrypted chunk size: size1=%u size2=%u", (unsigned)size1,
                         (unsigned)size2);
    if (size1 > RIO_INV_MAX_CHUNK_BYTES)
        return rugp_fail(err, RUGP_E_VALUE, "encrypted chunk expands to %u bytes; safety limit is %llu",
                         (unsigned)size1, (unsigned long long)RIO_INV_MAX_CHUNK_BYTES);
    *size = size1;
    return 0;
}

/* read_encrypted_from_bytes(data, key, offset) -> plaintext */
static int rio_inv_read_encrypted(const uint8_t *data, size_t len, uint32_t key, size_t offset, rugp_sb *out,
                                  rugp_err *err) {
    if (offset > len || len - offset < 8)
        return rugp_fail(err, RUGP_E_EOF, "%s", "encrypted chunk offset is outside the input");
    uint32_t size;
    if (rio_inv_decoded_size(data + offset, &size, err) < 0) return -1;
    size_t pos = offset + 8;
    out->len = 0;
    rugp_sb_reserve(out, size);
    uint32_t dst = 0;
    while (dst < size) {
        uint32_t checksum = 0;
        uint32_t portion = size - dst < 0x20 ? size - dst : 0x20;
        if (portion > len - pos) return rugp_fail(err, RUGP_E_EOF, "%s", "unexpected EOF in encrypted payload");
        for (uint32_t index = 0; index < portion; index++) {
            uint8_t plain = (uint8_t)(data[pos + index] ^ (key & 0xFF));
            out->data[out->len++] = (char)plain;
            dst++;
            checksum = (checksum + plain * (portion - index)) & 0xFFFF;
            uint32_t bit = (key >> 15) & 1;
            key = ~(bit + (key << 1) + 0xA3B376C9u);
        }
        pos += portion;
        if (portion < 0x20) break;
        if (len - pos < 2) return rugp_fail(err, RUGP_E_EOF, "%s", "encrypted chunk checksum is truncated");
        uint32_t stored = (uint32_t)data[pos] | ((uint32_t)data[pos + 1] << 8);
        pos += 2;
        if (stored != checksum) return rugp_fail(err, RUGP_E_VALUE, "%s", "encrypted chunk checksum mismatch");
    }
    out->data[out->len] = '\0';
    return 0;
}

/* read_encrypted_file(path, key) */
static int rio_inv_read_encrypted_file(const char *path, uint32_t key, rugp_sb *out, rugp_err *err) {
    rugp_stat_info info;
    if (rugp_stat_py(path, &info, err) < 0) return -1;
    if (info.size > RIO_INV_MAX_ICI_FILE_BYTES)
        return rugp_fail(err, RUGP_E_VALUE, "ICI file is unexpectedly large (%llu bytes); safety limit is %llu",
                         (unsigned long long)info.size, (unsigned long long)RIO_INV_MAX_ICI_FILE_BYTES);
    rugp_sb data;
    rugp_sb_init(&data);
    int result = rugp_read_file_py(path, &data, err);
    if (result == 0)
        result = rio_inv_read_encrypted((const uint8_t *)data.data, data.len, key, 0, out, err);
    rugp_sb_free(&data);
    return result;
}

/* One transposition step of decrypt_ici: out[row * w + col] = in[row + rows * col]. */
static void rio_inv_untranspose(const uint8_t *in, uint8_t *out, size_t len, size_t width, const uint8_t *xors) {
    size_t rows = len / width, tail = len % width;
    for (size_t row = 0; row < rows; row++)
        for (size_t col = 0; col < width; col++)
            out[row * width + col] = (uint8_t)(in[row + rows * col] ^ (xors ? xors[col] : 0));
    if (tail) memcpy(out + rows * width, in + len - tail, tail);
}

/* decrypt_ici */
static void rio_inv_decrypt_ici(const uint8_t *data, size_t len, rugp_sb *out) {
    uint8_t *a = (uint8_t *)rugp_xmalloc(len ? len : 1);
    uint8_t *b = (uint8_t *)rugp_xmalloc(len ? len : 1);
    rio_inv_untranspose(data, a, len, 6, NULL);
    uint8_t accumulator = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t value = (uint8_t)(a[i] - accumulator);
        accumulator = (uint8_t)(accumulator + value);
        a[i] = (uint8_t)(value ^ 0xA5);
    }
    rio_inv_untranspose(a, b, len, 5, NULL);
    accumulator = 0;
    for (size_t i = len; i-- > 0;) {
        uint8_t value = (uint8_t)(b[i] - accumulator);
        b[i] = value;
        accumulator = (uint8_t)(accumulator + value);
    }
    static const uint8_t xors[3] = {0x18, 0x3F, 0xE2};
    rio_inv_untranspose(b, a, len, 3, xors);
    out->len = 0;
    rugp_sb_put(out, a, len);
    free(a);
    free(b);
}

/* ---------- ICI ---------- */

typedef struct rio_inv_arc {
    rugp_sb name;
    int64_t offset;
    int64_t size;
} rio_inv_arc;

typedef struct rio_inv_ici {
    int32_t toc_offset;
    int32_t toc_size;
    rio_inv_arc *arcs;
    size_t arc_count;
} rio_inv_ici;

static void rio_inv_ici_free(rio_inv_ici *info) {
    for (size_t i = 0; i < info->arc_count; i++) rugp_sb_free(&info->arcs[i].name);
    free(info->arcs);
    memset(info, 0, sizeof *info);
}

/* parse_install_source */
static int rio_inv_install_source(rio_inv_reader *r, rio_inv_arc *arc, rugp_err *err) {
    uint32_t version, u;
    int32_t i;
    int64_t q;
    if (rio_inv_u16(r, &version, err) < 0) return -1;
    if (version >= 7) {
        if (rio_inv_i32(r, &i, err) < 0 || rio_inv_i32(r, &i, err) < 0 || rio_inv_u8(r, &u, err) < 0 ||
            rio_inv_string(r, NULL, err) < 0)
            return -1;
    }
    for (int k = 0; k < 5; k++)
        if (rio_inv_string(r, NULL, err) < 0) return -1;
    if (rio_inv_i64(r, &q, err) < 0 || rio_inv_i64(r, &q, err) < 0) return -1;
    if (version < 6) {
        if (rio_inv_i32(r, &i, err) < 0 || rio_inv_i32(r, &i, err) < 0) return -1;
    } else if (rio_inv_i32(r, &i, err) < 0) {
        return -1;
    }
    if (rio_inv_string(r, &arc->name, err) < 0 || rio_inv_i64(r, &arc->offset, err) < 0 ||
        rio_inv_i64(r, &arc->size, err) < 0)
        return -1;
    if (arc->offset < 0 || arc->size < 0)
        return rugp_fail(err, RUGP_E_VALUE, "%s", "ICI declares a negative RIO volume offset or size");
    if (version < 6 && rio_inv_i64(r, &q, err) < 0) return -1;
    if (rio_inv_i32(r, &i, err) < 0 || rio_inv_string(r, NULL, err) < 0) return -1;
    for (int k = 0; k < 5; k++)
        if (rio_inv_i32(r, &i, err) < 0) return -1;
    int64_t count;
    if (rio_inv_string(r, NULL, err) < 0 || rio_inv_count(r, &count, err) < 0) return -1;
    if (rio_inv_skip(r, (uint64_t)count * 4, err) < 0) return -1;
    uint64_t block_count = ((uint64_t)arc->size + 0xFFFF) >> 16;
    uint64_t bitmap_length = (block_count + 7) >> 3;
    return rio_inv_skip(r, bitmap_length, err);
}

/* parse_ici */
static int rio_inv_parse_ici(const char *path, rio_inv_ici *info, rugp_err *err) {
    memset(info, 0, sizeof *info);
    int is_file = rugp_is_file_py(path, err);
    if (is_file < 0) return -1;
    if (!is_file) return rugp_fail(err, RUGP_E_OS, "%s", path);
    rugp_sb encrypted, plain;
    rugp_sb_init(&encrypted);
    rugp_sb_init(&plain);
    int result = -1;
    if (rio_inv_read_encrypted_file(path, RIO_INV_ICI_KEY, &encrypted, err) < 0) goto done;
    rio_inv_decrypt_ici((const uint8_t *)encrypted.data, encrypted.len, &plain);
    rio_inv_reader r = {(const uint8_t *)plain.data, plain.len, 0};
    uint32_t u, signature, version, tag, length;
    int32_t i;
    int64_t count;
    if (rio_inv_u32(&r, &signature, err) < 0) goto done;
    if (signature != RIO_INV_ICI_SIGNATURE) {
        rugp_fail(err, RUGP_E_VALUE, "unexpected ICI signature: %08x", (unsigned)signature);
        goto done;
    }
    if (rio_inv_u16(&r, &version, err) < 0) goto done;
    if (version >= 0x10 && version <= 0x3FFF && version >= 0x11) {
        if (rio_inv_u16(&r, &u, err) < 0) goto done;
    } else if (!(version >= 0x10 && version <= 0x3FFF)) {
        rio_inv_unread2(&r);
    }
    if (rio_inv_u16(&r, &tag, err) < 0) goto done;
    if (tag != 0xFFFF) {
        rugp_fail(err, RUGP_E_VALUE, "%s", "unexpected ICI root class tag");
        goto done;
    }
    const uint8_t *p;
    if (rio_inv_u16(&r, &u, err) < 0 || rio_inv_u16(&r, &length, err) < 0 || rio_inv_take(&r, length, &p, err) < 0)
        goto done;
    rugp_sb class_name;
    rugp_sb_init(&class_name);
    rio_inv_ascii(p, length, &class_name);
    if (!rio_inv_str_eq(&class_name, "CObjectArcMan")) {
        rugp_sb message;
        rugp_sb_init(&message);
        rugp_sb_puts(&message, "unexpected ICI root class: ");
        rugp_sb_put(&message, class_name.data ? class_name.data : "", class_name.len);
        rugp_sb_free(&class_name);
        rugp_fail_sb(err, RUGP_E_VALUE, &message);
        goto done;
    }
    rugp_sb_free(&class_name);
    if (rio_inv_count(&r, &count, err) < 0) goto done;
    if (count != 0) {
        rugp_fail(err, RUGP_E_VALUE, "%s", "unexpected ICI class list");
        goto done;
    }
    int32_t object_version;
    if (rio_inv_i32(&r, &object_version, err) < 0 || rio_inv_i32(&r, &i, err) < 0 || rio_inv_u8(&r, &u, err) < 0 ||
        rio_inv_u8(&r, &u, err) < 0)
        goto done;
    if (object_version >= 10 && (rio_inv_i32(&r, &i, err) < 0 || rio_inv_i32(&r, &i, err) < 0)) goto done;
    for (int k = 0; k < 3; k++)
        if (rio_inv_i32(&r, &i, err) < 0) goto done;
    if (object_version >= 6) {
        if (rio_inv_i32(&r, &info->toc_offset, err) < 0 || rio_inv_i32(&r, &info->toc_size, err) < 0 ||
            rio_inv_i32(&r, &i, err) < 0)
            goto done;
    }
    if (object_version >= 8 && rio_inv_i32(&r, &i, err) < 0) goto done;
    if (rio_inv_string(&r, NULL, err) < 0 || rio_inv_i32(&r, &i, err) < 0 || rio_inv_string(&r, NULL, err) < 0 ||
        rio_inv_i32(&r, &i, err) < 0 || rio_inv_string(&r, NULL, err) < 0 || rio_inv_string(&r, NULL, err) < 0 ||
        rio_inv_string(&r, NULL, err) < 0 || rio_inv_i32(&r, &i, err) < 0 || rio_inv_string(&r, NULL, err) < 0)
        goto done;
    if (rio_inv_count(&r, &count, err) < 0) goto done;
    for (int64_t k = 0; k < count; k++)
        if (rio_inv_string(&r, NULL, err) < 0) goto done;
    if (rio_inv_i32(&r, &i, err) < 0) goto done;
    if (object_version >= 9 && rio_inv_string(&r, NULL, err) < 0) goto done; /* rio_file_name */
    if (object_version >= 7 && rio_inv_string(&r, NULL, err) < 0) goto done;
    if (object_version >= 5 && rio_inv_i32(&r, &i, err) < 0) goto done;
    if (rio_inv_count(&r, &count, err) < 0) goto done;
    for (int64_t k = 0; k < count; k++) {
        if (rio_inv_u8(&r, &u, err) < 0) goto done;
        if (!u) continue;
        rio_inv_arc arc;
        memset(&arc, 0, sizeof arc);
        rugp_sb_init(&arc.name);
        if (rio_inv_install_source(&r, &arc, err) < 0) {
            rugp_sb_free(&arc.name);
            goto done;
        }
        info->arcs = (rio_inv_arc *)rugp_xrealloc(info->arcs, (info->arc_count + 1) * sizeof(rio_inv_arc));
        info->arcs[info->arc_count++] = arc;
    }
    result = 0;
done:
    rugp_sb_free(&encrypted);
    rugp_sb_free(&plain);
    if (result < 0) rio_inv_ici_free(info);
    return result;
}

/* ---------- RioArchive ---------- */

typedef struct rio_inv_node {
    rugp_sb name;
    int has_class;
    rugp_sb class_name;
    long parent; /* arena index or -1 (None) */
    int64_t flags;
    uint64_t offset;
    uint64_t size;
    int64_t schema;
    int decoded;
    int is_root;
} rio_inv_node;

typedef enum { RIO_INV_NONE, RIO_INV_SELF, RIO_INV_STR, RIO_INV_NODE } rio_inv_obj_kind;

typedef struct rio_inv_obj {
    rio_inv_obj_kind kind;
    size_t ref; /* string index or node index */
} rio_inv_obj;

typedef struct rio_inv_objs {
    rio_inv_obj *items;
    size_t count, cap;
} rio_inv_objs;

typedef struct rio_inv_archive {
    rio_inv_reader reader;
    int shift;
    uint64_t field_4c;
    int field_60;
    rio_inv_objs load_array;
    /* ocean_map: open addressing, keys are the signed 32-bit id1 values */
    int32_t *map_keys;
    size_t *map_values;
    unsigned char *map_used;
    size_t map_cap, map_count;
    size_t *nodes; /* self.nodes */
    size_t node_count, node_cap;
    int64_t object_schema;
    int class_list_depth;
    rio_inv_node **arena;
    size_t arena_count, arena_cap;
    rugp_sb *strings; /* class names held by load_array */
    size_t string_count, string_cap;
} rio_inv_archive;

static void rio_inv_objs_push(rio_inv_objs *objs, rio_inv_obj_kind kind, size_t ref) {
    if (objs->count == objs->cap) {
        objs->cap = objs->cap ? objs->cap * 2 : 64;
        objs->items = (rio_inv_obj *)rugp_xrealloc(objs->items, objs->cap * sizeof(rio_inv_obj));
    }
    objs->items[objs->count].kind = kind;
    objs->items[objs->count].ref = ref;
    objs->count++;
}

static void rio_inv_reset_load_array(rio_inv_objs *objs) {
    objs->count = 0;
    rio_inv_objs_push(objs, RIO_INV_NONE, 0);
    rio_inv_objs_push(objs, RIO_INV_SELF, 0);
}

static size_t rio_inv_new_node(rio_inv_archive *a, const char *name) {
    if (a->arena_count == a->arena_cap) {
        a->arena_cap = a->arena_cap ? a->arena_cap * 2 : 256;
        a->arena = (rio_inv_node **)rugp_xrealloc(a->arena, a->arena_cap * sizeof(rio_inv_node *));
    }
    rio_inv_node *node = (rio_inv_node *)rugp_xcalloc(1, sizeof(rio_inv_node));
    rugp_sb_init(&node->name);
    rugp_sb_init(&node->class_name);
    rugp_sb_put(&node->name, name, strlen(name));
    node->parent = -1;
    node->schema = -1;
    a->arena[a->arena_count] = node;
    return a->arena_count++;
}

static size_t rio_inv_add_string(rio_inv_archive *a, rugp_sb *value) {
    if (a->string_count == a->string_cap) {
        a->string_cap = a->string_cap ? a->string_cap * 2 : 64;
        a->strings = (rugp_sb *)rugp_xrealloc(a->strings, a->string_cap * sizeof(rugp_sb));
    }
    a->strings[a->string_count] = *value;
    rugp_sb_init(value);
    return a->string_count++;
}

static size_t rio_inv_hash(int32_t key, size_t cap) {
    uint32_t h = (uint32_t)key * 2654435761u;
    return (size_t)(h ^ (h >> 16)) & (cap - 1);
}

static long rio_inv_map_get(const rio_inv_archive *a, int32_t key) {
    if (!a->map_cap) return -1;
    for (size_t i = rio_inv_hash(key, a->map_cap);; i = (i + 1) & (a->map_cap - 1)) {
        if (!a->map_used[i]) return -1;
        if (a->map_keys[i] == key) return (long)a->map_values[i];
    }
}

/* ocean_map.setdefault(key, node) */
static void rio_inv_map_setdefault(rio_inv_archive *a, int32_t key, size_t node) {
    if (rio_inv_map_get(a, key) >= 0) return;
    if ((a->map_count + 1) * 2 > a->map_cap) {
        size_t old_cap = a->map_cap;
        int32_t *old_keys = a->map_keys;
        size_t *old_values = a->map_values;
        unsigned char *old_used = a->map_used;
        a->map_cap = old_cap ? old_cap * 2 : 1024;
        a->map_keys = (int32_t *)rugp_xcalloc(a->map_cap, sizeof(int32_t));
        a->map_values = (size_t *)rugp_xcalloc(a->map_cap, sizeof(size_t));
        a->map_used = (unsigned char *)rugp_xcalloc(a->map_cap, 1);
        for (size_t i = 0; i < old_cap; i++) {
            if (!old_used[i]) continue;
            size_t j = rio_inv_hash(old_keys[i], a->map_cap);
            while (a->map_used[j]) j = (j + 1) & (a->map_cap - 1);
            a->map_used[j] = 1;
            a->map_keys[j] = old_keys[i];
            a->map_values[j] = old_values[i];
        }
        free(old_keys);
        free(old_values);
        free(old_used);
    }
    size_t j = rio_inv_hash(key, a->map_cap);
    while (a->map_used[j]) j = (j + 1) & (a->map_cap - 1);
    a->map_used[j] = 1;
    a->map_keys[j] = key;
    a->map_values[j] = node;
    a->map_count++;
}

static void rio_inv_nodes_append(rio_inv_archive *a, size_t node) {
    if (a->node_count == a->node_cap) {
        a->node_cap = a->node_cap ? a->node_cap * 2 : 256;
        a->nodes = (size_t *)rugp_xrealloc(a->nodes, a->node_cap * sizeof(size_t));
    }
    a->nodes[a->node_count++] = node;
}

static void rio_inv_archive_free(rio_inv_archive *a) {
    free(a->load_array.items);
    free(a->map_keys);
    free(a->map_values);
    free(a->map_used);
    free(a->nodes);
    for (size_t i = 0; i < a->arena_count; i++) {
        rugp_sb_free(&a->arena[i]->name);
        rugp_sb_free(&a->arena[i]->class_name);
        free(a->arena[i]);
    }
    free(a->arena);
    for (size_t i = 0; i < a->string_count; i++) rugp_sb_free(&a->strings[i]);
    free(a->strings);
    memset(a, 0, sizeof *a);
}

static int rio_inv_encrypted(const rio_inv_archive *a) {
    return (a->field_4c & 4) != 0;
}

/* Node.__eq__ of the dataclass: every field equal (tuple comparison, where an
 * identical parent object compares equal without recursion). */
static int rio_inv_node_eq(const rio_inv_archive *a, size_t x, size_t y) {
    if (x == y) return 1;
    const rio_inv_node *p = a->arena[x], *q = a->arena[y];
    if (!rio_inv_sb_eq(&p->name, &q->name)) return 0;
    if (p->has_class != q->has_class || (p->has_class && !rio_inv_sb_eq(&p->class_name, &q->class_name))) return 0;
    if ((p->parent < 0) != (q->parent < 0)) return 0;
    if (p->parent >= 0 && !rio_inv_node_eq(a, (size_t)p->parent, (size_t)q->parent)) return 0;
    return p->flags == q->flags && p->offset == q->offset && p->size == q->size && p->schema == q->schema &&
           p->decoded == q->decoded && p->is_root == q->is_root;
}

/* `node in self.nodes` */
static int rio_inv_nodes_contain(const rio_inv_archive *a, size_t node) {
    for (size_t i = 0; i < a->node_count; i++)
        if (rio_inv_node_eq(a, a->nodes[i], node)) return 1;
    return 0;
}

/* read_class: *str = index into a->strings or -1 (None); *tag = object_tag */
static int rio_inv_read_class(rio_inv_archive *a, long *str, int64_t *tag, rugp_err *err) {
    rio_inv_reader *r = &a->reader;
    uint32_t word_tag;
    *str = -1;
    if (rio_inv_u16(r, &word_tag, err) < 0) return -1;
    uint32_t object_tag;
    if (word_tag == 0x7FFF) {
        if (rio_inv_u32(r, &object_tag, err) < 0) return -1;
    } else {
        object_tag = ((word_tag & 0x8000u) << 16) | (word_tag & 0x7FFFu);
    }
    if (!(object_tag & 0x80000000u)) {
        *tag = object_tag;
        return 0;
    }
    if (word_tag == 0xFFFF) {
        uint32_t schema, length;
        const uint8_t *p;
        rugp_sb name;
        rugp_sb_init(&name);
        if (a->field_4c & 8) {
            if (rio_inv_u16(r, &schema, err) < 0 || rio_inv_u8(r, &length, err) < 0) return -1;
            if (length == 0xFF && rio_inv_u16(r, &length, err) < 0) return -1;
            if (rio_inv_take(r, length, &p, err) < 0) return -1;
            rio_decode_class_name(p, length, &name);
        } else {
            if (rio_inv_u16(r, &schema, err) < 0 || rio_inv_u16(r, &length, err) < 0 ||
                rio_inv_take(r, length, &p, err) < 0)
                return -1;
            rio_inv_ascii(p, length, &name);
        }
        a->object_schema = schema;
        size_t index = rio_inv_add_string(a, &name);
        rio_inv_objs_push(&a->load_array, RIO_INV_STR, index);
        *str = (long)index;
        *tag = object_tag;
        return 0;
    }
    object_tag &= 0x7FFFFFFFu;
    *tag = object_tag;
    if (object_tag == 0 || object_tag >= a->load_array.count) return 0;
    const rio_inv_obj *value = &a->load_array.items[object_tag];
    if (value->kind == RIO_INV_STR) *str = (long)value->ref;
    return 0;
}

/* read_class_ref; *name receives a copy of the class name */
static int rio_inv_read_class_ref(rio_inv_archive *a, rugp_sb *name, rugp_err *err) {
    long str;
    int64_t tag;
    if (rio_inv_read_class(a, &str, &tag, err) < 0) return -1;
    if (str < 0) return rugp_fail(err, RUGP_E_VALUE, "expected class ref, got tag %lld", (long long)tag);
    rio_inv_sb_set(name, a->strings[str].data, a->strings[str].len);
    return 0;
}

/* load_type_core: returns the signature and stores the class ref */
static int rio_inv_load_type_core(rio_inv_archive *a, uint32_t *signature, rugp_sb *class_ref, rugp_err *err) {
    rio_inv_reader *r = &a->reader;
    if (rio_inv_u32(r, signature, err) < 0) return -1;
    if (*signature != RIO_INV_ICI_SIGNATURE && *signature != RIO_INV_ENCRYPTED_SIGNATURE &&
        *signature != RIO_INV_RIO_SIGNATURE && *signature != RIO_INV_OBJECT_SIGNATURE)
        return rugp_fail(err, RUGP_E_VALUE, "invalid RIO signature %08x at %llu", (unsigned)*signature,
                         (unsigned long long)(r->pos - 4));
    uint32_t version, flags;
    if (rio_inv_u16(r, &version, err) < 0) return -1;
    if (version >= 0x10 && version <= 0x3FFF) {
        if (version >= 0x11) {
            if (rio_inv_u16(r, &flags, err) < 0) return -1;
            a->field_4c = (a->field_4c & 0xFFFF) | ((uint64_t)flags << 16);
        }
    } else {
        rio_inv_unread2(r);
    }
    if (*signature == RIO_INV_ENCRYPTED_SIGNATURE) a->field_4c |= 0x0C;
    return rio_inv_read_class_ref(a, class_ref, err);
}

static int rio_inv_deserialize_node(rio_inv_archive *a, size_t node, rugp_err *err);

/* deserialize_class_list */
static int rio_inv_deserialize_class_list(rio_inv_archive *a, size_t root, rugp_err *err) {
    if (rio_inv_encrypted(a) && (a->arena[root]->flags & 0x200)) return 0;
    a->class_list_depth++;
    int result = -1;
    if (a->class_list_depth > RIO_INV_MAX_CLASS_LIST_DEPTH) {
        rugp_fail(err, RUGP_E_VALUE, "%s", "RIO class-list recursion limit exceeded");
        goto done;
    }
    int64_t count;
    if (rio_inv_count(&a->reader, &count, err) < 0) goto done;
    for (int64_t k = 0; k < count; k++) {
        if (!rio_inv_encrypted(a)) {
            rugp_fail(err, RUGP_E_RUNTIME, "%s", "unencrypted class lists are outside the supported ICI workflow");
            goto done;
        }
        size_t node = rio_inv_new_node(a, "unrefix");
        if (rio_inv_deserialize_node(a, node, err) < 0) goto done;
        a->arena[node]->parent = (long)root;
        rio_inv_nodes_append(a, node);
    }
    result = 0;
done:
    a->class_list_depth--;
    return result;
}

/* read_ctype */
static int rio_inv_read_ctype(rio_inv_archive *a, rugp_sb *name, rugp_err *err) {
    uint32_t code, u, length;
    if (rio_inv_u16(&a->reader, &code, err) < 0) return -1;
    if (code == 0x1E57) return rio_inv_read_class_ref(a, name, err);
    if (code == 0x2D6B || code == 0x2F1A) {
        const uint8_t *p;
        if (rio_inv_u16(&a->reader, &u, err) < 0 || rio_inv_u16(&a->reader, &length, err) < 0 ||
            rio_inv_take(&a->reader, length, &p, err) < 0)
            return -1;
        name->len = 0;
        rio_inv_cp932(p, length, name);
        return 0;
    }
    return rugp_fail(err, RUGP_E_RUNTIME, "ctype %04x not implemented", (unsigned)code);
}

/* deserialize_node(node, store_to_map=True) */
static int rio_inv_deserialize_node(rio_inv_archive *a, size_t node, rugp_err *err) {
    rio_inv_reader *r = &a->reader;
    uint32_t flags, u;
    int32_t i;
    rugp_sb class_ref;
    rugp_sb_init(&class_ref);
    if (rio_inv_u16(r, &flags, err) < 0) goto fail;
    if ((flags & 7) == 0) {
        if (flags & 0x8000) {
            if (rio_inv_u8(r, &u, err) < 0) goto fail;
        } else if (rio_inv_u16(r, &u, err) < 0) {
            goto fail;
        }
        if (rio_inv_read_class_ref(a, &class_ref, err) < 0) goto fail;
    } else if ((flags & 7) == 1) {
        if (rio_inv_i32(r, &i, err) < 0 || rio_inv_read_ctype(a, &class_ref, err) < 0) goto fail;
    } else {
        rugp_fail(err, RUGP_E_VALUE, "unsupported node flags %04x", (unsigned)flags);
        goto fail;
    }
    rio_inv_node *n = a->arena[node];
    n->has_class = 1;
    rio_inv_sb_set(&n->class_name, class_ref.data, class_ref.len);
    rugp_sb_free(&class_ref);
    n->schema = a->object_schema;
    n->flags = flags;
    if (flags & 8) {
        int32_t id1, id2;
        if (rio_inv_i32(r, &id1, err) < 0 || rio_inv_i32(r, &id2, err) < 0) return -1;
        if (rio_inv_encrypted(a)) {
            n->flags |= 0x100;
            rio_inv_map_setdefault(a, id1, node);
        }
        n->offset = (uint32_t)id1;
        n->size = (uint32_t)id2;
    }
    return rio_inv_deserialize_class_list(a, node, err);
fail:
    rugp_sb_free(&class_ref);
    return -1;
}

static uint32_t rio_inv_decode_offset(uint32_t offset) {
    return offset - 0xA2FB6AD1u;
}

static uint32_t rio_inv_decode_size(uint32_t size) {
    uint32_t value = size - 0xE7B5D9F8u;
    uint32_t high = value >> 13;
    return ((value - (high & 0xFFF)) << 19) | high;
}

/* read_encrypted_object: the node stored for id1, or -1 */
static long rio_inv_read_encrypted_object(rio_inv_archive *a, int32_t id1, int32_t id2) {
    long node = rio_inv_map_get(a, id1);
    if (node < 0) return -1;
    rio_inv_node *n = a->arena[node];
    n->offset = rio_inv_decode_offset((uint32_t)id1);
    n->size = rio_inv_decode_size((uint32_t)id2);
    n->decoded = 1;
    return node;
}

/* read_rio_reference(base_ref); frame is the Python frame number this call
 * would occupy. Its read_class -> Reader.u16 -> Reader._take chain needs three
 * more frames, so CPython raises RecursionError before reading anything once
 * frame + 3 exceeds the recursion limit. *out = node index or -1 (None). */
static int rio_inv_read_rio_reference(rio_inv_archive *a, const char *base_ref, int frame, long *out,
                                      rugp_err *err) {
    *out = -1;
    if (frame + 3 > RIO_INV_RECURSION_LIMIT)
        return rugp_fail(err, RUGP_E_RECURSION, "%s", "maximum recursion depth exceeded");
    rio_inv_reader *r = &a->reader;
    if (!a->field_60) {
        a->field_60 = 1;
        if (rio_inv_encrypted(a)) {
            uint32_t count;
            if (rio_inv_short_count(r, &count, err) < 0) return -1;
            for (uint32_t k = 0; k < count; k++) rio_inv_objs_push(&a->load_array, RIO_INV_NONE, 0);
        }
    }
    long str;
    int64_t tag;
    if (rio_inv_read_class(a, &str, &tag, err) < 0) return -1;
    if (str < 0) {
        if (tag < 0 || (uint64_t)tag >= a->load_array.count) return 0;
        const rio_inv_obj *value = &a->load_array.items[tag];
        if (value->kind == RIO_INV_NODE) *out = (long)value->ref;
        return 0;
    }
    uint32_t flags, u;
    int32_t id1, id2, i;
    if (rio_inv_u16(r, &flags, err) < 0) return -1;
    if (flags & 0x40) return rugp_fail(err, RUGP_E_RUNTIME, "%s", "anonymous RIO reference not implemented");
    if (!rio_inv_encrypted(a))
        return rugp_fail(err, RUGP_E_RUNTIME, "%s", "unencrypted RIO reference is outside this workflow");
    if (rio_inv_i32(r, &id1, err) < 0 || rio_inv_i32(r, &id2, err) < 0) return -1;
    long ignored;
    if (rio_inv_read_rio_reference(a, "CRio", frame + 1, &ignored, err) < 0) return -1;
    if (flags & 7) {
        if (rio_inv_i32(r, &i, err) < 0) return -1;
    } else if (flags & 0x8000) {
        if (rio_inv_u8(r, &u, err) < 0) return -1;
    } else if (rio_inv_u16(r, &u, err) < 0) {
        return -1;
    }
    long node = rio_inv_read_encrypted_object(a, id1, id2);
    if (node >= 0) rio_inv_sb_set(&a->arena[node]->name, base_ref, strlen(base_ref));
    rio_inv_objs_push(&a->load_array, node >= 0 ? RIO_INV_NODE : RIO_INV_NONE, node >= 0 ? (size_t)node : 0);
    *out = node;
    return 0;
}

/* skip_unknown1 */
static int rio_inv_skip_unknown1(rio_inv_archive *a, rugp_err *err) {
    int32_t version, i;
    if (rio_inv_i32(&a->reader, &version, err) < 0) return -1;
    if (version >= 0x1C && rio_inv_string(&a->reader, NULL, err) < 0) return -1;
    if (version >= 0x1D && (rio_inv_string(&a->reader, NULL, err) < 0 || rio_inv_string(&a->reader, NULL, err) < 0))
        return -1;
    if (version >= 0x1E && (rio_inv_i32(&a->reader, &i, err) < 0 || rio_inv_i32(&a->reader, &i, err) < 0)) return -1;
    return 0;
}

/* deserialize_relic; frame is its own Python frame number */
static int rio_inv_deserialize_relic(rio_inv_archive *a, int frame, rugp_err *err) {
    rugp_sb data;
    rugp_sb_init(&data);
    if (rio_inv_read_encrypted(a->reader.data, a->reader.len, RIO_INV_RIO_KEY, a->reader.pos, &data, err) < 0) {
        rugp_sb_free(&data);
        return -1;
    }
    rio_inv_reader saved = a->reader;
    a->reader.data = (const uint8_t *)data.data;
    a->reader.len = data.len;
    a->reader.pos = 0;
    int result = -1;
    long node;
    int32_t version;
    int f = frame + 1;
#define RIO_INV_REF(name)                                                    \
    do {                                                                     \
        if (rio_inv_read_rio_reference(a, name, f, &node, err) < 0) goto done; \
    } while (0)
    if (rio_inv_i32(&a->reader, &version, err) < 0) goto done;
    if (version >= 0x24) {
        RIO_INV_REF("CDatabaseBase");
        RIO_INV_REF("CDatabaseBase");
        RIO_INV_REF("CBoxOcean");
        RIO_INV_REF("CObjectOcean");
        RIO_INV_REF("CObjectOcean");
        RIO_INV_REF("CProcessOcean");
        if (version >= 0x25) RIO_INV_REF("CStdb");
        if (version >= 0x26) RIO_INV_REF("CRio");
        if (version >= 0x27) RIO_INV_REF("CRio");
        if (version >= 0x29) RIO_INV_REF("CRio");
        if (rio_inv_skip_unknown1(a, err) < 0) goto done;
        if (version >= 0x28) RIO_INV_REF("CRio");
    } else if (version >= 0x20) {
        RIO_INV_REF("CProcessOcean");
        RIO_INV_REF("CBoxOcean");
        RIO_INV_REF("CObjectOcean");
        RIO_INV_REF("CObjectOcean");
        RIO_INV_REF("CSoundManEx");
        if (version >= 0x23) RIO_INV_REF("CDatabaseBase");
        if (version >= 0x22) RIO_INV_REF("CDatabaseBase");
        if (version >= 0x21 && rio_inv_skip_unknown1(a, err) < 0) goto done;
    } else {
        rugp_fail(err, RUGP_E_RUNTIME, "rUGP schema %d not supported", (int)version);
        goto done;
    }
#undef RIO_INV_REF
    result = 0;
done:
    a->reader = saved;
    rugp_sb_free(&data);
    return result;
}

/* deserialize_root; frame is its own Python frame number */
static int rio_inv_deserialize_root(rio_inv_archive *a, int frame, rugp_sb *root_class, rugp_err *err) {
    rio_inv_reset_load_array(&a->load_array);
    uint32_t signature;
    if (rio_inv_load_type_core(a, &signature, root_class, err) < 0) return -1;
    size_t root = rio_inv_new_node(a, "");
    rio_inv_node *n = a->arena[root];
    n->has_class = 1;
    rio_inv_sb_set(&n->class_name, root_class->data, root_class->len);
    n->is_root = 1;
    if (signature == RIO_INV_RIO_SIGNATURE) n->flags |= 0x80;
    else if (signature == RIO_INV_ENCRYPTED_SIGNATURE) n->flags |= 0x180;
    rio_inv_objs_push(&a->load_array, RIO_INV_NODE, root);
    if (rio_inv_deserialize_class_list(a, root, err) < 0) return -1;
    if (!rio_inv_str_eq(root_class, "CrelicUnitedGameProject")) {
        rugp_sb message;
        rugp_sb_init(&message);
        rugp_sb_puts(&message, "root class not supported: ");
        rugp_sb_put(&message, root_class->data ? root_class->data : "", root_class->len);
        return rugp_fail_sb(err, RUGP_E_VALUE, &message);
    }
    return rio_inv_deserialize_relic(a, frame + 1, err);
}

/* read_cui_list; frame is its own Python frame number */
static int rio_inv_read_cui_list(rio_inv_archive *a, int frame, rugp_err *err) {
    for (;;) {
        uint32_t more;
        long node;
        if (rio_inv_u8(&a->reader, &more, err) < 0) return -1;
        if (!more) return 0;
        if (rio_inv_read_rio_reference(a, "CUI", frame + 1, &node, err) < 0) return -1;
    }
}

/* deserialize_box_ocean; frame is its own Python frame number */
static int rio_inv_deserialize_box_ocean(rio_inv_archive *a, int frame, rugp_err *err) {
    long node;
    int f = frame + 1;
#define RIO_INV_REF(name)                                                     \
    do {                                                                      \
        if (rio_inv_read_rio_reference(a, name, f, &node, err) < 0) return -1; \
    } while (0)
    RIO_INV_REF("CFrameBuffer");
    int64_t schema = a->object_schema;
    if (schema >= 17 && rio_inv_skip(&a->reader, 16, err) < 0) return -1;
    if (schema < 3)
        for (int k = 0; k < 32; k++) RIO_INV_REF("CBox");
    if (schema >= 2) {
        RIO_INV_REF("CSbm");
        if (schema < 6) {
            RIO_INV_REF("CSbm");
        } else {
            int ref_count = 15, string_count = 0;
            if (schema >= 7) {
                ref_count = 32;
                string_count = 32;
            }
            for (int k = 0; k < ref_count; k++) RIO_INV_REF("CSbm");
            for (int k = 0; k < string_count; k++)
                if (rio_inv_string(&a->reader, NULL, err) < 0) return -1;
        }
        RIO_INV_REF("CUnitedMenu");
        if (schema >= 4) {
            if (rio_inv_read_cui_list(a, f, err) < 0) return -1;
            if (schema >= 5) {
                RIO_INV_REF("CUI");
                if (rio_inv_read_cui_list(a, f, err) < 0) return -1;
            }
        }
    }
#undef RIO_INV_REF
    return 0;
}

/* read_object_from_file(node, path, physical_offset=..., extent=...); frame
 * is its own Python frame number */
static int rio_inv_read_object_from_file(rio_inv_archive *a, size_t node, const char *path, int64_t physical,
                                         uint64_t extent, int frame, rugp_err *err) {
    rugp_stat_info info;
    if (rugp_stat_py(path, &info, err) < 0) return -1;
    if (physical < 0 || (uint64_t)physical >= info.size) {
        rugp_sb message;
        rugp_sb_init(&message);
        rugp_sb_printf(&message, "object offset 0x%llX is outside volume ", (unsigned long long)physical);
        rugp_sb_puts(&message, rugp_path_name(path));
        return rugp_fail_sb(err, RUGP_E_VALUE, &message);
    }
    if (extent == 0) return rugp_fail(err, RUGP_E_VALUE, "%s", "invalid object extent 0");
    uint64_t requested = extent + 0x100 > 0x1000 ? extent + 0x100 : 0x1000;
    if (requested > RIO_INV_MAX_CHUNK_BYTES)
        return rugp_fail(err, RUGP_E_VALUE, "object read window %llu exceeds safety limit %llu",
                         (unsigned long long)requested, (unsigned long long)RIO_INV_MAX_CHUNK_BYTES);
    uint64_t available = info.size - (uint64_t)physical;
    size_t read_size = (size_t)(requested < available ? requested : available);
    FILE *file = rugp_fopen(path, "rb");
    if (!file) return rugp_oserror_errno(err, errno, path);
    uint8_t *data = (uint8_t *)rugp_xmalloc(read_size ? read_size : 1);
    size_t got = 0;
    if (rugp_fseek64(file, physical) == 0) got = fread(data, 1, read_size, file);
    fclose(file);

    rio_inv_reader saved_reader = a->reader;
    rio_inv_objs saved_load_array = a->load_array;
    int saved_field_60 = a->field_60;
    a->reader.data = data;
    a->reader.len = got;
    a->reader.pos = 0;
    memset(&a->load_array, 0, sizeof a->load_array);
    rio_inv_reset_load_array(&a->load_array);
    a->field_60 = 1;
    int result = -1;
    uint32_t first, second, u, flags, schema;
    if (rio_inv_u8(&a->reader, &first, err) < 0 || rio_inv_u8(&a->reader, &second, err) < 0 ||
        rio_inv_u8(&a->reader, &u, err) < 0)
        goto done;
    first &= 3;
    if (((second >> 6) == 2 || (second >> 6) == 3) && rio_inv_u8(&a->reader, &u, err) < 0) goto done;
    const rio_inv_node *source = a->arena[node];
    a->object_schema = source->schema;
    size_t copy = rio_inv_new_node(a, "");
    source = a->arena[node];
    rio_inv_node *obj = a->arena[copy];
    rio_inv_sb_set(&obj->name, source->name.data, source->name.len);
    obj->has_class = source->has_class;
    rio_inv_sb_set(&obj->class_name, source->class_name.data, source->class_name.len);
    obj->parent = source->parent;
    obj->flags = source->flags;
    obj->offset = source->offset;
    obj->size = source->size;
    obj->schema = source->schema;
    obj->decoded = source->decoded;
    rio_inv_objs_push(&a->load_array, RIO_INV_NODE, copy);
    if (first == 2) {
        if (rio_inv_u16(&a->reader, &flags, err) < 0) goto done;
        a->field_4c = (a->field_4c & 0xFFFF) | ((uint64_t)flags << 16);
    } else if (first == 3) {
        if (rio_inv_u16(&a->reader, &schema, err) < 0 || rio_inv_u16(&a->reader, &flags, err) < 0) goto done;
        a->object_schema = schema;
        a->field_4c = (a->field_4c & 0xFFFF) | ((uint64_t)flags << 16);
    }
    source = a->arena[node];
    if (source->has_class && rio_inv_str_eq(&source->class_name, "CBoxOcean")) {
        if (rio_inv_deserialize_box_ocean(a, frame + 1, err) < 0) goto done;
    } else if (source->has_class && rio_inv_str_eq(&source->class_name, "CStdb")) {
        if (rio_inv_string(&a->reader, NULL, err) < 0) goto done;
    } else if (!(source->has_class && rio_inv_str_eq(&source->class_name, "CObjectOcean"))) {
        rugp_sb message;
        rugp_sb_init(&message);
        rugp_sb_puts(&message, "object class not supported: ");
        if (source->has_class) rugp_sb_put(&message, source->class_name.data ? source->class_name.data : "",
                                           source->class_name.len);
        else rugp_sb_puts(&message, "None");
        rugp_fail_sb(err, RUGP_E_RUNTIME, &message);
        goto done;
    }
    for (size_t k = 0; k < a->load_array.count; k++) {
        const rio_inv_obj *loaded = &a->load_array.items[k];
        if (loaded->kind == RIO_INV_NODE && !rio_inv_nodes_contain(a, loaded->ref))
            rio_inv_nodes_append(a, loaded->ref);
    }
    result = 0;
done:
    free(a->load_array.items);
    a->reader = saved_reader;
    a->load_array = saved_load_array;
    a->field_60 = saved_field_60;
    free(data);
    return result;
}

/* ---------- build_inventory ---------- */

typedef struct rio_inv_binding {
    rugp_sb name; /* declared volume name */
    const char *path;
    uint64_t size;
} rio_inv_binding;

typedef struct rio_inv_bindings {
    rio_inv_binding *items;
    size_t count;
} rio_inv_bindings;

static void rio_inv_bind(rio_inv_bindings *b, const char *name, size_t len, const char *path) {
    for (size_t i = 0; i < b->count; i++) {
        if (b->items[i].name.len == len && (len == 0 || memcmp(b->items[i].name.data, name, len) == 0)) {
            b->items[i].path = path;
            return;
        }
    }
    b->items = (rio_inv_binding *)rugp_xrealloc(b->items, (b->count + 1) * sizeof(rio_inv_binding));
    rugp_sb_init(&b->items[b->count].name);
    rugp_sb_put(&b->items[b->count].name, name, len);
    b->items[b->count].path = path;
    b->items[b->count].size = 0;
    b->count++;
}

static const rio_inv_binding *rio_inv_binding_get(const rio_inv_bindings *b, const rugp_sb *name) {
    for (size_t i = 0; i < b->count; i++)
        if (rio_inv_sb_eq(&b->items[i].name, name)) return &b->items[i];
    return NULL;
}

static void rio_inv_bindings_free(rio_inv_bindings *b) {
    for (size_t i = 0; i < b->count; i++) rugp_sb_free(&b->items[i].name);
    free(b->items);
    memset(b, 0, sizeof *b);
}

/* _bind_volume_paths for a sequence of paths */
static int rio_inv_bind_volumes(const rio_inv_ici *info, const char *main_rio, char *const *volumes, size_t nvolumes,
                                rio_inv_bindings *out, rugp_err *err) {
    if (info->arc_count) rio_inv_bind(out, info->arcs[0].name.data ? info->arcs[0].name.data : "",
                                      info->arcs[0].name.len, main_rio);
    /* declared_by_normal: the last arc wins for equal normal names */
    rugp_sb *normals = (rugp_sb *)rugp_xcalloc(info->arc_count ? info->arc_count : 1, sizeof(rugp_sb));
    size_t *declared = (size_t *)rugp_xcalloc(info->arc_count ? info->arc_count : 1, sizeof(size_t));
    size_t distinct = 0;
    rugp_sb normal;
    rugp_sb_init(&normal);
    for (size_t i = 0; i < info->arc_count; i++) {
        rio_inv_normal_name(info->arcs[i].name.data ? info->arcs[i].name.data : "", info->arcs[i].name.len, &normal);
        size_t k = 0;
        while (k < distinct && !rio_inv_sb_eq(&normals[k], &normal)) k++;
        if (k == distinct) {
            rugp_sb_init(&normals[distinct]);
            rugp_sb_put(&normals[distinct], normal.data ? normal.data : "", normal.len);
            distinct++;
        }
        declared[k] = i;
    }
    int result = 0;
    for (size_t v = 0; v < nvolumes; v++) {
        const char *name = rugp_path_name(volumes[v]);
        rio_inv_normal_name(name, strlen(name), &normal);
        size_t k = 0;
        while (k < distinct && !rio_inv_sb_eq(&normals[k], &normal)) k++;
        if (k == distinct) {
            rugp_sb message;
            rugp_sb_init(&message);
            rugp_sb_puts(&message, "volume ");
            rugp_py_repr_str(&message, name, strlen(name));
            rugp_sb_puts(&message, " does not match a filename declared by the ICI; use an explicit name=path binding");
            rugp_fail_sb(err, RUGP_E_VALUE, &message);
            result = -1;
            break;
        }
        const rugp_sb *arc_name = &info->arcs[declared[k]].name;
        rio_inv_bind(out, arc_name->data ? arc_name->data : "", arc_name->len, volumes[v]);
    }
    rugp_sb_free(&normal);
    for (size_t k = 0; k < distinct; k++) rugp_sb_free(&normals[k]);
    free(normals);
    free(declared);
    return result;
}

/* _find_toc: *data = TOC window, *physical and *scale as returned */
static int rio_inv_find_toc(const char *main_rio, const rio_inv_ici *info, rugp_sb *data, int64_t *physical,
                            int *scale, rugp_err *err) {
    rugp_stat_info st;
    if (rugp_stat_py(main_rio, &st, err) < 0) return -1;
    FILE *file = rugp_fopen(main_rio, "rb");
    if (!file) return rugp_oserror_errno(err, errno, main_rio);
    static const int scales[4] = {1, 2, 4, 8};
    int found = 0;
    for (int k = 0; k < 4 && !found; k++) {
        int64_t candidate = (int64_t)info->toc_offset * scales[k];
        if (candidate < 0 || (uint64_t)candidate + 4 > st.size) continue;
        uint8_t word[4];
        size_t got = 0;
        if (rugp_fseek64(file, candidate) == 0) got = fread(word, 1, 4, file);
        if (got != 4) {
            fclose(file);
            return rugp_fail(err, RUGP_E_EOF, "unexpected EOF: needed 4 bytes, got %d", (int)got);
        }
        uint32_t value = (uint32_t)word[0] | ((uint32_t)word[1] << 8) | ((uint32_t)word[2] << 16) |
                         ((uint32_t)word[3] << 24);
        if (value == RIO_INV_ENCRYPTED_SIGNATURE) {
            *physical = candidate;
            *scale = scales[k];
            found = 1;
        }
    }
    if (!found) {
        fclose(file);
        return rugp_fail(err, RUGP_E_VALUE, "%s", "could not locate the encrypted RIO TOC signature");
    }
    if (info->toc_size <= 0) {
        fclose(file);
        return rugp_fail(err, RUGP_E_VALUE, "invalid ICI TOC size %d", (int)info->toc_size);
    }
    int64_t a = (int64_t)info->toc_size * *scale, b = (int64_t)info->toc_size + 0x10000;
    int64_t requested = a > b ? a : b;
    if ((uint64_t)requested > RIO_INV_MAX_CHUNK_BYTES) {
        fclose(file);
        return rugp_fail(err, RUGP_E_VALUE, "RIO TOC read window %lld exceeds safety limit %llu", (long long)requested,
                         (unsigned long long)RIO_INV_MAX_CHUNK_BYTES);
    }
    uint64_t available = st.size - (uint64_t)*physical;
    size_t read_size = (size_t)((uint64_t)requested < available ? (uint64_t)requested : available);
    data->len = 0;
    rugp_sb_reserve(data, read_size);
    size_t got = 0;
    if (rugp_fseek64(file, *physical) == 0) got = fread(data->data, 1, read_size, file);
    data->len = got;
    data->data[got] = '\0';
    fclose(file);
    return 0;
}

/* _node_offsets */
static void rio_inv_node_offsets(const rio_inv_node *node, int shift, int64_t *global_offset, uint64_t *extent) {
    uint64_t offset_units = node->offset, size = node->size;
    if ((node->flags & 0x100) && !node->decoded) {
        offset_units = rio_inv_decode_offset((uint32_t)node->offset);
        size = rio_inv_decode_size((uint32_t)node->size);
    }
    *global_offset = (int64_t)(offset_units << shift);
    *extent = size;
}

typedef struct rio_inv_location {
    long arc; /* -1: no declared volume contains the offset */
    int64_t volume_offset;
    int volume_present;
    int within_declared;
    int within_provided; /* -1 = None */
} rio_inv_location;

/* _locate_volume */
static rio_inv_location rio_inv_locate(const rio_inv_ici *info, const rio_inv_bindings *sizes, int shift,
                                       int64_t global_offset, uint64_t extent) {
    rio_inv_location location = {-1, 0, 0, 0, -1};
    for (size_t i = 0; i < info->arc_count; i++) {
        __int128 start = (__int128)info->arcs[i].offset << shift;
        __int128 end = start + info->arcs[i].size;
        if (start <= global_offset && global_offset < end) {
            int64_t local = (int64_t)(global_offset - start);
            const rio_inv_binding *actual = rio_inv_binding_get(sizes, &info->arcs[i].name);
            location.arc = (long)i;
            location.volume_offset = local;
            location.volume_present = actual != NULL;
            location.within_declared = (__int128)local + extent <= info->arcs[i].size;
            location.within_provided = actual ? ((__int128)local + extent <= (__int128)actual->size) : -1;
            return location;
        }
    }
    return location;
}

static rugp_json *rio_inv_json_i128(__int128 value) {
    if (value >= INT64_MIN && value <= INT64_MAX) return rugp_json_new_int((int64_t)value);
    rugp_json *result = rugp_json_new_int(value < 0 ? INT64_MIN : INT64_MAX);
    char digits[48];
    size_t n = 0;
    unsigned __int128 magnitude = value < 0 ? (unsigned __int128)(-(value + 1)) + 1 : (unsigned __int128)value;
    while (magnitude) {
        digits[n++] = (char)('0' + (int)(magnitude % 10));
        magnitude /= 10;
    }
    char *text = (char *)rugp_xmalloc(n + 2);
    size_t k = 0;
    if (value < 0) text[k++] = '-';
    while (n) text[k++] = digits[--n];
    text[k] = '\0';
    result->u.integer.big = text;
    return result;
}

static rugp_json *rio_inv_json_sb(const rugp_sb *value) {
    return rugp_json_new_strn(value->data ? value->data : "", value->len);
}

/* SUPPORTED_CLASSES.get(class_name or "", "other") */
static const char *rio_inv_kind(const rio_inv_node *node) {
    static const char *const names[][2] = {
        {"CRip007", "image"}, {"CRip008", "image"}, {"CRip", "image"},     {"Cr6Ti", "image"},
        {"CS5i", "image"},    {"CIcon", "image"},   {"CBg2d", "image"},    {"CRsa", "script"},
        {"CVmFunc", "script"}, {"CWaveAudio", "audio"}, {"CrelicHicompAudio", "audio"},
    };
    if (!node->has_class) return "other";
    for (size_t i = 0; i < RIO_INV_COUNT(names); i++)
        if (rio_inv_str_eq(&node->class_name, names[i][0])) return names[i][1];
    return "other";
}

/* Node.path() */
static void rio_inv_node_path(const rio_inv_archive *a, size_t index, rugp_sb *out) {
    size_t parts[4096];
    size_t count = 0;
    long cursor = (long)index;
    size_t *heap = NULL;
    size_t heap_cap = 0;
    while (cursor >= 0) {
        const rio_inv_node *node = a->arena[cursor];
        if (node->is_root || !node->has_class || !node->class_name.len || !node->name.len) break;
        if (count < RIO_INV_COUNT(parts)) {
            parts[count] = (size_t)cursor;
        } else {
            if (count - RIO_INV_COUNT(parts) == heap_cap) {
                heap_cap = heap_cap ? heap_cap * 2 : 256;
                heap = (size_t *)rugp_xrealloc(heap, heap_cap * sizeof(size_t));
            }
            heap[count - RIO_INV_COUNT(parts)] = (size_t)cursor;
        }
        count++;
        cursor = node->parent;
    }
    out->len = 0;
    for (size_t k = count; k-- > 0;) {
        size_t item = k < RIO_INV_COUNT(parts) ? parts[k] : heap[k - RIO_INV_COUNT(parts)];
        if (out->len) rugp_sb_putc(out, '/');
        rugp_sb_put(out, a->arena[item]->name.data ? a->arena[item]->name.data : "", a->arena[item]->name.len);
    }
    if (!out->data) rugp_sb_put(out, "", 0);
    free(heap);
}

typedef struct rio_inv_row {
    size_t node;
    int64_t global_offset;
    uint64_t extent;
    rugp_sb path;
    size_t order;
} rio_inv_row;

static int rio_inv_row_cmp(const void *x, const void *y) {
    const rio_inv_row *a = (const rio_inv_row *)x, *b = (const rio_inv_row *)y;
    if (a->global_offset != b->global_offset) return a->global_offset < b->global_offset ? -1 : 1;
    size_t n = a->path.len < b->path.len ? a->path.len : b->path.len;
    int c = n ? memcmp(a->path.data, b->path.data, n) : 0;
    if (c) return c;
    if (a->path.len != b->path.len) return a->path.len < b->path.len ? -1 : 1;
    return a->order < b->order ? -1 : (a->order > b->order ? 1 : 0);
}

static void rio_inv_location_json(rugp_json *row, const rio_inv_ici *info, const rio_inv_location *location) {
    if (location->arc < 0) {
        rugp_json_obj_set(row, "volume", rugp_json_new_null());
        rugp_json_obj_set(row, "volume_offset", rugp_json_new_null());
        rugp_json_obj_set(row, "volume_present", rugp_json_new_bool(0));
        rugp_json_obj_set(row, "within_declared_volume", rugp_json_new_bool(0));
        rugp_json_obj_set(row, "within_provided_volume", rugp_json_new_null());
        return;
    }
    rugp_json_obj_set(row, "volume", rio_inv_json_sb(&info->arcs[location->arc].name));
    rugp_json_obj_set(row, "volume_offset", rugp_json_new_int(location->volume_offset));
    rugp_json_obj_set(row, "volume_present", rugp_json_new_bool(location->volume_present));
    rugp_json_obj_set(row, "within_declared_volume", rugp_json_new_bool(location->within_declared));
    rugp_json_obj_set(row, "within_provided_volume", location->within_provided < 0
                                                         ? rugp_json_new_null()
                                                         : rugp_json_new_bool(location->within_provided));
}

/* _expand_box_if_needed: 0 with *warning NULL or set, or -1 */
static int rio_inv_expand_box(rio_inv_archive *a, const rio_inv_ici *info, const rio_inv_bindings *bindings,
                              int frame, char **warning, rugp_err *err) {
    *warning = NULL;
    long box = -1;
    for (size_t k = 0; k < a->load_array.count; k++) {
        const rio_inv_obj *obj = &a->load_array.items[k];
        if (obj->kind != RIO_INV_NODE) continue;
        const rio_inv_node *node = a->arena[obj->ref];
        if (strcmp(rio_inv_kind(node), "other") != 0) return 0;
    }
    for (size_t k = 0; k < a->load_array.count && box < 0; k++) {
        const rio_inv_obj *obj = &a->load_array.items[k];
        if (obj->kind == RIO_INV_NODE && a->arena[obj->ref]->has_class &&
            rio_inv_str_eq(&a->arena[obj->ref]->class_name, "CBoxOcean"))
            box = (long)obj->ref;
    }
    if (box < 0) return 0;
    int64_t global_offset;
    uint64_t extent;
    rio_inv_node_offsets(a->arena[box], a->shift, &global_offset, &extent);
    rio_inv_location location = rio_inv_locate(info, bindings, a->shift, global_offset, extent);
    const rio_inv_binding *binding = NULL;
    if (location.arc >= 0 && info->arcs[location.arc].name.len)
        binding = rio_inv_binding_get(bindings, &info->arcs[location.arc].name);
    int is_file = 0;
    if (binding) {
        is_file = rugp_is_file_py(binding->path, err);
        if (is_file < 0) return -1;
    }
    if (!binding || !is_file) {
        rugp_sb message;
        rugp_sb_init(&message);
        rugp_sb_puts(&message, "CBoxOcean is in unavailable volume ");
        if (location.arc >= 0) {
            const rugp_sb *name = &info->arcs[location.arc].name;
            rugp_py_repr_str(&message, name->data ? name->data : "", name->len);
        } else {
            rugp_sb_puts(&message, "None");
        }
        rugp_sb_puts(&message, "; nested UI entries were not expanded");
        *warning = rugp_sb_take(&message);
        return 0;
    }
    return rio_inv_read_object_from_file(a, (size_t)box, binding->path, location.volume_offset, extent, frame + 1,
                                         err);
}

int rio_build_inventory(const char *ici, const char *main_rio, char *const *volumes, size_t nvolumes,
                        int caller_frames, rugp_json **report, rugp_err *err) {
    *report = NULL;
    int frame = caller_frames + 1; /* build_inventory */
    int is_file = rugp_is_file_py(ici, err);
    if (is_file < 0) return -1;
    if (!is_file) return rugp_fail(err, RUGP_E_OS, "%s", ici);
    is_file = rugp_is_file_py(main_rio, err);
    if (is_file < 0) return -1;
    if (!is_file) return rugp_fail(err, RUGP_E_OS, "%s", main_rio);

    rio_inv_ici info;
    if (rio_inv_parse_ici(ici, &info, err) < 0) return -1;
    rio_inv_bindings bindings = {NULL, 0};
    rio_inv_archive archive;
    memset(&archive, 0, sizeof archive);
    rugp_sb toc, root_class, normal_a, normal_b;
    rugp_sb_init(&toc);
    rugp_sb_init(&root_class);
    rugp_sb_init(&normal_a);
    rugp_sb_init(&normal_b);
    rio_inv_row *rows = NULL;
    size_t row_count = 0;
    char *warning = NULL;
    int result = -1;
    if (rio_inv_bind_volumes(&info, main_rio, volumes, nvolumes, &bindings, err) < 0) goto done;
    for (size_t i = 0; i < bindings.count; i++) {
        is_file = rugp_is_file_py(bindings.items[i].path, err);
        if (is_file < 0) goto done;
        if (!is_file) {
            rugp_sb message;
            rugp_sb_init(&message);
            rugp_sb_puts(&message, "RIO volume ");
            rugp_py_repr_str(&message, bindings.items[i].name.data ? bindings.items[i].name.data : "",
                             bindings.items[i].name.len);
            rugp_sb_puts(&message, ": ");
            rugp_sb_puts(&message, bindings.items[i].path);
            rugp_fail_sb(err, RUGP_E_OS, &message);
            goto done;
        }
    }
    for (size_t i = 0; i < bindings.count; i++) {
        rugp_stat_info st;
        if (rugp_stat_py(bindings.items[i].path, &st, err) < 0) goto done;
        bindings.items[i].size = st.size;
    }

    int64_t toc_physical = 0;
    int scale = 1;
    if (rio_inv_find_toc(main_rio, &info, &toc, &toc_physical, &scale, err) < 0) goto done;
    archive.shift = scale == 1 ? 0 : scale == 2 ? 1 : scale == 4 ? 2 : 3;
    archive.reader.data = (const uint8_t *)toc.data;
    archive.reader.len = toc.len;
    archive.field_4c = 4;
    archive.object_schema = -1;
    rio_inv_reset_load_array(&archive.load_array);
    if (rio_inv_deserialize_root(&archive, frame + 1, &root_class, err) < 0) goto done;
    if (rio_inv_expand_box(&archive, &info, &bindings, frame + 1, &warning, err) < 0) goto done;

    /* decoded_nodes: unique Node objects of load_array + nodes, first occurrence order */
    unsigned char *seen = (unsigned char *)rugp_xcalloc(archive.arena_count ? archive.arena_count : 1, 1);
    rows = (rio_inv_row *)rugp_xcalloc(archive.arena_count ? archive.arena_count : 1, sizeof(rio_inv_row));
    for (size_t pass = 0; pass < 2; pass++) {
        size_t count = pass == 0 ? archive.load_array.count : archive.node_count;
        for (size_t k = 0; k < count; k++) {
            size_t node;
            if (pass == 0) {
                if (archive.load_array.items[k].kind != RIO_INV_NODE) continue;
                node = archive.load_array.items[k].ref;
            } else {
                node = archive.nodes[k];
            }
            if (seen[node]) continue;
            seen[node] = 1;
            rio_inv_row *row = &rows[row_count];
            row->node = node;
            row->order = row_count;
            rio_inv_node_offsets(archive.arena[node], archive.shift, &row->global_offset, &row->extent);
            rugp_sb_init(&row->path);
            rio_inv_node_path(&archive, node, &row->path);
            row_count++;
        }
    }
    free(seen);
    qsort(rows, row_count, sizeof(rio_inv_row), rio_inv_row_cmp);

    rugp_json *out = rugp_json_new_object();
    rugp_json_obj_set(out, "schema", rugp_json_new_str("muvluv-rugp-rio-inventory/v1"));
    rugp_json_obj_set(out, "mode", rugp_json_new_str("read_only"));
    rugp_json *source = rugp_json_new_object();
    rugp_json_obj_set(source, "ici_name", rugp_json_new_str(rugp_path_name(ici)));
    rugp_json_obj_set(source, "main_rio_name", rugp_json_new_str(rugp_path_name(main_rio)));
    rugp_json_obj_set(out, "source", source);
    rugp_json *toc_json = rugp_json_new_object();
    rugp_json_obj_set(toc_json, "offset_units", rugp_json_new_int(info.toc_offset));
    rugp_json_obj_set(toc_json, "extent_raw", rugp_json_new_int(info.toc_size));
    rugp_json_obj_set(toc_json, "physical_offset", rugp_json_new_int(toc_physical));
    rugp_json_obj_set(toc_json, "allocation_unit_bytes", rugp_json_new_int(scale));
    rugp_json_obj_set(toc_json, "shift", rugp_json_new_int(archive.shift));
    rugp_json_obj_set(out, "toc", toc_json);
    rugp_json_obj_set(out, "root_class", rio_inv_json_sb(&root_class));
    rugp_json *declared = rugp_json_new_array();
    for (size_t i = 0; i < info.arc_count; i++) {
        const rio_inv_binding *actual = rio_inv_binding_get(&bindings, &info.arcs[i].name);
        rugp_json *volume = rugp_json_new_object();
        rugp_json_obj_set(volume, "name", rio_inv_json_sb(&info.arcs[i].name));
        rugp_json_obj_set(volume, "global_offset", rio_inv_json_i128((__int128)info.arcs[i].offset << archive.shift));
        rugp_json_obj_set(volume, "offset_units", rugp_json_new_int(info.arcs[i].offset));
        rugp_json_obj_set(volume, "declared_size", rugp_json_new_int(info.arcs[i].size));
        rugp_json_obj_set(volume, "provided", rugp_json_new_bool(actual != NULL));
        rugp_json_obj_set(volume, "actual_size", actual ? rugp_json_new_int((int64_t)actual->size) : rugp_json_new_null());
        rugp_json_arr_push(declared, volume);
    }
    rugp_json_obj_set(out, "volumes", declared);
    rugp_json *nodes = rugp_json_new_array();
    for (size_t k = 0; k < row_count; k++) {
        const rio_inv_row *row = &rows[k];
        const rio_inv_node *node = archive.arena[row->node];
        rugp_json *item = rugp_json_new_object();
        rugp_json_obj_set(item, "logical_path", rio_inv_json_sb(&row->path));
        size_t slash = row->path.len;
        while (slash > 0 && row->path.data[slash - 1] != '/') slash--;
        rugp_json_obj_set(item, "logical_directory",
                          rugp_json_new_strn(row->path.data ? row->path.data : "", slash ? slash - 1 : 0));
        rugp_json_obj_set(item, "name", rio_inv_json_sb(&node->name));
        rugp_json_obj_set(item, "class", node->has_class ? rio_inv_json_sb(&node->class_name) : rugp_json_new_null());
        rugp_json_obj_set(item, "kind", rugp_json_new_str(rio_inv_kind(node)));
        rio_inv_location location = rio_inv_locate(&info, &bindings, archive.shift, row->global_offset, row->extent);
        rio_inv_location_json(item, &info, &location);
        rugp_json_obj_set(item, "global_offset", rugp_json_new_int(row->global_offset));
        rugp_json_obj_set(item, "extent", rugp_json_new_int((int64_t)row->extent));
        rugp_json_obj_set(item, "flags", rugp_json_new_int(node->flags));
        rugp_json_obj_set(item, "schema", rugp_json_new_int(node->schema));
        rugp_json_arr_push(nodes, item);
    }
    rugp_json_obj_set(out, "nodes", nodes);
    rugp_json *warnings = rugp_json_new_array();
    if (warning) rugp_json_arr_push(warnings, rugp_json_new_str(warning));
    if (info.arc_count) {
        const char *main_name = rugp_path_name(main_rio);
        rio_inv_normal_name(info.arcs[0].name.data ? info.arcs[0].name.data : "", info.arcs[0].name.len, &normal_a);
        rio_inv_normal_name(main_name, strlen(main_name), &normal_b);
        if (!rio_inv_sb_eq(&normal_a, &normal_b))
            rugp_json_arr_push(warnings, rugp_json_new_str("main RIO filename differs from the first ICI volume name; "
                                                           "it was bound by its explicit --main-rio role"));
    }
    rugp_json_obj_set(out, "warnings", warnings);
    *report = out;
    result = 0;
done:
    for (size_t k = 0; k < row_count; k++) rugp_sb_free(&rows[k].path);
    free(rows);
    free(warning);
    rugp_sb_free(&toc);
    rugp_sb_free(&root_class);
    rugp_sb_free(&normal_a);
    rugp_sb_free(&normal_b);
    rio_inv_archive_free(&archive);
    rio_inv_bindings_free(&bindings);
    rio_inv_ici_free(&info);
    return result;
}

#endif
