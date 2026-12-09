#include "cr6ti_decode.h"


#define RUGP_CR6TI_MAX_ZERO_PADDING_BITS 15
#define RUGP_CR6TI_TRY(expr) do { if ((expr) < 0) goto fail; } while (0)

typedef struct rugp_cr6ti_bits {
    const uint8_t *data;
    uint64_t nbits;
    uint64_t pos;
} rugp_cr6ti_bits;

static int rugp_cr6ti_bit(rugp_cr6ti_bits *bits, int64_t *out, rugp_err *err) {
    if (bits->pos >= bits->nbits) {
        return rugp_fail(err, RUGP_E_VALUE, "Cr6Ti bitstream ended at bit %llu of %llu",
                         (unsigned long long)bits->pos, (unsigned long long)bits->nbits);
    }
    *out = (bits->data[bits->pos >> 3] >> (bits->pos & 7)) & 1;
    bits->pos++;
    return 0;
}

static int rugp_cr6ti_signed(rugp_cr6ti_bits *bits, int64_t *out, rugp_err *err) {
    int64_t bit, sign, value = 1;
    if (rugp_cr6ti_bit(bits, &bit, err) < 0) return -1;
    if (!bit) {
        *out = 0;
        return 0;
    }
    if (rugp_cr6ti_bit(bits, &bit, err) < 0) return -1;
    sign = bit ? -1 : 1;
    for (int i = 0; i < 6; i++) {
        if (rugp_cr6ti_bit(bits, &bit, err) < 0) return -1;
        if (!bit) {
            *out = sign * value;
            return 0;
        }
        if (rugp_cr6ti_bit(bits, &bit, err) < 0) return -1;
        value = (value << 1) | bit;
    }
    *out = sign * value;
    return 0;
}

static int rugp_cr6ti_unsigned(rugp_cr6ti_bits *bits, int64_t *out, rugp_err *err) {
    int64_t bit, value = 1;
    if (rugp_cr6ti_bit(bits, &bit, err) < 0) return -1;
    if (!bit) {
        *out = 0;
        return 0;
    }
    for (int i = 0; i < 31; i++) {
        if (rugp_cr6ti_bit(bits, &bit, err) < 0) return -1;
        value = (value << 1) | bit;
        if (rugp_cr6ti_bit(bits, &bit, err) < 0) return -1;
        if (!bit) {
            *out = value - 1;
            return 0;
        }
    }
    return rugp_fail(err, RUGP_E_VALUE, "Cr6Ti unsigned code exceeds 31 continuation pairs");
}

static int rugp_cr6ti_validate_zero_padding(const rugp_cr6ti_bits *bits, rugp_err *err) {
    uint64_t remaining = bits->nbits - bits->pos;
    if (remaining > RUGP_CR6TI_MAX_ZERO_PADDING_BITS) {
        return rugp_fail(err, RUGP_E_VALUE, "Cr6Ti decoder left %llu bits; expected at most %d alignment bits",
                         (unsigned long long)remaining, RUGP_CR6TI_MAX_ZERO_PADDING_BITS);
    }
    for (uint64_t pos = bits->pos; pos < bits->nbits; pos++) {
        if ((bits->data[pos >> 3] >> (pos & 7)) & 1) {
            return rugp_fail(err, RUGP_E_VALUE, "Cr6Ti padding contains a set bit at payload bit %llu",
                             (unsigned long long)pos);
        }
    }
    return 0;
}

static int64_t rugp_cr6ti_clamp8(int64_t value) {
    return value < 0 ? 0 : value > 255 ? 255 : value;
}

static int64_t rugp_cr6ti_clamp_i8(int64_t value) {
    return value < -128 ? -128 : value > 127 ? 127 : value;
}

/* Python floor division by a positive divisor. */
static int64_t rugp_cr6ti_floordiv(int64_t a, int64_t b) {
    int64_t q = a / b;
    if (a % b != 0 && a < 0) q--;
    return q;
}

static void rugp_cr6ti_put_rgba(uint8_t *output, int64_t width, int64_t x, int64_t y, int64_t r, int64_t g,
                           int64_t b, int64_t a) {
    uint8_t *p = output + ((size_t)y * (size_t)width + (size_t)x) * 4;
    /* Native predictor r/g/b reach the renderer as b,g,r. */
    p[0] = (uint8_t)b;
    p[1] = (uint8_t)g;
    p[2] = (uint8_t)r;
    p[3] = (uint8_t)a;
}

static int rugp_cr6ti_decode_kind2(rugp_cr6ti_bits *bits, const rugp_cr6ti_header *header, uint8_t *rect, rugp_err *err) {
    int64_t width = header->draw_width, height = header->draw_height;
    uint8_t *previous = (uint8_t *)rugp_xcalloc((size_t)width, 3);
    int64_t v;
    for (int64_t y = 0; y < height; y++) {
        int64_t r = 0, g = 0, b = 0, dg = 0, x = 0;
        while (x < width) {
            RUGP_CR6TI_TRY(rugp_cr6ti_unsigned(bits, &v, err));
            int64_t literal_count = v + 1;
            if (literal_count > width - x) {
                rugp_fail(err, RUGP_E_VALUE, "Cr6Ti literal run %lld exceeds row remainder %lld at y=%lld, x=%lld",
                          (long long)literal_count, (long long)(width - x), (long long)y, (long long)x);
                goto fail;
            }
            for (int64_t i = 0; i < literal_count; i++) {
                RUGP_CR6TI_TRY(rugp_cr6ti_bit(bits, &v, err));
                uint8_t *above = previous + (size_t)x * 3;
                if (v) {
                    r = above[0];
                    g = above[1];
                    b = above[2];
                    dg = 0;
                } else {
                    int64_t prediction = rugp_cr6ti_clamp8(g + dg * 2) - g;
                    RUGP_CR6TI_TRY(rugp_cr6ti_signed(bits, &v, err));
                    dg = rugp_cr6ti_clamp_i8(v + rugp_cr6ti_floordiv(prediction, 2));
                    r = rugp_cr6ti_clamp8(r + dg * 2);
                    g = rugp_cr6ti_clamp8(g + dg * 2);
                    b = rugp_cr6ti_clamp8(b + dg * 2);
                    RUGP_CR6TI_TRY(rugp_cr6ti_signed(bits, &v, err));
                    r = rugp_cr6ti_clamp8(r + v * 2);
                    RUGP_CR6TI_TRY(rugp_cr6ti_signed(bits, &v, err));
                    b = rugp_cr6ti_clamp8(b + v * 2);
                }
                above[0] = (uint8_t)r;
                above[1] = (uint8_t)g;
                above[2] = (uint8_t)b;
                rugp_cr6ti_put_rgba(rect, width, x, y, r, g, b, 0xFF);
                x++;
            }
            if (x == width) continue;
            RUGP_CR6TI_TRY(rugp_cr6ti_unsigned(bits, &v, err));
            int64_t repeat_count = v + 1;
            if (repeat_count > width - x) {
                rugp_fail(err, RUGP_E_VALUE, "Cr6Ti repeat run %lld exceeds row remainder %lld at y=%lld, x=%lld",
                          (long long)repeat_count, (long long)(width - x), (long long)y, (long long)x);
                goto fail;
            }
            for (int64_t i = 0; i < repeat_count; i++) {
                uint8_t *above = previous + (size_t)x * 3;
                above[0] = (uint8_t)r;
                above[1] = (uint8_t)g;
                above[2] = (uint8_t)b;
                rugp_cr6ti_put_rgba(rect, width, x, y, r, g, b, 0xFF);
                x++;
            }
            dg = 0;
        }
    }
    free(previous);
    return rugp_cr6ti_validate_zero_padding(bits, err);
fail:
    free(previous);
    return -1;
}

static void rugp_cr6ti_kind3_pixel(uint8_t *rect, uint8_t *previous, int64_t width, int64_t x, int64_t y, int64_t r,
                              int64_t g, int64_t b, int64_t alpha_code) {
    int64_t alpha = alpha_code == 32 ? 0xFF : alpha_code * 8;
    rugp_cr6ti_put_rgba(rect, width, x, y, r, g, b, alpha);
    uint8_t *above = previous + (size_t)x * 3;
    above[0] = (uint8_t)r;
    above[1] = (uint8_t)g;
    above[2] = (uint8_t)b;
}

static int rugp_cr6ti_decode_kind3(rugp_cr6ti_bits *bits, const rugp_cr6ti_header *header, uint8_t *rect, rugp_err *err) {
    int64_t width = header->draw_width, height = header->draw_height;
    uint8_t *previous = (uint8_t *)rugp_xcalloc((size_t)width, 3);
    int64_t v;
    for (int64_t y = 0; y < height; y++) {
        int64_t r = 0, g = 0, b = 0, alpha_code = 0, dg = 0;
        int64_t alpha_remaining = 0, frame_remaining = 0, x = 0;
        int frame_mode = 1;
        while (x < width) {
            alpha_remaining -= 1;
            if (alpha_remaining < 0) {
                RUGP_CR6TI_TRY(rugp_cr6ti_signed(bits, &v, err));
                alpha_code += v;
                if (!(alpha_code >= 0 && alpha_code <= 32)) {
                    rugp_fail(err, RUGP_E_VALUE, "Cr6Ti alpha code %lld is invalid at y=%lld, x=%lld",
                              (long long)alpha_code, (long long)y, (long long)x);
                    goto fail;
                }
                if (alpha_code == 0) {
                    RUGP_CR6TI_TRY(rugp_cr6ti_unsigned(bits, &v, err));
                    int64_t transparent_count = v + 1;
                    if (transparent_count > width - x) {
                        rugp_fail(err, RUGP_E_VALUE,
                                  "transparent run %lld exceeds row remainder %lld at y=%lld, x=%lld",
                                  (long long)transparent_count, (long long)(width - x), (long long)y, (long long)x);
                        goto fail;
                    }
                    x += transparent_count;
                    continue;
                }
                if (alpha_code == 32) RUGP_CR6TI_TRY(rugp_cr6ti_unsigned(bits, &alpha_remaining, err));
            }

            frame_remaining -= 1;
            if (frame_remaining < 0) {
                frame_mode = !frame_mode;
                RUGP_CR6TI_TRY(rugp_cr6ti_unsigned(bits, &frame_remaining, err));
                dg = 0;
            }

            if (frame_mode) {
                if (alpha_remaining < frame_remaining) {
                    rugp_cr6ti_kind3_pixel(rect, previous, width, x, y, r, g, b, alpha_code);
                    x++;
                } else {
                    if (frame_remaining > 0) alpha_remaining -= frame_remaining;
                    int64_t run = frame_remaining + 1;
                    if (run > width - x) {
                        rugp_fail(err, RUGP_E_VALUE, "frame run %lld exceeds row remainder %lld at y=%lld, x=%lld",
                                  (long long)run, (long long)(width - x), (long long)y, (long long)x);
                        goto fail;
                    }
                    for (int64_t i = 0; i < run; i++) {
                        rugp_cr6ti_kind3_pixel(rect, previous, width, x, y, r, g, b, alpha_code);
                        x++;
                    }
                    frame_remaining = 0;
                }
            } else {
                RUGP_CR6TI_TRY(rugp_cr6ti_bit(bits, &v, err));
                if (v) {
                    uint8_t *above = previous + (size_t)x * 3;
                    r = above[0];
                    g = above[1];
                    b = above[2];
                    rugp_cr6ti_kind3_pixel(rect, previous, width, x, y, r, g, b, alpha_code);
                    x++;
                    dg = 0;
                } else {
                    int64_t prediction = rugp_cr6ti_clamp8(g + dg * 2) - g;
                    if (prediction < -128) prediction += 256;
                    if (prediction > 127) prediction -= 256;
                    RUGP_CR6TI_TRY(rugp_cr6ti_signed(bits, &v, err));
                    dg = rugp_cr6ti_clamp_i8(rugp_cr6ti_floordiv(prediction, 2) + v);
                    r = rugp_cr6ti_clamp8(r + dg * 2);
                    g = rugp_cr6ti_clamp8(g + dg * 2);
                    b = rugp_cr6ti_clamp8(b + dg * 2);
                    RUGP_CR6TI_TRY(rugp_cr6ti_signed(bits, &v, err));
                    r = rugp_cr6ti_clamp8(r + v * 2) & 0xFE;
                    RUGP_CR6TI_TRY(rugp_cr6ti_signed(bits, &v, err));
                    b = rugp_cr6ti_clamp8(b + v * 2) & 0xFE;
                    g &= 0xFE;
                    rugp_cr6ti_kind3_pixel(rect, previous, width, x, y, r, g, b, alpha_code);
                    x++;
                }
            }
        }
    }
    free(previous);
    return rugp_cr6ti_validate_zero_padding(bits, err);
fail:
    free(previous);
    return -1;
}

int rugp_cr6ti_parse_standard_record(const uint8_t *record, size_t len, rugp_cr6ti_header *out, rugp_err *err) {
    rugp_cr6ti_header h;
    if (len < RUGP_CR6TI_HEADER_SIZE + RUGP_CR6TI_TRAILER_SIZE) {
        return rugp_fail(err, RUGP_E_VALUE, "standard Cr6Ti record is truncated");
    }
    if (record[0] != 0x00 || record[1] != 0x04 || record[2] != 0x45) {
        return rugp_fail(err, RUGP_E_VALUE, "not an AGES image object: magic=%02x%02x%02x", record[0], record[1],
                         record[2]);
    }
    h.width = rugp_le16(record + 0x06);
    h.height = rugp_le16(record + 0x08);
    h.x_offset = (int16_t)rugp_le16(record + 0x0A);
    h.y_offset = (int16_t)rugp_le16(record + 0x0C);
    h.draw_width = rugp_le16(record + 0x0E) ? rugp_le16(record + 0x0E) : h.width;
    h.draw_height = rugp_le16(record + 0x10) ? rugp_le16(record + 0x10) : h.height;
    h.kind = record[0x12];
    h.depth = record[0x13];
    h.flags = record[0x16];
    h.payload_length = rugp_le32(record + 0x20);
    h.header_size = RUGP_CR6TI_HEADER_SIZE;
    h.trailer_size = RUGP_CR6TI_TRAILER_SIZE;

    if (h.width <= 0 || h.height <= 0) {
        return rugp_fail(err, RUGP_E_VALUE, "invalid Cr6Ti canvas: %lldx%lld", (long long)h.width,
                         (long long)h.height);
    }
    if (h.kind != 2 && h.kind != 3) {
        return rugp_fail(err, RUGP_E_VALUE, "unsupported standard Cr6Ti kind: %lld", (long long)h.kind);
    }
    if (h.draw_width <= 0 || h.draw_height <= 0 || h.x_offset < 0 || h.y_offset < 0 ||
        h.x_offset + h.draw_width > h.width || h.y_offset + h.draw_height > h.height) {
        return rugp_fail(err, RUGP_E_VALUE,
                         "Cr6Ti draw rectangle is outside its canvas: canvas=%lldx%lld, rect=(%lld,%lld) %lldx%lld",
                         (long long)h.width, (long long)h.height, (long long)h.x_offset, (long long)h.y_offset,
                         (long long)h.draw_width, (long long)h.draw_height);
    }
    if (h.payload_length <= 0) return rugp_fail(err, RUGP_E_VALUE, "Cr6Ti payload length at 0x20 is zero");
    int64_t exact_extent = h.header_size + h.payload_length + h.trailer_size;
    if ((int64_t)len != exact_extent) {
        return rugp_fail(err, RUGP_E_VALUE,
                         "record extent %llu does not equal the standard Cr6Ti formula 0x2c + %lld + 2 = %lld",
                         (unsigned long long)len, (long long)h.payload_length, (long long)exact_extent);
    }
    if (record[len - 2] != 0 || record[len - 1] != 0) {
        return rugp_fail(err, RUGP_E_VALUE, "standard Cr6Ti trailer is %02x%02x, not 0000", record[len - 2],
                         record[len - 1]);
    }
    *out = h;
    return 0;
}

int rugp_cr6ti_decode_standard_record(const uint8_t *record, size_t len, rugp_cr6ti_result *out, rugp_err *err) {
    rugp_cr6ti_header h;
    memset(out, 0, sizeof *out);
    if (rugp_cr6ti_parse_standard_record(record, len, &h, err) < 0) return -1;
    rugp_cr6ti_bits bits = {record + RUGP_CR6TI_HEADER_SIZE, (uint64_t)h.payload_length * 8u, 0};
    size_t rect_len = (size_t)h.draw_width * (size_t)h.draw_height * 4u;
    uint8_t *rect = (uint8_t *)calloc(rect_len, 1);
    if (!rect) return rugp_fail(err, RUGP_E_MEMORY, "%s", ""); /* MemoryError */
    int status = h.kind == 2 ? rugp_cr6ti_decode_kind2(&bits, &h, rect, err) : rugp_cr6ti_decode_kind3(&bits, &h, rect, err);
    if (status < 0) {
        free(rect);
        return -1;
    }
    size_t canvas_len = (size_t)h.width * (size_t)h.height * 4u;
    uint8_t *canvas;
    if (h.x_offset == 0 && h.y_offset == 0 && h.draw_width == h.width && h.draw_height == h.height) {
        canvas = rect;
    } else {
        canvas = (uint8_t *)calloc(canvas_len, 1);
        if (!canvas) {
            free(rect);
            return rugp_fail(err, RUGP_E_MEMORY, "%s", "");
        }
        size_t row_size = (size_t)h.draw_width * 4u;
        for (int64_t y = 0; y < h.draw_height; y++) {
            size_t target = ((size_t)(h.y_offset + y) * (size_t)h.width + (size_t)h.x_offset) * 4u;
            memcpy(canvas + target, rect + (size_t)y * row_size, row_size);
        }
        free(rect);
    }
    out->header = h;
    out->rgba = canvas;
    out->rgba_len = canvas_len;
    return 0;
}

void rugp_cr6ti_result_free(rugp_cr6ti_result *result) {
    free(result->rgba);
    result->rgba = NULL;
    result->rgba_len = 0;
}

#undef RUGP_CR6TI_TRY

