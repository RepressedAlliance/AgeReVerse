#include "../../include/rugp/sha256.h"

static const uint32_t rugp_sha256_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define RUGP_ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void rugp_sha256_block(rugp_sha256_ctx *ctx, const uint8_t *p) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) | p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = RUGP_ROTR(w[i - 15], 7) ^ RUGP_ROTR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = RUGP_ROTR(w[i - 2], 17) ^ RUGP_ROTR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t s1 = RUGP_ROTR(e, 6) ^ RUGP_ROTR(e, 11) ^ RUGP_ROTR(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + s1 + ch + rugp_sha256_k[i] + w[i];
        uint32_t s0 = RUGP_ROTR(a, 2) ^ RUGP_ROTR(a, 13) ^ RUGP_ROTR(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = s0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

void rugp_sha256_init(rugp_sha256_ctx *ctx) {
    static const uint32_t initial[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(ctx->state, initial, sizeof initial);
    ctx->total = 0;
    ctx->used = 0;
}

void rugp_sha256_update(rugp_sha256_ctx *ctx, const void *data, size_t size) {
    const uint8_t *p = (const uint8_t *)data;
    ctx->total += size;
    while (size) {
        if (ctx->used == 0 && size >= 64) {
            rugp_sha256_block(ctx, p);
            p += 64;
            size -= 64;
            continue;
        }
        size_t take = 64 - ctx->used;
        if (take > size) take = size;
        memcpy(ctx->block + ctx->used, p, take);
        ctx->used += take;
        p += take;
        size -= take;
        if (ctx->used == 64) {
            rugp_sha256_block(ctx, ctx->block);
            ctx->used = 0;
        }
    }
}

void rugp_sha256_final(rugp_sha256_ctx *ctx, uint8_t digest[32]) {
    uint64_t bits = ctx->total * 8;
    uint8_t pad = 0x80;
    uint64_t saved_total = ctx->total;
    rugp_sha256_update(ctx, &pad, 1);
    uint8_t zero = 0;
    while (ctx->used != 56) rugp_sha256_update(ctx, &zero, 1);
    uint8_t length[8];
    for (int i = 0; i < 8; i++) length[i] = (uint8_t)(bits >> (56 - 8 * i));
    rugp_sha256_update(ctx, length, 8);
    (void)saved_total;
    for (int i = 0; i < 8; i++) {
        digest[4 * i] = (uint8_t)(ctx->state[i] >> 24);
        digest[4 * i + 1] = (uint8_t)(ctx->state[i] >> 16);
        digest[4 * i + 2] = (uint8_t)(ctx->state[i] >> 8);
        digest[4 * i + 3] = (uint8_t)ctx->state[i];
    }
}

static void rugp_sha256_hex(const void *data, size_t size, char out[65], const char *digits) {
    rugp_sha256_ctx ctx;
    uint8_t digest[32];
    rugp_sha256_init(&ctx);
    rugp_sha256_update(&ctx, data, size);
    rugp_sha256_final(&ctx, digest);
    for (int i = 0; i < 32; i++) {
        out[2 * i] = digits[digest[i] >> 4];
        out[2 * i + 1] = digits[digest[i] & 15];
    }
    out[64] = '\0';
}

void rugp_sha256_hex_upper(const void *data, size_t size, char out[65]) {
    rugp_sha256_hex(data, size, out, "0123456789ABCDEF");
}

void rugp_sha256_hex_lower(const void *data, size_t size, char out[65]) {
    rugp_sha256_hex(data, size, out, "0123456789abcdef");
}
