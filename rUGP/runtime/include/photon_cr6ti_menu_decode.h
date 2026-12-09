#ifndef PHOTON_CR6TI_MENU_DECODE_H
#define PHOTON_CR6TI_MENU_DECODE_H

#include <stdint.h>
#include <stddef.h>

/* Standard Cr6Ti kind 2/3, matching formats/images/cr6ti_decode.py.
 * The menu routes pin full-canvas records. The caller verifies their digest
 * and supplies a zeroed RGBA canvas and one zeroed predictor row. */
typedef struct PhotonCr6Bits {
    const uint8_t *data;
    size_t limit;
    size_t pos;
    int failed;
} PhotonCr6Bits;

typedef struct PhotonCr6Pixel {
    uint8_t red, green, blue, alpha;
} PhotonCr6Pixel;

static unsigned photon_cr6_bit(PhotonCr6Bits *bits) {
    size_t position = bits->pos;
    if (position == bits->limit) {
        bits->failed = 1;
        return 0;
    }
    ++bits->pos;
    return (bits->data[position / 8U] >> (position % 8U)) & 1U;
}

static int photon_cr6_signed(PhotonCr6Bits *bits) {
    unsigned value = 1;
    int sign;
    if (!photon_cr6_bit(bits)) return 0;
    sign = photon_cr6_bit(bits) ? -1 : 1;
    for (unsigned i = 0; i < 6 && photon_cr6_bit(bits); ++i)
        value = value * 2U + photon_cr6_bit(bits);
    return sign * (int)value;
}

static unsigned photon_cr6_run(PhotonCr6Bits *bits, unsigned remaining) {
    unsigned value = 1;
    if (!photon_cr6_bit(bits)) return 1;
    do {
        if (value > remaining / 2U) {
            bits->failed = 1;
            return 1;
        }
        value = value * 2U + photon_cr6_bit(bits);
    } while (photon_cr6_bit(bits));
    if (value > remaining) {
        bits->failed = 1;
        return 1;
    }
    return value;
}

static int photon_cr6_clamp(int value, int low, int high) {
    if (value < low) return low;
    return value > high ? high : value;
}

static unsigned photon_cr6_byte(int value) {
    return (unsigned)photon_cr6_clamp(value, 0, 255);
}

static void photon_cr6_delta(PhotonCr6Bits *bits, PhotonCr6Pixel *pixel,
    int *delta, int transparent_kind) {
    int prediction = (int)photon_cr6_byte(pixel->green + *delta * 2) - pixel->green;
    unsigned mask = transparent_kind ? 0xFEU : 0xFFU;
    if (transparent_kind) {
        if (prediction < -128) prediction += 256;
        if (prediction > 127) prediction -= 256;
    }
    /* The predictor uses arithmetic right shift even for odd negative values. */
    *delta = photon_cr6_clamp(
        (prediction < 0 ? (prediction - 1) / 2 : prediction / 2) + photon_cr6_signed(bits),
        -128, 127);
    pixel->blue = (uint8_t)photon_cr6_byte(
        (int)photon_cr6_byte(pixel->blue + *delta * 2) + photon_cr6_signed(bits) * 2);
    pixel->red = (uint8_t)(photon_cr6_byte(
        (int)photon_cr6_byte(pixel->red + *delta * 2) + photon_cr6_signed(bits) * 2) & mask);
    pixel->blue &= mask;
    pixel->green = (uint8_t)(photon_cr6_byte(pixel->green + *delta * 2) & mask);
}

static int photon_cr6_opaque_row(PhotonCr6Bits *bits, PhotonCr6Pixel *row,
    PhotonCr6Pixel *above, unsigned width) {
    PhotonCr6Pixel pixel = {0, 0, 0, 255};
    unsigned x = 0;
    int delta = 0;
    while (x < width && !bits->failed) {
        unsigned run = photon_cr6_run(bits, width - x);
        for (unsigned j = 0; j < run; ++j, ++x) {
            if (photon_cr6_bit(bits)) {
                pixel = above[x];
                pixel.alpha = 255;
                delta = 0;
            } else {
                photon_cr6_delta(bits, &pixel, &delta, 0);
            }
            above[x] = row[x] = pixel;
        }
        if (x == width) break;
        run = photon_cr6_run(bits, width - x);
        for (unsigned j = 0; j < run; ++j, ++x)
            above[x] = row[x] = pixel;
        delta = 0;
    }
    return !bits->failed;
}

static int photon_cr6_transparent_row(PhotonCr6Bits *bits, PhotonCr6Pixel *row,
    PhotonCr6Pixel *above, unsigned width) {
    PhotonCr6Pixel pixel = {0, 0, 0, 0};
    unsigned x = 0;
    int delta = 0, alpha = 0, alpha_left = 0, frame_left = 0, repeat = 1;
    while (x < width && !bits->failed) {
        unsigned run = 1;
        if (--alpha_left < 0) {
            alpha += photon_cr6_signed(bits);
            if (alpha < 0 || alpha > 32) return 0;
            if (alpha == 0) {
                x += photon_cr6_run(bits, width - x);
                continue;
            }
            if (alpha == 32) alpha_left = (int)photon_cr6_run(bits, width - x) - 1;
        }
        if (--frame_left < 0) {
            repeat = !repeat;
            frame_left = (int)photon_cr6_run(bits, width - x) - 1;
            delta = 0;
        }
        if (repeat) {
            if (alpha_left >= frame_left) {
                run += (unsigned)frame_left;
                alpha_left -= frame_left;
                frame_left = 0;
            }
        } else if (photon_cr6_bit(bits)) {
            pixel = above[x];
            delta = 0;
        } else {
            photon_cr6_delta(bits, &pixel, &delta, 1);
        }
        pixel.alpha = alpha == 32 ? 255U : (uint8_t)(alpha * 8);
        for (unsigned j = 0; j < run; ++j, ++x)
            above[x] = row[x] = pixel;
    }
    return !bits->failed;
}

static int photon_cr6_decode_menu(const uint8_t *data, size_t bytes,
    unsigned kind, unsigned width, unsigned height, PhotonCr6Pixel *canvas,
    PhotonCr6Pixel *predictor) {
    PhotonCr6Bits bits = {data, bytes * 8U, 0, 0};
    if (kind != 2 && kind != 3) return 0;
    for (unsigned y = 0; y < height; ++y) {
        PhotonCr6Pixel *row = canvas + (size_t)y * width;
        int exact = kind == 2 ? photon_cr6_opaque_row(&bits, row, predictor, width) :
            photon_cr6_transparent_row(&bits, row, predictor, width);
        if (!exact) return 0;
    }
    if (bits.limit - bits.pos > 15U) return 0;
    while (bits.pos < bits.limit)
        if (photon_cr6_bit(&bits)) return 0;
    return !bits.failed;
}

#endif
