/* audit-crsa-display-gaps: port of rUGP/tools/text/audit_crsa_display_gaps.py.
 *
 * Read-only all-volume CRsa census and display-gap evidence. Every six-byte CRsa
 * signature of every bound volume is decoded independently of ICI membership;
 * each decoded payload gets a <volume>.<offset>.plain copy and a .json evidence
 * file (slots, CVMMsg3 references, counted strings, class declarations, cached
 * command candidates, unowned UTF-16 strings). census.json and inventory.json
 * summarize the run. The outputs contain retail text.
 *
 * The volumes are read in a streaming pass (SHA-256 and signature search
 * together); Python maps each volume into memory and hashes it before the
 * search, which gives the same results while the files do not change.
 * Uses rio/rio_inventory.c (build_inventory), rio/crsa.c (records), rio/crsa_text.c
 * (extract_text_slots and its UTF-16 helpers; this file is included after it in
 * the unity build) and rio/cvm_msg3_pool.c (CVMMsg3 commands and pools).
 */
#include "../rio/crsa.h"
#include "../rio/crsa_text.h"
#include "../rio/cvm_msg3_pool.h"
#include "../rio/rio_inventory.c"
#include "../../include/rugp/args.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/io.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/sha256.h"
#include "../../include/rugp/utf.h"

#ifndef _WIN32
#include <dirent.h>
#endif

#define RUGP_ACDG_PROG "audit_crsa_display_gaps.py"
/* Python frames active when audit() calls build_inventory() for
 * `python rUGP/tools/text/audit_crsa_display_gaps.py`: <module> and audit(). */
#define ACDG_CALLER_FRAMES 2
#define ACDG_CHUNK (8u * 1024 * 1024)

/* ---------- glob ---------- */

typedef struct acdg_names {
    char **items;
    size_t count;
} acdg_names;

static void acdg_names_free(acdg_names *names) {
    for (size_t i = 0; i < names->count; i++) free(names->items[i]);
    free(names->items);
    names->items = NULL;
    names->count = 0;
}

static void acdg_names_push(acdg_names *names, char *name) {
    names->items = (char **)rugp_xrealloc(names->items, (names->count + 1) * sizeof(char *));
    names->items[names->count++] = name;
}

/* os.scandir(dir) entry names in directory order; an OSError gives no entries
 * (pathlib's _WildcardSelector ignores it). */
static void acdg_listdir(const char *dir, acdg_names *out) {
#ifdef _WIN32
    char *pattern = rugp_path_join2(dir, "*");
    wchar_t *wide = rugp_win_widen(pattern);
    free(pattern);
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW(wide, &data);
    free(wide);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
        acdg_names_push(out, rugp_win_narrow(data.cFileName, wcslen(data.cFileName)));
    } while (FindNextFileW(find, &data));
    FindClose(find);
#else
    DIR *handle = opendir(dir);
    if (!handle) return;
    struct dirent *entry;
    while ((entry = readdir(handle)) != NULL) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        acdg_names_push(out, rugp_xstrdup(entry->d_name));
    }
    closedir(handle);
#endif
}

static void acdg_decode(const char *text, uint32_t **out, size_t *count) {
    size_t len = strlen(text), index = 0, n = 0;
    *out = (uint32_t *)rugp_xmalloc((len + 1) * sizeof(uint32_t));
    while (index < len) (*out)[n++] = rugp_wtf8_next(text, len, &index);
    *count = n;
}

/* Simple (one-to-one) case mappings as used by re.IGNORECASE. */
static uint32_t acdg_simple_case(uint32_t cp, int upper) {
    uint32_t mapped[3];
    if (!upper && cp == 0x130) return 0x69;
    size_t n = upper ? rugp_uc_upper(cp, mapped) : rugp_uc_lower(cp, mapped);
    return n == 1 ? mapped[0] : cp;
}

typedef enum { ACDG_LIT, ACDG_ANY, ACDG_STAR, ACDG_SET, ACDG_NEVER } acdg_tok_kind;

typedef struct acdg_tok {
    acdg_tok_kind kind;
    uint32_t cp;
    int negate;
    uint32_t (*ranges)[2];
    size_t nranges;
} acdg_tok;

typedef struct acdg_pattern {
    acdg_tok *toks;
    size_t count;
} acdg_pattern;

static void acdg_pattern_free(acdg_pattern *pattern) {
    for (size_t i = 0; i < pattern->count; i++) free(pattern->toks[i].ranges);
    free(pattern->toks);
    pattern->toks = NULL;
    pattern->count = 0;
}

static acdg_tok *acdg_add(acdg_pattern *pattern, acdg_tok_kind kind, uint32_t cp) {
    pattern->toks = (acdg_tok *)rugp_xrealloc(pattern->toks, (pattern->count + 1) * sizeof(acdg_tok));
    acdg_tok *tok = &pattern->toks[pattern->count++];
    memset(tok, 0, sizeof *tok);
    tok->kind = kind;
    tok->cp = cp;
    return tok;
}

typedef struct acdg_cps {
    uint32_t *items;
    size_t count, cap;
} acdg_cps;

static void acdg_cps_push(acdg_cps *s, uint32_t cp) {
    if (s->count == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 16;
        s->items = (uint32_t *)rugp_xrealloc(s->items, s->cap * sizeof(uint32_t));
    }
    s->items[s->count++] = cp;
}

/* Escape one fnmatch chunk as fnmatch.translate does ('\' and '-' inside a set,
 * then the set operators & ~ |). */
static void acdg_escape_chunk(acdg_cps *out, const uint32_t *chunk, size_t n, int escape_hyphen) {
    for (size_t i = 0; i < n; i++) {
        uint32_t c = chunk[i];
        if (c == '\\' || (escape_hyphen && c == '-') || c == '&' || c == '~' || c == '|') acdg_cps_push(out, '\\');
        acdg_cps_push(out, c);
    }
}

/* Parse the body of the regex set "[stuff]" the way sre_parse does. */
static void acdg_parse_set(acdg_tok *tok, const uint32_t *s, size_t n) {
    size_t i = 0;
    if (i < n && s[i] == '^') {
        tok->negate = 1;
        i++;
    }
    size_t items = 0;
    while (i < n) {
        uint32_t lo = s[i] == '\\' && i + 1 < n ? s[++i] : s[i];
        i++;
        uint32_t hi = lo;
        if (i < n && s[i] == '-') {
            if (i + 1 >= n) {
                tok->ranges = (uint32_t(*)[2])rugp_xrealloc(tok->ranges, (items + 2) * sizeof(*tok->ranges));
                tok->ranges[items][0] = tok->ranges[items][1] = lo;
                tok->ranges[items + 1][0] = tok->ranges[items + 1][1] = '-';
                items += 2;
                i++;
                continue;
            }
            i++;
            hi = s[i] == '\\' && i + 1 < n ? s[++i] : s[i];
            i++;
        }
        tok->ranges = (uint32_t(*)[2])rugp_xrealloc(tok->ranges, (items + 1) * sizeof(*tok->ranges));
        tok->ranges[items][0] = lo;
        tok->ranges[items][1] = hi;
        items++;
    }
    tok->nranges = items;
}

/* fnmatch.translate(pat) as a token list */
static void acdg_translate(const char *text, acdg_pattern *out) {
    uint32_t *pat;
    size_t n;
    acdg_decode(text, &pat, &n);
    size_t i = 0;
    while (i < n) {
        uint32_t c = pat[i++];
        if (c == '*') {
            if (!out->count || out->toks[out->count - 1].kind != ACDG_STAR) acdg_add(out, ACDG_STAR, 0);
        } else if (c == '?') {
            acdg_add(out, ACDG_ANY, 0);
        } else if (c == '[') {
            size_t j = i;
            if (j < n && pat[j] == '!') j++;
            if (j < n && pat[j] == ']') j++;
            while (j < n && pat[j] != ']') j++;
            if (j >= n) {
                acdg_add(out, ACDG_LIT, '[');
                continue;
            }
            acdg_cps stuff = {NULL, 0, 0};
            int has_hyphen = 0;
            for (size_t k = i; k < j; k++)
                if (pat[k] == '-') has_hyphen = 1;
            if (!has_hyphen) {
                acdg_escape_chunk(&stuff, pat + i, j - i, 0);
            } else {
                /* chunk boundaries as (start, end) pairs into a private copy */
                size_t cap = 8, count = 0;
                acdg_cps *chunks = (acdg_cps *)rugp_xcalloc(cap, sizeof(acdg_cps));
                size_t start = i;
                size_t k = pat[i] == '!' ? i + 2 : i + 1;
                for (;;) {
                    size_t found = j;
                    for (size_t m = k; m < j; m++)
                        if (pat[m] == '-') {
                            found = m;
                            break;
                        }
                    if (found >= j) break;
                    if (count == cap) {
                        cap *= 2;
                        chunks = (acdg_cps *)rugp_xrealloc(chunks, cap * sizeof(acdg_cps));
                    }
                    memset(&chunks[count], 0, sizeof(acdg_cps));
                    for (size_t m = start; m < found; m++) acdg_cps_push(&chunks[count], pat[m]);
                    count++;
                    start = found + 1;
                    k = found + 3;
                }
                if (start < j) {
                    if (count == cap) {
                        cap *= 2;
                        chunks = (acdg_cps *)rugp_xrealloc(chunks, cap * sizeof(acdg_cps));
                    }
                    memset(&chunks[count], 0, sizeof(acdg_cps));
                    for (size_t m = start; m < j; m++) acdg_cps_push(&chunks[count], pat[m]);
                    count++;
                } else {
                    acdg_cps_push(&chunks[count - 1], '-');
                }
                for (size_t m = count - 1; m > 0; m--) {
                    acdg_cps *prev = &chunks[m - 1], *cur = &chunks[m];
                    if (prev->items[prev->count - 1] > cur->items[0]) {
                        prev->count--;
                        for (size_t t = 1; t < cur->count; t++) acdg_cps_push(prev, cur->items[t]);
                        free(cur->items);
                        memmove(&chunks[m], &chunks[m + 1], (count - m - 1) * sizeof(acdg_cps));
                        count--;
                    }
                }
                for (size_t m = 0; m < count; m++) {
                    if (m) acdg_cps_push(&stuff, '-');
                    acdg_escape_chunk(&stuff, chunks[m].items, chunks[m].count, 1);
                    free(chunks[m].items);
                }
                free(chunks);
            }
            i = j + 1;
            if (!stuff.count) {
                acdg_add(out, ACDG_NEVER, 0);
            } else if (stuff.count == 1 && stuff.items[0] == '!') {
                acdg_add(out, ACDG_ANY, 0);
            } else {
                acdg_cps set = {NULL, 0, 0};
                if (stuff.items[0] == '!') {
                    acdg_cps_push(&set, '^');
                    for (size_t m = 1; m < stuff.count; m++) acdg_cps_push(&set, stuff.items[m]);
                } else {
                    if (stuff.items[0] == '^' || stuff.items[0] == '[') acdg_cps_push(&set, '\\');
                    for (size_t m = 0; m < stuff.count; m++) acdg_cps_push(&set, stuff.items[m]);
                }
                acdg_tok *tok = acdg_add(out, ACDG_SET, 0);
                acdg_parse_set(tok, set.items, set.count);
                free(set.items);
            }
            free(stuff.items);
        } else {
            acdg_add(out, ACDG_LIT, c);
        }
    }
    free(pat);
}

static int acdg_in_set(const acdg_tok *tok, uint32_t cp) {
    for (size_t i = 0; i < tok->nranges; i++)
        if (cp >= tok->ranges[i][0] && cp <= tok->ranges[i][1]) return 1;
    return 0;
}

static int acdg_tok_match(const acdg_tok *tok, uint32_t cp, int icase) {
    switch (tok->kind) {
    case ACDG_ANY: return 1;
    case ACDG_LIT:
        return icase ? acdg_simple_case(cp, 0) == acdg_simple_case(tok->cp, 0) : cp == tok->cp;
    case ACDG_SET: {
        int in = acdg_in_set(tok, cp) ||
                 (icase && (acdg_in_set(tok, acdg_simple_case(cp, 0)) || acdg_in_set(tok, acdg_simple_case(cp, 1))));
        return tok->negate ? !in : in;
    }
    default: return 0;
    }
}

static int acdg_match_at(const acdg_pattern *pattern, size_t t, const uint32_t *s, size_t n, size_t i, int icase) {
    while (t < pattern->count) {
        const acdg_tok *tok = &pattern->toks[t];
        if (tok->kind == ACDG_STAR) {
            for (size_t k = n + 1; k-- > i;)
                if (acdg_match_at(pattern, t + 1, s, n, k, icase)) return 1;
            return 0;
        }
        if (i >= n || !acdg_tok_match(tok, s[i], icase)) return 0;
        t++;
        i++;
    }
    return i == n;
}

static int acdg_fnmatch(const acdg_pattern *pattern, const char *name) {
    uint32_t *s;
    size_t n;
    acdg_decode(name, &s, &n);
#ifdef _WIN32
    int icase = 1;
#else
    int icase = 0;
#endif
    int result = acdg_match_at(pattern, 0, s, n, 0, icase);
    free(s);
    return result;
}

/* Path(root).glob(pattern) for a single-component pattern: matching entry
 * names in scandir order. A component containing "**" is a ValueError. */
static int acdg_glob(const char *root, const char *pattern_text, acdg_names *out, rugp_err *err) {
    if (strstr(pattern_text, "**"))
        return rugp_fail(err, RUGP_E_VALUE, "%s", "Invalid pattern: '**' can only be an entire path component");
    acdg_pattern pattern = {NULL, 0};
    acdg_translate(pattern_text, &pattern);
    acdg_names entries = {NULL, 0};
    acdg_listdir(root, &entries);
    for (size_t i = 0; i < entries.count; i++) {
        if (acdg_fnmatch(&pattern, entries.items[i])) {
            acdg_names_push(out, entries.items[i]);
            entries.items[i] = NULL;
        }
    }
    acdg_names_free(&entries);
    acdg_pattern_free(&pattern);
    return 0;
}

/* sorted() key of sibling paths: str(path).lower() on Windows, str(path) elsewhere */
static int acdg_name_cmp(const void *x, const void *y) {
    const char *a = *(const char *const *)x, *b = *(const char *const *)y;
#ifdef _WIN32
    rugp_sb la, lb;
    rugp_sb_init(&la);
    rugp_sb_init(&lb);
    rugp_py_lower_utf8(&la, a, strlen(a));
    rugp_py_lower_utf8(&lb, b, strlen(b));
    size_t n = la.len < lb.len ? la.len : lb.len;
    int c = n ? memcmp(la.data, lb.data, n) : 0;
    if (!c && la.len != lb.len) c = la.len < lb.len ? -1 : 1;
    rugp_sb_free(&la);
    rugp_sb_free(&lb);
    return c;
#else
    return strcmp(a, b);
#endif
}

/* ---------- evidence helpers ---------- */

static rugp_json *acdg_utf16_json(const uint8_t *p, size_t off, size_t len) {
    rugp_sb text;
    rugp_sb_init(&text);
    if (rugp_utf16le_to_utf8(&text, p + off, len) < 0) {
        text.len = 0;
        rio_inv_utf16(p + off, len & ~(size_t)1, &text);
    }
    rugp_json *value = rugp_json_new_strn(text.data ? text.data : "", text.len);
    rugp_sb_free(&text);
    return value;
}

/* tuple(ord(c) for c in text if ord(c) < 0x20) of a UTF-16LE span */
static rugp_json *acdg_controls_json(const uint8_t *p, size_t off, size_t len) {
    rugp_json *list = rugp_json_new_array();
    for (size_t i = off; i + 1 < off + len; i += 2) {
        uint32_t unit = rugp_ct_u16(p, i);
        if (unit < 0x20) rugp_json_arr_push(list, rugp_json_new_int(unit));
    }
    return list;
}

static rugp_json *acdg_hex_json(const uint8_t *p, size_t len) {
    static const char digits[] = "0123456789abcdef";
    rugp_sb text;
    rugp_sb_init(&text);
    rugp_sb_reserve(&text, len * 2);
    for (size_t i = 0; i < len; i++) {
        rugp_sb_putc(&text, digits[p[i] >> 4]);
        rugp_sb_putc(&text, digits[p[i] & 15]);
    }
    rugp_json *value = rugp_json_new_strn(text.data ? text.data : "", text.len);
    rugp_sb_free(&text);
    return value;
}

/* First byte offset of the code units "\\|" in an aligned span, or SIZE_MAX. */
static size_t acdg_find_delimiter(const uint8_t *p, size_t off, size_t len) {
    for (size_t i = off; i + 3 < off + len; i += 2)
        if (rugp_ct_u16(p, i) == 0x5C && rugp_ct_u16(p, i + 2) == 0x7C) return i;
    return SIZE_MAX;
}

/* scan_inline_unicode_records */
typedef struct acdg_inline {
    size_t marker, text_offset, text_end, end_offset;
    size_t source_len, translation_off, translation_len;
    int has_delimiter;
} acdg_inline;

typedef struct acdg_inlines {
    acdg_inline *items;
    size_t count;
} acdg_inlines;

static void acdg_scan_inline(const uint8_t *p, size_t len, acdg_inlines *out) {
    out->items = NULL;
    out->count = 0;
    size_t cap = 0;
    rugp_err ignored = RUGP_ERR_INIT;
    for (size_t marker = 0; marker + 3 <= len; marker++) {
        if (memcmp(p + marker, rugp_crsa_unicode_marker, 3) != 0) continue;
        rugp_unicode_string_record counted;
        if (rugp_crsa_parse_unicode_string_at(p, len, marker, &counted, &ignored) < 0) {
            rugp_err_clear(&ignored);
            continue;
        }
        size_t text_end = counted.end_offset;
        while (text_end + 1 < len && rugp_ct_allowed_control(rugp_ct_u16(p, text_end))) text_end += 2;
        acdg_inline record;
        record.marker = marker;
        record.text_offset = counted.text_offset;
        record.text_end = text_end;
        record.end_offset = text_end + (text_end + 2 <= len && p[text_end] == 0 && p[text_end + 1] == 0 ? 2 : 0);
        size_t text_len = text_end - counted.text_offset;
        size_t delimiter = acdg_find_delimiter(p, counted.text_offset, text_len);
        record.has_delimiter = delimiter != SIZE_MAX;
        if (record.has_delimiter) {
            record.source_len = rugp_ct_rstrip_controls(p, counted.text_offset, delimiter - counted.text_offset);
            record.translation_off = delimiter + 4;
            record.translation_len = rugp_ct_rstrip_controls(p, delimiter + 4, text_end - delimiter - 4);
        } else {
            record.source_len = rugp_ct_rstrip_controls(p, counted.text_offset, text_len);
            record.translation_off = text_end;
            record.translation_len = 0;
        }
        if (out->count == cap) {
            cap = cap ? cap * 2 : 16;
            out->items = (acdg_inline *)rugp_xrealloc(out->items, cap * sizeof(acdg_inline));
        }
        out->items[out->count++] = record;
    }
}

static rugp_json *acdg_inline_json(const uint8_t *p, const acdg_inline *r) {
    rugp_json *item = rugp_json_new_object();
    rugp_json_obj_set(item, "marker_offset", rugp_json_new_int((int64_t)r->marker));
    rugp_json_obj_set(item, "text_offset", rugp_json_new_int((int64_t)r->text_offset));
    rugp_json_obj_set(item, "end_offset", rugp_json_new_int((int64_t)r->end_offset));
    rugp_json_obj_set(item, "text", acdg_utf16_json(p, r->text_offset, r->text_end - r->text_offset));
    rugp_json_obj_set(item, "source_text", acdg_utf16_json(p, r->text_offset, r->source_len));
    rugp_json_obj_set(item, "translation_text", acdg_utf16_json(p, r->translation_off, r->translation_len));
    rugp_json_obj_set(item, "source_end", rugp_json_new_int((int64_t)(r->text_offset + r->source_len)));
    rugp_json_obj_set(item, "translation_offset",
                      r->has_delimiter ? rugp_json_new_int((int64_t)r->translation_off) : rugp_json_new_null());
    rugp_json_obj_set(item, "control_codes", acdg_controls_json(p, r->text_offset, r->text_end - r->text_offset));
    rugp_json_obj_set(item, "has_translation_delimiter", rugp_json_new_bool(r->has_delimiter));
    return item;
}

/* owned(start, end) over the slot identity intervals */
typedef struct acdg_owner {
    size_t *starts;
    size_t *max_ends;
    size_t count;
} acdg_owner;

static int acdg_interval_cmp(const void *x, const void *y) {
    const size_t *a = (const size_t *)x, *b = (const size_t *)y;
    if (a[0] != b[0]) return a[0] < b[0] ? -1 : 1;
    if (a[1] != b[1]) return a[1] < b[1] ? -1 : 1;
    return 0;
}

static void acdg_owner_init(acdg_owner *owner, const rugp_text_report *report) {
    size_t n = report->count;
    size_t (*intervals)[2] = (size_t(*)[2])rugp_xmalloc((n ? n : 1) * sizeof(*intervals));
    for (size_t i = 0; i < n; i++) {
        intervals[i][0] = report->slots[i].identity_start;
        intervals[i][1] = report->slots[i].identity_end;
    }
    qsort(intervals, n, sizeof(*intervals), acdg_interval_cmp);
    owner->starts = (size_t *)rugp_xmalloc((n ? n : 1) * sizeof(size_t));
    owner->max_ends = (size_t *)rugp_xmalloc((n ? n : 1) * sizeof(size_t));
    owner->count = n;
    for (size_t i = 0; i < n; i++) {
        owner->starts[i] = intervals[i][0];
        size_t previous = i ? owner->max_ends[i - 1] : 0;
        owner->max_ends[i] = intervals[i][1] > previous ? intervals[i][1] : previous;
    }
    free(intervals);
}

static int acdg_owned(const acdg_owner *owner, size_t start, size_t end) {
    size_t lo = 0, hi = owner->count;
    while (lo < hi) { /* bisect_right */
        size_t mid = lo + (hi - lo) / 2;
        if (start < owner->starts[mid]) hi = mid;
        else lo = mid + 1;
    }
    return lo > 0 && owner->max_ends[lo - 1] >= end;
}

static uint32_t acdg_u32(const uint8_t *p, size_t i) {
    return (uint32_t)p[i] | ((uint32_t)p[i + 1] << 8) | ((uint32_t)p[i + 2] << 16) | ((uint32_t)p[i + 3] << 24);
}

static rugp_json *acdg_command_json(const uint8_t *p, const rugp_cvm_command *c) {
    rugp_json *item = rugp_json_new_object();
    rugp_json_obj_set(item, "object_offset", rugp_json_new_int(c->object_offset));
    rugp_json_obj_set(item, "body_offset", rugp_json_new_int((int64_t)c->body_offset));
    rugp_json_obj_set(item, "end_offset", rugp_json_new_int((int64_t)c->end_offset));
    rugp_json_obj_set(item, "class_reference",
                      c->has_class_reference ? rugp_json_new_int(c->class_reference) : rugp_json_new_null());
    rugp_json_obj_set(item, "command_offset", rugp_json_new_int(c->command_offset));
    rugp_json_obj_set(item, "flags", rugp_json_new_int(c->flags));
    rugp_json_obj_set(item, "string_group", rugp_json_new_int(c->string_group));
    rugp_json_obj_set(item, "string_index", rugp_json_new_int(c->string_index));
    rugp_json *first = rugp_json_new_array();
    for (size_t k = 0; k < 2; k++) {
        rugp_json *record = rugp_json_new_array();
        for (size_t m = 0; m < 3; m++)
            rugp_json_arr_push(record, rugp_json_new_int(acdg_u32(p, c->body_offset + 14 + k * 12 + m * 4)));
        rugp_json_arr_push(first, record);
    }
    rugp_json_obj_set(item, "first_records", first);
    rugp_json *second = rugp_json_new_array();
    size_t second_base = c->body_offset + 38;
    for (size_t at = second_base; at + 10 <= c->end_offset; at += 10) {
        rugp_json *record = rugp_json_new_array();
        for (size_t m = 0; m < 4; m++) rugp_json_arr_push(record, rugp_json_new_int(rugp_ct_u16(p, at + m * 2)));
        rugp_json_arr_push(record, rugp_json_new_int(p[at + 8]));
        rugp_json_arr_push(record, rugp_json_new_int(p[at + 9]));
        rugp_json_arr_push(second, record);
    }
    rugp_json_obj_set(item, "second_records", second);
    return item;
}

static rugp_json *acdg_direct_slot_json(const uint8_t *p, const rugp_cvm_slot *slot) {
    rugp_json *item = rugp_json_new_object();
    rugp_json_obj_set(item, "index", rugp_json_new_int(slot->index));
    rugp_json_obj_set(item, "offset", rugp_json_new_int((int64_t)slot->offset));
    rugp_json_obj_set(item, "prefix_size", rugp_json_new_int((int64_t)slot->prefix_size));
    rugp_json_obj_set(item, "raw", acdg_hex_json(p + slot->offset, slot->raw_len));
    rugp_json_obj_set(item, "text",
                      acdg_utf16_json(p, slot->offset + slot->prefix_size, slot->raw_len - 2 - slot->prefix_size));
    return item;
}

/* candidates of scan_utf16_strings: '\x05' start, "\\|" inside, or more than two
 * code units ending in U+0001/U+0002 */
static int acdg_marked(const uint8_t *p, size_t start, size_t end) {
    size_t len = end - start;
    if (rugp_ct_u16(p, start) == 5) return 1;
    if (acdg_find_delimiter(p, start, len) != SIZE_MAX) return 1;
    if (len / 2 > 2) {
        uint32_t last = rugp_ct_u16(p, end - 2);
        if (last == 1 || last == 2) return 1;
    }
    return 0;
}

static int acdg_class_name_ok(const rugp_sb *name) {
    if (name->len < 1 || name->len > 64) return 0;
    for (size_t i = 0; i < name->len; i++) {
        unsigned char c = (unsigned char)name->data[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '&' ||
              c == '-'))
            return 0;
    }
    return 1;
}

static int acdg_u32_cmp(const void *x, const void *y) {
    uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y;
    return a < b ? -1 : (a > b ? 1 : 0);
}

/* inspect_payload(payload): fails (err set) where Python raises */
static int acdg_inspect(const uint8_t *p, size_t len, rugp_json **out, rugp_err *err) {
    *out = NULL;
    rugp_text_report report;
    memset(&report, 0, sizeof report);
    if (rugp_crsa_extract_text_slots(p, len, NULL, 0, &report, err) < 0) return -1;
    rugp_cvm_commands commands = {NULL, 0};
    rugp_cvm_direct_pool pool;
    memset(&pool, 0, sizeof pool);
    int have_pool = 0;
    if (rugp_cvm_find_message_commands(p, len, &commands, err) < 0) {
        rugp_text_report_free(&report);
        return -1;
    }
    if (report.has_vm_pool_base) {
        if (rugp_cvm_parse_direct_pool(p, len, &commands, (int64_t)report.vm_pool_base, &pool, err) < 0) {
            rugp_cvm_commands_free(&commands);
            rugp_text_report_free(&report);
            return -1;
        }
        have_pool = 1;
    }
    acdg_owner owner;
    acdg_owner_init(&owner, &report);
    acdg_inlines counted;
    acdg_scan_inline(p, len, &counted);
    rugp_ct_candidates strings;
    rugp_ct_scan_strings(p, len, &strings);

    rugp_json *evidence = rugp_json_new_object();
    /* slots */
    rugp_json *slots = rugp_json_new_array();
    for (size_t i = 0; i < report.count; i++) {
        const rugp_text_slot *s = &report.slots[i];
        rugp_json *item = rugp_json_new_object();
        rugp_json_obj_set(item, "payload_offset", rugp_json_new_int((int64_t)s->payload_offset));
        rugp_json_obj_set(item, "source_end", rugp_json_new_int((int64_t)s->source_end));
        rugp_json_obj_set(item, "translation_offset", s->has_translation_offset
                                                          ? rugp_json_new_int((int64_t)s->translation_offset)
                                                          : rugp_json_new_null());
        rugp_json_obj_set(item, "source_text", acdg_utf16_json(p, s->source_off, s->source_len));
        rugp_json_obj_set(item, "existing_translation_text", acdg_utf16_json(p, s->translation_off, s->translation_len));
        rugp_json_obj_set(item, "slot_kind", rugp_json_new_str(s->slot_kind));
        rugp_json_obj_set(item, "evidence", rugp_json_new_str(s->evidence));
        rugp_json *controls = NULL;
        if (strcmp(s->slot_kind, "counted_unicode_string") == 0) {
            for (size_t k = 0; k < counted.count && !controls; k++)
                if (counted.items[k].marker == s->identity_start)
                    controls = acdg_controls_json(p, counted.items[k].text_offset,
                                                  counted.items[k].text_end - counted.items[k].text_offset);
        }
        if (!controls) controls = acdg_controls_json(p, s->source_off, s->source_len);
        rugp_json_obj_set(item, "control_codes", controls);
        rugp_json_obj_set(item, "identity_start", rugp_json_new_int((int64_t)s->identity_start));
        rugp_json_obj_set(item, "identity_end", rugp_json_new_int((int64_t)s->identity_end));
        rugp_json_arr_push(slots, item);
    }
    rugp_json_obj_set(evidence, "slots", slots);
    rugp_json *warnings = rugp_json_new_array();
    for (size_t i = 0; i < report.warning_count; i++) rugp_json_arr_push(warnings, rugp_json_new_str(report.warnings[i]));
    rugp_json_obj_set(evidence, "warnings", warnings);
    /* ambiguous_ascii_pairs (find_ambiguous_ascii_display_pairs) */
    rugp_json *pairs = rugp_json_new_array();
    {
        char *display = (char *)rugp_xcalloc(strings.count ? strings.count : 1, 1);
        for (size_t i = 0; i < strings.count; i++) {
            size_t n = strings.items[i].end - strings.items[i].start;
            display[i] = (char)(rugp_ct_ends_display(p, strings.items[i].start, n) &&
                                rugp_ct_ascii_like(p, strings.items[i].start, n));
        }
        for (size_t i = 0; i < strings.count; i++) {
            if (!display[i]) continue;
            const rugp_ct_candidate *following =
                rugp_ct_by_start(strings.items, strings.count, strings.items[i].end + 2);
            if (!following || !display[following - strings.items]) continue;
            rugp_json *pair = rugp_json_new_array();
            rugp_json_arr_push(pair, rugp_json_new_int((int64_t)strings.items[i].start));
            rugp_json_arr_push(pair, rugp_json_new_int((int64_t)following->start));
            rugp_json_arr_push(pairs, pair);
        }
        free(display);
    }
    rugp_json_obj_set(evidence, "ambiguous_ascii_pairs", pairs);
    rugp_json_obj_set(evidence, "vm_pool_base",
                      report.has_vm_pool_base ? rugp_json_new_int((int64_t)report.vm_pool_base) : rugp_json_new_null());
    rugp_json_obj_set(evidence, "vm_pool_end", have_pool ? rugp_json_new_int((int64_t)pool.end) : rugp_json_new_null());
    rugp_json_obj_set(evidence, "vm_commands", rugp_json_new_int((int64_t)commands.count));
    size_t control_commands = 0;
    for (size_t i = 0; i < commands.count; i++)
        if (commands.items[i].source_index == 0 && commands.items[i].translation_index == 0) control_commands++;
    rugp_json_obj_set(evidence, "vm_control_commands", rugp_json_new_int((int64_t)control_commands));
    /* refs */
    rugp_json *refs = rugp_json_new_array();
    if (have_pool) {
        size_t text_order = 0;
        for (size_t i = 0; i < commands.count; i++) {
            const rugp_cvm_command *c = &commands.items[i];
            if (c->source_index == 0 && c->translation_index == 0) continue;
            const rugp_cvm_slot *source = &pool.slots[text_order][0], *translation = &pool.slots[text_order][1];
            text_order++;
            size_t source_offset = source->offset + source->prefix_size;
            int extracted = 0;
            for (size_t k = 0; k < report.count && !extracted; k++)
                if (report.slots[k].payload_offset == source_offset) extracted = 1;
            rugp_json *ref = rugp_json_new_object();
            rugp_json_obj_set(ref, "command_order", rugp_json_new_int((int64_t)(i + 1)));
            rugp_json_obj_set(ref, "text_command_order", rugp_json_new_int((int64_t)text_order));
            rugp_json_obj_set(ref, "command", acdg_command_json(p, c));
            rugp_json_obj_set(ref, "source", acdg_direct_slot_json(p, source));
            rugp_json_obj_set(ref, "translation", acdg_direct_slot_json(p, translation));
            rugp_json_obj_set(ref, "extracted", rugp_json_new_bool(extracted));
            rugp_json_arr_push(refs, ref);
        }
    }
    rugp_json_obj_set(evidence, "refs", refs);
    /* declarations */
    rugp_json *decls = rugp_json_new_array();
    {
        rugp_sb name;
        rugp_sb_init(&name);
        for (size_t pos = 0; pos + 2 <= len;) {
            if (!(p[pos] == 0xFF && p[pos + 1] == 0xFF)) {
                pos++;
                continue;
            }
            size_t at = pos;
            pos += 2; /* re.finditer: non-overlapping */
            if (at + 5 > len) continue;
            size_t size = p[at + 4];
            if (size < 1 || size > 64 || at + 5 + size > len) continue;
            name.len = 0;
            rio_decode_class_name(p + at + 5, size, &name);
            if (!acdg_class_name_ok(&name)) continue;
            rugp_json *row = rugp_json_new_object();
            rugp_json_obj_set(row, "offset", rugp_json_new_int((int64_t)at));
            rugp_json_obj_set(row, "end", rugp_json_new_int((int64_t)(at + 5 + size)));
            rugp_json_obj_set(row, "schema", rugp_json_new_int(rugp_ct_u16(p, at + 2)));
            rugp_json_obj_set(row, "name", rugp_json_new_strn(name.data, name.len));
            rugp_json_arr_push(decls, row);
        }
        rugp_sb_free(&name);
    }
    rugp_json_obj_set(evidence, "declarations", decls);
    /* cached_command_candidates */
    rugp_json *cached = rugp_json_new_array();
    {
        uint32_t *tokens = (uint32_t *)rugp_xmalloc((commands.count ? commands.count : 1) * sizeof(uint32_t));
        size_t ntokens = 0;
        for (size_t i = 0; i < commands.count; i++)
            if (commands.items[i].has_class_reference) tokens[ntokens++] = commands.items[i].class_reference;
        qsort(tokens, ntokens, sizeof(uint32_t), acdg_u32_cmp);
        for (size_t t = 0; t < ntokens; t++) {
            if (t && tokens[t] == tokens[t - 1]) continue;
            uint8_t lo = (uint8_t)(tokens[t] & 0xFF), hi = (uint8_t)(tokens[t] >> 8);
            for (size_t pos = 0; pos + 2 <= len;) {
                if (!(p[pos] == lo && p[pos + 1] == hi)) {
                    pos++;
                    continue;
                }
                size_t at = pos;
                pos += 2;
                int selected = 0;
                for (size_t i = 0; i < commands.count && !selected; i++)
                    if (commands.items[i].object_offset == (int64_t)at) selected = 1;
                if (selected || at + 16 > len) continue;
                uint32_t offset = acdg_u32(p, at + 2), flags = acdg_u32(p, at + 6);
                uint32_t group = rugp_ct_u16(p, at + 10), index = rugp_ct_u16(p, at + 12);
                uint32_t first = p[at + 14], second = p[at + 15];
                if (offset % 4 == 0 && offset <= 0x40000000u && first >= 1 && first <= 16 && second <= 16) {
                    rugp_json *row = rugp_json_new_object();
                    rugp_json_obj_set(row, "object_offset", rugp_json_new_int((int64_t)at));
                    rugp_json_obj_set(row, "command_offset", rugp_json_new_int(offset));
                    rugp_json_obj_set(row, "flags", rugp_json_new_int(flags));
                    rugp_json_obj_set(row, "group", rugp_json_new_int(group));
                    rugp_json_obj_set(row, "index", rugp_json_new_int(index));
                    rugp_json_obj_set(row, "first_count", rugp_json_new_int(first));
                    rugp_json_obj_set(row, "second_count", rugp_json_new_int(second));
                    rugp_json_arr_push(cached, row);
                }
            }
        }
        free(tokens);
    }
    rugp_json_obj_set(evidence, "cached_command_candidates", cached);
    rugp_json_obj_set(evidence, "counted_records", rugp_json_new_int((int64_t)counted.count));
    /* counted_markers / malformed_counted_markers: re.finditer is non-overlapping */
    size_t markers = 0;
    rugp_json *malformed = rugp_json_new_array();
    for (size_t pos = 0; pos + 3 <= len;) {
        if (memcmp(p + pos, rugp_crsa_unicode_marker, 3) != 0) {
            pos++;
            continue;
        }
        markers++;
        rugp_unicode_string_record record;
        rugp_err parse_err = RUGP_ERR_INIT;
        if (rugp_crsa_parse_unicode_string_at(p, len, pos, &record, &parse_err) < 0) {
            rugp_json *row = rugp_json_new_object();
            rugp_json_obj_set(row, "offset", rugp_json_new_int((int64_t)pos));
            rugp_json_obj_set(row, "error", rugp_json_new_strn(parse_err.msg ? parse_err.msg : "", parse_err.len));
            rugp_json_arr_push(malformed, row);
            rugp_err_clear(&parse_err);
        }
        pos += 3;
    }
    rugp_json_obj_set(evidence, "counted_markers", rugp_json_new_int((int64_t)markers));
    rugp_json_obj_set(evidence, "malformed_counted_markers", malformed);
    rugp_json *unowned_counted = rugp_json_new_array();
    for (size_t k = 0; k < counted.count; k++)
        if (!acdg_owned(&owner, counted.items[k].marker, counted.items[k].end_offset))
            rugp_json_arr_push(unowned_counted, acdg_inline_json(p, &counted.items[k]));
    rugp_json_obj_set(evidence, "unowned_counted", unowned_counted);
    rugp_json *pool_strings = rugp_json_new_array();
    if (have_pool) {
        for (size_t i = 0; i < strings.count; i++) {
            size_t start = strings.items[i].start, end = strings.items[i].end;
            if ((start & 1) != (report.vm_pool_base & 1) || start < report.vm_pool_base || (uint64_t)end > pool.end ||
                acdg_owned(&owner, start, end))
                continue;
            rugp_json *row = rugp_json_new_object();
            rugp_json_obj_set(row, "start", rugp_json_new_int((int64_t)start));
            rugp_json_obj_set(row, "end", rugp_json_new_int((int64_t)end));
            rugp_json_obj_set(row, "text", acdg_utf16_json(p, start, end - start));
            rugp_json_arr_push(pool_strings, row);
        }
    }
    rugp_json_obj_set(evidence, "unowned_pool_strings", pool_strings);
    rugp_json_obj_set(evidence, "nul_candidates", rugp_json_new_int((int64_t)strings.count));
    rugp_json *marked = rugp_json_new_array();
    for (size_t i = 0; i < strings.count; i++) {
        size_t start = strings.items[i].start, end = strings.items[i].end;
        if (acdg_owned(&owner, start, end) || !rugp_ct_printable_nonspace(p, start, end - start) ||
            !acdg_marked(p, start, end))
            continue;
        rugp_json *row = rugp_json_new_object();
        rugp_json_obj_set(row, "start", rugp_json_new_int((int64_t)start));
        rugp_json_obj_set(row, "end", rugp_json_new_int((int64_t)end));
        rugp_json_obj_set(row, "parity", rugp_json_new_int((int64_t)(start & 1)));
        rugp_json_obj_set(row, "text", acdg_utf16_json(p, start, end - start));
        rugp_json_arr_push(marked, row);
    }
    rugp_json_obj_set(evidence, "unowned_marked_strings", marked);

    free(strings.items);
    free(counted.items);
    free(owner.starts);
    free(owner.max_ends);
    if (have_pool) rugp_cvm_direct_pool_free(&pool);
    rugp_cvm_commands_free(&commands);
    rugp_text_report_free(&report);
    *out = evidence;
    return 0;
}

/* ---------- audit ---------- */

typedef struct acdg_state {
    const char *root;
    const char *output;
    rugp_json *census; /* {"root": ..., "volumes": [...]} */
} acdg_state;

static void acdg_print(const char *text, size_t len) {
    rugp_io_write(RUGP_STDOUT, text, len);
    rugp_io_flush();
}

static int acdg_write_json_text(const char *path, const rugp_json *value, int ensure_ascii, int indent,
                                rugp_err *err) {
    rugp_sb text;
    rugp_sb_init(&text);
    rugp_json_dump_opts opts = {ensure_ascii, 0, indent};
    rugp_json_dump(&text, value, &opts);
    int result = rugp_write_text_py(path, text.data ? text.data : "", text.len, err);
    rugp_sb_free(&text);
    return result;
}

/* One decoded block: .plain, .json and its census entry. */
static int acdg_block(acdg_state *state, const char *volume_path, const char *volume_name, uint64_t offset,
                      rugp_json *item, rugp_err *err) {
    rugp_crsa_record record;
    if (rugp_crsa_read_record(volume_path, (int64_t)offset, &record, err) < 0) {
        if (!rugp_err_is_value_error(err->kind)) return -1;
        rugp_json *failure = rugp_json_new_object();
        rugp_json_obj_set(failure, "offset", rugp_json_new_int((int64_t)offset));
        rugp_json_obj_set(failure, "error", rugp_json_new_strn(err->msg ? err->msg : "", err->len));
        rugp_json_arr_push(rugp_json_get(item, "failures"), failure);
        rugp_err_clear(err);
        return 0;
    }
    char *name = rugp_strprintf("%s.%010llu", volume_name, (unsigned long long)offset);
    char *plain_name = rugp_strprintf("%s.plain", name);
    char *plain_path = rugp_path_join2(state->output, plain_name);
    int result = rugp_write_bytes_py(plain_path, record.plaintext.data ? record.plaintext.data : "",
                                     record.plaintext.len, err);
    free(plain_name);
    free(plain_path);
    if (result < 0) goto done;
    rugp_json *entry = rugp_json_new_object();
    char hex[65];
    rugp_json_obj_set(entry, "offset", rugp_json_new_int((int64_t)offset));
    rugp_json_obj_set(entry, "extent", rugp_json_new_int((int64_t)record.record.len));
    rugp_sha256_hex_upper(record.record.data, record.record.len, hex);
    rugp_json_obj_set(entry, "record_sha256", rugp_json_new_str(hex));
    rugp_sha256_hex_upper(record.plaintext.data ? record.plaintext.data : "", record.plaintext.len, hex);
    rugp_json_obj_set(entry, "payload_sha256", rugp_json_new_str(hex));
    rugp_json_obj_set(entry, "header_hex", acdg_hex_json(record.header, sizeof record.header));
    rugp_json_obj_set(entry, "plaintext_bytes", rugp_json_new_int((int64_t)record.plaintext.len));
    rugp_json *evidence = NULL;
    const uint8_t *payload = (const uint8_t *)(record.plaintext.data ? record.plaintext.data : "");
    if (acdg_inspect(payload, record.plaintext.len, &evidence, err) < 0) {
        if (!rugp_err_is_value_error(err->kind)) {
            rugp_json_free(entry);
            result = -1;
            goto done;
        }
        rugp_json_obj_set(entry, "parse_failure", rugp_json_new_strn(err->msg ? err->msg : "", err->len));
        rugp_err_clear(err);
    } else {
        char *json_name = rugp_strprintf("%s.json", name);
        char *json_path = rugp_path_join2(state->output, json_name);
        free(json_name);
        result = acdg_write_json_text(json_path, evidence, 0, -1, err);
        free(json_path);
        if (result < 0) {
            rugp_json_free(evidence);
            rugp_json_free(entry);
            goto done;
        }
        const rugp_json *refs = rugp_json_get(evidence, "refs");
        size_t omitted = 0;
        for (size_t k = 0; k < refs->u.array.len; k++)
            if (!rugp_json_truthy(rugp_json_get(refs->u.array.items[k], "extracted"))) omitted++;
        rugp_json_obj_set(entry, "slots", rugp_json_new_int((int64_t)rugp_json_get(evidence, "slots")->u.array.len));
        rugp_json_obj_set(entry, "vm_commands", rugp_pj_copy(rugp_json_get(evidence, "vm_commands")));
        rugp_json_obj_set(entry, "refs", rugp_json_new_int((int64_t)refs->u.array.len));
        rugp_json_obj_set(entry, "omitted_refs", rugp_json_new_int((int64_t)omitted));
        rugp_json_obj_set(entry, "warnings", rugp_pj_copy(rugp_json_get(evidence, "warnings")));
        rugp_json_obj_set(entry, "unowned_marked_strings",
                          rugp_json_new_int((int64_t)rugp_json_get(evidence, "unowned_marked_strings")->u.array.len));
        rugp_json_obj_set(entry, "unowned_counted",
                          rugp_json_new_int((int64_t)rugp_json_get(evidence, "unowned_counted")->u.array.len));
        rugp_json_obj_set(entry, "cached_candidates",
                          rugp_json_new_int((int64_t)rugp_json_get(evidence, "cached_command_candidates")->u.array.len));
        rugp_json_free(evidence);
    }
    rugp_json *blocks = rugp_json_get(item, "blocks");
    rugp_json_arr_push(blocks, entry);
    if (blocks->u.array.len % 20 == 0) {
        rugp_sb line;
        rugp_sb_init(&line);
        rugp_sb_printf(&line, "%s: %llu blocks\n", volume_name, (unsigned long long)blocks->u.array.len);
        acdg_print(line.data, line.len);
        rugp_sb_free(&line);
    }
    result = 0;
done:
    free(name);
    rugp_crsa_record_free(&record);
    return result;
}

static int acdg_volume(acdg_state *state, const char *volume_path, rugp_err *err) {
    const char *volume_name = rugp_path_name(volume_path);
    /* before = (volume.stat().st_size, volume.stat().st_mtime_ns): two stat calls */
    rugp_stat_info before, second;
    if (rugp_stat_py(volume_path, &before, err) < 0 || rugp_stat_py(volume_path, &second, err) < 0) return -1;
    before.mtime_ns = second.mtime_ns;
    rugp_json *item = rugp_json_new_object();
    rugp_json_obj_set(item, "name", rugp_json_new_str(volume_name));
    rugp_json_obj_set(item, "bytes", rugp_json_new_int((int64_t)before.size));
    rugp_json_obj_set(item, "mtime_ns", rugp_json_new_int(before.mtime_ns));
    rugp_json_obj_set(item, "signatures", rugp_json_new_int(0));
    rugp_json_obj_set(item, "failures", rugp_json_new_array());
    rugp_json_obj_set(item, "blocks", rugp_json_new_array());
    FILE *file = rugp_fopen(volume_path, "rb");
    if (!file) {
        rugp_json_free(item);
        return rugp_oserror_errno(err, errno, volume_path);
    }
    rugp_stat_info opened;
    if (rugp_fstat_info(file, &opened) == 0 && opened.size == 0) {
        fclose(file);
        rugp_json_free(item);
        return rugp_fail(err, RUGP_E_VALUE, "%s", "cannot mmap an empty file");
    }
    rugp_sha256_ctx sha;
    rugp_sha256_init(&sha);
    uint8_t *buffer = (uint8_t *)rugp_xmalloc(ACDG_CHUNK + 8);
    size_t carry = 0; /* bytes kept from the previous chunk (fewer than the 6-byte prefix) */
    uint64_t base = 0;  /* file offset of buffer[0] */
    uint64_t signatures = 0;
    int result = 0;
    for (;;) {
        size_t got = fread(buffer + carry, 1, ACDG_CHUNK, file);
        if (got == 0) break;
        rugp_sha256_update(&sha, buffer + carry, got);
        size_t total = carry + got;
        for (size_t i = 0; i + 6 <= total; i++) {
            if (buffer[i] != 0x00 || memcmp(buffer + i, rugp_crsa_prefix, 6) != 0) continue;
            signatures++;
            if (acdg_block(state, volume_path, volume_name, base + i, item, err) < 0) {
                result = -1;
                break;
            }
        }
        if (result < 0) break;
        size_t keep = total < 5 ? total : 5;
        memmove(buffer, buffer + total - keep, keep);
        base += total - keep;
        carry = keep;
    }
    fclose(file);
    free(buffer);
    if (result < 0) {
        rugp_json_free(item);
        return -1;
    }
    uint8_t digest[32];
    rugp_sha256_final(&sha, digest);
    char hex[65];
    static const char digits[] = "0123456789ABCDEF";
    for (int k = 0; k < 32; k++) {
        hex[2 * k] = digits[digest[k] >> 4];
        hex[2 * k + 1] = digits[digest[k] & 15];
    }
    hex[64] = '\0';
    rugp_json_obj_set(item, "signatures", rugp_json_new_int((int64_t)signatures));
    rugp_json_obj_set(item, "sha256", rugp_json_new_str(hex));
    rugp_stat_info after;
    if (rugp_stat_py(volume_path, &after, err) < 0 || rugp_stat_py(volume_path, &second, err) < 0) {
        rugp_json_free(item);
        return -1;
    }
    after.mtime_ns = second.mtime_ns;
    if (after.size != before.size || after.mtime_ns != before.mtime_ns) {
        rugp_json_free(item);
        return rugp_fail(err, RUGP_E_RUNTIME, "input changed during scan: %s", volume_path);
    }
    size_t valid = rugp_json_get(item, "blocks")->u.array.len;
    rugp_json_arr_push(rugp_json_get(state->census, "volumes"), item);
    char *census_path = rugp_path_join2(state->output, "census.json");
    result = acdg_write_json_text(census_path, state->census, 1, 2, err);
    free(census_path);
    if (result < 0) return -1;
    rugp_sb line;
    rugp_sb_init(&line);
    rugp_sb_printf(&line, "%s: %llu valid / %llu signatures\n", volume_name, (unsigned long long)valid,
                   (unsigned long long)signatures);
    acdg_print(line.data, line.len);
    rugp_sb_free(&line);
    return 0;
}

/* audit(root, output) */
static int acdg_audit(const char *root, const char *output, rugp_err *err) {
    if (rugp_mkdir_new_py(output, err) < 0) return -1;
    acdg_names icis = {NULL, 0}, volumes = {NULL, 0};
    rugp_json *inventory = NULL;
    acdg_state state = {root, output, NULL};
    char *ici = NULL;
    int result = -1;
    if (acdg_glob(root, "*.rio.ici", &icis, err) < 0) goto done;
    if (icis.count == 0) {
        rugp_fail(err, RUGP_E_VALUE, "%s", "not enough values to unpack (expected 1, got 0)");
        goto done;
    }
    if (icis.count > 1) {
        rugp_fail(err, RUGP_E_VALUE, "%s", "too many values to unpack (expected 1)");
        goto done;
    }
    ici = rugp_path_join2(root, icis.items[0]);
    /* main = root / ici.name[:-4] (four code points) */
    {
        const char *ici_name = icis.items[0];
        size_t end = strlen(ici_name);
        for (int k = 0; k < 4 && end > 0; k++) {
            end--;
            while (end > 0 && ((unsigned char)ici_name[end] & 0xC0) == 0x80) end--;
        }
        char *main_name = (char *)rugp_xmemdup(ici_name, end + 1);
        main_name[end] = '\0';
        acdg_names_push(&volumes, main_name);
    }
    {
        char *pattern = rugp_strprintf("%s.00[2-9]", volumes.items[0]);
        result = acdg_glob(root, pattern, &volumes, err);
        free(pattern);
        if (result < 0) goto done;
        result = -1;
    }
    qsort(volumes.items, volumes.count, sizeof(char *), acdg_name_cmp);
    for (size_t i = 0; i < volumes.count; i++) {
        char *path = rugp_path_join2(root, volumes.items[i]);
        free(volumes.items[i]);
        volumes.items[i] = path;
    }
    if (rio_build_inventory(ici, volumes.items[0], volumes.items + 1, volumes.count - 1, ACDG_CALLER_FRAMES,
                            &inventory, err) < 0)
        goto done;
    {
        char *inventory_path = rugp_path_join2(output, "inventory.json");
        int status = acdg_write_json_text(inventory_path, inventory, 0, 2, err);
        free(inventory_path);
        if (status < 0) goto done;
    }
    state.census = rugp_json_new_object();
    rugp_json_obj_set(state.census, "root", rugp_json_new_str(root));
    rugp_json_obj_set(state.census, "volumes", rugp_json_new_array());
    for (size_t i = 0; i < volumes.count; i++)
        if (acdg_volume(&state, volumes.items[i], err) < 0) goto done;
    result = 0;
done:
    free(ici);
    if (inventory) rugp_json_free(inventory);
    if (state.census) rugp_json_free(state.census);
    acdg_names_free(&icis);
    acdg_names_free(&volumes);
    return result;
}

int rugp_cmd_audit_crsa_display_gaps(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_STORE, "--root", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--output", NULL, 1, NULL, NULL, NULL},
    };
    rugp_argparser parser = {RUGP_ACDG_PROG,
                             "Read-only all-volume CRsa census and display-gap evidence (no auto-translation).",
                             specs, sizeof specs / sizeof specs[0], NULL};
    int status = 0;
    if (rugp_args_parse(&parser, argc - 1, argv + 1, &status)) {
        rugp_args_free(&parser);
        return status;
    }
    rugp_err err = RUGP_ERR_INIT;
    char *root_display = rugp_path_display(parser.values[0].value);
    char *output_display = rugp_path_display(parser.values[1].value);
    char *root = NULL, *output = NULL;
    int exit_code = 0;
    if (rugp_resolve_py(root_display, 0, &root, &err) < 0 || rugp_resolve_py(output_display, 0, &output, &err) < 0 ||
        acdg_audit(root, output, &err) < 0)
        exit_code = rugp_uncaught(RUGP_ACDG_PROG, &err);
    free(root_display);
    free(output_display);
    free(root);
    free(output);
    rugp_err_clear(&err);
    rugp_args_free(&parser);
    return exit_code;
}
