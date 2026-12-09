#include "crip008_decode.h"

#define RUGP_CRIP008_MAX_PIXELS (16LL * 1024 * 1024)
#define RUGP_CRIP008_TRY(expr) do { if ((expr) < 0) goto fail; } while (0)

static uint8_t rugp_crip008_table[0x1000 * 2];
static int rugp_crip008_table_ready;

/* load_crip008_code_table(): value and bit count of every 12-bit GetInt prefix. */
static void rugp_crip008_build_table(void) {
    if (rugp_crip008_table_ready) return;
    for (int index = 0; index < 0x1000; index++) {
        int value = 1, bit_count = 1, bit = 12;
        for (;;) {
            bit_count += 2;
            bit -= 1;
            value = ((index >> ((unsigned)bit & 0x1F)) & 1) + value * 2;
            bit -= 1;
            if (((index >> ((unsigned)bit & 0x1F)) & 1) == 0) break;
        }
        if (bit_count >= 0x0E) value >>= 1;
        rugp_crip008_table[index * 2] = (uint8_t)value;
        rugp_crip008_table[index * 2 + 1] = (uint8_t)bit_count;
    }
    rugp_crip008_table_ready = 1;
}

int rugp_crip008_parse_header(const uint8_t *data, size_t len, rugp_crip008_header *out, rugp_err *err) {
    if (len < 0x29) return rugp_fail(err, RUGP_E_VALUE, "CRip008 header is truncated");
    if (data[0] != 0x00 || data[1] != 0x04 || data[2] != 0x45)
        return rugp_fail(err, RUGP_E_VALUE, "not a CRip008 resource: magic=%02x%02x%02x", data[0], data[1], data[2]);
    rugp_crip008_header h;
    uint8_t flags = data[0x16];
    h.width = rugp_le16(data + 0x06);
    h.height = rugp_le16(data + 0x08);
    h.x_offset = (int16_t)rugp_le16(data + 0x0A);
    h.y_offset = (int16_t)rugp_le16(data + 0x0C);
    h.draw_width = rugp_le16(data + 0x0E);
    h.draw_height = rugp_le16(data + 0x10);
    h.kind = data[0x12];
    h.depth = data[0x13];
    h.header_version = rugp_le16(data + 0x14);
    h.compress_flags = flags;
    h.b_bits = data[0x17];
    h.g_bits = data[0x18];
    h.r_bits = data[0x19];
    h.predict_green = (flags & 0x01) != 0;
    h.predict_red_blue = (flags & 0x02) != 0;
    h.flag7 = (flags & 0x04) != 0;
    h.flag8 = (flags & 0x08) != 0;
    h.flag_c = (flags & 0x10) != 0;
    h.payload_start = RUGP_CRIP008_PAYLOAD_START;
    h.payload_length = rugp_le32(data + 0x1D);
    *out = h;
    return 0;
}

rugp_json *rugp_crip008_header_json(const rugp_crip008_header *h) {
    rugp_json *o = rugp_json_new_object();
    rugp_json_obj_set(o, "width", rugp_json_new_int(h->width));
    rugp_json_obj_set(o, "height", rugp_json_new_int(h->height));
    rugp_json_obj_set(o, "x_offset", rugp_json_new_int(h->x_offset));
    rugp_json_obj_set(o, "y_offset", rugp_json_new_int(h->y_offset));
    rugp_json_obj_set(o, "draw_width", rugp_json_new_int(h->draw_width));
    rugp_json_obj_set(o, "draw_height", rugp_json_new_int(h->draw_height));
    rugp_json_obj_set(o, "kind", rugp_json_new_int(h->kind));
    rugp_json_obj_set(o, "depth", rugp_json_new_int(h->depth));
    rugp_json_obj_set(o, "header_version", rugp_json_new_int(h->header_version));
    rugp_json_obj_set(o, "compress_flags", rugp_json_new_int(h->compress_flags));
    rugp_json_obj_set(o, "b_bits", rugp_json_new_int(h->b_bits));
    rugp_json_obj_set(o, "g_bits", rugp_json_new_int(h->g_bits));
    rugp_json_obj_set(o, "r_bits", rugp_json_new_int(h->r_bits));
    rugp_json_obj_set(o, "predict_green", rugp_json_new_bool(h->predict_green));
    rugp_json_obj_set(o, "predict_red_blue", rugp_json_new_bool(h->predict_red_blue));
    rugp_json_obj_set(o, "flag7", rugp_json_new_bool(h->flag7));
    rugp_json_obj_set(o, "flag8", rugp_json_new_bool(h->flag8));
    rugp_json_obj_set(o, "flag_c", rugp_json_new_bool(h->flag_c));
    rugp_json_obj_set(o, "payload_start", rugp_json_new_int(h->payload_start));
    rugp_json_obj_set(o, "payload_length", rugp_json_new_int(h->payload_length));
    return o;
}

/* ---------- NativeMsbBitReader ---------- */

typedef struct rugp_crip008_bits {
    const uint8_t *data;
    size_t pos;
    size_t end;
    uint64_t bit_position;
    uint64_t total_bits;
    int64_t bits_left;
    uint32_t bits;
} rugp_crip008_bits;

static void rugp_crip008_bits_init(rugp_crip008_bits *b, const uint8_t *data, size_t len) {
    b->data = data;
    b->pos = 0;
    b->end = len;
    b->bit_position = 0;
    b->total_bits = (uint64_t)len * 8u;
    b->bits_left = 32;
    b->bits = 0;
    for (int shift = 24; shift >= 0; shift -= 8) {
        uint32_t value = b->pos < b->end ? data[b->pos] : 0;
        if (b->pos < b->end) b->pos++;
        b->bits |= value << shift;
    }
}

static void rugp_crip008_refill(rugp_crip008_bits *b) {
    if (b->bits_left > 24) return;
    int64_t shift = 24 - b->bits_left;
    int64_t count = (shift >> 3) + 1;
    b->bits_left += count * 8;
    while (count) {
        if (b->pos < b->end) {
            b->bits |= (uint32_t)b->data[b->pos] << ((unsigned)shift & 0x1F);
            b->pos++;
        }
        shift -= 8;
        count--;
    }
}

static int rugp_crip008_consume(rugp_crip008_bits *b, int64_t bit_count, rugp_err *err) {
    uint64_t remaining = b->total_bits - b->bit_position;
    if ((uint64_t)bit_count > remaining)
        return rugp_fail(err, RUGP_E_VALUE, "CRip008 payload ended while decoding: need %lld bits with %llu remaining",
                         (long long)bit_count, (unsigned long long)remaining);
    b->bit_position += (uint64_t)bit_count;
    b->bits = (uint32_t)((uint64_t)b->bits << ((unsigned)bit_count & 0x1F));
    b->bits_left -= bit_count;
    rugp_crip008_refill(b);
    return 0;
}

static int rugp_crip008_bit(rugp_crip008_bits *b, int *out, rugp_err *err) {
    *out = (b->bits & 0x80000000u) ? 1 : 0;
    return rugp_crip008_consume(b, 1, err);
}

static int rugp_crip008_read_int(rugp_crip008_bits *b, int64_t *out, rugp_err *err) {
    if (!(b->bits & 0x80000000u)) {
        *out = 1;
        return rugp_crip008_consume(b, 1, err);
    }
    unsigned index = (b->bits >> 19) & 0xFFF;
    int64_t value = rugp_crip008_table[index * 2];
    int64_t bit_count = rugp_crip008_table[index * 2 + 1];
    if (bit_count < 0x0E) {
        *out = value;
        return rugp_crip008_consume(b, bit_count, err);
    }
    if (rugp_crip008_consume(b, 13, err) < 0) return -1;
    index = (b->bits >> 20) & 0xFFF;
    int64_t low_value = rugp_crip008_table[index * 2];
    int64_t extra_bits = (int64_t)rugp_crip008_table[index * 2 + 1] - 1;
    int64_t shift = extra_bits >> 1;
    /* Python int "|": a negative low part keeps its infinite two's complement. */
    *out = (value * ((int64_t)1 << shift)) | (low_value - ((int64_t)1 << shift));
    return rugp_crip008_consume(b, extra_bits, err);
}

static int rugp_crip008_read_signed(rugp_crip008_bits *b, int64_t *out, rugp_err *err) {
    if (!(b->bits & 0x80000000u)) {
        *out = 0;
        return rugp_crip008_consume(b, 1, err);
    }
    int sign = (b->bits & 0x40000000u) != 0;
    if (rugp_crip008_consume(b, 2, err) < 0) return -1;
    int64_t value;
    if (rugp_crip008_read_int(b, &value, err) < 0) return -1;
    *out = sign ? -value : value;
    return 0;
}

static int rugp_crip008_validate_padding(const rugp_crip008_bits *b, rugp_err *err) {
    uint64_t remaining = b->total_bits - b->bit_position;
    if (remaining > 7)
        return rugp_fail(err, RUGP_E_VALUE, "excess CRip008 payload padding: %llu bits", (unsigned long long)remaining);
    for (uint64_t position = b->bit_position; position < b->total_bits; position++)
        if (b->data[position >> 3] & (1u << (7 - (position & 7))))
            return rugp_fail(err, RUGP_E_VALUE, "CRip008 payload padding contains a set bit at payload bit %llu",
                             (unsigned long long)position);
    return 0;
}

/* ---------- pixel helpers ---------- */

static int64_t rugp_crip008_i32(int64_t value) {
    uint32_t word = (uint32_t)(uint64_t)value;
    return word & 0x80000000u ? (int64_t)word - 0x100000000LL : (int64_t)word;
}

static int64_t rugp_crip008_floor_shift(int64_t value, unsigned n) {
    return value >= 0 ? value >> n : -((-value + ((int64_t)1 << n) - 1) >> n);
}

static int64_t rugp_crip008_clamp_relative(int64_t value, int64_t current, int64_t maximum) {
    int64_t low = -current, high = maximum - current;
    return value < low ? low : value > high ? high : value;
}

static uint32_t rugp_crip008_pixel_from_delta(int64_t delta, int64_t baseline) {
    if (rugp_crip008_i32(delta) == 0) return 0x80000000u;
    return 0x80000000u | ((uint32_t)(uint64_t)(baseline + rugp_crip008_i32(delta)) & 0x00FFFFFFu);
}

static void rugp_crip008_put(uint8_t *out, uint32_t pixel) {
    out[0] = (uint8_t)pixel;
    out[1] = (uint8_t)(pixel >> 8);
    out[2] = (uint8_t)(pixel >> 16);
    out[3] = (uint8_t)(pixel >> 24);
}

/* validate_crip008_decode_profile */
static int rugp_crip008_validate_profile(const rugp_crip008_header *h, rugp_err *err) {
    if (h->kind != 2 && h->kind != 3) return rugp_fail(err, RUGP_E_VALUE, "unsupported CRip008 kind: %lld", (long long)h->kind);
    if (h->width <= 0 || h->height <= 0)
        return rugp_fail(err, RUGP_E_VALUE, "CRip008 canvas must be positive: %lldx%lld", (long long)h->width,
                         (long long)h->height);
    if (h->width * h->height > RUGP_CRIP008_MAX_PIXELS)
        return rugp_fail(err, RUGP_E_VALUE,
                         "CRip008 canvas exceeds the review decoder safety limit: %lldx%lld > %lld pixels",
                         (long long)h->width, (long long)h->height, (long long)RUGP_CRIP008_MAX_PIXELS);
    if (h->payload_length <= 0) return rugp_fail(err, RUGP_E_VALUE, "CRip008 payload length must be positive");
    if (h->header_version != 0 && h->header_version != 0x81)
        return rugp_fail(err, RUGP_E_VALUE, "unsupported CRip008 header version: %lld", (long long)h->header_version);
    if (h->compress_flags & ~(int64_t)0x07)
        return rugp_fail(err, RUGP_E_VALUE, "unsupported CRip008 compression flags: 0x%02llX",
                         (unsigned long long)h->compress_flags);
    if (h->kind == 2) {
        if (h->depth != 3 && h->depth != 6)
            return rugp_fail(err, RUGP_E_VALUE, "unsupported CRip008 kind=2 depth: %lld", (long long)h->depth);
        if (h->x_offset != 0 || h->y_offset != 0 || (h->draw_width != 0 && h->draw_width != h->width) ||
            (h->draw_height != 0 && h->draw_height != h->height))
            return rugp_fail(err, RUGP_E_VALUE, "CRip008 kind=2 requires a full-canvas draw rectangle");
    } else if (h->depth != 3) {
        return rugp_fail(err, RUGP_E_VALUE, "unsupported CRip008 kind=3 depth: %lld", (long long)h->depth);
    }
    return 0;
}

/* Common prologue of both native decoders. */
static int rugp_crip008_prologue(size_t payload_len, const rugp_crip008_header *h, rugp_err *err) {
    if (rugp_crip008_validate_profile(h, err) < 0) return -1;
    if ((int64_t)payload_len != h->payload_length)
        return rugp_fail(err, RUGP_E_VALUE, "CRip008 payload length mismatch: %llu != %lld",
                         (unsigned long long)payload_len, (long long)h->payload_length);
    const char *names[3] = {"b_bits", "g_bits", "r_bits"};
    int64_t values[3] = {h->b_bits, h->g_bits, h->r_bits};
    for (int i = 0; i < 3; i++)
        if (values[i] < 1 || values[i] > 8)
            return rugp_fail(err, RUGP_E_VALUE, "unsupported %s: %lld", names[i], (long long)values[i]);
    rugp_crip008_build_table();
    return 0;
}

static int rugp_crip008_kind2(rugp_crip008_bits *bits, const rugp_crip008_header *h, uint8_t *output, rugp_err *err) {
    int64_t width = h->width, height = h->height;
    uint32_t *previous_row = (uint32_t *)rugp_xcalloc((size_t)width, sizeof(uint32_t));
    unsigned b_shift = (unsigned)(8 - h->b_bits), g_shift = (unsigned)(16 - h->g_bits), r_shift = (unsigned)(24 - h->r_bits);
    int64_t max_b = 0xFF >> b_shift, max_g = 0xFF >> (8 - h->g_bits), max_r = 0xFF >> (8 - h->r_bits);
    int64_t baseline = ((int64_t)(0xFF >> h->r_bits) << 16) | ((int64_t)(0xFF >> h->g_bits) << 8) | (0xFF >> h->b_bits);
    int green_shift_mode = 0;
    if (h->b_bits == 6 && h->g_bits == 7 && h->r_bits == 6) green_shift_mode = 1;
    else if (h->b_bits == 6 && h->g_bits == 8 && h->r_bits == 6) green_shift_mode = 2;

    for (int64_t y = 0; y < height; y++) {
        int64_t row_delta = 0, x = 0;
        while (x < width) {
            int64_t literal_count;
            RUGP_CRIP008_TRY(rugp_crip008_read_int(bits, &literal_count, err));
            if (literal_count < 0 || literal_count > width - x) {
                rugp_fail(err, RUGP_E_VALUE, "literal run %lld exceeds row remainder %lld at y=%lld x=%lld",
                          (long long)literal_count, (long long)(width - x), (long long)y, (long long)x);
                goto fail;
            }
            int64_t green_acc = 0;
            for (int64_t i = 0; i < literal_count; i++) {
                int bit;
                RUGP_CRIP008_TRY(rugp_crip008_bit(bits, &bit, err));
                if (bit) {
                    uint32_t low = previous_row[x] & 0x00FFFFFFu;
                    green_acc = 0;
                    row_delta = low == 0 ? 0 : rugp_crip008_i32((int64_t)low - baseline);
                } else {
                    int64_t raw_g, b_inc, r_inc;
                    RUGP_CRIP008_TRY(rugp_crip008_read_signed(bits, &raw_g, err));
                    RUGP_CRIP008_TRY(rugp_crip008_read_signed(bits, &b_inc, err));
                    RUGP_CRIP008_TRY(rugp_crip008_read_signed(bits, &r_inc, err));
                    uint32_t word = (uint32_t)(uint64_t)row_delta;
                    int64_t current_g = (word & 0x0000FF00u) >> g_shift;
                    int64_t green = raw_g + rugp_crip008_clamp_relative(green_acc, current_g, max_g);
                    green_acc = green;
                    int64_t green_pred = green_shift_mode == 1   ? rugp_crip008_floor_shift(green, 1)
                                         : green_shift_mode == 2 ? rugp_crip008_floor_shift(green, 2)
                                                                 : green;
                    int64_t b_base = green_pred, r_base = green_pred;
                    if (h->predict_red_blue) {
                        int64_t current_b = (word & 0x000000FFu) >> b_shift;
                        int64_t current_r = (word & 0x00FF0000u) >> r_shift;
                        b_base = rugp_crip008_clamp_relative(green_pred, current_b, max_b);
                        r_base = rugp_crip008_clamp_relative(green_pred, current_r, max_r);
                    }
                    row_delta = rugp_crip008_i32(row_delta + (b_base + b_inc) * ((int64_t)1 << b_shift) +
                                                 green * ((int64_t)1 << g_shift) +
                                                 (r_base + r_inc) * ((int64_t)1 << r_shift));
                }
                uint32_t pixel = rugp_crip008_pixel_from_delta(row_delta, baseline);
                rugp_crip008_put(output + ((size_t)y * (size_t)width + (size_t)x) * 4u, pixel);
                previous_row[x] = pixel;
                x++;
            }
            if (x >= width) break;
            int64_t repeat_count;
            RUGP_CRIP008_TRY(rugp_crip008_read_int(bits, &repeat_count, err));
            if (repeat_count < 0 || repeat_count > width - x) {
                rugp_fail(err, RUGP_E_VALUE, "repeat run %lld exceeds row remainder %lld at y=%lld x=%lld",
                          (long long)repeat_count, (long long)(width - x), (long long)y, (long long)x);
                goto fail;
            }
            uint32_t pixel = rugp_crip008_pixel_from_delta(row_delta, baseline);
            for (int64_t i = 0; i < repeat_count; i++) {
                rugp_crip008_put(output + ((size_t)y * (size_t)width + (size_t)x) * 4u, pixel);
                previous_row[x] = pixel;
                x++;
            }
        }
    }
    free(previous_row);
    return rugp_crip008_validate_padding(bits, err);
fail:
    free(previous_row);
    return -1;
}

/* apply_crip008_rgb_delta */
static void rugp_crip008_rgb_delta(int64_t *rgb, int64_t *green_acc, int64_t raw_g, int64_t b_inc, int64_t r_inc,
                                   const rugp_crip008_header *h) {
    unsigned b_shift = (unsigned)(8 - h->b_bits), g_shift = (unsigned)(16 - h->g_bits), r_shift = (unsigned)(24 - h->r_bits);
    int64_t max_b = 0xFF >> b_shift, max_g = 0xFF >> (8 - h->g_bits), max_r = 0xFF >> (8 - h->r_bits);
    uint32_t word = (uint32_t)(uint64_t)*rgb;
    int64_t current_g = (word & 0x0000FF00u) >> g_shift;
    int64_t green = raw_g + rugp_crip008_clamp_relative(*green_acc, current_g, max_g);
    int64_t current_b = (word & 0x000000FFu) >> b_shift;
    int64_t b_base = rugp_crip008_clamp_relative(green, current_b, max_b);
    int64_t current_r = (word & 0x00FF0000u) >> r_shift;
    int64_t r_base = rugp_crip008_clamp_relative(green, current_r, max_r);
    *rgb = rugp_crip008_i32(*rgb + (b_base + b_inc) * ((int64_t)1 << b_shift) + green * ((int64_t)1 << g_shift) +
                            (r_base + r_inc) * ((int64_t)1 << r_shift));
    *green_acc = green;
}

static int rugp_crip008_kind3(rugp_crip008_bits *bits, const rugp_crip008_header *h, uint8_t *output,
                              int64_t decode_width, int64_t decode_height, rugp_err *err) {
    int64_t width = h->width;
    int64_t *line_buf = (int64_t *)rugp_xcalloc((size_t)decode_width, sizeof(int64_t));
    int64_t baseline = ((int64_t)(0xFF >> h->r_bits) << 16) | ((int64_t)(0xFF >> h->g_bits) << 8) | (0xFF >> h->b_bits);
    for (int64_t y = 0; y < decode_height; y++) {
        int64_t alpha = 0, rgb = 0, green_acc = 0, repeat_count = 0, chunk_size = 0, x = 0;
        int repeat = 1;
        while (x < decode_width) {
            if (chunk_size == 0) {
                int64_t delta;
                RUGP_CRIP008_TRY(rugp_crip008_read_signed(bits, &delta, err));
                alpha += delta;
                if (alpha < 0 || alpha > 32) {
                    rugp_fail(err, RUGP_E_VALUE, "CRip008 kind=3 alpha out of range: %lld at y=%lld x=%lld",
                              (long long)alpha, (long long)y, (long long)x);
                    goto fail;
                }
                if (alpha == 0 || alpha == 32) {
                    RUGP_CRIP008_TRY(rugp_crip008_read_int(bits, &chunk_size, err));
                    if (chunk_size < 0 || chunk_size > decode_width - x) {
                        rugp_fail(err, RUGP_E_VALUE, "alpha chunk %lld exceeds row remainder %lld at y=%lld x=%lld",
                                  (long long)chunk_size, (long long)(decode_width - x), (long long)y, (long long)x);
                        goto fail;
                    }
                }
            }
            if (alpha != 0) {
                if (alpha == 32) chunk_size -= 1;
                if (repeat_count == 0) {
                    RUGP_CRIP008_TRY(rugp_crip008_read_int(bits, &repeat_count, err));
                    repeat = !repeat;
                    green_acc = 0;
                    if (repeat_count < 0 || repeat_count > decode_width - x) {
                        rugp_fail(err, RUGP_E_VALUE, "repeat segment %lld exceeds row remainder %lld at y=%lld x=%lld",
                                  (long long)repeat_count, (long long)(decode_width - x), (long long)y, (long long)x);
                        goto fail;
                    }
                }
                repeat_count -= 1;
                if (!repeat) {
                    int bit;
                    RUGP_CRIP008_TRY(rugp_crip008_bit(bits, &bit, err));
                    if (bit) {
                        rgb = line_buf[x];
                        green_acc = 0;
                    } else {
                        int64_t raw_g, b_inc, r_inc;
                        RUGP_CRIP008_TRY(rugp_crip008_read_signed(bits, &raw_g, err));
                        RUGP_CRIP008_TRY(rugp_crip008_read_signed(bits, &b_inc, err));
                        RUGP_CRIP008_TRY(rugp_crip008_read_signed(bits, &r_inc, err));
                        rugp_crip008_rgb_delta(&rgb, &green_acc, raw_g, b_inc, r_inc, h);
                    }
                }
                uint32_t pixel = (uint32_t)(uint64_t)(baseline + rugp_crip008_i32(rgb)) & 0x00FFFFFFu;
                pixel |= alpha == 32 ? 0x80000000u : ((uint32_t)alpha << 26) & 0xFF000000u;
                size_t out = ((size_t)(h->y_offset + y) * (size_t)width + (size_t)(h->x_offset + x)) * 4u;
                rugp_crip008_put(output + out, pixel);
                line_buf[x] = rgb;
                x++;
            } else {
                x += chunk_size;
                chunk_size = 0;
            }
        }
    }
    free(line_buf);
    return rugp_crip008_validate_padding(bits, err);
fail:
    free(line_buf);
    return -1;
}

/* round((alpha + 3) * 0xFF / 0x80) with round-half-even; the quotient is exact in binary. */
static uint8_t rugp_crip008_review_alpha(unsigned alpha) {
    if (alpha == 0) return 0;
    if (alpha >= 0x80) return 0xFF;
    unsigned scaled = (alpha + 3) * 0xFF, quotient = scaled / 0x80, remainder = scaled % 0x80;
    if (remainder > 0x40 || (remainder == 0x40 && (quotient & 1))) quotient++;
    return (uint8_t)(quotient > 0xFF ? 0xFF : quotient);
}

/* native_crip008_to_rgba, in place. */
static void rugp_crip008_to_rgba(uint8_t *pixels, size_t len) {
    uint8_t alpha_map[256];
    for (unsigned a = 0; a < 256; a++) alpha_map[a] = rugp_crip008_review_alpha(a);
    for (size_t i = 0; i + 4 <= len; i += 4) {
        uint8_t c0 = pixels[i], c1 = pixels[i + 1], c2 = pixels[i + 2];
        pixels[i] = c2;
        pixels[i + 1] = c0;
        pixels[i + 2] = c1;
        pixels[i + 3] = alpha_map[pixels[i + 3]];
    }
}

int rugp_crip008_decode_rgba(const uint8_t *payload, size_t len, const rugp_crip008_header *h, uint8_t **rgba,
                             size_t *rgba_len, rugp_err *err) {
    *rgba = NULL;
    *rgba_len = 0;
    if (rugp_crip008_prologue(len, h, err) < 0) return -1;
    rugp_crip008_bits bits;
    rugp_crip008_bits_init(&bits, payload, len);
    int64_t decode_width = h->width, decode_height = h->height;
    if (h->kind == 3) {
        decode_width = h->draw_width ? h->draw_width : h->width;
        decode_height = h->draw_height ? h->draw_height : h->height;
        if (decode_width <= 0 || decode_height <= 0 || h->x_offset < 0 || h->y_offset < 0 ||
            h->x_offset + decode_width > h->width || h->y_offset + decode_height > h->height)
            return rugp_fail(err, RUGP_E_VALUE,
                             "CRip008 kind=3 draw rect is outside canvas: canvas=%lldx%lld rect=(%lld,%lld) %lldx%lld",
                             (long long)h->width, (long long)h->height, (long long)h->x_offset, (long long)h->y_offset,
                             (long long)decode_width, (long long)decode_height);
    }
    size_t size = (size_t)h->width * (size_t)h->height * 4u;
    uint8_t *output = (uint8_t *)calloc(size, 1);
    if (!output) return rugp_fail(err, RUGP_E_MEMORY, "%s", "");
    int status = h->kind == 2 ? rugp_crip008_kind2(&bits, h, output, err)
                              : rugp_crip008_kind3(&bits, h, output, decode_width, decode_height, err);
    if (status < 0) {
        free(output);
        return -1;
    }
    rugp_crip008_to_rgba(output, size);
    *rgba = output;
    *rgba_len = size;
    return 0;
}

#undef RUGP_CRIP008_TRY
