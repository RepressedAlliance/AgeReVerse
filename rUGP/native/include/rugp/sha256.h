/* SHA-256 (FIPS 180-4).
 *
 * Streaming: rugp_sha256_init, rugp_sha256_update (any number of times),
 * rugp_sha256_final (32-byte digest). One-shot helpers write the digest as
 * hexadecimal text: rugp_sha256_hex_upper matches Python
 * hashlib.sha256(data).hexdigest().upper(); rugp_sha256_hex_lower matches
 * .hexdigest(). Output buffers need 65 bytes (64 digits plus NUL).
 */
#ifndef RUGP_SHA256_H
#define RUGP_SHA256_H

#include "base.h"

typedef struct rugp_sha256_ctx {
    uint32_t state[8];
    uint64_t total;
    uint8_t block[64];
    size_t used;
} rugp_sha256_ctx;

void rugp_sha256_init(rugp_sha256_ctx *ctx);
void rugp_sha256_update(rugp_sha256_ctx *ctx, const void *data, size_t size);
void rugp_sha256_final(rugp_sha256_ctx *ctx, uint8_t digest[32]);
void rugp_sha256_hex_upper(const void *data, size_t size, char out[65]);
void rugp_sha256_hex_lower(const void *data, size_t size, char out[65]);

#endif
