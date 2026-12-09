#include "../../include/rugp/io.h"
#include "../../include/rugp/error.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif

static rugp_sb *rugp_io_capture_out = NULL;
static rugp_sb *rugp_io_capture_err = NULL;

void rugp_io_init(void) {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#endif
}

void rugp_io_capture(rugp_sb *out, rugp_sb *err) {
    rugp_io_capture_out = out;
    rugp_io_capture_err = err;
}

void rugp_io_flush(void) {
    fflush(stdout);
    fflush(stderr);
}

/* Python's stderr uses errors="backslashreplace": a lone surrogate (kept as
 * WTF-8 ED A0..BF xx) is written as "\udXXX". */
static void rugp_io_backslashreplace(rugp_sb *out, const char *data, size_t size) {
    for (size_t i = 0; i < size; i++) {
        unsigned char b = (unsigned char)data[i];
        if (b == 0xED && i + 2 < size && ((unsigned char)data[i + 1] & 0xE0) == 0xA0) {
            unsigned cp = 0xD000u | (((unsigned char)data[i + 1] & 0x3Fu) << 6) | ((unsigned char)data[i + 2] & 0x3Fu);
            rugp_sb_printf(out, "\\u%04x", cp);
            i += 2;
        } else {
            rugp_sb_putc(out, (char)b);
        }
    }
}

#ifdef _WIN32
static int rugp_io_console_write(FILE *stream, const char *data, size_t size) {
    HANDLE handle = (HANDLE)_get_osfhandle(_fileno(stream));
    DWORD mode;
    if (handle == INVALID_HANDLE_VALUE || !GetConsoleMode(handle, &mode)) return 0;
    fflush(stream);
    if (size == 0) return 1;
    int wide_len = MultiByteToWideChar(CP_UTF8, 0, data, (int)size, NULL, 0);
    if (wide_len <= 0) return 0;
    wchar_t *wide = (wchar_t *)rugp_xmalloc((size_t)wide_len * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, data, (int)size, wide, wide_len);
    DWORD written = 0;
    WriteConsoleW(handle, wide, (DWORD)wide_len, &written, NULL);
    free(wide);
    return 1;
}
#endif

void rugp_io_write(int stream, const char *data, size_t size) {
    rugp_sb replaced;
    rugp_sb_init(&replaced);
    if (stream == RUGP_STDERR && memchr(data, 0xED, size)) {
        rugp_io_backslashreplace(&replaced, data, size);
        data = replaced.data;
        size = replaced.len;
    }
    rugp_sb *capture = stream == RUGP_STDOUT ? rugp_io_capture_out : rugp_io_capture_err;
    if (capture) {
        rugp_sb_put(capture, data, size);
        rugp_sb_free(&replaced);
        return;
    }
    FILE *target = stream == RUGP_STDOUT ? stdout : stderr;
#ifdef _WIN32
    if (!rugp_io_console_write(target, data, size)) {
        size_t start = 0;
        for (size_t i = 0; i < size; i++) {
            if (data[i] == '\n') {
                if (i > start) fwrite(data + start, 1, i - start, target);
                fwrite("\r\n", 1, 2, target);
                start = i + 1;
            }
        }
        if (size > start) fwrite(data + start, 1, size - start, target);
    }
#else
    fwrite(data, 1, size, target);
#endif
    if (stream == RUGP_STDERR) fflush(target);
    rugp_sb_free(&replaced);
}

void rugp_io_puts(int stream, const char *text) {
    rugp_io_write(stream, text, strlen(text));
}

void rugp_io_printf(int stream, const char *format, ...) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(&sb, format, args);
    va_end(args);
    rugp_io_write(stream, sb.data ? sb.data : "", sb.len);
    rugp_sb_free(&sb);
}

static const char *rugp_err_kind_name(rugp_err_kind kind) {
    switch (kind) {
    case RUGP_E_VALUE: return "ValueError";
    case RUGP_E_TYPE: return "TypeError";
    case RUGP_E_ATTRIBUTE: return "AttributeError";
    case RUGP_E_OVERFLOW: return "OverflowError";
    case RUGP_E_RECURSION: return "RecursionError";
    case RUGP_E_RUNTIME: return "RuntimeError";
    case RUGP_E_OS: return "OSError";
    case RUGP_E_UNICODE_DECODE: return "UnicodeDecodeError";
    case RUGP_E_UNICODE_ENCODE: return "UnicodeEncodeError";
    case RUGP_E_JSON_DECODE: return "JSONDecodeError";
    case RUGP_E_CSV: return "csv.Error";
    case RUGP_E_ASSERT: return "AssertionError";
    case RUGP_E_CRSA: return "CrsaRebuildError";
    case RUGP_E_CVM_POOL: return "CvmPoolError";
    case RUGP_E_CRIMP: return "CrimpDecodeError";
    case RUGP_E_IMAGE_EXTRACT: return "ImageExtractError";
    case RUGP_E_ROUTE: return "RouteError";
    case RUGP_E_CRSA_TEXT_EXTRACT: return "CrsaTextExtractError";
    case RUGP_E_KEY: return "KeyError";
    case RUGP_E_INDEX: return "IndexError";
    case RUGP_E_STOP_ITERATION: return "StopIteration";
    case RUGP_E_STRUCT: return "struct.error";
    case RUGP_E_VM_STREAM: return "VmStreamError";
    case RUGP_E_RIO_REBUILD: return "RioRebuildError";
    case RUGP_E_MEMORY: return "MemoryError";
    case RUGP_E_EOF: return "EOFError";
    default: return "Exception";
    }
}

int rugp_uncaught(const char *prog, const rugp_err *err) {
    rugp_io_printf(RUGP_STDERR, "%s: internal error: %s: ", prog, rugp_err_kind_name(err->kind));
    if (err->msg) rugp_io_write(RUGP_STDERR, err->msg, err->len);
    rugp_io_puts(RUGP_STDERR, "\n");
    return 1;
}
