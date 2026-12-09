#include "crip007_decode.h"


#define RUGP_CRIP007_PAYLOAD_LENGTH_OFFSET 0x20
#define RUGP_CRIP007_COMPRESS_Q_OFFSET 0x16
#define RUGP_CRIP007_PRED_FLAG_OFFSET 0x19
#define RUGP_CRIP007_B_BITS_OFFSET 0x1A
#define RUGP_CRIP007_G_BITS_OFFSET 0x1B
#define RUGP_CRIP007_R_BITS_OFFSET 0x1C
#define RUGP_CRIP007_TRY(expr) do { if ((expr) < 0) goto fail; } while (0)

int rugp_crip007_parse_legacy_record(const uint8_t *record, size_t len, rugp_crip007_header *out, rugp_err *err) {
    rugp_crip007_header h;
    if (len < RUGP_CRIP007_HEADER_SIZE) {
        return rugp_fail(err, RUGP_E_VALUE, "record is shorter than the 0x28-byte header");
    }
    if (record[0] != 0x00 || record[1] != 0x04 || record[2] != 0x45) {
        return rugp_fail(err, RUGP_E_VALUE, "record signature is not 00 04 45");
    }
    h.width = rugp_le16(record + 0x06);
    h.height = rugp_le16(record + 0x08);
    h.draw_width = rugp_le16(record + 0x0E);
    h.draw_height = rugp_le16(record + 0x10);
    h.kind = record[0x12];
    h.payload_length = rugp_le32(record + RUGP_CRIP007_PAYLOAD_LENGTH_OFFSET);
    if (h.width <= 0 || h.height <= 0 || h.draw_width <= 0 || h.draw_height <= 0) {
        return rugp_fail(err, RUGP_E_VALUE, "record dimensions are invalid");
    }
    if (h.width != h.draw_width || h.height != h.draw_height) {
        return rugp_fail(err, RUGP_E_VALUE, "scoped encoder requires a full-canvas record");
    }
    if (h.kind != 2) {
        return rugp_fail(err, RUGP_E_VALUE, "scoped encoder requires opaque kind 2, got %lld", (long long)h.kind);
    }
    if ((int64_t)RUGP_CRIP007_HEADER_SIZE + h.payload_length != (int64_t)len) {
        return rugp_fail(err, RUGP_E_VALUE, "legacy record extent is not exactly 0x28 + payload length");
    }
    h.q = record[RUGP_CRIP007_COMPRESS_Q_OFFSET];
    h.pred_flag = record[RUGP_CRIP007_PRED_FLAG_OFFSET];
    h.b_bits = record[RUGP_CRIP007_B_BITS_OFFSET];
    h.g_bits = record[RUGP_CRIP007_G_BITS_OFFSET];
    h.r_bits = record[RUGP_CRIP007_R_BITS_OFFSET];
    if (h.b_bits < 1 || h.b_bits > 8 || h.g_bits < 1 || h.g_bits > 8 || h.r_bits < 1 || h.r_bits > 8) {
        return rugp_fail(err, RUGP_E_VALUE, "source channel precision is outside 1..8");
    }
    *out = h;
    return 0;
}

/* MsbBitReader: one byte is loaded whenever the cache is empty. */
typedef struct rugp_crip007_bits {
    const uint8_t *data;
    size_t len;
    size_t index;
    unsigned cached;
    unsigned current;
} rugp_crip007_bits;

static int rugp_crip007_bit(rugp_crip007_bits *bits, int *out, rugp_err *err) {
    if (bits->cached == 0) {
        if (bits->index >= bits->len) return rugp_fail(err, RUGP_E_EOF, "CRip007 bitstream ended early");
        bits->current = bits->data[bits->index++];
        bits->cached = 8;
    }
    bits->cached--;
    *out = (int)((bits->current >> bits->cached) & 1u);
    return 0;
}

static uint64_t rugp_crip007_position(const rugp_crip007_bits *bits) {
    return (uint64_t)bits->index * 8u - bits->cached;
}

/* rip_get_int result. Value = binary 1 followed by nbits data bits, which sit at
 * payload bit positions start, start + 2, ... Values of 2**62 or more are "big". */
typedef struct rugp_crip007_int {
    uint64_t low; /* value mod 2**64 */
    int big;
    uint64_t start;
    uint64_t nbits;
} rugp_crip007_int;

static int rugp_crip007_get_int(rugp_crip007_bits *bits, rugp_crip007_int *out, rugp_err *err) {
    int bit;
    out->low = 1;
    out->nbits = 0;
    out->start = 0;
    for (;;) {
        if (rugp_crip007_bit(bits, &bit, err) < 0) return -1;
        if (!bit) break;
        if (out->nbits == 0) out->start = rugp_crip007_position(bits);
        if (rugp_crip007_bit(bits, &bit, err) < 0) return -1;
        out->low = (out->low << 1) | (uint64_t)bit;
        out->nbits++;
    }
    out->big = out->nbits >= 62;
    return 0;
}

#define RUGP_CRIP007_PY_MAX_STR_DIGITS 4300

/* str(value + addend) for a rugp_crip007_int value, as Python formats it (including
 * the int max-str-digits ValueError, which then replaces the whole message). */
static int rugp_crip007_format_int(rugp_sb *out, const uint8_t *payload, const rugp_crip007_int *value, uint64_t addend,
                              rugp_err *err) {
    if (!value->big) {
        rugp_sb_printf(out, "%llu", (unsigned long long)(value->low + addend));
        return 0;
    }
    uint64_t total_bits = value->nbits + 1;
    if (total_bits > 15000) goto too_many;
    size_t limbs = (size_t)(total_bits / 32 + 2);
    uint32_t *limb = (uint32_t *)rugp_xcalloc(limbs, sizeof *limb);
    for (uint64_t k = 0; k <= value->nbits; k++) {
        unsigned bit;
        if (k == 0) {
            bit = 1;
        } else {
            uint64_t pos = value->start + 2 * (k - 1);
            bit = (payload[pos >> 3] >> (7 - (pos & 7))) & 1u;
        }
        uint64_t weight = value->nbits - k;
        if (bit) limb[weight / 32] |= 1u << (weight % 32);
    }
    uint64_t carry = addend;
    for (size_t i = 0; i < limbs && carry; i++) {
        uint64_t sum = (uint64_t)limb[i] + (carry & 0xFFFFFFFFu);
        limb[i] = (uint32_t)sum;
        carry = (carry >> 32) + (sum >> 32);
    }
    /* Repeated division by 10**9 gives base-1e9 chunks, least significant first. */
    size_t chunk_cap = limbs * 2 + 1, chunk_count = 0, used = limbs;
    uint32_t *chunks = (uint32_t *)rugp_xmalloc(chunk_cap * sizeof *chunks);
    while (used > 0 && limb[used - 1] == 0) used--;
    while (used > 0) {
        uint64_t rem = 0;
        for (size_t i = used; i-- > 0;) {
            uint64_t cur = (rem << 32) | limb[i];
            limb[i] = (uint32_t)(cur / 1000000000u);
            rem = cur % 1000000000u;
        }
        chunks[chunk_count++] = (uint32_t)rem;
        while (used > 0 && limb[used - 1] == 0) used--;
    }
    rugp_sb digits;
    rugp_sb_init(&digits);
    rugp_sb_printf(&digits, "%u", (unsigned)chunks[chunk_count - 1]);
    for (size_t i = chunk_count - 1; i-- > 0;) rugp_sb_printf(&digits, "%09u", (unsigned)chunks[i]);
    free(limb);
    free(chunks);
    if (digits.len > RUGP_CRIP007_PY_MAX_STR_DIGITS) {
        rugp_sb_free(&digits);
        goto too_many;
    }
    rugp_sb_put(out, digits.data, digits.len);
    rugp_sb_free(&digits);
    return 0;
too_many:
    return rugp_fail(err, RUGP_E_VALUE,
                     "Exceeds the limit (%d digits) for integer string conversion; "
                     "use sys.set_int_max_str_digits() to increase the limit",
                     RUGP_CRIP007_PY_MAX_STR_DIGITS);
}

/* rip_get_signed / green delta: sign + magnitude, kept as two's complement mod 2**64. */
typedef struct rugp_crip007_signed {
    uint64_t tc; /* value mod 2**64 */
    int big;
    int negative;
} rugp_crip007_signed;

static int64_t rugp_crip007_floor_half(int64_t value) {
    return value >= 0 ? value / 2 : -((-value + 1) / 2);
}

static int64_t rugp_crip007_clamp_base(const rugp_crip007_signed *predict, int64_t predict_value, int64_t low, int64_t high) {
    if (predict->big) return predict->negative ? low : high;
    if (predict_value >= low) return predict_value <= high ? predict_value : high;
    return low;
}

static int rugp_crip007_quant(int64_t q, const uint8_t *payload, const rugp_crip007_int *value, int64_t *out, rugp_err *err) {
    if (q != 0) {
        return rugp_fail(err, RUGP_E_VALUE, "unsupported scoped CRip007 quant table %lld; expected 0", (long long)q);
    }
    if (value->big || value->low > 0xFF) {
        rugp_sb msg;
        rugp_sb_init(&msg);
        rugp_sb_puts(&msg, "CRip007 quant value out of range: ");
        if (rugp_crip007_format_int(&msg, payload, value, 0, err) < 0) {
            rugp_sb_free(&msg);
            return -1;
        }
        return rugp_fail_owned(err, RUGP_E_VALUE, rugp_sb_take(&msg));
    }
    *out = (int64_t)(value->low & 0x7F);
    return 0;
}

static int rugp_crip007_run_error(const char *what, int64_t y, int64_t x_before, const uint8_t *payload,
                             const rugp_crip007_int *count, int64_t width, rugp_err *err) {
    rugp_sb msg;
    rugp_sb_init(&msg);
    rugp_sb_printf(&msg, "legacy RIP007 %s run exceeds row at y=%lld: ", what, (long long)y);
    if (rugp_crip007_format_int(&msg, payload, count, (uint64_t)x_before, err) < 0) {
        rugp_sb_free(&msg);
        return -1;
    }
    rugp_sb_printf(&msg, ">%lld", (long long)width);
    return rugp_fail_owned(err, RUGP_E_VALUE, rugp_sb_take(&msg));
}

/* decode_legacy_rip007_bgra + legacy_bgra_to_rgba(force_opaque=True). Instead
 * of the full native surface only the previous native row is kept. */
static int rugp_crip007_decode_rgba(const uint8_t *payload, size_t payload_len, const rugp_crip007_header *h, uint8_t *rgba,
                               rugp_err *err) {
    int64_t width = h->width, height = h->height;
    if (width <= 0 || height <= 0) {
        return rugp_fail(err, RUGP_E_VALUE, "invalid legacy RIP007 dimensions: %lldx%lld", (long long)width,
                         (long long)height);
    }
    if (h->b_bits < 1 || h->b_bits > 8 || h->g_bits < 1 || h->g_bits > 8 || h->r_bits < 1 || h->r_bits > 8) {
        return rugp_fail(err, RUGP_E_VALUE, "invalid legacy RIP007 channel widths: %lld/%lld/%lld",
                         (long long)h->b_bits, (long long)h->g_bits, (long long)h->r_bits);
    }
    rugp_crip007_bits bits = {payload, payload_len, 0, 0, 0};
    uint32_t *above_row = (uint32_t *)rugp_xcalloc((size_t)width, sizeof *above_row);
    unsigned b_shift = (unsigned)(8 - h->b_bits);
    unsigned g_shift = (unsigned)(16 - h->g_bits);
    unsigned r_shift = (unsigned)(24 - h->r_bits);
    int is_bgr676 = h->b_bits == 6 && h->g_bits == 7 && h->r_bits == 6;
    uint32_t baseline_rgb = (0xFFu >> h->b_bits) | (((0xFFu >> h->g_bits) | ((0xFFu >> h->r_bits) << 8)) << 8);
    uint32_t baseline_native = 0x80000000u | baseline_rgb;
    int bit;
    rugp_crip007_int code;

    for (int64_t y = 0; y < height; y++) {
        uint32_t rgb = 0, rgb_previous = 0;
        uint8_t *destination = rgba + (size_t)y * (size_t)width * 4u;
        int64_t x = 0, column = 0;
        while (x < width) {
            RUGP_CRIP007_TRY(rugp_crip007_get_int(&bits, &code, err));
            if (code.big || (int64_t)code.low > width - x) {
                rugp_crip007_run_error("literal", y, x, payload, &code, width, err);
                goto fail;
            }
            int64_t count = (int64_t)code.low;
            x += count;
            while (count > 0) {
                RUGP_CRIP007_TRY(rugp_crip007_bit(&bits, &bit, err));
                if (bit) {
                    uint32_t above_rgb = above_row[column] & 0x00FFFFFFu;
                    rgb = above_rgb != 0 ? above_rgb - baseline_rgb : 0;
                    rgb_previous = rgb;
                } else {
                    rugp_crip007_signed green = {0, 0, 0};
                    RUGP_CRIP007_TRY(rugp_crip007_bit(&bits, &bit, err));
                    if (bit) {
                        RUGP_CRIP007_TRY(rugp_crip007_bit(&bits, &bit, err));
                        green.negative = bit;
                        RUGP_CRIP007_TRY(rugp_crip007_get_int(&bits, &code, err));
                        green.big = code.big;
                        green.tc = green.negative ? (uint64_t)0 - code.low : code.low;
                    }
                    int64_t blue_increment = 0, red_increment = 0;
                    RUGP_CRIP007_TRY(rugp_crip007_bit(&bits, &bit, err));
                    if (bit) {
                        int negative;
                        RUGP_CRIP007_TRY(rugp_crip007_bit(&bits, &negative, err));
                        RUGP_CRIP007_TRY(rugp_crip007_get_int(&bits, &code, err));
                        RUGP_CRIP007_TRY(rugp_crip007_quant(h->q, payload, &code, &blue_increment, err));
                        if (negative) blue_increment = -blue_increment;
                    }
                    RUGP_CRIP007_TRY(rugp_crip007_bit(&bits, &bit, err));
                    if (bit) {
                        int negative;
                        RUGP_CRIP007_TRY(rugp_crip007_bit(&bits, &negative, err));
                        RUGP_CRIP007_TRY(rugp_crip007_get_int(&bits, &code, err));
                        RUGP_CRIP007_TRY(rugp_crip007_quant(h->q, payload, &code, &red_increment, err));
                        if (negative) red_increment = -red_increment;
                    }

                    /* green_predict = green >> 1 (floor) for BGR676, else green. */
                    rugp_crip007_signed predict = green;
                    int64_t predict_value = 0;
                    if (is_bgr676) predict.tc = (uint64_t)((green.tc >> 1) | (green.tc & 0x8000000000000000u));
                    if (!green.big) {
                        int64_t green_value = (int64_t)green.tc;
                        predict_value = is_bgr676 ? rugp_crip007_floor_half(green_value) : green_value;
                    }
                    uint32_t blue_u, red_u;
                    if (h->pred_flag) {
                        int64_t low = -(int64_t)((rgb_previous >> b_shift) & (0xFFu >> b_shift));
                        int64_t high = (int64_t)(0xFFu >> b_shift) + low;
                        blue_u = (uint32_t)(rugp_crip007_clamp_base(&predict, predict_value, low, high) + blue_increment);
                        low = -(int64_t)((rgb_previous >> r_shift) & (0xFF0000u >> r_shift));
                        high = (int64_t)(0xFF0000u >> r_shift) + low;
                        red_u = (uint32_t)(rugp_crip007_clamp_base(&predict, predict_value, low, high) + red_increment);
                    } else {
                        blue_u = (uint32_t)predict.tc + (uint32_t)blue_increment;
                        red_u = (uint32_t)predict.tc + (uint32_t)red_increment;
                    }
                    rgb_previous = rgb_previous + (blue_u << b_shift) + (red_u << r_shift) +
                                   ((uint32_t)green.tc << g_shift);
                    rgb = rgb_previous;
                }
                uint32_t pixel = rgb != 0 ? rgb + baseline_native : 0x80000000u;
                above_row[column] = pixel;
                destination[0] = (uint8_t)(pixel >> 16);
                destination[1] = (uint8_t)(pixel >> 8);
                destination[2] = (uint8_t)pixel;
                destination[3] = 0xFF;
                destination += 4;
                column++;
                count--;
            }
            if (x >= width) break;

            RUGP_CRIP007_TRY(rugp_crip007_get_int(&bits, &code, err));
            if (code.big || (int64_t)code.low > width - x) {
                rugp_crip007_run_error("repeat", y, x, payload, &code, width, err);
                goto fail;
            }
            count = (int64_t)code.low;
            x += count;
            uint32_t pixel = rgb != 0 ? rgb + baseline_native : 0x80000000u;
            while (count > 0) {
                above_row[column] = pixel;
                destination[0] = (uint8_t)(pixel >> 16);
                destination[1] = (uint8_t)(pixel >> 8);
                destination[2] = (uint8_t)pixel;
                destination[3] = 0xFF;
                destination += 4;
                column++;
                count--;
            }
        }
    }
    free(above_row);
    if (bits.index != payload_len || bits.cached != 0) {
        return rugp_fail(err, RUGP_E_VALUE,
                         "legacy RIP007 did not consume payload exactly: bytes=%llu/%llu, cached_bits=%u",
                         (unsigned long long)bits.index, (unsigned long long)payload_len, bits.cached);
    }
    return 0;
fail:
    free(above_row);
    return -1;
}

int rugp_crip007_decode_record_rgba(const uint8_t *record, size_t len, rugp_crip007_header *header, uint8_t **rgba,
                               size_t *rgba_len, rugp_err *err) {
    *rgba = NULL;
    *rgba_len = 0;
    if (rugp_crip007_parse_legacy_record(record, len, header, err) < 0) return -1;
    size_t size = (size_t)header->width * (size_t)header->height * 4u;
    uint8_t *output = (uint8_t *)calloc(size, 1);
    if (!output) return rugp_fail(err, RUGP_E_MEMORY, "%s", ""); /* MemoryError */
    if (rugp_crip007_decode_rgba(record + RUGP_CRIP007_HEADER_SIZE, len - RUGP_CRIP007_HEADER_SIZE, header, output, err) < 0) {
        free(output);
        return -1;
    }
    *rgba = output;
    *rgba_len = size;
    return 0;
}

#undef RUGP_CRIP007_TRY

