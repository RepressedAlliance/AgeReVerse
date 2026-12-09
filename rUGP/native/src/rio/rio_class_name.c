/*
 * This C file ports the rUGP object-directory decoding (decode_class_name)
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
#ifndef RUGP_RIO_CLASS_NAME_C
#define RUGP_RIO_CLASS_NAME_C

#include "rio_class_name.h"
#include "../../include/rugp/utf.h"

typedef struct {
    const uint8_t *data;
    size_t size;
    size_t bit;
} rio_lsb_bits;

/* LsbBits.get: least-significant bit first; -1 once the input is exhausted. */
static long rio_lsb_get(rio_lsb_bits *bits, int count) {
    long value = 0;
    for (int index = 0; index < count; index++) {
        if (bits->bit >= bits->size * 8) return -1;
        value |= (long)((bits->data[bits->bit / 8] >> (bits->bit % 8)) & 1) << index;
        bits->bit++;
    }
    return value;
}

void rio_decode_class_name(const uint8_t *encoded, size_t size, rugp_sb *out) {
    static const char map1[] = "eaitrosducmnSglR";
    static const char map2[] = "\001COFLfBMxphyAVbI";
    static const char map3[] = "EHTDPWXkqvNjwGz02U_K15JQZ467839"; /* index 31 is NUL */
    rio_lsb_bits bits = {encoded, size, 0};
    if (rio_lsb_get(&bits, 1) == 0) rugp_sb_putc(out, 'C');
    for (;;) {
        long bit = rio_lsb_get(&bits, 1);
        uint32_t ch;
        if (bit == -1) break;
        if (bit == 0) {
            long index = rio_lsb_get(&bits, 4);
            if (index == -1) break;
            ch = (unsigned char)map1[index];
        } else if (rio_lsb_get(&bits, 1) != 0) {
            long index = rio_lsb_get(&bits, 5);
            if (index == -1) break;
            ch = index == 31 ? 0 : (unsigned char)map3[index];
        } else {
            long index = rio_lsb_get(&bits, 4);
            if (index == -1) break;
            if (index) {
                ch = (unsigned char)map2[index];
            } else {
                long value = rio_lsb_get(&bits, 8);
                if (value == -1) break;
                ch = (uint32_t)value;
            }
        }
        if (ch == 0) break;
        rugp_utf8_append(out, ch);
    }
}

#endif
