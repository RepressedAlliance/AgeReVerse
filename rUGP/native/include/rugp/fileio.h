/* File and extent IO with Python-compatible OSError text.
 *
 * Paths are UTF-8 (WTF-8 when argv held a lone surrogate); on Windows they are
 * converted to UTF-16 and opened with _wfopen / wide Win32 calls, so paths with
 * Chinese characters work. `display` arguments are str(pathlib.Path(arg)) as
 * built by rugp_path_display; Python shows exactly that string in OSError text.
 *
 *   rugp_fopen(path, mode)            fopen/_wfopen wrapper; errno on failure.
 *   rugp_fseek64(file, offset)        64-bit absolute seek.
 *   rugp_oserror_errno(err, e, name)  "[Errno 2] No such file or directory: 'name'"
 *                                     (strerror text, filename shown with repr).
 *   rugp_oserror_win(err, code, name) "[WinError 2] <FormatMessageW text>: 'name'"
 *                                     (trailing spaces/dots trimmed like CPython).
 *   rugp_read_file_py(path, out)      open(path, "rb").read().
 *   rugp_decode_text_py(data, n, translate, out)
 *                                     bytes -> str as encoding="utf-8-sig": a
 *                                     leading BOM removed (error positions then
 *                                     count from after it), a 1-2 byte BOM prefix
 *                                     reads as "", strict UTF-8 with Python's
 *                                     UnicodeDecodeError text, and with
 *                                     translate = 1 "\r\n"/"\r" -> "\n".
 *   rugp_read_text_py(path, out)      Path.read_text(encoding="utf-8-sig").
 *   rugp_stat_py(path, info, err)     os.stat(path) (follows links).
 *   rugp_fstat_info(file, info)       the same for an open FILE*.
 *   rugp_stat_identity_equal(a, b)    (st_dev, st_ino, st_size, st_mtime_ns) equal.
 *   rugp_resolve_py(display, strict, &out, err)
 *                                     str(Path(display).resolve(strict)): the
 *                                     ntpath/posixpath realpath algorithms with
 *                                     their OSError text; a symlink loop is a
 *                                     RuntimeError "Symlink loop from 'name'".
 *   rugp_stat_or_missing_py(path, info, err) os.stat with pathlib._ignore_error:
 *                                     1 found, 0 missing (ignored error), -1 OSError.
 *   rugp_exists_py / rugp_is_file_py  Path.exists() / Path.is_file() (1, 0 or -1).
 *   rugp_mkdir_parents_py(dir, err)   Path(dir).mkdir(parents=True, exist_ok=True).
 *   rugp_atomic_write_py(path, data, n, err)
 *                                     mkstemp(".<name>.XXXXXXXX.tmp") in the same
 *                                     directory, write, fsync, os.replace.
 *   rugp_read_exact_extent(path, offset, extent, out, err)
 *                                     rUGP.tools.images.decode_record.read_exact_extent:
 *                                     256 MiB limit, regular-file and bounds checks,
 *                                     identity re-check around the read; reads only
 *                                     the requested bytes. Errors are
 *                                     RUGP_E_IMAGE_EXTRACT (ImageExtractError),
 *                                     RUGP_E_OS or RUGP_E_RUNTIME (symlink loop).
 *   rugp_mkdir_new_py(dir, err)       Path(dir).mkdir(parents=True, exist_ok=False).
 *   rugp_write_new_py(path, data, n, err)
 *                                     open(path, "xb").write(data): create-only.
 *   rugp_link_new_py(path, data, n, err)
 *                                     tempfile.NamedTemporaryFile(prefix=".<name>.",
 *                                     suffix=".tmp", dir=<parent>) written and fsynced,
 *                                     then os.link(temp, path) and the temp removed.
 *                                     Returns -2 without a message when path already
 *                                     exists (os.link raised FileExistsError).
 *   rugp_unlink_quiet(path)           best-effort Path(path).unlink(missing_ok=True).
 */
#ifndef RUGP_FILEIO_H
#define RUGP_FILEIO_H

#include "base.h"
#include "error.h"
#include "pyint.h"

typedef struct rugp_stat_info {
    int is_reg;
    int is_dir;
    uint64_t size;
    uint64_t dev;
    uint64_t ino;
    int64_t mtime_ns;
} rugp_stat_info;

FILE *rugp_fopen(const char *path, const char *mode);
int rugp_fseek64(FILE *file, int64_t offset);
int rugp_oserror_errno(rugp_err *err, int errnum, const char *filename);
int rugp_oserror_win(rugp_err *err, unsigned long code, const char *filename);
int rugp_read_file_py(const char *path, rugp_sb *out, rugp_err *err);
int rugp_decode_text_py(const uint8_t *data, size_t len, int translate, rugp_sb *out, rugp_err *err);
int rugp_read_text_py(const char *path, rugp_sb *out, rugp_err *err);
int rugp_stat_py(const char *path, rugp_stat_info *info, rugp_err *err);
int rugp_fstat_info(FILE *file, rugp_stat_info *info);
int rugp_stat_identity_equal(const rugp_stat_info *a, const rugp_stat_info *b);
int rugp_resolve_py(const char *display, int strict, char **out, rugp_err *err);
int rugp_stat_or_missing_py(const char *display, rugp_stat_info *info, rugp_err *err);
int rugp_exists_py(const char *display, rugp_err *err);
int rugp_is_file_py(const char *display, rugp_err *err);
int rugp_mkdir_parents_py(const char *dir, rugp_err *err);
int rugp_atomic_write_py(const char *path, const void *data, size_t size, rugp_err *err);
int rugp_read_exact_extent(const char *path, const rugp_pyint *offset, const rugp_pyint *extent, rugp_sb *out,
                           rugp_err *err);

int rugp_mkdir_new_py(const char *dir, rugp_err *err);
int rugp_write_new_py(const char *path, const void *data, size_t size, rugp_err *err);
int rugp_link_new_py(const char *path, const void *data, size_t size, rugp_err *err);
void rugp_unlink_quiet(const char *path);

#define RUGP_MAX_RECORD_BYTES (256LL * 1024 * 1024)

#endif
