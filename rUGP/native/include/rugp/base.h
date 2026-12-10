/* Base helpers shared by all rugp-tools code.
 *
 * Memory: rugp_xmalloc/rugp_xcalloc/rugp_xrealloc/rugp_xstrdup/rugp_xmemdup never
 * return NULL; allocation failure prints a message and aborts (the Python tools
 * would raise MemoryError, which none of them handle).
 *
 * String/byte builder rugp_sb {data, len, cap}: data stays NUL-terminated after
 * every append, so it can hold binary data and C strings alike.
 *   rugp_sb_put(sb, data, n), rugp_sb_putc, rugp_sb_puts, rugp_sb_printf (vsnprintf
 *   syntax; use long long casts with %lld/%llu, not %zu), rugp_sb_take (returns the
 *   heap buffer and resets the builder), rugp_sb_free.
 *
 * Little-endian readers rugp_le16/rugp_le32 read from unaligned byte pointers;
 * rugp_put_le32 writes one.
 * rugp_hex_spaced appends Python bytes.hex(" ") (lowercase, space separated).
 */
#ifndef RUGP_BASE_H
#define RUGP_BASE_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct rugp_sb {
    char *data;
    size_t len;
    size_t cap;
} rugp_sb;

void *rugp_xmalloc(size_t size);
void *rugp_xcalloc(size_t count, size_t size);
void *rugp_xrealloc(void *pointer, size_t size);
char *rugp_xstrdup(const char *text);
void *rugp_xmemdup(const void *data, size_t size);

void rugp_sb_init(rugp_sb *sb);
void rugp_sb_free(rugp_sb *sb);
void rugp_sb_reserve(rugp_sb *sb, size_t extra);
void rugp_sb_put(rugp_sb *sb, const void *data, size_t size);
void rugp_sb_putc(rugp_sb *sb, char c);
void rugp_sb_puts(rugp_sb *sb, const char *text);
void rugp_sb_printf(rugp_sb *sb, const char *format, ...);
void rugp_sb_vprintf(rugp_sb *sb, const char *format, va_list args);
char *rugp_sb_take(rugp_sb *sb);
char *rugp_strprintf(const char *format, ...);

uint16_t rugp_le16(const uint8_t *p);
uint32_t rugp_le32(const uint8_t *p);
void rugp_put_le32(uint8_t *p, uint32_t value);
void rugp_hex_spaced(rugp_sb *sb, const uint8_t *data, size_t size);

#endif
