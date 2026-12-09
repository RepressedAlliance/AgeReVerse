#include "../../include/rugp/fileio.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/utf.h"

#include <errno.h>
#include <time.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

/* ---------- platform strings ---------- */

#ifdef _WIN32
wchar_t *rugp_win_widen(const char *text) {
    size_t len = strlen(text), i = 0, n = 0;
    wchar_t *out = (wchar_t *)rugp_xmalloc((len + 1) * sizeof(wchar_t));
    while (i < len) {
        uint32_t c = rugp_wtf8_next(text, len, &i);
        if (c >= 0x10000) {
            c -= 0x10000;
            out[n++] = (wchar_t)(0xD800 | (c >> 10));
            out[n++] = (wchar_t)(0xDC00 | (c & 0x3FF));
        } else {
            out[n++] = (wchar_t)c;
        }
    }
    out[n] = 0;
    return out;
}

char *rugp_win_narrow(const wchar_t *wide, size_t len) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    for (size_t i = 0; i < len; i++) {
        uint32_t u = (uint16_t)wide[i];
        if (u >= 0xD800 && u <= 0xDBFF && i + 1 < len && (uint16_t)wide[i + 1] >= 0xDC00 &&
            (uint16_t)wide[i + 1] <= 0xDFFF) {
            u = 0x10000 + ((u - 0xD800) << 10) + ((uint16_t)wide[i + 1] - 0xDC00);
            i++;
        }
        rugp_utf8_append(&sb, u);
    }
    return rugp_sb_take(&sb);
}
#endif

FILE *rugp_fopen(const char *path, const char *mode) {
#ifdef _WIN32
    wchar_t *wpath = rugp_win_widen(path);
    wchar_t *wmode = rugp_win_widen(mode);
    FILE *file = _wfopen(wpath, wmode);
    free(wpath);
    free(wmode);
    return file;
#else
    return fopen(path, mode);
#endif
}

int rugp_fseek64(FILE *file, int64_t offset) {
#ifdef _WIN32
    return _fseeki64(file, offset, SEEK_SET);
#else
    return fseeko(file, (off_t)offset, SEEK_SET);
#endif
}

/* ---------- OSError text ---------- */

int rugp_oserror_errno(rugp_err *err, int errnum, const char *filename) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_printf(&sb, "[Errno %d] %s", errnum, errnum ? strerror(errnum) : "Error");
    if (filename) {
        rugp_sb_puts(&sb, ": ");
        rugp_py_repr_str(&sb, filename, strlen(filename));
    }
    return rugp_fail_owned(err, RUGP_E_OS, rugp_sb_take(&sb));
}

static void rugp_win_message(rugp_sb *out, unsigned long code) {
#ifdef _WIN32
    wchar_t *buffer = NULL;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                             NULL, (DWORD)code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPWSTR)&buffer, 0, NULL);
    if (n == 0 || !buffer) {
        rugp_sb_printf(out, "Windows Error 0x%lx", code);
        return;
    }
    while (n > 0 && (buffer[n - 1] <= L' ' || buffer[n - 1] == L'.')) n--;
    char *text = rugp_win_narrow(buffer, n);
    rugp_sb_puts(out, text);
    free(text);
    LocalFree(buffer);
#else
    rugp_sb_printf(out, "Windows Error 0x%lx", code);
#endif
}

int rugp_oserror_win(rugp_err *err, unsigned long code, const char *filename) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_printf(&sb, "[WinError %lu] ", code);
    rugp_win_message(&sb, code);
    if (filename) {
        rugp_sb_puts(&sb, ": ");
        rugp_py_repr_str(&sb, filename, strlen(filename));
    }
    return rugp_fail_owned(err, RUGP_E_OS, rugp_sb_take(&sb));
}

/* ---------- reading ---------- */

int rugp_read_file_py(const char *path, rugp_sb *out, rugp_err *err) {
    FILE *file = rugp_fopen(path, "rb");
    if (!file) return rugp_oserror_errno(err, errno, path);
    char buffer[65536];
    size_t n;
    while ((n = fread(buffer, 1, sizeof buffer, file)) > 0) rugp_sb_put(out, buffer, n);
    int failed = ferror(file);
    int saved = errno;
    fclose(file);
    if (failed) return rugp_oserror_errno(err, saved ? saved : EIO, NULL);
    if (!out->data) rugp_sb_reserve(out, 0), out->data[0] = '\0';
    return 0;
}

int rugp_decode_text_py(const uint8_t *data, size_t len, int translate, rugp_sb *out, rugp_err *err) {
    static const uint8_t bom[3] = {0xEF, 0xBB, 0xBF};
    if (len < 3 && memcmp(data, bom, len) == 0) {
        /* utf_8_sig.IncrementalDecoder waits for more data and drops it at EOF. */
        rugp_sb_reserve(out, 0);
        out->data[out->len] = '\0';
        return 0;
    }
    if (len >= 3 && memcmp(data, bom, 3) == 0) {
        data += 3;
        len -= 3;
    }
    if (rugp_utf8_validate_py(data, len, err) < 0) return -1;
    rugp_sb_reserve(out, len);
    for (size_t i = 0; i < len; i++) {
        char c = (char)data[i];
        if (translate && c == '\r') {
            if (i + 1 < len && data[i + 1] == '\n') i++;
            c = '\n';
        }
        rugp_sb_putc(out, c);
    }
    out->data[out->len] = '\0';
    return 0;
}

int rugp_read_text_py(const char *path, rugp_sb *out, rugp_err *err) {
    rugp_sb raw;
    rugp_sb_init(&raw);
    if (rugp_read_file_py(path, &raw, err) < 0) {
        rugp_sb_free(&raw);
        return -1;
    }
    int result = rugp_decode_text_py((const uint8_t *)raw.data, raw.len, 1, out, err);
    rugp_sb_free(&raw);
    return result;
}

/* ---------- stat ---------- */

#ifdef _WIN32
static int rugp_win_handle_info(HANDLE handle, rugp_stat_info *info) {
    memset(info, 0, sizeof *info);
    if (GetFileType(handle) != FILE_TYPE_DISK) return 0; /* character device or pipe */
    BY_HANDLE_FILE_INFORMATION bhfi;
    if (!GetFileInformationByHandle(handle, &bhfi)) return -1;
    info->is_dir = (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    info->is_reg = !info->is_dir;
    info->size = ((uint64_t)bhfi.nFileSizeHigh << 32) | bhfi.nFileSizeLow;
    info->dev = bhfi.dwVolumeSerialNumber;
    info->ino = ((uint64_t)bhfi.nFileIndexHigh << 32) | bhfi.nFileIndexLow;
    uint64_t t = ((uint64_t)bhfi.ftLastWriteTime.dwHighDateTime << 32) | bhfi.ftLastWriteTime.dwLowDateTime;
    info->mtime_ns = ((int64_t)t - 116444736000000000LL) * 100;
    return 0;
}

static int rugp_win_stat(const char *path, rugp_stat_info *info, DWORD *code) {
    wchar_t *wide = rugp_win_widen(path);
    HANDLE handle = CreateFileW(wide, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) {
        *code = GetLastError();
        return -1;
    }
    int result = rugp_win_handle_info(handle, info);
    if (result < 0) *code = GetLastError();
    CloseHandle(handle);
    return result;
}
#else
static void rugp_posix_info(const struct stat *st, rugp_stat_info *info) {
    memset(info, 0, sizeof *info);
    info->is_reg = S_ISREG(st->st_mode) ? 1 : 0;
    info->is_dir = S_ISDIR(st->st_mode) ? 1 : 0;
    info->size = (uint64_t)st->st_size;
    info->dev = (uint64_t)st->st_dev;
    info->ino = (uint64_t)st->st_ino;
    info->mtime_ns = (int64_t)st->st_mtim.tv_sec * 1000000000LL + (int64_t)st->st_mtim.tv_nsec;
}
#endif

int rugp_stat_py(const char *path, rugp_stat_info *info, rugp_err *err) {
#ifdef _WIN32
    DWORD code = 0;
    if (rugp_win_stat(path, info, &code) < 0) return rugp_oserror_win(err, code, path);
    return 0;
#else
    struct stat st;
    if (stat(path, &st) != 0) return rugp_oserror_errno(err, errno, path);
    rugp_posix_info(&st, info);
    return 0;
#endif
}

int rugp_fstat_info(FILE *file, rugp_stat_info *info) {
#ifdef _WIN32
    HANDLE handle = (HANDLE)_get_osfhandle(_fileno(file));
    if (handle == INVALID_HANDLE_VALUE) return -1;
    return rugp_win_handle_info(handle, info);
#else
    struct stat st;
    if (fstat(fileno(file), &st) != 0) return -1;
    rugp_posix_info(&st, info);
    return 0;
#endif
}

int rugp_stat_identity_equal(const rugp_stat_info *a, const rugp_stat_info *b) {
    return a->dev == b->dev && a->ino == b->ino && a->size == b->size && a->mtime_ns == b->mtime_ns;
}

/* pathlib._ignore_error: ENOENT, ENOTDIR, EBADF, ELOOP and winerror 21, 123,
 * 1921 (Windows error codes reach errno through CPython's winerror_to_errno). */
static int rugp_stat_ignorable(int is_win, unsigned long code) {
    if (is_win) {
        static const unsigned long codes[] = {2, 3, 15, 18, 53, 67, 161, 206, 6, 114, 130, 21, 123, 1921};
        for (size_t i = 0; i < sizeof codes / sizeof codes[0]; i++)
            if (codes[i] == code) return 1;
        return 0;
    }
    return code == ENOENT || code == ENOTDIR || code == EBADF
#ifdef ELOOP
           || code == ELOOP
#endif
        ;
}

int rugp_stat_or_missing_py(const char *display, rugp_stat_info *info, rugp_err *err) {
#ifdef _WIN32
    DWORD code = 0;
    if (rugp_win_stat(display, info, &code) == 0) return 1;
    if (rugp_stat_ignorable(1, code)) return 0;
    return rugp_oserror_win(err, code, display);
#else
    struct stat st;
    if (stat(display, &st) == 0) {
        rugp_posix_info(&st, info);
        return 1;
    }
    int saved = errno;
    if (rugp_stat_ignorable(0, (unsigned long)saved)) return 0;
    return rugp_oserror_errno(err, saved, display);
#endif
}

int rugp_exists_py(const char *display, rugp_err *err) {
    rugp_stat_info info;
    return rugp_stat_or_missing_py(display, &info, err);
}

int rugp_is_file_py(const char *display, rugp_err *err) {
    rugp_stat_info info;
    int found = rugp_stat_or_missing_py(display, &info, err);
    return found < 0 ? -1 : found && info.is_reg;
}

/* ---------- realpath ---------- */

static char *rugp_getcwd(void) {
#ifdef _WIN32
    DWORD n = GetCurrentDirectoryW(0, NULL);
    wchar_t *buffer = (wchar_t *)rugp_xmalloc((size_t)(n + 1) * sizeof(wchar_t));
    DWORD got = GetCurrentDirectoryW(n + 1, buffer);
    char *result = rugp_win_narrow(buffer, got);
    free(buffer);
    return result;
#else
    size_t size = 256;
    char *buffer = NULL;
    for (;;) {
        buffer = (char *)rugp_xrealloc(buffer, size);
        if (getcwd(buffer, size)) return buffer;
        if (errno != ERANGE) {
            buffer[0] = '\0';
            return buffer;
        }
        size *= 2;
    }
#endif
}

/* An OS failure inside realpath: errno or winerror plus the filename shown. */
typedef struct rugp_os_failure {
    int is_win;
    unsigned long code;
    char *filename;
} rugp_os_failure;

static int rugp_os_failure_raise(rugp_os_failure *failure, rugp_err *err) {
    int loop = failure->is_win ? failure->code == 1921 : 0;
#ifndef _WIN32
    if (!failure->is_win && failure->code == ELOOP) loop = 1;
#endif
    int result;
    if (loop) {
        rugp_sb sb;
        rugp_sb_init(&sb);
        rugp_sb_puts(&sb, "Symlink loop from ");
        rugp_py_repr_str(&sb, failure->filename, strlen(failure->filename));
        result = rugp_fail_owned(err, RUGP_E_RUNTIME, rugp_sb_take(&sb));
    } else if (failure->is_win) {
        result = rugp_oserror_win(err, failure->code, failure->filename);
    } else {
        result = rugp_oserror_errno(err, (int)failure->code, failure->filename);
    }
    free(failure->filename);
    failure->filename = NULL;
    return result;
}

#ifdef _WIN32
static int rugp_win_finalpath(const char *path, char **out, unsigned long *code) {
    wchar_t *wide = rugp_win_widen(path);
    HANDLE handle = CreateFileW(wide, 0, 0, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) {
        *code = GetLastError();
        return -1;
    }
    DWORD size = MAX_PATH;
    wchar_t *buffer = NULL;
    int result = -1;
    for (;;) {
        buffer = (wchar_t *)rugp_xrealloc(buffer, ((size_t)size + 1) * sizeof(wchar_t));
        DWORD n = GetFinalPathNameByHandleW(handle, buffer, size, VOLUME_NAME_DOS);
        if (n == 0) {
            *code = GetLastError();
            break;
        }
        if (n < size) {
            *out = rugp_win_narrow(buffer, n);
            result = 0;
            break;
        }
        size = n + 1;
    }
    free(buffer);
    CloseHandle(handle);
    return result;
}

static int rugp_winerror_allowed(unsigned long code) {
    static const unsigned long allowed[] = {1, 2, 3, 5, 21, 32, 50, 53, 65, 67, 87, 123, 161, 1920, 1921};
    for (size_t i = 0; i < sizeof allowed / sizeof allowed[0]; i++)
        if (allowed[i] == code) return 1;
    return 0;
}

static int rugp_win_finalpath_nonstrict(char *path, char **out, rugp_os_failure *failure) {
    char *tail = rugp_xstrdup("");
    while (path[0]) {
        char *final = NULL;
        unsigned long code = 0;
        if (rugp_win_finalpath(path, &final, &code) == 0) {
            *out = tail[0] ? rugp_path_join2(final, tail) : rugp_xstrdup(final);
            free(final);
            free(tail);
            free(path);
            return 0;
        }
        if (!rugp_winerror_allowed(code)) {
            failure->is_win = 1;
            failure->code = code;
            failure->filename = path;
            free(tail);
            return -1;
        }
        char *head, *name;
        rugp_path_split(path, &head, &name);
        free(path);
        path = head;
        if (path[0] && !name[0]) {
            *out = rugp_strprintf("%s%s", path, tail);
            free(name);
            free(tail);
            free(path);
            return 0;
        }
        char *joined = tail[0] ? rugp_path_join2(name, tail) : rugp_xstrdup(name);
        free(tail);
        free(name);
        tail = joined;
    }
    free(path);
    *out = tail;
    return 0;
}

static int rugp_realpath(const char *display, int strict, char **out, rugp_os_failure *failure) {
    char *path = rugp_path_normpath(display);
    rugp_sb lowered;
    rugp_sb_init(&lowered);
    rugp_py_lower_utf8(&lowered, path, strlen(path));
    int is_nul = lowered.len == 3 && memcmp(lowered.data, "nul", 3) == 0;
    rugp_sb_free(&lowered);
    if (is_nul) {
        free(path);
        *out = rugp_xstrdup("\\\\.\\NUL");
        return 0;
    }
    int had_prefix = strncmp(path, "\\\\?\\", 4) == 0;
    if (!had_prefix && !rugp_path_isabs(path)) {
        char *cwd = rugp_getcwd();
        char *joined = rugp_path_join2(cwd, path);
        free(cwd);
        free(path);
        path = joined;
    }
    char *final = NULL;
    unsigned long code = 0, initial = 0;
    if (rugp_win_finalpath(path, &final, &code) < 0) {
        if (strict) {
            failure->is_win = 1;
            failure->code = code;
            failure->filename = path;
            return -1;
        }
        initial = code;
        if (rugp_win_finalpath_nonstrict(path, &final, failure) < 0) return -1;
        path = NULL;
    }
    free(path);
    if (!had_prefix && strncmp(final, "\\\\?\\", 4) == 0) {
        char *spath = strncmp(final, "\\\\?\\UNC\\", 8) == 0 ? rugp_strprintf("\\\\%s", final + 8)
                                                            : rugp_xstrdup(final + 4);
        char *again = NULL;
        if (rugp_win_finalpath(spath, &again, &code) == 0) {
            if (strcmp(again, final) == 0) {
                free(final);
                final = spath;
                spath = NULL;
            }
            free(again);
        } else if (code == initial) {
            free(final);
            final = spath;
            spath = NULL;
        }
        free(spath);
    }
    *out = final;
    return 0;
}
#else
typedef struct rugp_seen_link {
    char *link;
    char *resolved; /* NULL while being resolved */
} rugp_seen_link;

typedef struct rugp_seen_links {
    rugp_seen_link *items;
    size_t len, cap;
} rugp_seen_links;

static long rugp_seen_find(rugp_seen_links *seen, const char *link) {
    for (size_t i = 0; i < seen->len; i++)
        if (strcmp(seen->items[i].link, link) == 0) return (long)i;
    return -1;
}

static char *rugp_readlink(const char *path) {
    size_t size = 256;
    char *buffer = NULL;
    for (;;) {
        buffer = (char *)rugp_xrealloc(buffer, size);
        ssize_t n = readlink(path, buffer, size);
        if (n < 0) {
            free(buffer);
            return NULL;
        }
        if ((size_t)n < size) {
            buffer[n] = '\0';
            return buffer;
        }
        size *= 2;
    }
}

/* posixpath._joinrealpath; *path and the result are heap strings. */
static int rugp_joinrealpath(char **path_io, const char *rest_in, int strict, rugp_seen_links *seen, int *ok,
                             rugp_os_failure *failure) {
    char *path = *path_io;
    const char *rest = rest_in;
    if (rest[0] == '/') {
        rest++;
        free(path);
        path = rugp_xstrdup("/");
    }
    *ok = 1;
    while (rest[0]) {
        const char *slash = strchr(rest, '/');
        size_t name_len = slash ? (size_t)(slash - rest) : strlen(rest);
        char *name = (char *)rugp_xmemdup(rest, name_len + 1);
        name[name_len] = '\0';
        rest = slash ? slash + 1 : rest + name_len;
        if (!name[0] || strcmp(name, ".") == 0) {
            free(name);
            continue;
        }
        if (strcmp(name, "..") == 0) {
            free(name);
            if (path[0]) {
                char *head, *tail;
                rugp_path_split(path, &head, &tail);
                free(path);
                path = head;
                if (strcmp(tail, "..") == 0) {
                    char *a = rugp_path_join2(path, "..");
                    char *b = rugp_path_join2(a, "..");
                    free(a);
                    free(path);
                    path = b;
                }
                free(tail);
            } else {
                free(path);
                path = rugp_xstrdup("..");
            }
            continue;
        }
        char *newpath = rugp_path_join2(path, name);
        free(name);
        struct stat st;
        int is_link = 0;
        if (lstat(newpath, &st) != 0) {
            if (strict) {
                failure->is_win = 0;
                failure->code = (unsigned long)errno;
                failure->filename = newpath;
                free(path);
                *path_io = NULL;
                return -1;
            }
        } else {
            is_link = S_ISLNK(st.st_mode);
        }
        if (!is_link) {
            free(path);
            path = newpath;
            continue;
        }
        long found = rugp_seen_find(seen, newpath);
        if (found >= 0) {
            if (seen->items[found].resolved) {
                free(path);
                path = rugp_xstrdup(seen->items[found].resolved);
                free(newpath);
                continue;
            }
            if (strict) {
                struct stat st2;
                if (stat(newpath, &st2) != 0) {
                    failure->is_win = 0;
                    failure->code = (unsigned long)errno;
                    failure->filename = newpath;
                    free(path);
                    *path_io = NULL;
                    return -1;
                }
            } else {
                free(path);
                path = rugp_path_join2(newpath, rest);
                free(newpath);
                *ok = 0;
                *path_io = path;
                return 0;
            }
        }
        if (seen->len == seen->cap) {
            seen->cap = seen->cap ? seen->cap * 2 : 8;
            seen->items = (rugp_seen_link *)rugp_xrealloc(seen->items, seen->cap * sizeof(rugp_seen_link));
        }
        size_t index = seen->len++;
        seen->items[index].link = rugp_xstrdup(newpath);
        seen->items[index].resolved = NULL;
        char *target = rugp_readlink(newpath);
        if (!target) {
            failure->is_win = 0;
            failure->code = (unsigned long)errno;
            failure->filename = newpath;
            free(path);
            *path_io = NULL;
            return -1;
        }
        int inner_ok = 1;
        if (rugp_joinrealpath(&path, target, strict, seen, &inner_ok, failure) < 0) {
            free(target);
            free(newpath);
            *path_io = NULL;
            return -1;
        }
        free(target);
        if (!inner_ok) {
            char *joined = rugp_path_join2(path, rest);
            free(path);
            free(newpath);
            *ok = 0;
            *path_io = joined;
            return 0;
        }
        free(seen->items[index].resolved);
        seen->items[index].resolved = rugp_xstrdup(path);
        free(newpath);
    }
    *path_io = path;
    return 0;
}

static int rugp_realpath(const char *display, int strict, char **out, rugp_os_failure *failure) {
    rugp_seen_links seen = {NULL, 0, 0};
    char *path = rugp_xstrdup("");
    int ok = 1;
    int result = rugp_joinrealpath(&path, display, strict, &seen, &ok, failure);
    for (size_t i = 0; i < seen.len; i++) {
        free(seen.items[i].link);
        free(seen.items[i].resolved);
    }
    free(seen.items);
    if (result < 0) return -1;
    if (!rugp_path_isabs(path)) {
        char *cwd = rugp_getcwd();
        char *joined = rugp_path_join2(cwd, path);
        free(cwd);
        free(path);
        path = joined;
    }
    *out = rugp_path_normpath(path);
    free(path);
    return 0;
}
#endif

int rugp_resolve_py(const char *display, int strict, char **out, rugp_err *err) {
    rugp_os_failure failure = {0, 0, NULL};
    char *real = NULL;
    if (rugp_realpath(display, strict, &real, &failure) < 0) return rugp_os_failure_raise(&failure, err);
    if (!strict) {
        /* Path.resolve(strict=False) stats the result only to turn loops into RuntimeError. */
#ifdef _WIN32
        rugp_stat_info info;
        DWORD code = 0;
        if (rugp_win_stat(real, &info, &code) < 0 && code == 1921) {
            failure.is_win = 1;
            failure.code = code;
            failure.filename = real;
            return rugp_os_failure_raise(&failure, err);
        }
#else
        struct stat st;
        if (stat(real, &st) != 0 && errno == ELOOP) {
            failure.code = ELOOP;
            failure.filename = real;
            return rugp_os_failure_raise(&failure, err);
        }
#endif
    }
    *out = rugp_path_display(real);
    free(real);
    return 0;
}

/* ---------- writing ---------- */

static int rugp_os_mkdir(const char *path, rugp_err *err, int *not_found) {
    *not_found = 0;
#ifdef _WIN32
    wchar_t *wide = rugp_win_widen(path);
    BOOL ok = CreateDirectoryW(wide, NULL);
    free(wide);
    if (ok) return 0;
    DWORD code = GetLastError();
    *not_found = code == 2 || code == 3 || code == 15 || code == 53 || code == 67 || code == 161 || code == 206;
    return rugp_oserror_win(err, code, path);
#else
    if (mkdir(path, 0777) == 0) return 0;
    int saved = errno;
    *not_found = saved == ENOENT;
    return rugp_oserror_errno(err, saved, path);
#endif
}

static int rugp_is_dir(const char *path) {
    rugp_stat_info info;
    rugp_err err = RUGP_ERR_INIT;
    int ok = rugp_stat_py(path, &info, &err) == 0 && info.is_dir;
    rugp_err_clear(&err);
    return ok;
}

int rugp_mkdir_parents_py(const char *dir, rugp_err *err) {
    int not_found = 0;
    if (rugp_os_mkdir(dir, err, &not_found) == 0) return 0;
    if (not_found) {
        char *parent, *name;
        rugp_path_split(dir, &parent, &name);
        free(name);
        if (strcmp(parent, dir) == 0 || !parent[0]) {
            free(parent);
            return -1;
        }
        rugp_err_clear(err);
        int result = rugp_mkdir_parents_py(parent, err);
        free(parent);
        if (result < 0) return -1;
        if (rugp_os_mkdir(dir, err, &not_found) == 0) return 0;
    }
    if (!rugp_is_dir(dir)) return -1;
    rugp_err_clear(err);
    return 0;
}

static int rugp_os_replace(const char *source, const char *target, rugp_err *err) {
#ifdef _WIN32
    wchar_t *ws = rugp_win_widen(source), *wt = rugp_win_widen(target);
    BOOL ok = MoveFileExW(ws, wt, MOVEFILE_REPLACE_EXISTING);
    DWORD code = ok ? 0 : GetLastError();
    free(ws);
    free(wt);
    if (ok) return 0;
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_printf(&sb, "[WinError %lu] ", (unsigned long)code);
    rugp_win_message(&sb, code);
#else
    if (rename(source, target) == 0) return 0;
    int code = errno;
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_printf(&sb, "[Errno %d] %s", code, strerror(code));
#endif
    rugp_sb_puts(&sb, ": ");
    rugp_py_repr_str(&sb, source, strlen(source));
    rugp_sb_puts(&sb, " -> ");
    rugp_py_repr_str(&sb, target, strlen(target));
    return rugp_fail_owned(err, RUGP_E_OS, rugp_sb_take(&sb));
}

static void rugp_remove(const char *path) {
#ifdef _WIN32
    wchar_t *wide = rugp_win_widen(path);
    DeleteFileW(wide);
    free(wide);
#else
    unlink(path);
#endif
}

/* os.open(path, O_RDWR | O_CREAT | O_EXCL | O_BINARY, 0o600) as a FILE*. */
static FILE *rugp_create_exclusive(const char *path) {
#ifdef _WIN32
    wchar_t *wide = rugp_win_widen(path);
    int fd = _wopen(wide, _O_RDWR | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT, _S_IREAD | _S_IWRITE);
    free(wide);
    if (fd < 0) return NULL;
    FILE *file = _fdopen(fd, "wb");
    if (!file) _close(fd);
    return file;
#else
    int fd = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return NULL;
    FILE *file = fdopen(fd, "wb");
    if (!file) close(fd);
    return file;
#endif
}

int rugp_atomic_write_py(const char *path, const void *data, size_t size, rugp_err *err) {
    static unsigned long long counter = 0;
    char *dir, *name;
    rugp_path_split(path, &dir, &name);
    if (rugp_mkdir_parents_py(dir[0] ? dir : ".", err) < 0) {
        free(dir);
        free(name);
        return -1;
    }
    static const char letters[] = "abcdefghijklmnopqrstuvwxyz0123456789_";
    unsigned long long state = (unsigned long long)time(NULL) ^ ((unsigned long long)(uintptr_t)&counter << 16);
    char *temporary = NULL;
    FILE *file = NULL;
    for (int attempt = 0; attempt < 10000 && !file; attempt++) {
        char random[9];
        state = state * 6364136223846793005ULL + 1442695040888963407ULL + (++counter);
        for (int i = 0; i < 8; i++) random[i] = letters[(state >> (8 + 5 * i)) % 37];
        random[8] = '\0';
        char *base = rugp_strprintf(".%s.%s.tmp", name, random);
        free(temporary);
        temporary = rugp_path_join2(dir[0] ? dir : ".", base);
        free(base);
        file = rugp_create_exclusive(temporary);
        if (!file && errno != EEXIST) {
            int saved = errno;
            rugp_oserror_errno(err, saved, temporary);
            free(temporary);
            free(dir);
            free(name);
            return -1;
        }
    }
    free(dir);
    free(name);
    if (!file) {
        free(temporary);
        return rugp_oserror_errno(err, EEXIST, NULL);
    }
    int failed = size && fwrite(data, 1, size, file) != size;
    failed = fflush(file) != 0 || failed;
#ifdef _WIN32
    failed = _commit(_fileno(file)) != 0 || failed;
#else
    failed = fsync(fileno(file)) != 0 || failed;
#endif
    int saved = errno;
    failed = fclose(file) != 0 || failed;
    if (failed) {
        rugp_remove(temporary);
        free(temporary);
        return rugp_oserror_errno(err, saved ? saved : EIO, NULL);
    }
    if (rugp_os_replace(temporary, path, err) < 0) {
        rugp_remove(temporary);
        free(temporary);
        return -1;
    }
    free(temporary);
    return 0;
}

/* ---------- decode_record.read_exact_extent ---------- */

int rugp_read_exact_extent(const char *path, const rugp_pyint *offset, const rugp_pyint *extent, rugp_sb *out,
                           rugp_err *err) {
    if (rugp_pyint_cmp_i64(offset, 0) < 0 || rugp_pyint_cmp_i64(extent, 0) <= 0 ||
        rugp_pyint_cmp_i64(extent, RUGP_MAX_RECORD_BYTES) > 0)
        return rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "offset/extent is invalid or exceeds the safety limit");
    char *source = NULL;
    rugp_stat_info before_path, before_handle, after_handle, after_path;
    if (rugp_resolve_py(path, 1, &source, err) < 0) {
        if (err->kind == RUGP_E_RUNTIME) return -1;
        return rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "source file is missing or inaccessible");
    }
    if (rugp_stat_py(source, &before_path, err) < 0) {
        free(source);
        return rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "source file is missing or inaccessible");
    }
    /* offset + extent > st_size; extent <= 256 MiB, so only offset can be huge. */
    if (!before_path.is_reg || offset->mag || (uint64_t)offset->small + (uint64_t)extent->small > before_path.size) {
        free(source);
        return rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "requested image extent is outside the source file");
    }
    FILE *file = rugp_fopen(source, "rb");
    if (!file) {
        int saved = errno;
        rugp_oserror_errno(err, saved, source);
        free(source);
        return -1;
    }
    if (rugp_fstat_info(file, &before_handle) < 0 || !rugp_stat_identity_equal(&before_handle, &before_path)) {
        fclose(file);
        free(source);
        return rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "source file changed before the extent was read");
    }
    size_t want = (size_t)extent->small, got = 0;
    rugp_sb_reserve(out, want);
    if (rugp_fseek64(file, offset->small) == 0) got = fread(out->data + out->len, 1, want, file);
    out->len += got;
    out->data[out->len] = '\0';
    int handle_ok = rugp_fstat_info(file, &after_handle) == 0;
    fclose(file);
    if (rugp_stat_py(source, &after_path, err) < 0) {
        free(source);
        return -1;
    }
    free(source);
    if (got != want) return rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "requested image extent was truncated");
    if (!handle_ok || !rugp_stat_identity_equal(&before_handle, &after_handle) ||
        !rugp_stat_identity_equal(&before_handle, &after_path))
        return rugp_fail(err, RUGP_E_IMAGE_EXTRACT, "source file changed while the image extent was read");
    return 0;
}

/* ---------- writeback helpers ---------- */

#include "../../include/rugp/sha256.h"

#ifndef _WIN32
#include <dirent.h>
#endif

int rugp_decode_utf8_text_py(const uint8_t *data, size_t len, int translate, rugp_sb *out, rugp_err *err) {
    if (rugp_utf8_validate_py(data, len, err) < 0) return -1;
    rugp_sb_reserve(out, len);
    for (size_t i = 0; i < len; i++) {
        char c = (char)data[i];
        if (translate && c == '\r') {
            if (i + 1 < len && data[i + 1] == '\n') i++;
            c = '\n';
        }
        rugp_sb_putc(out, c);
    }
    out->data[out->len] = '\0';
    return 0;
}

int rugp_read_text_utf8_py(const char *path, rugp_sb *out, rugp_err *err) {
    rugp_sb raw;
    rugp_sb_init(&raw);
    if (rugp_read_file_py(path, &raw, err) < 0) {
        rugp_sb_free(&raw);
        return -1;
    }
    int result = rugp_decode_utf8_text_py((const uint8_t *)raw.data, raw.len, 1, out, err);
    rugp_sb_free(&raw);
    return result;
}

static int rugp_write_all(const char *path, const void *data, size_t size, rugp_err *err) {
    FILE *file = rugp_fopen(path, "wb");
    if (!file) return rugp_oserror_errno(err, errno, path);
    int failed = size && fwrite(data, 1, size, file) != size;
    int saved = errno;
    failed = fclose(file) != 0 || failed;
    if (failed) return rugp_oserror_errno(err, saved ? saved : EIO, NULL);
    return 0;
}

int rugp_write_bytes_py(const char *path, const void *data, size_t size, rugp_err *err) {
    return rugp_write_all(path, data, size, err);
}

int rugp_write_text_py(const char *path, const char *text, size_t len, rugp_err *err) {
#ifdef _WIN32
    const int crlf = 1;
#else
    const int crlf = 0;
#endif
    FILE *file = rugp_fopen(path, "wb");
    if (!file) return rugp_oserror_errno(err, errno, path);
    if (rugp_py_utf8_encodable(text, len, crlf, err) < 0) {
        fclose(file);
        return -1;
    }
    rugp_sb sb;
    rugp_sb_init(&sb);
    for (size_t i = 0; i < len; i++) {
        if (crlf && text[i] == '\n') rugp_sb_putc(&sb, '\r');
        rugp_sb_putc(&sb, text[i]);
    }
    int failed = sb.len && fwrite(sb.data, 1, sb.len, file) != sb.len;
    int saved = errno;
    rugp_sb_free(&sb);
    failed = fclose(file) != 0 || failed;
    if (failed) return rugp_oserror_errno(err, saved ? saved : EIO, NULL);
    return 0;
}

int rugp_hash_file_py(const char *path, char hex[65], int upper, rugp_err *err) {
    FILE *file = rugp_fopen(path, "rb");
    if (!file) return rugp_oserror_errno(err, errno, path);
    rugp_sha256_ctx ctx;
    rugp_sha256_init(&ctx);
    size_t cap = 8u * 1024 * 1024;
    unsigned char *buffer = (unsigned char *)rugp_xmalloc(cap);
    size_t n;
    while ((n = fread(buffer, 1, cap, file)) > 0) rugp_sha256_update(&ctx, buffer, n);
    int failed = ferror(file);
    int saved = errno;
    free(buffer);
    fclose(file);
    if (failed) return rugp_oserror_errno(err, saved ? saved : EIO, NULL);
    uint8_t digest[32];
    rugp_sha256_final(&ctx, digest);
    static const char lower_digits[] = "0123456789abcdef", upper_digits[] = "0123456789ABCDEF";
    const char *digits = upper ? upper_digits : lower_digits;
    for (int i = 0; i < 32; i++) {
        hex[2 * i] = digits[digest[i] >> 4];
        hex[2 * i + 1] = digits[digest[i] & 15];
    }
    hex[64] = '\0';
    return 0;
}

int rugp_is_dir_py(const char *display, rugp_err *err) {
    rugp_stat_info info;
    int found = rugp_stat_or_missing_py(display, &info, err);
    return found < 0 ? -1 : found && info.is_dir;
}

int rugp_mkdir_py(const char *path, rugp_err *err) {
    int not_found = 0;
    return rugp_os_mkdir(path, err, &not_found);
}

int rugp_mkdtemp_py(const char *dir, const char *prefix, char **out, rugp_err *err) {
    static const char letters[] = "abcdefghijklmnopqrstuvwxyz0123456789_";
    static unsigned long long counter = 0;
    unsigned long long state = (unsigned long long)time(NULL) ^ ((unsigned long long)(uintptr_t)&counter << 12) ^
                               ((unsigned long long)clock() << 32);
    for (int attempt = 0; attempt < 10000; attempt++) {
        char random[9];
        state = state * 6364136223846793005ULL + 1442695040888963407ULL + (++counter);
        for (int i = 0; i < 8; i++) random[i] = letters[(state >> (8 + 5 * i)) % 37];
        random[8] = '\0';
        char *base = rugp_strprintf("%s%s", prefix, random);
        char *candidate = rugp_path_join2(dir, base);
        free(base);
        int not_found = 0;
        if (rugp_os_mkdir(candidate, err, &not_found) == 0) {
            *out = candidate;
            return 0;
        }
        int exists = rugp_exists_py(candidate, NULL) == 1;
        free(candidate);
        if (!exists) return -1;
        rugp_err_clear(err);
    }
    return rugp_fail(err, RUGP_E_OS, "[Errno %d] No usable temporary directory name found", EEXIST);
}

void rugp_rmtree_quiet(const char *path) {
#ifdef _WIN32
    char *pattern = rugp_path_join2(path, "*");
    wchar_t *wide = rugp_win_widen(pattern);
    free(pattern);
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW(wide, &data);
    free(wide);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
            char *name = rugp_win_narrow(data.cFileName, wcslen(data.cFileName));
            char *child = rugp_path_join2(path, name);
            free(name);
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                rugp_rmtree_quiet(child);
            } else {
                wchar_t *wchild = rugp_win_widen(child);
                if (data.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                    SetFileAttributesW(wchild, data.dwFileAttributes & ~(DWORD)FILE_ATTRIBUTE_READONLY);
                if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryW(wchild);
                else DeleteFileW(wchild);
                free(wchild);
            }
            free(child);
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    wchar_t *wpath = rugp_win_widen(path);
    RemoveDirectoryW(wpath);
    free(wpath);
#else
    DIR *dir = opendir(path);
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
            char *child = rugp_path_join2(path, entry->d_name);
            struct stat st;
            if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode)) rugp_rmtree_quiet(child);
            else unlink(child);
            free(child);
        }
        closedir(dir);
    }
    rmdir(path);
#endif
}

int rugp_copyfile_py(const char *src, const char *dst, rugp_err *err) {
    FILE *in = rugp_fopen(src, "rb");
    if (!in) return rugp_oserror_errno(err, errno, src);
    FILE *out = rugp_fopen(dst, "wb");
    if (!out) {
        int saved = errno;
        fclose(in);
        return rugp_oserror_errno(err, saved, dst);
    }
    size_t cap = 1024u * 1024;
    unsigned char *buffer = (unsigned char *)rugp_xmalloc(cap);
    size_t n;
    int failed = 0;
    while (!failed && (n = fread(buffer, 1, cap, in)) > 0) failed = fwrite(buffer, 1, n, out) != n;
    failed = failed || ferror(in);
    int saved = errno;
    free(buffer);
    fclose(in);
    failed = fclose(out) != 0 || failed;
    if (failed) return rugp_oserror_errno(err, saved ? saved : EIO, NULL);
    return 0;
}

int rugp_rename_py(const char *src, const char *dst, rugp_err *err) {
#ifdef _WIN32
    wchar_t *ws = rugp_win_widen(src), *wt = rugp_win_widen(dst);
    BOOL ok = MoveFileExW(ws, wt, 0);
    DWORD code = ok ? 0 : GetLastError();
    free(ws);
    free(wt);
    if (ok) return 0;
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_printf(&sb, "[WinError %lu] ", (unsigned long)code);
    rugp_win_message(&sb, code);
#else
    if (rename(src, dst) == 0) return 0;
    int code = errno;
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_printf(&sb, "[Errno %d] %s", code, strerror(code));
#endif
    rugp_sb_puts(&sb, ": ");
    rugp_py_repr_str(&sb, src, strlen(src));
    rugp_sb_puts(&sb, " -> ");
    rugp_py_repr_str(&sb, dst, strlen(dst));
    return rugp_fail_owned(err, RUGP_E_OS, rugp_sb_take(&sb));
}

/* ---------- create-only outputs (decode_record.write_new_outputs, export_crmt_layers) ---------- */

int rugp_mkdir_new_py(const char *dir, rugp_err *err) {
    int not_found = 0;
    if (rugp_os_mkdir(dir, err, &not_found) == 0) return 0;
    if (!not_found) return -1;
    char *parent, *name;
    rugp_path_split(dir, &parent, &name);
    free(name);
    if (strcmp(parent, dir) == 0 || !parent[0]) {
        free(parent);
        return -1;
    }
    rugp_err_clear(err);
    int result = rugp_mkdir_parents_py(parent, err);
    free(parent);
    if (result < 0) return -1;
    return rugp_os_mkdir(dir, err, &not_found);
}

/* Writes, flushes and (sync = 1) fsyncs data, then closes; errno text on failure. */
static int rugp_finish_new_file(FILE *file, const char *path, const void *data, size_t size, int sync, rugp_err *err) {
    int failed = size && fwrite(data, 1, size, file) != size;
    failed = fflush(file) != 0 || failed;
    if (sync) {
#ifdef _WIN32
        failed = _commit(_fileno(file)) != 0 || failed;
#else
        failed = fsync(fileno(file)) != 0 || failed;
#endif
    }
    int saved = errno;
    failed = fclose(file) != 0 || failed;
    if (failed) return rugp_oserror_errno(err, saved ? saved : EIO, path);
    return 0;
}

int rugp_write_new_py(const char *path, const void *data, size_t size, rugp_err *err) {
    FILE *file = rugp_create_exclusive(path);
    if (!file) return rugp_oserror_errno(err, errno, path);
    return rugp_finish_new_file(file, path, data, size, 0, err);
}

void rugp_unlink_quiet(const char *path) {
    rugp_remove(path);
}

int rugp_link_new_py(const char *path, const void *data, size_t size, rugp_err *err) {
    static unsigned long long counter = 0;
    static const char letters[] = "abcdefghijklmnopqrstuvwxyz0123456789_";
    char *dir, *name;
    rugp_path_split(path, &dir, &name);
    const char *parent = dir[0] ? dir : ".";
    unsigned long long state = (unsigned long long)time(NULL) ^ ((unsigned long long)(uintptr_t)&counter << 16);
    char *temporary = NULL;
    FILE *file = NULL;
    for (int attempt = 0; attempt < 10000 && !file; attempt++) {
        char random[9];
        state = state * 6364136223846793005ULL + 1442695040888963407ULL + (++counter);
        for (int i = 0; i < 8; i++) random[i] = letters[(state >> (8 + 5 * i)) % 37];
        random[8] = '\0';
        char *base = rugp_strprintf(".%s.%s.tmp", name, random);
        free(temporary);
        temporary = rugp_path_join2(parent, base);
        free(base);
        file = rugp_create_exclusive(temporary);
        if (!file && errno != EEXIST) break;
    }
    free(dir);
    free(name);
    if (!file) {
        int result = rugp_oserror_errno(err, errno == EEXIST ? EEXIST : errno, temporary);
        free(temporary);
        return result;
    }
    if (rugp_finish_new_file(file, temporary, data, size, 1, err) < 0) {
        rugp_remove(temporary);
        free(temporary);
        return -1;
    }
#ifdef _WIN32
    wchar_t *wtarget = rugp_win_widen(path), *wsource = rugp_win_widen(temporary);
    BOOL linked = CreateHardLinkW(wtarget, wsource, NULL);
    DWORD code = linked ? 0 : GetLastError();
    free(wtarget);
    free(wsource);
    int exists = code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS;
#else
    int linked = link(temporary, path) == 0;
    int code = linked ? 0 : errno;
    int exists = code == EEXIST;
#endif
    int result = 0;
    if (!linked && exists) {
        result = -2;
    } else if (!linked) {
        rugp_sb sb;
        rugp_sb_init(&sb);
#ifdef _WIN32
        rugp_sb_printf(&sb, "[WinError %lu] ", (unsigned long)code);
        rugp_win_message(&sb, code);
#else
        rugp_sb_printf(&sb, "[Errno %d] %s", code, strerror(code));
#endif
        rugp_sb_puts(&sb, ": ");
        rugp_py_repr_str(&sb, temporary, strlen(temporary));
        rugp_sb_puts(&sb, " -> ");
        rugp_py_repr_str(&sb, path, strlen(path));
        result = rugp_fail_owned(err, RUGP_E_OS, rugp_sb_take(&sb));
    }
    rugp_remove(temporary);
    free(temporary);
    return result;
}
