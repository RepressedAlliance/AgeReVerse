/* Tests for audit-crsa-display-gaps (rUGP/tests/text/test_audit_crsa_display_gaps.py) and the RIO
 * inventory it builds (rio_inventory.c, build_inventory of rUGP/tools/catalog/rio_inventory.py).
 *
 * audit_crsa_display_gaps_cli.json runs the command on synthetic game folders: an encrypted .rio.ici,
 * the main volume with an encrypted TOC, extra .002-.009 volumes and CRsa records (valid, truncated,
 * size or checksum mismatches) holding invented text: CVmMsg3 commands with a UTF-16 pool, counted
 * strings, adjacent display pairs, class declarations and marked strings. Inputs are stored sparse
 * (size plus [offset, hex] runs) and every input's mtime is set to the fixture's mtime_ns, so
 * census.json is reproducible; {GAME_JSON} stands for the resolved --root as json.dumps writes it.
 * The Python tests map to these cases:
 *   test_all_six_byte_signatures_and_failures_are_accounted_for   python_test_census (three
 *       signatures, two blocks at offsets 6 and 6+len(first)+3, one failure; the volume is unchanged)
 *   test_rio_inventory: synthetic ICI resolving two volumes        rio_inventory_fixture (inventory.json)
 *   test_rio_inventory: unbounded TOC / nested object windows      toc_window_limit, object_window_limit
 * Further cases cover RecursionError at Python's depth limit (relic and CBoxOcean references), the
 * class-list depth limit, CBoxOcean expansion for each object schema branch (1-17, header forms, a
 * box in a missing volume, outside or past the end of its file), class-list forms (u8-prefixed
 * nodes, the three ctypes, long class names, 0x7FFF tags, i32 counts), relic versions 0x20-0x29,
 * ICI header, string and encrypted-chunk errors, ICI glob errors, missing or empty volumes, an
 * existing output folder, argparse, and random folders.
 * Outputs come from running the current Python tool. Text written in text mode (inventory.json,
 * census.json) is stored with "\n" and compared with "\r\n" on Windows.
 */

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#endif

static int acdg_test_set_mtime(const char *path, int64_t ns) {
#ifdef _WIN32
    wchar_t *wide = rugp_win_widen(path);
    HANDLE handle = CreateFileW(wide, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                                FILE_FLAG_BACKUP_SEMANTICS, NULL);
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) return -1;
    unsigned long long ticks = (unsigned long long)(ns / 100) + 116444736000000000ULL;
    FILETIME time;
    time.dwLowDateTime = (DWORD)ticks;
    time.dwHighDateTime = (DWORD)(ticks >> 32);
    BOOL ok = SetFileTime(handle, NULL, &time, &time);
    CloseHandle(handle);
    return ok ? 0 : -1;
#else
    struct timespec times[2];
    times[0].tv_sec = times[1].tv_sec = (time_t)(ns / 1000000000);
    times[0].tv_nsec = times[1].tv_nsec = (long)(ns % 1000000000);
    return utimensat(AT_FDCWD, path, times, 0);
#endif
}

/* {"size": n, "chunks": [[offset, hex], ...]} -> bytes */
static int acdg_test_sparse(const rugp_json *entry, rugp_sb *out) {
    int64_t size = rugp_test_int(entry, "size");
    out->len = 0;
    rugp_sb_put(out, "", 0);
    for (int64_t i = 0; i < size; i++) rugp_sb_putc(out, '\0');
    const rugp_json *chunks = rugp_json_get(entry, "chunks");
    rugp_sb run;
    rugp_sb_init(&run);
    int status = 0;
    for (size_t i = 0; chunks && i < chunks->u.array.len; i++) {
        const rugp_json *chunk = chunks->u.array.items[i];
        int64_t offset = chunk->u.array.items[0]->u.integer.value;
        if (rugp_test_hex(chunk->u.array.items[1]->u.string.data, &run) < 0 || offset < 0 ||
            (uint64_t)offset + run.len > (uint64_t)size) {
            status = -1;
            break;
        }
        memcpy(out->data + offset, run.data, run.len);
    }
    rugp_sb_free(&run);
    return status;
}

static void acdg_test_case(const char *stem, const rugp_json *c, int64_t mtime_ns) {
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
    char *dir = rugp_strprintf("%s/%s/%s", rugp_test_tmp_dir, stem, name);
    rugp_test_rmtree(dir);
    rugp_err err = RUGP_ERR_INIT;
    rugp_mkdir_parents_py(dir, &err);
    rugp_err_clear(&err);
    if (rugp_test_chdir(dir) != 0) {
        rugp_test_fail(__FILE__, __LINE__, "%s: cannot enter %s", name, dir);
        free(dir);
        return;
    }
    rugp_sb data, out, err_text;
    rugp_sb_init(&data);
    rugp_sb_init(&out);
    rugp_sb_init(&err_text);
    const rugp_json *dirs = rugp_json_get(c, "dirs");
    for (size_t i = 0; dirs && i < dirs->u.array.len; i++) {
        rugp_mkdir_parents_py(dirs->u.array.items[i]->u.string.data, &err);
        rugp_err_clear(&err);
    }
    const rugp_json *inputs = rugp_json_get(c, "inputs");
    for (size_t i = 0; inputs && i < inputs->u.array.len; i++) {
        const rugp_json *entry = inputs->u.array.items[i];
        const char *path = rugp_test_str(entry, "path");
        RUGP_CHECK(acdg_test_sparse(entry, &data) == 0, "%s: bad sparse input %s", name, path);
        RUGP_CHECK(rugp_test_write_file(path, data.data, data.len) == 0, "%s: cannot write input %s", name, path);
        RUGP_CHECK(acdg_test_set_mtime(path, mtime_ns) == 0, "%s: cannot set the mtime of %s", name, path);
    }
    char *game = NULL;
    if (rugp_resolve_py("game", 0, &game, &err) < 0) game = rugp_xstrdup("game");
    rugp_err_clear(&err);
    rugp_sb game_json;
    rugp_sb_init(&game_json);
    rugp_json_dump_string(&game_json, game, strlen(game), 1);

    const rugp_json *args = rugp_json_get(c, "args");
    size_t argc = args->u.array.len + 1;
    char **argv = (char **)rugp_xcalloc(argc + 1, sizeof(char *));
    argv[0] = (char *)"audit_crsa_display_gaps.py";
    for (size_t i = 1; i < argc; i++) argv[i] = args->u.array.items[i - 1]->u.string.data;
    rugp_io_capture(&out, &err_text);
    int status = rugp_cmd_audit_crsa_display_gaps((int)argc, argv);
    rugp_io_capture(NULL, NULL);
    free(argv);
    if (!out.data) rugp_sb_put(&out, "", 0);
    if (!err_text.data) rugp_sb_put(&err_text, "", 0);

    RUGP_CHECK(status == rugp_test_int(c, "exit"), "%s/%s: exit %d, expected %lld", stem, name, status,
               (long long)rugp_test_int(c, "exit"));
    char *label = rugp_strprintf("%s/%s stdout", stem, name);
    rugp_test_check_bytes(__FILE__, __LINE__, label, rugp_test_str(c, "stdout"), rugp_test_strlen(c, "stdout"),
                          out.data, out.len);
    free(label);
    const char *want_err = rugp_test_str(c, "stderr");
    if (want_err) {
        label = rugp_strprintf("%s/%s stderr", stem, name);
        rugp_test_check_bytes(__FILE__, __LINE__, label, want_err, rugp_test_strlen(c, "stderr"), err_text.data,
                              err_text.len);
        free(label);
    } else {
        RUGP_CHECK(strstr(err_text.data, "internal error") != NULL, "%s/%s: expected an internal-error report, got %s",
                   stem, name, err_text.data);
    }
    const rugp_json *after = rugp_json_get(c, "after");
    for (size_t i = 0; after && i < after->u.array.len; i++) {
        const rugp_json *entry = after->u.array.items[i];
        const char *path = rugp_test_str(entry, "path");
        rugp_sb actual;
        rugp_sb_init(&actual);
        int present = rugp_read_file_py(path, &actual, &err) == 0;
        rugp_err_clear(&err);
        RUGP_CHECK(present, "%s/%s: %s is missing", stem, name, path);
        const char *want_sha = rugp_test_str(entry, "sha256");
        if (present && want_sha) {
            char hex[65];
            rugp_sha256_hex_upper(actual.data ? actual.data : "", actual.len, hex);
            RUGP_CHECK(rugp_test_hex_equal(hex, want_sha), "%s/%s: %s has SHA-256 %s, expected %s", stem, name, path,
                       hex, want_sha);
        } else if (present) {
            const char *text = rugp_test_str(entry, "text");
            size_t len = rugp_test_strlen(entry, "text");
            /* game_json holds the quoted string; the token stands for its inside. */
            rugp_sb filled;
            rugp_sb_init(&filled);
            rugp_sb_put(&filled, "", 0);
            for (size_t k = 0; k < len;) {
                if (k + 11 <= len && memcmp(text + k, "{GAME_JSON}", 11) == 0) {
                    rugp_sb_put(&filled, game_json.data + 1, game_json.len - 2);
                    k += 11;
                    continue;
                }
#ifdef _WIN32
                if (text[k] == '\n' && rugp_json_truthy(rugp_json_get(entry, "crlf_on_windows")))
                    rugp_sb_putc(&filled, '\r');
#endif
                rugp_sb_putc(&filled, text[k++]);
            }
            if (!actual.data) rugp_sb_put(&actual, "", 0);
            label = rugp_strprintf("%s/%s file %s", stem, name, path);
            rugp_test_check_bytes(__FILE__, __LINE__, label, filled.data, filled.len, actual.data, actual.len);
            free(label);
            rugp_sb_free(&filled);
        }
        rugp_sb_free(&actual);
    }
    const rugp_json *listing = rugp_json_get(c, "listing");
    if (listing) {
        rugp_test_names names = {NULL, 0};
        rugp_test_listing(".", "", &names);
        int same = names.count == listing->u.array.len;
        for (size_t i = 0; same && i < names.count; i++)
            same = strcmp(names.items[i], listing->u.array.items[i]->u.string.data) == 0;
        RUGP_CHECK(same, "%s/%s: directory listing differs (%llu files)", stem, name, (unsigned long long)names.count);
        rugp_test_names_free(&names);
    }
    rugp_test_chdir(rugp_test_repo_root);
    rugp_test_rmtree(dir);
    free(game);
    free(dir);
    rugp_sb_free(&game_json);
    rugp_sb_free(&data);
    rugp_sb_free(&out);
    rugp_sb_free(&err_text);
}

void rugp_test_audit_crsa_display_gaps(void) {
    rugp_test_use_data(RUGP_TEST_DISPLAY_DATA, RUGP_TEST_DISPLAY_TMP);
    rugp_json *doc = rugp_test_load("audit_crsa_display_gaps_cli.json");
    if (doc) {
        const rugp_json *cases = rugp_json_get(doc, "cases");
        int64_t mtime_ns = rugp_json_get(doc, "mtime_ns")->u.integer.value;
        for (size_t i = 0; i < cases->u.array.len; i++)
            acdg_test_case("audit_crsa_display_gaps_cli", cases->u.array.items[i], mtime_ns);
        rugp_json_free(doc);
    }
    rugp_test_use_data(NULL, NULL);
}
