#include "crsa.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/utf.h"

#include <errno.h>

const uint8_t rugp_crsa_prefix[6] = {0x00, 0x05, 0x6E, 0x03, 0x01, 0x00};
const uint8_t rugp_crsa_unicode_marker[3] = {0xFF, 0xFE, 0xFF};

#define RUGP_CRSA_SIZE_XOR_1 0xC92E568Bu
#define RUGP_CRSA_SIZE_XOR_2 0xC92E568Fu
#define RUGP_CRSA_KEY_STEP 0xA3B376C9u

static uint32_t rugp_crsa_advance_key(uint32_t key) {
    uint32_t bit = (key >> 15) & 1u;
    return ~(bit + (key << 1) + RUGP_CRSA_KEY_STEP);
}

int rugp_crsa_decode_encrypted_header(const uint8_t *header, size_t len, uint32_t *size, rugp_err *err) {
    if (len != 8) return rugp_fail(err, RUGP_E_CRSA, "encrypted header must be exactly 8 bytes");
    uint32_t stored1 = rugp_le32(header), stored2 = rugp_le32(header + 4);
    uint32_t size1 = ~(stored1 ^ RUGP_CRSA_SIZE_XOR_1);
    uint32_t size2 = (stored2 ^ RUGP_CRSA_SIZE_XOR_2) >> 3;
    if (size1 != size2)
        return rugp_fail(err, RUGP_E_CRSA, "encrypted size mismatch: %lu != %lu", (unsigned long)size1,
                         (unsigned long)size2);
    *size = size1;
    return 0;
}

int rugp_crsa_storage_size(uint64_t plain_size, uint64_t *out, rugp_err *err) {
    if (plain_size == 0) return rugp_fail(err, RUGP_E_CRSA, "CRsa plaintext must not be empty");
    *out = 8 + plain_size + 2 * ((plain_size + 0x1F) / 0x20);
    return 0;
}

int rugp_crsa_decode_encrypted(const uint8_t *data, size_t len, uint32_t key, rugp_sb *plaintext, size_t *consumed,
                               rugp_err *err) {
    if (len < 8) return rugp_fail(err, RUGP_E_CRSA, "encrypted CRsa header is truncated");
    uint32_t size = 0;
    uint64_t expected = 0;
    if (rugp_crsa_decode_encrypted_header(data, 8, &size, err) < 0) return -1;
    if (rugp_crsa_storage_size(size, &expected, err) < 0) return -1;
    if ((uint64_t)len < expected)
        return rugp_fail(err, RUGP_E_CRSA, "encrypted CRsa is truncated: need %llu, got %llu",
                         (unsigned long long)expected, (unsigned long long)len);
    rugp_sb_reserve(plaintext, size);
    uint8_t *output = (uint8_t *)plaintext->data + plaintext->len;
    size_t src = 8, dst = 0;
    uint32_t state = key;
    while (dst < size) {
        size_t portion = size - dst < 0x20 ? size - dst : 0x20;
        uint32_t checksum = 0;
        for (size_t index = 0; index < portion; index++) {
            uint8_t value = (uint8_t)(data[src + index] ^ (state & 0xFFu));
            output[dst + index] = value;
            checksum = (checksum + (uint32_t)value * (uint32_t)(portion - index)) & 0xFFFFu;
            state = rugp_crsa_advance_key(state);
        }
        src += portion;
        dst += portion;
        uint32_t stored = rugp_le16(data + src);
        if (stored != checksum)
            return rugp_fail(err, RUGP_E_CRSA, "CRsa checksum mismatch at 0x%llX: %04X != %04X",
                             (unsigned long long)src, (unsigned)stored, (unsigned)checksum);
        src += 2;
    }
    plaintext->len += size;
    plaintext->data[plaintext->len] = '\0';
    *consumed = src;
    return 0;
}

int rugp_crsa_encode_encrypted(const uint8_t *plaintext, size_t size, uint32_t key, const uint8_t *template_header,
                               rugp_sb *out, rugp_err *err) {
    if (size == 0) return rugp_fail(err, RUGP_E_CRSA, "CRsa plaintext must not be empty");
    uint32_t stored1 = (~(uint32_t)size) ^ RUGP_CRSA_SIZE_XOR_1;
    uint32_t stored2 = ((uint32_t)size << 3) ^ RUGP_CRSA_SIZE_XOR_2;
    if (template_header) stored2 = (stored2 & ~7u) | (rugp_le32(template_header + 4) & 7u);
    uint8_t header[8];
    for (int i = 0; i < 4; i++) {
        header[i] = (uint8_t)(stored1 >> (8 * i));
        header[4 + i] = (uint8_t)(stored2 >> (8 * i));
    }
    size_t start = out->len;
    rugp_sb_put(out, header, 8);
    size_t src = 0;
    uint32_t state = key;
    while (src < size) {
        size_t portion = size - src < 0x20 ? size - src : 0x20;
        uint32_t checksum = 0;
        for (size_t index = 0; index < portion; index++) {
            uint8_t value = plaintext[src + index];
            rugp_sb_putc(out, (char)(value ^ (uint8_t)(state & 0xFFu)));
            checksum = (checksum + (uint32_t)value * (uint32_t)(portion - index)) & 0xFFFFu;
            state = rugp_crsa_advance_key(state);
        }
        src += portion;
        rugp_sb_putc(out, (char)(checksum & 0xFF));
        rugp_sb_putc(out, (char)(checksum >> 8));
    }
    uint64_t expected = 0;
    rugp_crsa_storage_size(size, &expected, NULL);
    if (out->len - start != expected) return rugp_fail(err, RUGP_E_ASSERT, "internal CRsa encrypted-size mismatch");
    return 0;
}

void rugp_crsa_record_free(rugp_crsa_record *record) {
    rugp_sb_free(&record->plaintext);
    rugp_sb_free(&record->record);
}

int rugp_crsa_read_record(const char *path, int64_t block_offset, rugp_crsa_record *out, rugp_err *err) {
    memset(out, 0, sizeof *out);
    rugp_sb_init(&out->plaintext);
    rugp_sb_init(&out->record);
    FILE *file = rugp_fopen(path, "rb");
    if (!file) return rugp_oserror_errno(err, errno, path);
    rugp_stat_info info;
    uint64_t file_size = rugp_fstat_info(file, &info) == 0 ? info.size : 0;
    uint64_t position = (uint64_t)block_offset;
    uint8_t header[RUGP_CRSA_HEADER_SIZE];
    size_t got = 0;
    if (rugp_fseek64(file, block_offset) == 0) got = fread(header, 1, sizeof header, file);
    position += got;
    if (got != RUGP_CRSA_HEADER_SIZE || memcmp(header, rugp_crsa_prefix, sizeof rugp_crsa_prefix) != 0) {
        fclose(file);
        rugp_sb hex;
        rugp_sb_init(&hex);
        rugp_hex_spaced(&hex, header, got);
        rugp_fail(err, RUGP_E_CRSA, "0x%llX is not the expected CRsa record: %s", (unsigned long long)block_offset,
                  hex.data ? hex.data : "");
        rugp_sb_free(&hex);
        return -1;
    }
    memcpy(out->header, header, sizeof header);
    uint8_t encrypted_header[8];
    size_t got_header = fread(encrypted_header, 1, 8, file);
    position += got_header;
    uint32_t plain_size = 0;
    uint64_t encrypted_size = 0;
    if (rugp_crsa_decode_encrypted_header(encrypted_header, got_header, &plain_size, err) < 0 ||
        rugp_crsa_storage_size(plain_size, &encrypted_size, err) < 0) {
        fclose(file);
        return -1;
    }
    uint64_t want = encrypted_size - 8;
    uint64_t remaining = file_size > position ? file_size - position : 0;
    if (want > remaining) {
        fclose(file);
        return rugp_fail(err, RUGP_E_CRSA, "encrypted CRsa is truncated: need %llu, got %llu",
                         (unsigned long long)encrypted_size, (unsigned long long)(8 + remaining));
    }
    rugp_sb_put(&out->record, header, sizeof header);
    rugp_sb_put(&out->record, encrypted_header, 8);
    rugp_sb_reserve(&out->record, (size_t)want);
    size_t read_bytes = fread(out->record.data + out->record.len, 1, (size_t)want, file);
    out->record.len += read_bytes;
    out->record.data[out->record.len] = '\0';
    fclose(file);
    size_t consumed = 0;
    const uint8_t *encrypted = (const uint8_t *)out->record.data + RUGP_CRSA_HEADER_SIZE;
    if (rugp_crsa_decode_encrypted(encrypted, out->record.len - RUGP_CRSA_HEADER_SIZE, RUGP_RIO_KEY, &out->plaintext,
                                   &consumed, err) < 0) {
        rugp_crsa_record_free(out);
        return -1;
    }
    if (consumed != encrypted_size) {
        rugp_crsa_record_free(out);
        return rugp_fail(err, RUGP_E_ASSERT, "strict CRsa decoder did not consume the exact extent");
    }
    return 0;
}

int rugp_crsa_decode_count(const uint8_t *data, size_t len, size_t offset, uint64_t *value, size_t *size,
                           rugp_err *err) {
    if (offset >= len) return rugp_fail(err, RUGP_E_CRSA, "string length field is truncated");
    if (data[offset] < 0xFF) {
        *value = data[offset];
        *size = 1;
        return 0;
    }
    if (offset + 3 > len) return rugp_fail(err, RUGP_E_CRSA, "16-bit string length field is truncated");
    uint32_t medium = rugp_le16(data + offset + 1);
    if (medium < 0xFFFF) {
        *value = medium;
        *size = 3;
        return 0;
    }
    if (offset + 7 > len) return rugp_fail(err, RUGP_E_CRSA, "32-bit string length field is truncated");
    *value = rugp_le32(data + offset + 3);
    *size = 7;
    return 0;
}

int rugp_crsa_parse_unicode_string_at(const uint8_t *data, size_t len, size_t marker_offset,
                                      rugp_unicode_string_record *out, rugp_err *err) {
    if (marker_offset > len || len - marker_offset < 3 || memcmp(data + marker_offset, rugp_crsa_unicode_marker, 3) != 0)
        return rugp_fail(err, RUGP_E_CRSA, "no Unicode CString marker at 0x%llX", (unsigned long long)marker_offset);
    uint64_t units = 0;
    size_t length_size = 0;
    if (rugp_crsa_decode_count(data, len, marker_offset + 3, &units, &length_size, err) < 0) return -1;
    uint64_t text_offset = marker_offset + 3 + length_size;
    uint64_t end_offset = text_offset + units * 2;
    if (end_offset > len) return rugp_fail(err, RUGP_E_CRSA, "Unicode CString payload is truncated");
    if (!rugp_utf16le_valid(data + text_offset, (size_t)(end_offset - text_offset)))
        return rugp_fail(err, RUGP_E_CRSA, "Unicode CString contains invalid UTF-16LE");
    out->marker_offset = marker_offset;
    out->text_offset = (size_t)text_offset;
    out->end_offset = (size_t)end_offset;
    out->code_units = units;
    out->length_field_size = length_size;
    return 0;
}
