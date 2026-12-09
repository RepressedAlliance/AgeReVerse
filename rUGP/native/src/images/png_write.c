#include "png_write.h"

#include "zlib.h"


static uint32_t rugp_png_crc_table[256];
static int rugp_png_crc_ready;

uint32_t rugp_png_crc32(uint32_t crc, const uint8_t *data, size_t len) {
    if (!rugp_png_crc_ready) {
        for (uint32_t n = 0; n < 256; n++) {
            uint32_t c = n;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            rugp_png_crc_table[n] = c;
        }
        rugp_png_crc_ready = 1;
    }
    crc = ~crc;
    for (size_t i = 0; i < len; i++) crc = rugp_png_crc_table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

static void rugp_png_be32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)(value >> 24);
    p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8);
    p[3] = (uint8_t)value;
}

/* Close the chunk started at chunk_at (length placeholder + type, then body):
 * patch the length and append the CRC over type + body. */
static void rugp_png_finish_chunk(rugp_sb *out, size_t chunk_at) {
    size_t body_len = out->len - chunk_at - 8;
    uint8_t crc_bytes[4];
    rugp_png_be32((uint8_t *)out->data + chunk_at, (uint32_t)body_len);
    rugp_png_be32(crc_bytes, rugp_png_crc32(0, (const uint8_t *)out->data + chunk_at + 4, body_len + 4));
    rugp_sb_put(out, crc_bytes, 4);
}

static void rugp_png_start_chunk(rugp_sb *out, const char *kind, size_t *chunk_at) {
    static const uint8_t zero[4] = {0, 0, 0, 0};
    *chunk_at = out->len;
    rugp_sb_put(out, zero, 4);
    rugp_sb_put(out, kind, 4);
}

int rugp_png_rgba_bytes(uint32_t width, uint32_t height, const uint8_t *rgba, size_t rgba_len,
                        rugp_sb *out, rugp_err *err) {
    static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    uint64_t stride = (uint64_t)width * 4u;
    uint64_t expected = stride * height;
    if (expected != (uint64_t)rgba_len) {
        return rugp_fail(err, RUGP_E_VALUE, "RGBA length does not match PNG dimensions");
    }
    uint64_t rows_len64 = (stride + 1u) * height;
    if (rows_len64 > (uint64_t)SIZE_MAX) return rugp_fail(err, RUGP_E_MEMORY, "%s", "");
    size_t rows_len = (size_t)rows_len64;
    uint8_t *rows = (uint8_t *)malloc(rows_len ? rows_len : 1);
    if (!rows) return rugp_fail(err, RUGP_E_MEMORY, "%s", ""); /* MemoryError */
    for (uint32_t y = 0; y < height; y++) {
        uint8_t *row = rows + (size_t)y * (size_t)(stride + 1u);
        row[0] = 0;
        memcpy(row + 1, rgba + (size_t)y * (size_t)stride, (size_t)stride);
    }

    size_t chunk_at;
    uint8_t ihdr[13];
    rugp_sb_put(out, signature, sizeof signature);
    rugp_png_start_chunk(out, "IHDR", &chunk_at);
    rugp_png_be32(ihdr, width);
    rugp_png_be32(ihdr + 4, height);
    ihdr[8] = 8;  /* bit depth */
    ihdr[9] = 6;  /* RGBA */
    ihdr[10] = 0; /* deflate */
    ihdr[11] = 0; /* adaptive filtering */
    ihdr[12] = 0; /* no interlace */
    rugp_sb_put(out, ihdr, sizeof ihdr);
    rugp_png_finish_chunk(out, chunk_at);

    rugp_png_start_chunk(out, "IDAT", &chunk_at);
    z_stream stream;
    memset(&stream, 0, sizeof stream);
    if (deflateInit(&stream, 9) != Z_OK) {
        free(rows);
        return rugp_fail(err, RUGP_E_MEMORY, "Out of memory while compressing data");
    }
    size_t consumed = 0;
    int status = Z_OK;
    /* Output does not depend on how input or output space is split up. */
    rugp_sb_reserve(out, rows_len / 4 + 4096);
    while (status != Z_STREAM_END) {
        if (stream.avail_in == 0 && consumed < rows_len) {
            size_t piece = rows_len - consumed;
            if (piece > 0x40000000u) piece = 0x40000000u;
            stream.next_in = rows + consumed;
            stream.avail_in = (uInt)piece;
            consumed += piece;
        }
        if (out->cap - out->len < 2) rugp_sb_reserve(out, out->cap);
        size_t room = out->cap - out->len - 1; /* keep the builder's NUL slot */
        if (room > 0x40000000u) room = 0x40000000u;
        stream.next_out = (Bytef *)out->data + out->len;
        stream.avail_out = (uInt)room;
        status = deflate(&stream, consumed == rows_len ? Z_FINISH : Z_NO_FLUSH);
        out->len += room - stream.avail_out;
        out->data[out->len] = '\0';
        if (status != Z_OK && status != Z_STREAM_END && status != Z_BUF_ERROR) {
            deflateEnd(&stream);
            free(rows);
            return rugp_fail(err, RUGP_E_MEMORY, "Out of memory while compressing data");
        }
    }
    deflateEnd(&stream);
    free(rows);
    rugp_png_finish_chunk(out, chunk_at);

    rugp_png_start_chunk(out, "IEND", &chunk_at);
    rugp_png_finish_chunk(out, chunk_at);
    return 0;
}

