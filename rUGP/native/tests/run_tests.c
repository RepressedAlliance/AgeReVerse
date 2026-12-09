/* run-tests: unity test entry for rugp-tools. Run with the repository root as
 * the working directory; prints one line per failure and a summary, and exits
 * non-zero when any check fails.
 *
 * Expected outputs under rUGP/native/tests/data/groupA/ were produced by running
 * the current Python tools. CLI fixtures ("<tool>_cli.json") list cases with
 * input files, arguments, the exact stdout/stderr (with "\n" line ends; stderr
 * null where Python ends in an uncaught traceback), the exit code and files to
 * check afterwards. "{ROOT}", "{ROOT2}" and "{ROOT4}" stand for the case
 * directory as an absolute path, with each backslash written 1, 2 or 4 times.
 * An "after" entry gives the file's text/hex (tokens expanded when "expand" is
 * true), its uppercase "sha256", or "absent": true.
 *
 * The write-back and display suites (data/writeback/, data/display/) switch rugp_test_data_dir and
 * rugp_test_tmp_dir with rugp_test_use_data() and restore them afterwards.
 *
 * Adding a test file: write tests/test_<name>.c defining
 * `void rugp_test_<name>(void)`, add one #include and one table row below.
 */
#define RUGP_NO_MAIN
#include "../src/rugp_tools.c"

#ifndef _WIN32
#include <dirent.h>
#endif

#define RUGP_TEST_DATA "rUGP/native/tests/data/groupA/"
#define RUGP_TEST_TMP "rUGP/native/build/test-tmp/groupA"
#define RUGP_TEST_WRITEBACK_DATA "rUGP/native/tests/data/writeback/"
#define RUGP_TEST_WRITEBACK_TMP "rUGP/native/build/test-tmp/writeback"
#define RUGP_TEST_DISPLAY_DATA "rUGP/native/tests/data/display/"
#define RUGP_TEST_DISPLAY_TMP "rUGP/native/build/test-tmp/display"

static const char *rugp_test_data_dir = RUGP_TEST_DATA;
static const char *rugp_test_tmp_dir = RUGP_TEST_TMP;

/* Selects the fixture directory (with a trailing slash) and the scratch root; NULLs restore group A's. */
static void rugp_test_use_data(const char *data_dir, const char *tmp_dir) {
    rugp_test_data_dir = data_dir ? data_dir : RUGP_TEST_DATA;
    rugp_test_tmp_dir = tmp_dir ? tmp_dir : RUGP_TEST_TMP;
}

static long rugp_test_checks = 0, rugp_test_failures = 0, rugp_test_skipped = 0;
static const char *rugp_test_suite = "";
static char *rugp_test_repo_root = NULL;

static void rugp_test_fail(const char *file, int line, const char *format, ...) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    va_list args;
    va_start(args, format);
    rugp_sb_vprintf(&sb, format, args);
    va_end(args);
    rugp_io_printf(RUGP_STDOUT, "FAIL [%s] %s:%d: %s\n", rugp_test_suite, file, line, sb.data);
    rugp_sb_free(&sb);
    rugp_test_failures++;
}

#define RUGP_CHECK(cond, ...)                                                                                          \
    do {                                                                                                               \
        rugp_test_checks++;                                                                                            \
        if (!(cond)) rugp_test_fail(__FILE__, __LINE__, __VA_ARGS__);                                                  \
    } while (0)

/* ---------- small helpers ---------- */

static int rugp_test_hex(const char *hex, rugp_sb *out) {
    static const char digits[] = "0123456789abcdef";
    out->len = 0;
    rugp_sb_put(out, "", 0);
    for (size_t i = 0; hex[i]; i += 2) {
        const char *hi = strchr(digits, hex[i]), *lo = hex[i + 1] ? strchr(digits, hex[i + 1]) : NULL;
        if (!hi || !lo) return -1;
        rugp_sb_putc(out, (char)(((hi - digits) << 4) | (lo - digits)));
    }
    return 0;
}

static const char *rugp_test_str(const rugp_json *object, const char *key) {
    const rugp_json *value = rugp_json_get(object, key);
    return value && value->type == RUGP_JSON_STRING ? value->u.string.data : NULL;
}

static size_t rugp_test_strlen(const rugp_json *object, const char *key) {
    const rugp_json *value = rugp_json_get(object, key);
    return value && value->type == RUGP_JSON_STRING ? value->u.string.len : 0;
}

static int64_t rugp_test_int(const rugp_json *object, const char *key) {
    const rugp_json *value = rugp_json_get(object, key);
    return value && value->type == RUGP_JSON_INT ? value->u.integer.value : -1;
}

/* {"text": ...} or {"hex": ...} -> bytes */
static void rugp_test_blob(const rugp_json *entry, rugp_sb *out) {
    out->len = 0;
    rugp_sb_put(out, "", 0);
    const char *hex = rugp_test_str(entry, "hex");
    if (hex) rugp_test_hex(hex, out);
    else rugp_sb_put(out, rugp_test_str(entry, "text"), rugp_test_strlen(entry, "text"));
}

static rugp_json *rugp_test_load(const char *name) {
    char *path = rugp_strprintf("%s%s", rugp_test_data_dir, name);
    rugp_sb text;
    rugp_sb_init(&text);
    rugp_err err = RUGP_ERR_INIT;
    rugp_json *doc = NULL;
    if (rugp_read_text_py(path, &text, &err) < 0 || rugp_json_parse(text.data, text.len, &doc, &err) < 0) {
        rugp_test_fail(__FILE__, __LINE__, "cannot load %s: %s", path, err.msg ? err.msg : "");
        doc = NULL;
    }
    rugp_err_clear(&err);
    rugp_sb_free(&text);
    free(path);
    return doc;
}

static char *rugp_test_dump(const rugp_json *value) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_json_dump_opts opts = {0, 1, -1};
    rugp_json_dump(&sb, value, &opts);
    return rugp_sb_take(&sb);
}

/* Shows the first difference of two byte strings. */
static void rugp_test_diff(rugp_sb *out, const char *expected, size_t elen, const char *actual, size_t alen) {
    size_t i = 0;
    while (i < elen && i < alen && expected[i] == actual[i]) i++;
    size_t start = i > 40 ? i - 40 : 0;
    rugp_sb_printf(out, "first difference at byte %llu\n      expected: ", (unsigned long long)i);
    rugp_py_repr_str(out, expected + start, (elen - start) > 120 ? 120 : elen - start);
    rugp_sb_puts(out, "\n      actual:   ");
    rugp_py_repr_str(out, actual + start, (alen - start) > 120 ? 120 : alen - start);
}

static void rugp_test_check_bytes(const char *file, int line, const char *what, const char *expected, size_t elen,
                                  const char *actual, size_t alen) {
    rugp_test_checks++;
    if (elen == alen && memcmp(expected, actual, elen) == 0) return;
    rugp_sb msg;
    rugp_sb_init(&msg);
    rugp_sb_printf(&msg, "%s differs: ", what);
    rugp_test_diff(&msg, expected, elen, actual, alen);
    rugp_test_fail(file, line, "%s", msg.data);
    rugp_sb_free(&msg);
}

/* ---------- file system helpers (test directories only) ---------- */

static int rugp_test_chdir(const char *path) {
#ifdef _WIN32
    wchar_t *wide = rugp_win_widen(path);
    int result = SetCurrentDirectoryW(wide) ? 0 : -1;
    free(wide);
    return result;
#else
    return chdir(path);
#endif
}

static int rugp_test_is_dir(const char *path) {
    return rugp_is_dir(path);
}

typedef struct rugp_test_names {
    char **items;
    size_t count;
} rugp_test_names;

static void rugp_test_names_push(rugp_test_names *names, char *item) {
    names->items = (char **)rugp_xrealloc(names->items, (names->count + 1) * sizeof(char *));
    names->items[names->count++] = item;
}

static void rugp_test_names_free(rugp_test_names *names) {
    for (size_t i = 0; i < names->count; i++) free(names->items[i]);
    free(names->items);
    memset(names, 0, sizeof *names);
}

/* Entries of one directory (not "." or ".."). */
static void rugp_test_readdir(const char *dir, rugp_test_names *out) {
#ifdef _WIN32
    char *pattern = rugp_strprintf("%s\\*", dir);
    wchar_t *wide = rugp_win_widen(pattern);
    WIN32_FIND_DATAW data;
    HANDLE handle = FindFirstFileW(wide, &data);
    free(wide);
    free(pattern);
    if (handle == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
        rugp_test_names_push(out, rugp_win_narrow(data.cFileName, wcslen(data.cFileName)));
    } while (FindNextFileW(handle, &data));
    FindClose(handle);
#else
    DIR *handle = opendir(dir);
    if (!handle) return;
    struct dirent *entry;
    while ((entry = readdir(handle)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        rugp_test_names_push(out, rugp_xstrdup(entry->d_name));
    }
    closedir(handle);
#endif
}

static void rugp_test_remove_file(const char *path) {
#ifdef _WIN32
    wchar_t *wide = rugp_win_widen(path);
    SetFileAttributesW(wide, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(wide);
    free(wide);
#else
    unlink(path);
#endif
}

static void rugp_test_remove_dir(const char *path) {
#ifdef _WIN32
    wchar_t *wide = rugp_win_widen(path);
    RemoveDirectoryW(wide);
    free(wide);
#else
    rmdir(path);
#endif
}

/* Removes a scratch tree; refuses anything outside build/test-tmp. */
static void rugp_test_rmtree(const char *path) {
    if (!strstr(path, "build/test-tmp") && !strstr(path, "build\\test-tmp")) return;
    if (!rugp_test_is_dir(path)) {
        rugp_test_remove_file(path);
        return;
    }
    rugp_test_names names = {NULL, 0};
    rugp_test_readdir(path, &names);
    for (size_t i = 0; i < names.count; i++) {
        char *child = rugp_strprintf("%s/%s", path, names.items[i]);
        rugp_test_rmtree(child);
        free(child);
    }
    rugp_test_names_free(&names);
    rugp_test_remove_dir(path);
}

static int rugp_test_name_cmp(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* Recursive file listing with "/" separators, sorted like Python's sorted(). */
static void rugp_test_listing(const char *dir, const char *prefix, rugp_test_names *out) {
    rugp_test_names names = {NULL, 0};
    rugp_test_readdir(dir, &names);
    for (size_t i = 0; i < names.count; i++) {
        char *child = rugp_strprintf("%s/%s", dir, names.items[i]);
        char *relative = prefix[0] ? rugp_strprintf("%s/%s", prefix, names.items[i]) : rugp_xstrdup(names.items[i]);
        if (rugp_test_is_dir(child)) {
            rugp_test_listing(child, relative, out);
            free(relative);
        } else {
            rugp_test_names_push(out, relative);
        }
        free(child);
    }
    rugp_test_names_free(&names);
    if (!prefix[0]) qsort(out->items, out->count, sizeof(char *), rugp_test_name_cmp);
}

static int rugp_test_write_file(const char *path, const char *data, size_t len) {
    char *dir, *name;
    rugp_path_split(path, &dir, &name);
    rugp_err err = RUGP_ERR_INIT;
    if (dir[0]) rugp_mkdir_parents_py(dir, &err);
    rugp_err_clear(&err);
    free(dir);
    free(name);
    FILE *file = rugp_fopen(path, "wb");
    if (!file) return -1;
    size_t written = len ? fwrite(data, 1, len, file) : 0;
    return fclose(file) == 0 && written == len ? 0 : -1;
}

/* ---------- CLI fixture runner ---------- */

static void rugp_test_replace(rugp_sb *out, const char *text, size_t len, const char *token, const char *value) {
    size_t tlen = strlen(token);
    rugp_sb result;
    rugp_sb_init(&result);
    rugp_sb_put(&result, "", 0);
    for (size_t i = 0; i < len;) {
        if (i + tlen <= len && memcmp(text + i, token, tlen) == 0) {
            rugp_sb_puts(&result, value);
            i += tlen;
        } else {
            rugp_sb_putc(&result, text[i++]);
        }
    }
    rugp_sb_free(out);
    *out = result;
}

static char *rugp_test_repeat_backslashes(const char *root, int times) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_sb_put(&sb, "", 0);
    for (size_t i = 0; root[i]; i++) {
        if (root[i] == '\\')
            for (int k = 0; k < times; k++) rugp_sb_putc(&sb, '\\');
        else rugp_sb_putc(&sb, root[i]);
    }
    return rugp_sb_take(&sb);
}

/* Case-insensitive comparison of two hexadecimal digests. */
static int rugp_test_hex_equal(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        int x = (*a >= 'a' && *a <= 'f') ? *a - 32 : *a, y = (*b >= 'a' && *b <= 'f') ? *b - 32 : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

static void rugp_test_expand(rugp_sb *out, const rugp_json *value, const char *root) {
    out->len = 0;
    rugp_sb_put(out, value->u.string.data, value->u.string.len);
    char *root2 = rugp_test_repeat_backslashes(root, 2), *root4 = rugp_test_repeat_backslashes(root, 4);
    rugp_test_replace(out, out->data, out->len, "{ROOT4}", root4);
    rugp_test_replace(out, out->data, out->len, "{ROOT2}", root2);
    rugp_test_replace(out, out->data, out->len, "{ROOT}", root);
    free(root2);
    free(root4);
}

typedef int (*rugp_test_command)(int argc, char **argv);

static void rugp_test_cli_case(const char *tool, const char *stem, const rugp_json *c, rugp_test_command command) {
    const char *name = rugp_test_str(c, "name");
    const char *platform = rugp_test_str(c, "platform");
#ifndef _WIN32
    if (platform && strcmp(platform, "win32") == 0) {
        rugp_test_skipped++;
        return;
    }
#else
    (void)platform;
#endif
    const char *cwd_kind = rugp_test_str(c, "cwd");
    int in_repo = cwd_kind && strcmp(cwd_kind, "repo") == 0;
    char *dir = rugp_strprintf("%s/%s/%s", rugp_test_tmp_dir, stem, name);
    if (!in_repo) {
        rugp_test_rmtree(dir);
        rugp_err err = RUGP_ERR_INIT;
        rugp_mkdir_parents_py(dir, &err);
        rugp_err_clear(&err);
        if (rugp_test_chdir(dir) != 0) {
            rugp_test_fail(__FILE__, __LINE__, "%s: cannot enter %s", name, dir);
            free(dir);
            return;
        }
    }
    rugp_sb data, out, err_text, expected;
    rugp_sb_init(&data);
    rugp_sb_init(&out);
    rugp_sb_init(&err_text);
    rugp_sb_init(&expected);
    const rugp_json *dirs = rugp_json_get(c, "dirs");
    for (size_t i = 0; dirs && i < dirs->u.array.len; i++) {
        rugp_err err = RUGP_ERR_INIT;
        rugp_mkdir_parents_py(dirs->u.array.items[i]->u.string.data, &err);
        rugp_err_clear(&err);
    }
    const rugp_json *files = rugp_json_get(c, "files");
    for (size_t i = 0; files && i < files->u.array.len; i++) {
        const rugp_json *entry = files->u.array.items[i];
        rugp_test_blob(entry, &data);
        RUGP_CHECK(rugp_test_write_file(rugp_test_str(entry, "path"), data.data, data.len) == 0,
                   "%s: cannot write input %s", name, rugp_test_str(entry, "path"));
    }
    char *root = NULL;
    rugp_err rerr = RUGP_ERR_INIT;
    if (rugp_resolve_py(".", 0, &root, &rerr) < 0) root = rugp_xstrdup(".");
    rugp_err_clear(&rerr);

    const rugp_json *args = rugp_json_get(c, "args");
    size_t argc = args->u.array.len + 1;
    char **argv = (char **)rugp_xcalloc(argc + 1, sizeof(char *));
    argv[0] = (char *)tool;
    for (size_t i = 1; i < argc; i++) argv[i] = args->u.array.items[i - 1]->u.string.data;
    rugp_io_capture(&out, &err_text);
    int status = command((int)argc, argv);
    rugp_io_capture(NULL, NULL);
    free(argv);
    if (!out.data) rugp_sb_put(&out, "", 0);
    if (!err_text.data) rugp_sb_put(&err_text, "", 0);

    int64_t want_exit = rugp_test_int(c, "exit");
    RUGP_CHECK(status == want_exit, "%s/%s: exit %d, expected %lld", stem, name, status, (long long)want_exit);
    rugp_test_expand(&expected, rugp_json_get(c, "stdout"), root);
    char *label = rugp_strprintf("%s/%s stdout", stem, name);
    rugp_test_check_bytes(__FILE__, __LINE__, label, expected.data, expected.len, out.data, out.len);
    free(label);
    const rugp_json *want_err = rugp_json_get(c, "stderr");
    if (want_err && want_err->type == RUGP_JSON_STRING) {
        rugp_test_expand(&expected, want_err, root);
        label = rugp_strprintf("%s/%s stderr", stem, name);
        rugp_test_check_bytes(__FILE__, __LINE__, label, expected.data, expected.len, err_text.data, err_text.len);
        free(label);
    } else {
        /* Python ended in an uncaught exception (traceback): only the exit code and stdout are compared. */
        RUGP_CHECK(strstr(err_text.data, "internal error") != NULL, "%s/%s: expected an internal-error report, got %s",
                   stem, name, err_text.data);
    }
    const rugp_json *after = rugp_json_get(c, "after");
    for (size_t i = 0; after && i < after->u.array.len; i++) {
        const rugp_json *entry = after->u.array.items[i];
        const char *path = rugp_test_str(entry, "path");
        rugp_sb actual;
        rugp_sb_init(&actual);
        rugp_err ferr = RUGP_ERR_INIT;
        int present = rugp_read_file_py(path, &actual, &ferr) == 0;
        rugp_err_clear(&ferr);
        if (rugp_json_truthy(rugp_json_get(entry, "absent"))) {
            RUGP_CHECK(!present, "%s/%s: %s should not exist", stem, name, path);
        } else {
            RUGP_CHECK(present, "%s/%s: %s is missing", stem, name, path);
            const char *want_sha = rugp_test_str(entry, "sha256");
            if (present && want_sha) {
                char hex[65];
                rugp_sha256_hex_upper(actual.data ? actual.data : "", actual.len, hex);
                RUGP_CHECK(rugp_test_hex_equal(hex, want_sha), "%s/%s: %s has SHA-256 %s, expected %s", stem, name,
                           path, hex, want_sha);
            } else if (present) {
                rugp_test_blob(entry, &expected);
                if (rugp_json_truthy(rugp_json_get(entry, "expand"))) {
                    rugp_json text_value;
                    memset(&text_value, 0, sizeof text_value);
                    text_value.type = RUGP_JSON_STRING;
                    text_value.u.string.data = expected.data;
                    text_value.u.string.len = expected.len;
                    rugp_sb expanded;
                    rugp_sb_init(&expanded);
                    rugp_test_expand(&expanded, &text_value, root);
                    rugp_sb_free(&expected);
                    expected = expanded;
                }
#ifdef _WIN32
                /* Text-mode outputs are stored with "\n"; Python writes "\r\n" on Windows. */
                if (rugp_json_truthy(rugp_json_get(entry, "crlf_on_windows"))) {
                    rugp_sb crlf;
                    rugp_sb_init(&crlf);
                    rugp_sb_put(&crlf, "", 0);
                    for (size_t k = 0; k < expected.len; k++) {
                        if (expected.data[k] == '\n') rugp_sb_putc(&crlf, '\r');
                        rugp_sb_putc(&crlf, expected.data[k]);
                    }
                    rugp_sb_free(&expected);
                    expected = crlf;
                }
#endif
                if (!actual.data) rugp_sb_put(&actual, "", 0);
                label = rugp_strprintf("%s/%s file %s", stem, name, path);
                rugp_test_check_bytes(__FILE__, __LINE__, label, expected.data, expected.len, actual.data, actual.len);
                free(label);
            }
        }
        rugp_sb_free(&actual);
    }
    const rugp_json *listing = rugp_json_get(c, "listing");
    if (listing) {
        rugp_test_names names = {NULL, 0};
        rugp_test_listing(".", "", &names);
        int same = names.count == listing->u.array.len;
        for (size_t i = 0; same && i < names.count; i++) same = strcmp(names.items[i], listing->u.array.items[i]->u.string.data) == 0;
        RUGP_CHECK(same, "%s/%s: directory listing differs (%llu files)", stem, name, (unsigned long long)names.count);
        rugp_test_names_free(&names);
    }
    if (!in_repo) rugp_test_chdir(rugp_test_repo_root);
    free(root);
    free(dir);
    rugp_sb_free(&data);
    rugp_sb_free(&out);
    rugp_sb_free(&err_text);
    rugp_sb_free(&expected);
}

/* Runs every case of <rugp_test_data_dir>/<file>; returns the number of cases. */
static size_t rugp_test_cli_file(const char *file, rugp_test_command command) {
    rugp_json *doc = rugp_test_load(file);
    if (!doc) return 0;
    const char *tool = rugp_test_str(doc, "tool");
    const rugp_json *cases = rugp_json_get(doc, "cases");
    char *stem = rugp_xstrdup(file);
    char *dot = strrchr(stem, '.');
    if (dot) *dot = '\0';
    for (size_t i = 0; i < cases->u.array.len; i++) rugp_test_cli_case(tool, stem, cases->u.array.items[i], command);
    size_t count = cases->u.array.len;
    free(stem);
    rugp_json_free(doc);
    return count;
}

/* ---------- test files ---------- */

#include "test_verify_route_closure.c"
#include "test_inspect_crimp.c"
#include "test_extract_crsa_text.c"
#include "test_rio_core.c"
#include "test_crsa_vm_stream.c"
#include "test_crsa_vm_edit.c"
#include "test_build_crsa_native_increment.c"
#include "test_build_crsa_native_volume_patch.c"
#include "test_rebase_speaker_prefix_repairs.c"
#include "test_decode_record.c"
#include "test_decode_crmti.c"
#include "test_export_crmt_layers.c"
#include "test_existing_binding.c"
#include "test_build_crsa_display_increment.c"
#include "test_audit_crsa_display_gaps.c"

/* The rugp-tools command table: unknown or missing subcommands exit 2. */
static void rugp_test_dispatch(void) {
    char *unknown[] = {"rugp-tools", "no-such-command", NULL};
    char *missing[] = {"rugp-tools", NULL};
    char *known[] = {"rugp-tools", "inspect-crimp", NULL};
    rugp_sb out, err;
    rugp_sb_init(&out);
    rugp_sb_init(&err);
    rugp_io_capture(&out, &err);
    int unknown_status = rugp_tools_dispatch(2, unknown);
    int missing_status = rugp_tools_dispatch(1, missing);
    int known_status = rugp_tools_dispatch(2, known);
    rugp_io_capture(NULL, NULL);
    RUGP_CHECK(unknown_status == 2 && err.data && strstr(err.data, "unknown command 'no-such-command'"),
               "unknown subcommand is not rejected");
    RUGP_CHECK(missing_status == 2, "missing subcommand is not rejected");
    RUGP_CHECK(known_status == 2 && strstr(err.data, "inspect_crimp.py: error: the following arguments are required"),
               "inspect-crimp is not dispatched");
    rugp_sb_free(&out);
    rugp_sb_free(&err);
}

typedef struct rugp_test_entry {
    const char *name;
    void (*run)(void);
} rugp_test_entry;

static const rugp_test_entry rugp_tests[] = {
    {"dispatch", rugp_test_dispatch},
    {"verify_route_closure", rugp_test_verify_route_closure},
    {"inspect_crimp", rugp_test_inspect_crimp},
    {"extract_crsa_text", rugp_test_extract_crsa_text},
    {"rio_core", rugp_test_rio_core},
    {"crsa_vm_stream", rugp_test_crsa_vm_stream},
    {"crsa_vm_edit", rugp_test_crsa_vm_edit},
    {"build_crsa_native_increment", rugp_test_build_crsa_native_increment},
    {"build_crsa_native_volume_patch", rugp_test_build_crsa_native_volume_patch},
    {"rebase_speaker_prefix_repairs", rugp_test_rebase_speaker_prefix_repairs},
    {"decode_record", rugp_test_decode_record},
    {"decode_crmti", rugp_test_decode_crmti},
    {"export_crmt_layers", rugp_test_export_crmt_layers},
    {"existing_binding", rugp_test_existing_binding},
    {"build_crsa_display_increment", rugp_test_build_crsa_display_increment},
    {"audit_crsa_display_gaps", rugp_test_audit_crsa_display_gaps},
};

static int rugp_test_main(int argc, char **argv) {
    rugp_io_init();
#ifdef _WIN32
    _putenv("COLUMNS=80");
#else
    setenv("COLUMNS", "80", 1);
#endif
    rugp_test_repo_root = rugp_getcwd();
    if (!rugp_test_is_dir("rUGP/native/tests/data/groupA")) {
        rugp_io_puts(RUGP_STDERR, "run-tests: run from the repository root\n");
        return 2;
    }
    for (size_t i = 0; i < sizeof rugp_tests / sizeof rugp_tests[0]; i++) {
        int selected = argc < 2;
        for (int k = 1; k < argc; k++) selected |= strcmp(argv[k], rugp_tests[i].name) == 0;
        if (!selected) continue;
        long before = rugp_test_failures, checks = rugp_test_checks;
        rugp_test_suite = rugp_tests[i].name;
        rugp_tests[i].run();
        rugp_io_printf(RUGP_STDOUT, "%-31s %6ld checks, %ld failed\n", rugp_tests[i].name, rugp_test_checks - checks,
                       rugp_test_failures - before);
    }
    rugp_io_printf(RUGP_STDOUT, "total: %ld checks, %ld failed, %ld cases skipped on this platform\n", rugp_test_checks,
                   rugp_test_failures, rugp_test_skipped);
    rugp_io_flush();
    free(rugp_test_repo_root);
    return rugp_test_failures ? 1 : 0;
}

#ifdef _WIN32
int wmain(int argc, wchar_t **wargv) {
    char **argv = (char **)rugp_xcalloc((size_t)argc + 1, sizeof(char *));
    for (int i = 0; i < argc; i++) argv[i] = rugp_win_narrow(wargv[i], wcslen(wargv[i]));
    int status = rugp_test_main(argc, argv);
    for (int i = 0; i < argc; i++) free(argv[i]);
    free(argv);
    return status;
}
#else
int main(int argc, char **argv) {
    return rugp_test_main(argc, argv);
}
#endif
