/* Port of rUGP/formats/rio/crypto.py (extent fields and the compatible block reader); see crypto.h. */
#ifndef RUGP_RIO_CRYPTO_C
#define RUGP_RIO_CRYPTO_C

#include "crypto.h"

#define RUGP_RIO_SIZE_XOR_1 0xC92E568Bu
#define RUGP_RIO_SIZE_XOR_2 0xC92E568Fu
#define RUGP_RIO_KEY_STEP 0xA3B376C9u

uint64_t rugp_rio_round_up(uint64_t value, uint64_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

uint64_t rugp_rio_decode_extent_offset(uint32_t raw_offset, uint64_t unit_size) {
    return (uint64_t)(uint32_t)(raw_offset - RUGP_RIO_EXTENT_OFFSET_BIAS) * unit_size;
}

int rugp_rio_encode_extent_offset(uint64_t byte_offset, uint64_t unit_size, uint32_t *raw, rugp_err *err) {
    if (unit_size == 0 || byte_offset % unit_size)
        return rugp_fail(err, RUGP_E_RIO_REBUILD, "extent offset must be non-negative and aligned to unit_size");
    uint64_t units = byte_offset / unit_size;
    if (units > 0xFFFFFFFFu) return rugp_fail(err, RUGP_E_RIO_REBUILD, "extent offset exceeds the 32-bit unit field");
    *raw = (uint32_t)(units + RUGP_RIO_EXTENT_OFFSET_BIAS);
    return 0;
}

uint32_t rugp_rio_decode_extent_size(uint32_t raw_size) {
    uint32_t a = raw_size - RUGP_RIO_EXTENT_SIZE_BIAS;
    uint32_t low_19 = a >> 13;
    return ((uint32_t)(a - (low_19 & 0xFFF)) << 19) | low_19;
}

int rugp_rio_encode_extent_size(uint64_t size, uint32_t *raw, rugp_err *err) {
    if (size > 0xFFFFFFFFu) return rugp_fail(err, RUGP_E_RIO_REBUILD, "extent size must fit in 32 bits");
    uint32_t low_19 = (uint32_t)size & 0x7FFFF;
    uint32_t high_13 = (uint32_t)(size >> 19);
    uint32_t low_13 = (high_13 + (low_19 & 0xFFF)) & 0x1FFF;
    uint32_t encoded = ((low_19 << 13) | low_13) + RUGP_RIO_EXTENT_SIZE_BIAS;
    if (rugp_rio_decode_extent_size(encoded) != size)
        return rugp_fail(err, RUGP_E_RIO_REBUILD, "internal extent-size inverse check failed");
    *raw = encoded;
    return 0;
}

uint32_t rugp_rio_advance_key(uint32_t key) {
    uint32_t bit = (key >> 15) & 1;
    return ~(bit + (key << 1) + RUGP_RIO_KEY_STEP);
}

int rugp_rio_decode_encrypted_block(const uint8_t *data, size_t len, uint32_t key, rugp_sb *plaintext, size_t *consumed,
                                    rugp_err *err) {
    if (len < 8) return rugp_fail(err, RUGP_E_RIO_REBUILD, "encrypted block header is truncated");
    uint32_t size1 = ~(rugp_le32(data) ^ RUGP_RIO_SIZE_XOR_1);
    uint32_t size2 = (rugp_le32(data + 4) ^ RUGP_RIO_SIZE_XOR_2) >> 3;
    if (size1 != size2)
        return rugp_fail(err, RUGP_E_RIO_REBUILD, "encrypted block size mismatch: %lu != %lu", (unsigned long)size1,
                         (unsigned long)size2);
    uint64_t expected = 8 + (uint64_t)size1 + 2 * ((uint64_t)size1 / 0x20);
    if (len < expected)
        return rugp_fail(err, RUGP_E_RIO_REBUILD, "encrypted block is truncated: need %llu, got %llu",
                         (unsigned long long)expected, (unsigned long long)len);
    rugp_sb_reserve(plaintext, size1);
    uint8_t *out = (uint8_t *)plaintext->data + plaintext->len;
    size_t src = 8, dst = 0;
    uint32_t state = key;
    while (dst < size1) {
        size_t portion = size1 - dst < 0x20 ? size1 - dst : 0x20;
        uint32_t checksum = 0;
        for (size_t i = 0; i < portion; i++) {
            uint8_t value = data[src + i] ^ (uint8_t)state;
            out[dst + i] = value;
            checksum = (checksum + value * (uint32_t)(portion - i)) & 0xFFFF;
            state = rugp_rio_advance_key(state);
        }
        src += portion;
        dst += portion;
        if (portion == 0x20) {
            uint32_t stored = rugp_le16(data + src);
            if (stored != checksum)
                return rugp_fail(err, RUGP_E_RIO_REBUILD,
                                 "encrypted checksum mismatch at stored offset 0x%llX: %04X != %04X",
                                 (unsigned long long)src, (unsigned)stored, (unsigned)checksum);
            src += 2;
        }
    }
    plaintext->len += size1;
    plaintext->data[plaintext->len] = '\0';
    *consumed = src;
    return 0;
}

#endif
