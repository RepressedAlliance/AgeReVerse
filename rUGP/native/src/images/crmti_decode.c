#include "crmti_decode.h"

#define RUGP_CRMTI_MAX_LEVELS 16
#define RUGP_CRMTI_MAX_PIXELS 16777216LL
#define RUGP_CRMTI_CHILD_HEADER_SIZE 18
#define RUGP_CRMTI_STANDALONE_HEADER 20
#define RUGP_CRMTI_STANDALONE_META 0x0707070Fu
#define RUGP_CRMTI_TRY(expr) do { if ((expr) < 0) goto fail; } while (0)

typedef struct rugp_crmt_layout {
    uint8_t prefix[4];
    size_t count_offset;
    uint8_t wrapper[4];
} rugp_crmt_layout;

/* CRMT_LAYOUTS: the five parent layouts of the PF/PM census, in table order. */
static const rugp_crmt_layout rugp_crmt_layouts[] = {
    {{0x80, 0x04, 0x02, 0x05}, 0x2D, {0x0A, 0x80, 0x40, 0xC0}},
    {{0x80, 0x04, 0x02, 0x05}, 0x40, {0x0C, 0x80, 0x40, 0xC0}},
    {{0x80, 0x04, 0x02, 0x05}, 0x53, {0x0E, 0x80, 0x40, 0xC0}},
    {{0x80, 0x04, 0x02, 0x06}, 0x40, {0x0D, 0x80, 0x40, 0xC0}},
    {{0x80, 0x04, 0x02, 0x06}, 0x53, {0x0F, 0x80, 0x40, 0xC0}},
};

/* profile_for(meta): returns the colour step (1 << (8 - bits)); sets *lsb_first. */
static int rugp_crmti_profile(uint32_t meta, int64_t *step, int *lsb_first, rugp_err *err) {
    unsigned flags = meta & 0xFF, red = (meta >> 8) & 0xFF, green = (meta >> 16) & 0xFF, blue = (meta >> 24) & 0xFF;
    if (!(red == green && green == blue && red >= 5 && red <= 7))
        return rugp_fail(err, RUGP_E_VALUE, "unsupported CRmti RGB precision profile 0x%08X", (unsigned)meta);
    if (flags != 0x07 && flags != 0x0F)
        return rugp_fail(err, RUGP_E_VALUE, "unsupported CRmti codec flags in profile 0x%08X", (unsigned)meta);
    *step = (int64_t)1 << (8 - red);
    *lsb_first = (flags & 8) != 0;
    return 0;
}

int rugp_crmt_parse(const uint8_t *record, size_t len, rugp_crmti_level **levels, size_t *count,
                    size_t *trailer_offset, rugp_err *err) {
    *levels = NULL;
    *count = 0;
    int known_prefix = 0;
    const rugp_crmt_layout *match = NULL;
    size_t matches = 0;
    for (size_t i = 0; i < sizeof rugp_crmt_layouts / sizeof rugp_crmt_layouts[0]; i++) {
        const rugp_crmt_layout *layout = &rugp_crmt_layouts[i];
        if (len < 4 || memcmp(record, layout->prefix, 4) != 0) continue;
        known_prefix = 1;
        size_t wrapper_offset = layout->count_offset + 1;
        if (wrapper_offset + 4 > len) continue;
        uint8_t n = record[layout->count_offset];
        if (n >= 1 && n <= RUGP_CRMTI_MAX_LEVELS && memcmp(record + wrapper_offset, layout->wrapper, 4) == 0) {
            if (!matches) match = layout;
            matches++;
        }
    }
    if (!known_prefix) return rugp_fail(err, RUGP_E_VALUE, "CRmt prefix mismatch");
    if (!matches) return rugp_fail(err, RUGP_E_VALUE, "CRmt record has no audited child-table layout");
    if (matches != 1) return rugp_fail(err, RUGP_E_VALUE, "CRmt record has an ambiguous child-table layout");
    size_t n = record[match->count_offset], cursor = match->count_offset + 1;
    rugp_crmti_level *out = (rugp_crmti_level *)rugp_xcalloc(n, sizeof *out);
    for (size_t index = 0; index < n; index++) {
        if (cursor + 4 > len) {
            rugp_fail(err, RUGP_E_VALUE, "CRmti child %llu wrapper is truncated", (unsigned long long)index);
            goto fail;
        }
        if (memcmp(record + cursor, match->wrapper, 4) != 0) {
            rugp_fail(err, RUGP_E_VALUE, "CRmti child %llu wrapper mismatch at 0x%llX", (unsigned long long)index,
                      (unsigned long long)cursor);
            goto fail;
        }
        size_t header = cursor + 4;
        if (header + RUGP_CRMTI_CHILD_HEADER_SIZE > len) {
            rugp_fail(err, RUGP_E_VALUE, "CRmti child %llu header is truncated", (unsigned long long)index);
            goto fail;
        }
        rugp_crmti_level *level = &out[index];
        level->index = (int64_t)index;
        level->width = rugp_le16(record + header);
        level->height = rugp_le16(record + header + 2);
        level->meta = rugp_le32(record + header + 4);
        level->blob_length = rugp_le32(record + header + 8);
        level->decoded_size_hint = rugp_le32(record + header + 12);
        level->active_row_count = rugp_le16(record + header + 16);
        size_t blob_offset = header + RUGP_CRMTI_CHILD_HEADER_SIZE;
        uint64_t blob_end = (uint64_t)blob_offset + (uint64_t)level->blob_length;
        if (level->width <= 0 || level->height <= 0) {
            rugp_fail(err, RUGP_E_VALUE, "invalid CRmti size %lldx%lld", (long long)level->width, (long long)level->height);
            goto fail;
        }
        if (level->width * level->height > RUGP_CRMTI_MAX_PIXELS) {
            rugp_fail(err, RUGP_E_VALUE, "CRmti canvas exceeds %lld pixels", RUGP_CRMTI_MAX_PIXELS);
            goto fail;
        }
        if (level->active_row_count > level->height) {
            rugp_fail(err, RUGP_E_VALUE, "CRmti active row count exceeds height");
            goto fail;
        }
        if (level->blob_length <= 0) {
            rugp_fail(err, RUGP_E_VALUE, "CRmti child %llu has an empty blob", (unsigned long long)index);
            goto fail;
        }
        if (blob_end > len) {
            rugp_fail(err, RUGP_E_VALUE, "CRmti child %llu blob is truncated", (unsigned long long)index);
            goto fail;
        }
        int64_t step;
        int lsb_first;
        RUGP_CRMTI_TRY(rugp_crmti_profile(level->meta, &step, &lsb_first, err));
        level->blob = record + blob_offset;
        cursor = (size_t)blob_end;
    }
    *levels = out;
    *count = n;
    *trailer_offset = cursor;
    return 0;
fail:
    free(out);
    return -1;
}

/* ---------- CrmtiBitReader ---------- */

typedef struct rugp_crmti_bits {
    const uint8_t *data;
    uint64_t nbits;
    uint64_t pos;
    int lsb_first;
} rugp_crmti_bits;

static int rugp_crmti_bit(rugp_crmti_bits *b, int64_t *out, rugp_err *err) {
    if (b->pos >= b->nbits)
        return rugp_fail(err, RUGP_E_VALUE, "CRmti bitstream ended at bit %llu of %llu", (unsigned long long)b->pos,
                         (unsigned long long)b->nbits);
    unsigned bit_index = (unsigned)(b->pos & 7);
    if (!b->lsb_first) bit_index = 7 - bit_index;
    *out = (b->data[b->pos >> 3] >> bit_index) & 1;
    b->pos++;
    return 0;
}

/* CrmtiBitReader.signed (wide = 0) or _read_signed_wide (wide = 1). */
static int rugp_crmti_signed(rugp_crmti_bits *b, int wide, int64_t *out, rugp_err *err) {
    int64_t bit, value = 1;
    if (rugp_crmti_bit(b, &bit, err) < 0) return -1;
    if (!bit) {
        *out = 0;
        return 0;
    }
    int64_t negative;
    if (rugp_crmti_bit(b, &negative, err) < 0) return -1;
    int limit = wide || !b->lsb_first ? 31 : 6;
    for (int i = 0; i < limit; i++) {
        if (rugp_crmti_bit(b, &bit, err) < 0) return -1;
        if (!bit) {
            *out = negative ? -value : value;
            return 0;
        }
        if (rugp_crmti_bit(b, &bit, err) < 0) return -1;
        value = (value << 1) | bit;
    }
    if (wide) return rugp_fail(err, RUGP_E_VALUE, "CRmti wide signed code exceeds 31 continuation pairs");
    if (b->lsb_first) {
        *out = negative ? -value : value;
        return 0;
    }
    return rugp_fail(err, RUGP_E_VALUE, "CRmti MSB-first signed code exceeds 31 continuation pairs");
}

static int rugp_crmti_unsigned(rugp_crmti_bits *b, int64_t *out, rugp_err *err) {
    int64_t bit, value = 1;
    if (rugp_crmti_bit(b, &bit, err) < 0) return -1;
    if (!bit) {
        *out = 0;
        return 0;
    }
    for (int i = 0; i < 31; i++) {
        if (rugp_crmti_bit(b, &bit, err) < 0) return -1;
        value = (value << 1) | bit;
        if (rugp_crmti_bit(b, &bit, err) < 0) return -1;
        if (!bit) {
            *out = value - 1;
            return 0;
        }
    }
    return rugp_fail(err, RUGP_E_VALUE, "CRmti unsigned code exceeds 31 continuation pairs");
}

/* ---------- decode_level ---------- */

static int64_t rugp_crmti_clamp8(int64_t value) {
    return value < 0 ? 0 : value > 255 ? 255 : value;
}

static int64_t rugp_crmti_floordiv(int64_t a, int64_t b) {
    int64_t q = a / b;
    return (a % b != 0 && a < 0) ? q - 1 : q;
}

typedef struct rugp_crmti_rows {
    int64_t *start;
    int64_t *end;
} rugp_crmti_rows;

/* read_active_ranges */
static int rugp_crmti_ranges(rugp_crmti_bits *b, const rugp_crmti_level *level, rugp_crmti_rows *rows, rugp_err *err) {
    rows->start = (int64_t *)rugp_xcalloc((size_t)level->height, sizeof(int64_t));
    rows->end = (int64_t *)rugp_xcalloc((size_t)level->height, sizeof(int64_t));
    if (level->active_row_count > level->height)
        return rugp_fail(err, RUGP_E_VALUE, "CRmti active row count exceeds height");
    int64_t span = 0, start = 0, delta;
    for (int64_t y = 0; y < level->active_row_count; y++) {
        if (rugp_crmti_signed(b, 1, &delta, err) < 0) return -1;
        span += delta;
        int64_t row_start = 0, row_end = 0;
        if (span == 0) {
            start = 0;
        } else {
            if (rugp_crmti_signed(b, 1, &delta, err) < 0) return -1;
            start += delta;
            row_start = start;
            row_end = start + span;
        }
        if (!(0 <= row_start && row_start <= row_end && row_end <= level->width))
            return rugp_fail(err, RUGP_E_VALUE, "CRmti active range (%lld, %lld) is outside width %lld at row %lld",
                             (long long)row_start, (long long)row_end, (long long)level->width, (long long)y);
        rows->start[y] = row_start;
        rows->end[y] = row_end;
    }
    return 0;
}

static void rugp_crmti_put(uint8_t *output, int64_t width, int64_t x, int64_t y, int64_t r, int64_t g, int64_t b,
                           int64_t alpha) {
    uint8_t *p = output + ((size_t)y * (size_t)width + (size_t)x) * 4u;
    /* RioX predictor variables reach the renderer in native B,G,R order. */
    p[0] = (uint8_t)b;
    p[1] = (uint8_t)g;
    p[2] = (uint8_t)r;
    p[3] = (uint8_t)alpha;
}

#define RUGP_CRMTI_ALPHA(code) ((code) == 32 ? 255 : (code) * 8)

int rugp_crmti_decode_level(const rugp_crmti_level *level, rugp_crmti_result *result, rugp_err *err) {
    memset(result, 0, sizeof *result);
    int64_t step;
    int lsb_first;
    if (rugp_crmti_profile(level->meta, &step, &lsb_first, err) < 0) return -1;
    int64_t mask = 0xFF & ~(step - 1), width = level->width, height = level->height;
    rugp_crmti_bits bits = {level->blob, (uint64_t)level->blob_length * 8u, 0, lsb_first};
    rugp_crmti_rows rows = {NULL, NULL};
    uint8_t *output = NULL, *previous = NULL;
    rugp_crmti_stats *s = &result->stats;
    RUGP_CRMTI_TRY(rugp_crmti_ranges(&bits, level, &rows, err));
    size_t size = (size_t)width * (size_t)height * 4u;
    output = (uint8_t *)calloc(size, 1);
    if (!output) {
        rugp_fail(err, RUGP_E_MEMORY, "%s", "");
        goto fail;
    }
    previous = (uint8_t *)rugp_xcalloc((size_t)width, 3);
    for (int64_t y = 0; y < height; y++) {
        int64_t start = rows.start[y], end = rows.end[y];
        int64_t r = 0, g = 0, b = 0, alpha_code = 0, previous_dg = 0, alpha_remaining = 0, frame_remaining = 0;
        int64_t x = start, v;
        int frame_mode_repeat = 1;
        s->active_pixels += end - start;
        if (end > start) s->active_rows++;
        while (x < end) {
            alpha_remaining -= 1;
            if (alpha_remaining < 0) {
                RUGP_CRMTI_TRY(rugp_crmti_signed(&bits, 0, &v, err));
                alpha_code += v;
                if (!(0 <= alpha_code && alpha_code <= 32)) {
                    rugp_fail(err, RUGP_E_VALUE, "CRmti alpha code %lld outside 0..32 at mip=%lld, y=%lld, x=%lld",
                              (long long)alpha_code, (long long)level->index, (long long)y, (long long)x);
                    goto fail;
                }
                if (alpha_code == 0) {
                    RUGP_CRMTI_TRY(rugp_crmti_unsigned(&bits, &v, err));
                    int64_t count = v + 1;
                    if (count > end - x) {
                        rugp_fail(err, RUGP_E_VALUE,
                                  "CRmti transparent run %lld exceeds row remainder %lld at mip=%lld, y=%lld, x=%lld",
                                  (long long)count, (long long)(end - x), (long long)level->index, (long long)y,
                                  (long long)x);
                        goto fail;
                    }
                    x += count;
                    s->transparent_pixels += count;
                    continue;
                }
                if (alpha_code == 32) RUGP_CRMTI_TRY(rugp_crmti_unsigned(&bits, &alpha_remaining, err));
            }
            frame_remaining -= 1;
            if (frame_remaining < 0) {
                frame_mode_repeat = !frame_mode_repeat;
                RUGP_CRMTI_TRY(rugp_crmti_unsigned(&bits, &frame_remaining, err));
                previous_dg = 0;
            }
            uint8_t *above = previous + (size_t)x * 3u;
            if (frame_mode_repeat) {
                if (alpha_remaining < frame_remaining) {
                    rugp_crmti_put(output, width, x, y, r, g, b, RUGP_CRMTI_ALPHA(alpha_code));
                    above[0] = (uint8_t)r;
                    above[1] = (uint8_t)g;
                    above[2] = (uint8_t)b;
                    x++;
                    s->repeated_pixels++;
                } else {
                    if (frame_remaining > 0) alpha_remaining -= frame_remaining;
                    int64_t count = frame_remaining + 1;
                    if (count > end - x) {
                        rugp_fail(err, RUGP_E_VALUE,
                                  "CRmti repeat frame %lld exceeds row remainder %lld at mip=%lld, y=%lld, x=%lld",
                                  (long long)count, (long long)(end - x), (long long)level->index, (long long)y,
                                  (long long)x);
                        goto fail;
                    }
                    int64_t alpha = RUGP_CRMTI_ALPHA(alpha_code);
                    for (int64_t i = 0; i < count; i++) {
                        rugp_crmti_put(output, width, x, y, r, g, b, alpha);
                        uint8_t *cell = previous + (size_t)x * 3u;
                        cell[0] = (uint8_t)r;
                        cell[1] = (uint8_t)g;
                        cell[2] = (uint8_t)b;
                        x++;
                    }
                    s->repeated_pixels += count;
                    frame_remaining = 0;
                }
                continue;
            }
            RUGP_CRMTI_TRY(rugp_crmti_bit(&bits, &v, err));
            if (v) {
                r = above[0];
                g = above[1];
                b = above[2];
                previous_dg = 0;
                s->copied_from_above++;
            } else {
                int64_t prediction = rugp_crmti_clamp8(g + previous_dg * step) - g;
                if (prediction < -128) prediction += 256;
                if (prediction > 127) prediction -= 256;
                RUGP_CRMTI_TRY(rugp_crmti_signed(&bits, 0, &v, err));
                previous_dg = rugp_crmti_floordiv(prediction, step) + v;
                previous_dg = previous_dg < -128 ? -128 : previous_dg > 127 ? 127 : previous_dg;
                r = rugp_crmti_clamp8(r + previous_dg * step);
                g = rugp_crmti_clamp8(g + previous_dg * step);
                b = rugp_crmti_clamp8(b + previous_dg * step);
                RUGP_CRMTI_TRY(rugp_crmti_signed(&bits, 0, &v, err));
                r = rugp_crmti_clamp8(r + v * step) & mask;
                RUGP_CRMTI_TRY(rugp_crmti_signed(&bits, 0, &v, err));
                b = rugp_crmti_clamp8(b + v * step) & mask;
                g &= mask;
                s->delta_pixels++;
            }
            rugp_crmti_put(output, width, x, y, r, g, b, RUGP_CRMTI_ALPHA(alpha_code));
            above[0] = (uint8_t)r;
            above[1] = (uint8_t)g;
            above[2] = (uint8_t)b;
            x++;
        }
    }
    for (uint64_t position = bits.pos; position < bits.nbits; position++) {
        unsigned bit_index = (unsigned)(position & 7);
        if (!lsb_first) bit_index = 7 - bit_index;
        if ((level->blob[position >> 3] >> bit_index) & 1) {
            rugp_fail(err, RUGP_E_VALUE, "CRmti non-zero padding at mip %lld, payload bit %llu", (long long)level->index,
                      (unsigned long long)position);
            goto fail;
        }
    }
    s->consumed_bits = (int64_t)bits.pos;
    s->payload_bits = (int64_t)bits.nbits;
    s->zero_padding_bits = (int64_t)(bits.nbits - bits.pos);
    free(rows.start);
    free(rows.end);
    free(previous);
    result->rgba = output;
    result->rgba_len = size;
    return 0;
fail:
    free(rows.start);
    free(rows.end);
    free(previous);
    free(output);
    memset(result, 0, sizeof *result);
    return -1;
}

void rugp_crmti_result_free(rugp_crmti_result *result) {
    free(result->rgba);
    result->rgba = NULL;
    result->rgba_len = 0;
}

rugp_json *rugp_crmti_stats_json(const rugp_crmti_stats *s) {
    rugp_json *o = rugp_json_new_object();
    rugp_json_obj_set(o, "active_rows", rugp_json_new_int(s->active_rows));
    rugp_json_obj_set(o, "active_pixels", rugp_json_new_int(s->active_pixels));
    rugp_json_obj_set(o, "transparent_pixels", rugp_json_new_int(s->transparent_pixels));
    rugp_json_obj_set(o, "repeated_pixels", rugp_json_new_int(s->repeated_pixels));
    rugp_json_obj_set(o, "copied_from_above", rugp_json_new_int(s->copied_from_above));
    rugp_json_obj_set(o, "delta_pixels", rugp_json_new_int(s->delta_pixels));
    rugp_json_obj_set(o, "consumed_bits", rugp_json_new_int(s->consumed_bits));
    rugp_json_obj_set(o, "payload_bits", rugp_json_new_int(s->payload_bits));
    rugp_json_obj_set(o, "zero_padding_bits", rugp_json_new_int(s->zero_padding_bits));
    return o;
}

/* ---------- standalone schema-1 CRmti (crmti_record.py) ---------- */

int rugp_crmti_standalone_level(const uint8_t *record, size_t len, rugp_crmti_level *level, rugp_err *err) {
    if (!(len > RUGP_CRMTI_STANDALONE_HEADER && len <= (size_t)(256u * 1024u * 1024u)))
        return rugp_fail(err, RUGP_E_VALUE, "standalone CRmti extent outside supported bounds");
    if (record[0] != 0x00 || record[1] != 0x01)
        return rugp_fail(err, RUGP_E_VALUE, "unsupported standalone CRmti compact header");
    memset(level, 0, sizeof *level);
    level->width = rugp_le16(record + 2);
    level->height = rugp_le16(record + 4);
    level->meta = rugp_le32(record + 6);
    level->blob_length = rugp_le32(record + 10);
    level->decoded_size_hint = rugp_le32(record + 14);
    level->active_row_count = rugp_le16(record + 18);
    level->blob = record + RUGP_CRMTI_STANDALONE_HEADER;
    if (level->width <= 0 || level->height <= 0)
        return rugp_fail(err, RUGP_E_VALUE, "invalid standalone CRmti dimensions");
    if (level->width * level->height > RUGP_CRMTI_MAX_PIXELS)
        return rugp_fail(err, RUGP_E_VALUE, "standalone CRmti canvas exceeds pixel safety limit");
    if (level->meta != RUGP_CRMTI_STANDALONE_META)
        return rugp_fail(err, RUGP_E_VALUE, "unsupported standalone CRmti channel profile");
    if (level->active_row_count > level->height)
        return rugp_fail(err, RUGP_E_VALUE, "standalone CRmti active row count exceeds height");
    if (level->blob_length <= 0) return rugp_fail(err, RUGP_E_VALUE, "standalone CRmti blob is empty");
    if ((uint64_t)RUGP_CRMTI_STANDALONE_HEADER + (uint64_t)level->blob_length != (uint64_t)len)
        return rugp_fail(err, RUGP_E_VALUE, "standalone CRmti declared blob does not exactly fill the record extent");
    return 0;
}

#undef RUGP_CRMTI_ALPHA
#undef RUGP_CRMTI_TRY
