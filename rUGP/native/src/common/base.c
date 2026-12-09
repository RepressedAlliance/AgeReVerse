#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"

static void rugp_out_of_memory(void) {
    fputs("rugp-tools: out of memory\n", stderr);
    abort();
}

void *rugp_xmalloc(size_t size) {
    void *pointer = malloc(size ? size : 1);
    if (!pointer) rugp_out_of_memory();
    return pointer;
}

void *rugp_xcalloc(size_t count, size_t size) {
    void *pointer = calloc(count ? count : 1, size ? size : 1);
    if (!pointer) rugp_out_of_memory();
    return pointer;
}

void *rugp_xrealloc(void *pointer, size_t size) {
    void *result = realloc(pointer, size ? size : 1);
    if (!result) rugp_out_of_memory();
    return result;
}

char *rugp_xstrdup(const char *text) {
    return (char *)rugp_xmemdup(text, strlen(text) + 1);
}

void *rugp_xmemdup(const void *data, size_t size) {
    void *copy = rugp_xmalloc(size);
    if (size) memcpy(copy, data, size);
    return copy;
}

void rugp_sb_init(rugp_sb *sb) {
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
}

void rugp_sb_free(rugp_sb *sb) {
    free(sb->data);
    rugp_sb_init(sb);
}

void rugp_sb_reserve(rugp_sb *sb, size_t extra) {
    size_t needed = sb->len + extra + 1;
    if (needed <= sb->cap) return;
    size_t cap = sb->cap ? sb->cap : 64;
    while (cap < needed) cap *= 2;
    sb->data = (char *)rugp_xrealloc(sb->data, cap);
    sb->cap = cap;
}

void rugp_sb_put(rugp_sb *sb, const void *data, size_t size) {
    rugp_sb_reserve(sb, size);
    if (size) memcpy(sb->data + sb->len, data, size);
    sb->len += size;
    sb->data[sb->len] = '\0';
}

void rugp_sb_putc(rugp_sb *sb, char c) {
    rugp_sb_put(sb, &c, 1);
}

void rugp_sb_puts(rugp_sb *sb, const char *text) {
    rugp_sb_put(sb, text, strlen(text));
}

void rugp_sb_vprintf(rugp_sb *sb, const char *format, va_list args) {
    va_list copy;
    va_copy(copy, args);
    int needed = vsnprintf(NULL, 0, format, copy);
    va_end(copy);
    if (needed < 0) return;
    rugp_sb_reserve(sb, (size_t)needed);
    vsnprintf(sb->data + sb->len, (size_t)needed + 1, format, args);
    sb->len += (size_t)needed;
}

void rugp_sb_printf(rugp_sb *sb, const char *format, ...) {
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(sb, format, args);
    va_end(args);
}

char *rugp_sb_take(rugp_sb *sb) {
    if (!sb->data) rugp_sb_reserve(sb, 0), sb->data[0] = '\0';
    char *data = sb->data;
    rugp_sb_init(sb);
    return data;
}

char *rugp_strprintf(const char *format, ...) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(&sb, format, args);
    va_end(args);
    return rugp_sb_take(&sb);
}

uint16_t rugp_le16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

uint32_t rugp_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void rugp_put_le32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

void rugp_hex_spaced(rugp_sb *sb, const uint8_t *data, size_t size) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < size; i++) {
        if (i) rugp_sb_putc(sb, ' ');
        rugp_sb_putc(sb, digits[data[i] >> 4]);
        rugp_sb_putc(sb, digits[data[i] & 15]);
    }
}

/* ---- errors ---- */

static int rugp_fail_set(rugp_err *err, rugp_err_kind kind, char *message, size_t len) {
    if (!err) {
        free(message);
        return -1;
    }
    free(err->msg);
    err->kind = kind;
    err->msg = message;
    err->len = len;
    return -1;
}

int rugp_fail_owned(rugp_err *err, rugp_err_kind kind, char *message) {
    return rugp_fail_set(err, kind, message, strlen(message));
}

int rugp_fail_sb(rugp_err *err, rugp_err_kind kind, rugp_sb *message) {
    size_t len = message->len;
    return rugp_fail_set(err, kind, rugp_sb_take(message), len);
}

int rugp_fail(rugp_err *err, rugp_err_kind kind, const char *format, ...) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(&sb, format, args);
    va_end(args);
    return rugp_fail_sb(err, kind, &sb);
}

void rugp_err_clear(rugp_err *err) {
    free(err->msg);
    err->msg = NULL;
    err->len = 0;
    err->kind = RUGP_OK;
}

int rugp_err_is_value_error(rugp_err_kind kind) {
    switch (kind) {
    case RUGP_E_VALUE:
    case RUGP_E_UNICODE_DECODE:
    case RUGP_E_UNICODE_ENCODE:
    case RUGP_E_JSON_DECODE:
    case RUGP_E_CRSA:
    case RUGP_E_CVM_POOL:
    case RUGP_E_CRIMP:
    case RUGP_E_CRSA_TEXT_EXTRACT:
    case RUGP_E_VM_STREAM:
    case RUGP_E_RIO_REBUILD:
        return 1;
    default:
        return 0;
    }
}
