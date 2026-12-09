#include "crsa_text.h"
#include "crsa.h"
#include "cvm_msg3_pool.h"
#include "../../include/rugp/utf.h"

/* ---------- UTF-16LE span helpers ---------- */

static uint32_t rugp_ct_u16(const uint8_t *p, size_t i) {
    return (uint32_t)p[i] | ((uint32_t)p[i + 1] << 8);
}

/* Next code point of a valid UTF-16LE span; returns the following position. */
static size_t rugp_ct_next(const uint8_t *p, size_t pos, size_t end, uint32_t *cp) {
    uint32_t u = rugp_ct_u16(p, pos);
    if (u >= 0xD800 && u <= 0xDBFF && pos + 4 <= end) {
        uint32_t v = rugp_ct_u16(p, pos + 2);
        if (v >= 0xDC00 && v <= 0xDFFF) {
            *cp = 0x10000 + ((u - 0xD800) << 10) + (v - 0xDC00);
            return pos + 4;
        }
    }
    *cp = u;
    return pos + 2;
}

static size_t rugp_ct_cp_len(const uint8_t *p, size_t off, size_t len) {
    size_t count = 0;
    uint32_t cp;
    for (size_t i = off; i < off + len; i = rugp_ct_next(p, i, off + len, &cp)) count++;
    return count;
}

static int rugp_ct_in(uint32_t cp, const uint32_t (*ranges)[2], size_t count) {
    for (size_t i = 0; i < count; i++)
        if (cp >= ranges[i][0] && cp <= ranges[i][1]) return 1;
    return 0;
}

#define RUGP_CT_COUNT(a) (sizeof(a) / sizeof((a)[0]))

static int rugp_ct_allowed_control(uint32_t cu) {
    return cu == 1 || cu == 2 || cu == 3 || cu == 5 || cu == 9 || cu == 10 || cu == 12 || cu == 13;
}

static int rugp_ct_terminator(uint32_t cu) {
    return cu == 1 || cu == 2;
}

/* ord(text[-1]) in DISPLAY_TERMINATORS for a non-empty span. */
static int rugp_ct_ends_display(const uint8_t *p, size_t off, size_t len) {
    return len >= 2 && rugp_ct_terminator(rugp_ct_u16(p, off + len - 2));
}

static int rugp_ct_is_text_code_unit(uint32_t cu) {
    if (rugp_ct_allowed_control(cu)) return 1;
    if (cu < 0x20 || (cu >= 0xD800 && cu <= 0xDFFF)) return 0;
    return cu != 0xFFFE && cu != 0xFFFF;
}

static int rugp_ct_japanese(uint32_t cp) {
    return (cp >= 0x3040 && cp <= 0x30FF) || (cp >= 0x3400 && cp <= 0x9FFF);
}

/* _is_translation_like */
static int rugp_ct_translation_like(const uint8_t *p, size_t off, size_t len) {
    static const uint32_t allowed[][2] = {{0x20, 0x024F},   {0x0370, 0x052F}, {0x2000, 0x218F},
                                          {0x2190, 0x26FF}, {0x3000, 0x303F}, {0xFF00, 0xFF65}};
    size_t visible = 0;
    int alpha = 0;
    uint32_t cp;
    for (size_t i = off; i < off + len;) {
        i = rugp_ct_next(p, i, off + len, &cp);
        if (cp < 0x20) continue;
        visible++;
        if (rugp_ct_japanese(cp) || !rugp_ct_in(cp, allowed, RUGP_CT_COUNT(allowed))) return 0;
        if (rugp_uc_isalpha(cp) && !(cp >= 0x0370 && cp <= 0x03FF)) alpha = 1;
    }
    return visible > 0 && alpha;
}

/* is_source_text_candidate */
static int rugp_ct_source_candidate(const uint8_t *p, size_t off, size_t len) {
    static const uint32_t allowed[][2] = {{0x20, 0x024F},   {0x0370, 0x052F}, {0x2000, 0x26FF}, {0x3000, 0x30FF},
                                          {0x31F0, 0x33FF}, {0x3400, 0x9FFF}, {0xFF00, 0xFFEF}};
    size_t visible = 0, lexical = 0, non_ascii = 0;
    int terminator_inside = 0, disallowed = 0;
    uint32_t cp;
    for (size_t i = off; i < off + len;) {
        i = rugp_ct_next(p, i, off + len, &cp);
        if (i < off + len && rugp_ct_terminator(cp)) terminator_inside = 1;
        if (cp < 0x20) continue;
        visible++;
        if (!rugp_ct_in(cp, allowed, RUGP_CT_COUNT(allowed))) disallowed = 1;
        if (rugp_ct_japanese(cp)) lexical++;
        if (cp > 0x7E) non_ascii++;
    }
    if (!visible || terminator_inside || disallowed) return 0;
    if (lexical >= 2) return 1;
    return visible >= 2 && non_ascii == visible;
}

static int rugp_ct_has_visible(const uint8_t *p, size_t off, size_t len) {
    uint32_t cp;
    for (size_t i = off; i < off + len;) {
        i = rugp_ct_next(p, i, off + len, &cp);
        if (cp >= 0x20) return 1;
    }
    return 0;
}

/* any(c.isprintable() and not c.isspace() for c in text) */
static int rugp_ct_printable_nonspace(const uint8_t *p, size_t off, size_t len) {
    uint32_t cp;
    for (size_t i = off; i < off + len;) {
        i = rugp_ct_next(p, i, off + len, &cp);
        if (rugp_uc_isprintable(cp) && !rugp_uc_isspace(cp)) return 1;
    }
    return 0;
}

static uint32_t rugp_ct_controls(const uint8_t *p, size_t off, size_t len) {
    uint32_t mask = 0;
    for (size_t i = off; i + 1 < off + len; i += 2) {
        uint32_t cu = rugp_ct_u16(p, i);
        if (cu < 0x20) mask |= 1u << cu;
    }
    return mask;
}

static int rugp_ct_span_equal(const uint8_t *p, size_t a_off, size_t a_len, size_t b_off, size_t b_len) {
    return a_len == b_len && memcmp(p + a_off, p + b_off, a_len) == 0;
}

/* ---------- results ---------- */

typedef struct rugp_ct_map {
    rugp_text_slot *items;
    size_t count, cap;
} rugp_ct_map;

typedef struct rugp_ct_warnings {
    char **items;
    size_t count;
} rugp_ct_warnings;

static void rugp_ct_warn(rugp_ct_warnings *w, char *message) {
    w->items = (char **)rugp_xrealloc(w->items, (w->count + 1) * sizeof(char *));
    w->items[w->count++] = message;
}

static int rugp_ct_priority(const char *evidence) {
    if (strcmp(evidence, "adjacent_source_translation") == 0) return 10;
    if (strcmp(evidence, "source_with_empty_translation") == 0) return 10;
    if (strcmp(evidence, "recovered_between_source_anchors") == 0) return 20;
    if (strcmp(evidence, "seeded_adjacent_pair") == 0) return 25;
    if (strcmp(evidence, "inline_length_record") == 0) return 30;
    if (strcmp(evidence, "cvmmsg3_exact_reference") == 0) return 40;
    return 0;
}

static long rugp_ct_map_find(const rugp_ct_map *map, size_t offset) {
    for (size_t i = 0; i < map->count; i++)
        if (map->items[i].payload_offset == offset) return (long)i;
    return -1;
}

/* extract_text_slots.add */
static void rugp_ct_add(const uint8_t *p, rugp_ct_map *map, rugp_ct_warnings *warnings, const rugp_text_slot *slot) {
    long found = rugp_ct_map_find(map, slot->payload_offset);
    if (found < 0) {
        if (map->count == map->cap) {
            map->cap = map->cap ? map->cap * 2 : 64;
            map->items = (rugp_text_slot *)rugp_xrealloc(map->items, map->cap * sizeof(rugp_text_slot));
        }
        map->items[map->count++] = *slot;
        return;
    }
    rugp_text_slot *previous = &map->items[found];
    int old_priority = rugp_ct_priority(previous->evidence), new_priority = rugp_ct_priority(slot->evidence);
    if (!rugp_ct_span_equal(p, previous->source_off, previous->source_len, slot->source_off, slot->source_len)) {
        rugp_ct_warn(warnings, rugp_strprintf("conflicting_source_at_0x%llX:%s:%s",
                                              (unsigned long long)slot->payload_offset, previous->evidence,
                                              slot->evidence));
        if (new_priority > old_priority) *previous = *slot;
        return;
    }
    if (new_priority > old_priority) *previous = *slot;
}

/* ---------- scan_utf16_strings ---------- */

typedef struct rugp_ct_candidate {
    size_t start;
    size_t end; /* terminator_end = end + 2, parity = start & 1 */
} rugp_ct_candidate;

typedef struct rugp_ct_candidates {
    rugp_ct_candidate *items;
    size_t count;
} rugp_ct_candidates;

static int rugp_ct_candidate_cmp(const void *a, const void *b) {
    const rugp_ct_candidate *x = (const rugp_ct_candidate *)a, *y = (const rugp_ct_candidate *)b;
    if (x->start != y->start) return x->start < y->start ? -1 : 1;
    if (x->end != y->end) return x->end < y->end ? -1 : 1;
    return 0;
}

static void rugp_ct_scan_strings(const uint8_t *p, size_t len, rugp_ct_candidates *out) {
    size_t cap = 64;
    out->items = (rugp_ct_candidate *)rugp_xmalloc(cap * sizeof(rugp_ct_candidate));
    out->count = 0;
    for (size_t parity = 0; parity < 2; parity++) {
        int open = 0;
        size_t start = 0;
        for (size_t pos = parity; pos + 1 < len; pos += 2) {
            uint32_t cu = rugp_ct_u16(p, pos);
            if (cu == 0) {
                if (open && pos > start) {
                    if (out->count == cap) {
                        cap *= 2;
                        out->items = (rugp_ct_candidate *)rugp_xrealloc(out->items, cap * sizeof(rugp_ct_candidate));
                    }
                    out->items[out->count].start = start;
                    out->items[out->count].end = pos;
                    out->count++;
                }
                open = 0;
            } else if (rugp_ct_is_text_code_unit(cu)) {
                if (!open) {
                    open = 1;
                    start = pos;
                }
            } else {
                open = 0;
            }
        }
    }
    qsort(out->items, out->count, sizeof(rugp_ct_candidate), rugp_ct_candidate_cmp);
}

static const rugp_ct_candidate *rugp_ct_by_start(const rugp_ct_candidate *items, size_t count, size_t start) {
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (items[mid].start < start) lo = mid + 1;
        else hi = mid;
    }
    return lo < count && items[lo].start == start ? &items[lo] : NULL;
}

/* ---------- find_structural_source_pairs(allow_empty_translation=True) ---------- */

static void rugp_ct_structural(const uint8_t *p, size_t len, const rugp_ct_candidates *candidates, rugp_ct_map *map,
                               rugp_ct_warnings *warnings) {
    for (size_t k = 0; k < candidates->count; k++) {
        const rugp_ct_candidate *source = &candidates->items[k];
        size_t source_len = source->end - source->start;
        if (!rugp_ct_ends_display(p, source->start, source_len) ||
            !rugp_ct_source_candidate(p, source->start, source_len))
            continue;
        size_t cursor = source->end + 2;
        int accepted = 0;
        rugp_text_slot slot;
        memset(&slot, 0, sizeof slot);
        for (int step = 0; step < 5; step++) {
            if (cursor + 2 <= len && p[cursor] == 0 && p[cursor + 1] == 0) {
                size_t lexical = 0;
                uint32_t cp;
                for (size_t i = source->start; i < source->end;) {
                    i = rugp_ct_next(p, i, source->end, &cp);
                    if (cp >= 0x20 && ((cp >= 0x3040 && cp <= 0x30FF) || (cp >= 0x4E00 && cp <= 0x9FFF))) lexical++;
                }
                if (lexical >= 2) {
                    accepted = 1;
                    slot.translation_offset = cursor;
                    slot.translation_off = cursor;
                    slot.translation_len = 0;
                    slot.identity_end = cursor + 2;
                    slot.evidence = "source_with_empty_translation";
                }
                break;
            }
            const rugp_ct_candidate *item = rugp_ct_by_start(candidates->items, candidates->count, cursor);
            if (!item) break;
            size_t item_len = item->end - item->start;
            if (rugp_ct_ends_display(p, item->start, item_len)) {
                if (rugp_ct_translation_like(p, item->start, item_len)) {
                    accepted = 1;
                    slot.translation_offset = item->start;
                    slot.translation_off = item->start;
                    slot.translation_len = item_len;
                    slot.identity_end = item->end + 2;
                    slot.evidence = "adjacent_source_translation";
                }
                break;
            }
            if (rugp_ct_cp_len(p, item->start, item_len) > 200) break;
            cursor = item->end + 2;
        }
        if (!accepted) continue;
        slot.payload_offset = source->start;
        slot.source_end = source->end;
        slot.has_translation_offset = 1;
        slot.source_off = source->start;
        slot.source_len = source_len;
        slot.slot_kind = "adjacent_utf16_pair";
        slot.control_codes = rugp_ct_controls(p, source->start, source_len);
        slot.identity_start = source->start;
        rugp_ct_add(p, map, warnings, &slot);
    }
}

/* ---------- seeded adjacent pairs ---------- */

typedef struct rugp_ct_pair {
    size_t start;
    size_t source_end;
    size_t translation_start;
    size_t translation_end; /* slot_end = translation_end + 2 */
} rugp_ct_pair;

static int rugp_ct_find_next_nul(const uint8_t *p, size_t len, size_t offset, size_t *out, rugp_err *err) {
    if (offset > len)
        return rugp_fail(err, RUGP_E_VALUE, "invalid UTF-16LE payload offset: %llu", (unsigned long long)offset);
    for (size_t pos = offset; pos + 1 < len; pos += 2) {
        if (p[pos] == 0 && p[pos + 1] == 0) {
            *out = pos;
            return 0;
        }
    }
    return rugp_fail(err, RUGP_E_VALUE, "unterminated UTF-16LE string at %llu", (unsigned long long)offset);
}

static int rugp_ct_parse_pair_at(const uint8_t *p, size_t len, size_t start, rugp_ct_pair *out, rugp_err *err) {
    if (start > len)
        return rugp_fail(err, RUGP_E_VALUE, "invalid UTF-16LE payload offset: %llu", (unsigned long long)start);
    size_t source_end = 0, translation_end = 0;
    if (rugp_ct_find_next_nul(p, len, start, &source_end, err) < 0) return -1;
    if (rugp_ct_find_next_nul(p, len, source_end + 2, &translation_end, err) < 0) return -1;
    if (!rugp_utf16le_valid(p + start, source_end - start))
        return rugp_fail(err, RUGP_E_VALUE, "invalid UTF-16LE string at %llu:%llu", (unsigned long long)start,
                         (unsigned long long)source_end);
    if (!rugp_utf16le_valid(p + source_end + 2, translation_end - source_end - 2))
        return rugp_fail(err, RUGP_E_VALUE, "invalid UTF-16LE string at %llu:%llu",
                         (unsigned long long)(source_end + 2), (unsigned long long)translation_end);
    out->start = start;
    out->source_end = source_end;
    out->translation_start = source_end + 2;
    out->translation_end = translation_end;
    return 0;
}

/* _slot_for_offset */
static int rugp_ct_slot_for_offset(const uint8_t *p, size_t len, const rugp_pyint *offset, rugp_ct_pair *out,
                                   rugp_err *err) {
    if (rugp_pyint_cmp_i64(offset, 0) < 0 || offset->mag || (uint64_t)offset->small > len) {
        rugp_sb text;
        rugp_sb_init(&text);
        rugp_pyint_format(&text, offset, 0);
        int result = rugp_fail(err, RUGP_E_VALUE, "invalid UTF-16LE payload offset: %s", text.data);
        rugp_sb_free(&text);
        return result;
    }
    size_t o = (size_t)offset->small;
    int64_t position = (int64_t)o - 2;
    while (position >= 0 && !(p[position] == 0 && p[position + 1] == 0)) position -= 2;
    size_t start = (size_t)((position >= 0 ? position : -2) + 2);
    if (rugp_ct_parse_pair_at(p, len, start, out, err) < 0) return -1;
    if (!(start <= o && o <= out->source_end))
        return rugp_fail(err, RUGP_E_VALUE, "offset %llu is outside source string %llu:%llu", (unsigned long long)o,
                         (unsigned long long)start, (unsigned long long)out->source_end);
    return 0;
}

static int rugp_ct_valid_neighbor(const uint8_t *p, const rugp_ct_pair *pair) {
    size_t source_len = pair->source_end - pair->start;
    size_t translation_len = pair->translation_end - pair->translation_start;
    if (source_len == 0 || rugp_ct_cp_len(p, pair->start, source_len) > 2000 ||
        rugp_ct_cp_len(p, pair->translation_start, translation_len) > 4000)
        return 0;
    if (!rugp_ct_ends_display(p, pair->start, source_len)) return 0;
    const size_t offs[2] = {pair->start, pair->translation_start};
    const size_t lens[2] = {source_len, translation_len};
    for (int t = 0; t < 2; t++) {
        uint32_t cp;
        for (size_t i = offs[t]; i < offs[t] + lens[t];) {
            i = rugp_ct_next(p, i, offs[t] + lens[t], &cp);
            if (!(cp >= 0x20 || rugp_ct_allowed_control(cp)) || cp == 0xFFFD) return 0;
        }
    }
    return 1;
}

static int rugp_ct_try_neighbor(const uint8_t *p, size_t len, size_t start, rugp_ct_pair *out) {
    rugp_err ignored = RUGP_ERR_INIT;
    int ok = rugp_ct_parse_pair_at(p, len, start, out, &ignored) == 0;
    rugp_err_clear(&ignored);
    return ok && rugp_ct_valid_neighbor(p, out);
}

/* _previous_pair_start; returns 0 and sets *out, or -1 (ValueError). */
static int rugp_ct_previous_pair_start(const uint8_t *p, size_t current, size_t *out) {
    if (current < 4 || !(p[current - 2] == 0 && p[current - 1] == 0)) return -1;
    int64_t position = (int64_t)current - 4;
    while (position >= 0 && !(p[position] == 0 && p[position + 1] == 0)) position -= 2;
    if (position < 0) return -1;
    position -= 2;
    while (position >= 0 && !(p[position] == 0 && p[position + 1] == 0)) position -= 2;
    if (position < 0) return -1;
    *out = (size_t)position + 2;
    return 0;
}

typedef struct rugp_ct_pairs {
    rugp_ct_pair *items;
    size_t count, cap;
} rugp_ct_pairs;

static long rugp_ct_pairs_find(const rugp_ct_pairs *pairs, size_t start) {
    for (size_t i = 0; i < pairs->count; i++)
        if (pairs->items[i].start == start) return (long)i;
    return -1;
}

static void rugp_ct_pairs_setdefault(rugp_ct_pairs *pairs, const rugp_ct_pair *pair) {
    if (rugp_ct_pairs_find(pairs, pair->start) >= 0) return;
    if (pairs->count == pairs->cap) {
        pairs->cap = pairs->cap ? pairs->cap * 2 : 16;
        pairs->items = (rugp_ct_pair *)rugp_xrealloc(pairs->items, pairs->cap * sizeof(rugp_ct_pair));
    }
    pairs->items[pairs->count++] = *pair;
}

static int rugp_ct_pair_cmp(const void *a, const void *b) {
    const rugp_ct_pair *x = (const rugp_ct_pair *)a, *y = (const rugp_ct_pair *)b;
    return x->start < y->start ? -1 : x->start > y->start ? 1 : 0;
}

/* parse_text_slots followed by expand_seeded_text_slots. */
static int rugp_ct_expand_seeded(const uint8_t *p, size_t len, const rugp_pyint *seeds, size_t nseeds,
                                 rugp_ct_pairs *out, rugp_err *err) {
    memset(out, 0, sizeof *out);
    for (size_t i = 0; i < nseeds; i++) {
        rugp_ct_pair pair;
        if (rugp_ct_slot_for_offset(p, len, &seeds[i], &pair, err) < 0) {
            free(out->items);
            return -1;
        }
        rugp_ct_pairs_setdefault(out, &pair);
    }
    qsort(out->items, out->count, sizeof(rugp_ct_pair), rugp_ct_pair_cmp);
    for (size_t i = 0; i + 1 < out->count; i++) {
        if (out->items[i + 1].start < out->items[i].translation_end + 2) {
            int result = rugp_fail(err, RUGP_E_VALUE, "overlapping text slots at %llu and %llu",
                                   (unsigned long long)out->items[i].start, (unsigned long long)out->items[i + 1].start);
            free(out->items);
            out->items = NULL;
            return result;
        }
    }
    size_t nseed_pairs = out->count;
    rugp_ct_pair *seed_pairs = (rugp_ct_pair *)rugp_xmemdup(out->items, (nseed_pairs ? nseed_pairs : 1) * sizeof(rugp_ct_pair));
    for (size_t s = 0; s < nseed_pairs; s++) {
        size_t cursor = seed_pairs[s].translation_end + 2;
        while (cursor < len) {
            rugp_ct_pair pair;
            if (!rugp_ct_try_neighbor(p, len, cursor, &pair)) break;
            rugp_ct_pairs_setdefault(out, &pair);
            cursor = pair.translation_end + 2;
        }
        cursor = seed_pairs[s].start;
        while (cursor > 0) {
            size_t previous_start = 0;
            if (rugp_ct_previous_pair_start(p, cursor, &previous_start) < 0) break;
            rugp_ct_pair pair;
            if (!rugp_ct_try_neighbor(p, len, previous_start, &pair) || pair.translation_end + 2 != cursor) break;
            rugp_ct_pairs_setdefault(out, &pair);
            cursor = pair.start;
        }
    }
    free(seed_pairs);
    qsort(out->items, out->count, sizeof(rugp_ct_pair), rugp_ct_pair_cmp);
    return 0;
}

/* ---------- recover_seeded_source_strings ---------- */

typedef struct rugp_ct_string {
    size_t start;
    size_t end; /* terminator_end = end + 2 */
} rugp_ct_string;

/* _read_terminated_string_at; returns 0 or -1 (ValueError). */
static int rugp_ct_read_terminated(const uint8_t *p, size_t len, size_t start, rugp_ct_string *out) {
    if (start > len) return -1;
    size_t units = 0;
    for (size_t position = start; position + 1 < len; position += 2) {
        uint32_t cu = rugp_ct_u16(p, position);
        if (cu == 0) {
            out->start = start;
            out->end = position;
            return 0;
        }
        if (!rugp_ct_is_text_code_unit(cu)) return -1;
        if (++units > 4000) return -1;
    }
    return -1;
}

typedef struct rugp_ct_strings {
    rugp_ct_string *items;
    size_t count, cap;
} rugp_ct_strings;

static void rugp_ct_strings_set(rugp_ct_strings *strings, const rugp_ct_string *item) {
    for (size_t i = 0; i < strings->count; i++) {
        if (strings->items[i].start == item->start) {
            strings->items[i] = *item;
            return;
        }
    }
    if (strings->count == strings->cap) {
        strings->cap = strings->cap ? strings->cap * 2 : 16;
        strings->items = (rugp_ct_string *)rugp_xrealloc(strings->items, strings->cap * sizeof(rugp_ct_string));
    }
    strings->items[strings->count++] = *item;
}

static int rugp_ct_string_cmp(const void *a, const void *b) {
    const rugp_ct_string *x = (const rugp_ct_string *)a, *y = (const rugp_ct_string *)b;
    return x->start < y->start ? -1 : x->start > y->start ? 1 : 0;
}

static int rugp_ct_is_known(const size_t *known, size_t count, size_t value) {
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (known[mid] < value) lo = mid + 1;
        else hi = mid;
    }
    return lo < count && known[lo] == value;
}

static void rugp_ct_recover(const uint8_t *p, size_t len, const size_t *known, size_t count, rugp_ct_strings *out) {
    memset(out, 0, sizeof *out);
    rugp_ct_strings local;
    memset(&local, 0, sizeof local);
    for (size_t index = 0; index < count; index++) {
        rugp_ct_string seed;
        if (rugp_ct_read_terminated(p, len, known[index], &seed) < 0) continue;
        rugp_ct_strings_set(out, &seed);
        int has_next = index + 1 < count;
        size_t next_known = has_next ? known[index + 1] : 0;
        local.count = 0;
        size_t cursor = seed.end + 2;
        int expect_translation = 1, interval_valid = 0;
        for (int step = 0; step < 10000; step++) {
            if (has_next && cursor == next_known) {
                interval_valid = !expect_translation;
                break;
            }
            if (has_next && cursor > next_known) break;
            rugp_ct_string item;
            if (rugp_ct_read_terminated(p, len, cursor, &item) < 0) {
                interval_valid = !has_next && !expect_translation;
                break;
            }
            if (rugp_ct_is_known(known, count, item.start)) {
                interval_valid = !expect_translation;
                break;
            }
            if (item.end == item.start) {
                if (expect_translation) expect_translation = 0;
                else break;
            } else if (rugp_ct_ends_display(p, item.start, item.end - item.start)) {
                if (expect_translation) {
                    expect_translation = 0;
                } else {
                    rugp_ct_strings_set(&local, &item);
                    expect_translation = 1;
                }
            }
            cursor = item.end + 2;
            if (cursor >= len) {
                interval_valid = !has_next && !expect_translation;
                break;
            }
        }
        if (interval_valid)
            for (size_t i = 0; i < local.count; i++) rugp_ct_strings_set(out, &local.items[i]);
    }
    free(local.items);
    qsort(out->items, out->count, sizeof(rugp_ct_string), rugp_ct_string_cmp);
}

/* ---------- scan_inline_unicode_records ---------- */

static size_t rugp_ct_rstrip_controls(const uint8_t *p, size_t off, size_t len) {
    while (len >= 2 && rugp_ct_u16(p, off + len - 2) < 0x20) len -= 2;
    return len;
}

static void rugp_ct_inline(const uint8_t *p, size_t len, rugp_ct_map *map, rugp_ct_warnings *warnings) {
    size_t search_from = 0;
    rugp_err ignored = RUGP_ERR_INIT;
    for (;;) {
        size_t marker = (size_t)-1;
        for (size_t i = search_from; i + 3 <= len; i++) {
            if (p[i] == 0xFF && p[i + 1] == 0xFE && p[i + 2] == 0xFF) {
                marker = i;
                break;
            }
        }
        if (marker == (size_t)-1) break;
        search_from = marker + 1;
        rugp_unicode_string_record counted;
        if (rugp_crsa_parse_unicode_string_at(p, len, marker, &counted, &ignored) < 0) continue;
        size_t text_end = counted.end_offset;
        while (text_end + 1 < len && rugp_ct_allowed_control(rugp_ct_u16(p, text_end))) text_end += 2;
        size_t text_off = counted.text_offset, text_len = text_end - counted.text_offset;
        size_t record_end = text_end;
        if (text_end + 2 <= len && p[text_end] == 0 && p[text_end + 1] == 0) record_end += 2;
        size_t delimiter = (size_t)-1;
        for (size_t i = text_off; i + 4 <= text_end; i += 2) {
            if (rugp_ct_u16(p, i) == 0x5C && rugp_ct_u16(p, i + 2) == 0x7C) {
                delimiter = i;
                break;
            }
        }
        int has_delimiter = delimiter != (size_t)-1;
        rugp_text_slot slot;
        memset(&slot, 0, sizeof slot);
        slot.payload_offset = text_off;
        slot.source_off = text_off;
        if (has_delimiter) {
            slot.source_len = rugp_ct_rstrip_controls(p, text_off, delimiter - text_off);
            slot.translation_off = delimiter + 4;
            slot.translation_len = rugp_ct_rstrip_controls(p, delimiter + 4, text_end - delimiter - 4);
            slot.has_translation_offset = 1;
            slot.translation_offset = delimiter + 4;
        } else {
            slot.source_len = rugp_ct_rstrip_controls(p, text_off, text_len);
            slot.translation_off = text_end;
            slot.translation_len = 0;
        }
        slot.source_end = text_off + slot.source_len;
        if (slot.source_len == 0 &&
            !(has_delimiter && rugp_ct_printable_nonspace(p, slot.translation_off, slot.translation_len)))
            continue;
        if (!(has_delimiter || rugp_ct_source_candidate(p, slot.source_off, slot.source_len))) continue;
        slot.slot_kind = "counted_unicode_string";
        slot.evidence = "inline_length_record";
        slot.control_codes = rugp_ct_controls(p, text_off, text_len);
        slot.identity_start = marker;
        slot.identity_end = record_end;
        rugp_ct_add(p, map, warnings, &slot);
    }
    rugp_err_clear(&ignored);
}

/* ---------- derive_pool_base_from_source_offsets ---------- */

static int rugp_ct_size_cmp(const void *a, const void *b) {
    size_t x = *(const size_t *)a, y = *(const size_t *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static int rugp_ct_i64_cmp(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static size_t rugp_ct_canonical(const uint8_t *p, size_t len, size_t reference) {
    if (reference + 2 <= len && p[reference] == 0x10 && p[reference + 1] == 0x00) return reference + 2;
    return reference;
}

static int rugp_ct_derive_pool_base(const uint8_t *p, size_t len, const rugp_cvm_commands *commands,
                                    const size_t *native, size_t nnative, int include_translation, size_t *base,
                                    rugp_err *err) {
    size_t nreferenced = 0;
    for (size_t i = 0; i < commands->count; i++)
        if (commands->items[i].source_index < commands->items[i].translation_index) nreferenced++;
    if (!nreferenced || !nnative)
        return rugp_fail(err, RUGP_E_CVM_POOL, "pool inference needs text commands and source offsets");
    int64_t *bases = NULL;
    size_t nbases = 0, cap = 0, seen_referenced = 0;
    for (size_t i = 0; i < commands->count && seen_referenced < 32; i++) {
        const rugp_cvm_command *command = &commands->items[i];
        if (!(command->source_index < command->translation_index)) continue;
        seen_referenced++;
        for (size_t n = 0; n < nnative && n < 64; n++) {
            uint32_t indices[2] = {command->source_index, command->translation_index};
            for (int k = 0; k < (include_translation ? 2 : 1); k++) {
                static const int prefixes[3] = {0, 2, 8};
                for (int q = 0; q < 3; q++) {
                    int64_t candidate = (int64_t)native[n] - (int64_t)indices[k] * 2 - prefixes[q];
                    if (candidate >= 4 && candidate < (int64_t)len) {
                        if (nbases == cap) {
                            cap = cap ? cap * 2 : 64;
                            bases = (int64_t *)rugp_xrealloc(bases, cap * sizeof(int64_t));
                        }
                        bases[nbases++] = candidate;
                    }
                }
            }
        }
    }
    if (nbases) qsort(bases, nbases, sizeof(int64_t), rugp_ct_i64_cmp);
    size_t unique = 0;
    for (size_t i = 0; i < nbases; i++)
        if (unique == 0 || bases[unique - 1] != bases[i]) bases[unique++] = bases[i];
    /* Scored candidates in ascending base order; Python sorts (score, base) descending. */
    int64_t best_score = -1;
    size_t scored = 0;
    int64_t *tied = (int64_t *)rugp_xmalloc((unique ? unique : 1) * sizeof(int64_t));
    size_t ntied = 0;
    rugp_err ignored = RUGP_ERR_INIT;
    for (size_t b = unique; b-- > 0;) {
        rugp_cvm_direct_pool layout;
        if (rugp_cvm_parse_direct_pool(p, len, commands, bases[b], &layout, &ignored) < 0) continue;
        int64_t matched = 0;
        for (size_t s = 0; s < layout.count; s++) {
            size_t source = rugp_ct_canonical(p, len, layout.slots[s][0].offset);
            size_t translation = rugp_ct_canonical(p, len, layout.slots[s][1].offset);
            if (rugp_ct_is_known(native, nnative, source) ||
                (include_translation && rugp_ct_is_known(native, nnative, translation)))
                matched++;
        }
        rugp_cvm_direct_pool_free(&layout);
        scored++;
        if (matched > best_score) {
            best_score = matched;
            ntied = 0;
        }
        if (matched == best_score) tied[ntied++] = bases[b];
    }
    rugp_err_clear(&ignored);
    free(bases);
    if (!scored) {
        free(tied);
        return rugp_fail(err, RUGP_E_CVM_POOL, "no source-anchored pool base candidate");
    }
    int64_t minimum = 2;
    if ((int64_t)nreferenced < minimum) minimum = (int64_t)nreferenced;
    if ((int64_t)nnative < minimum) minimum = (int64_t)nnative;
    if (best_score < minimum || ntied != 1) {
        rugp_sb text;
        rugp_sb_init(&text);
        rugp_sb_putc(&text, '[');
        for (size_t i = 0; i < ntied && i < 20; i++) {
            if (i) rugp_sb_puts(&text, ", ");
            rugp_sb_printf(&text, "%lld", (long long)tied[i]);
        }
        rugp_sb_putc(&text, ']');
        int result = rugp_fail(err, RUGP_E_CVM_POOL, "ambiguous source-anchored pool base: score=%lld bases=%s",
                               (long long)best_score, text.data);
        rugp_sb_free(&text);
        free(tied);
        return result;
    }
    *base = (size_t)tied[0];
    free(tied);
    return 0;
}

/* ---------- find_ambiguous_ascii_display_pairs ---------- */

static int rugp_ct_ascii_like(const uint8_t *p, size_t off, size_t len) {
    size_t visible = 0, ascii = 0;
    uint32_t cp;
    for (size_t i = off; i < off + len;) {
        i = rugp_ct_next(p, i, off + len, &cp);
        if (cp < 0x20) continue;
        visible++;
        if (cp <= 0x7E) ascii++;
    }
    return visible > 0 && (double)ascii / (double)visible >= 0.95;
}

static size_t rugp_ct_ambiguous_pairs(const uint8_t *p, const rugp_ct_candidates *candidates) {
    size_t count = 0;
    char *display = (char *)rugp_xcalloc(candidates->count ? candidates->count : 1, 1);
    for (size_t i = 0; i < candidates->count; i++) {
        const rugp_ct_candidate *item = &candidates->items[i];
        size_t n = item->end - item->start;
        display[i] = (char)(rugp_ct_ends_display(p, item->start, n) && rugp_ct_ascii_like(p, item->start, n));
    }
    for (size_t i = 0; i < candidates->count; i++) {
        if (!display[i]) continue;
        const rugp_ct_candidate *following =
            rugp_ct_by_start(candidates->items, candidates->count, candidates->items[i].end + 2);
        if (following && display[following - candidates->items]) count++;
    }
    free(display);
    return count;
}

/* ---------- extract_text_slots ---------- */

static int rugp_ct_slot_cmp(const void *a, const void *b) {
    const rugp_text_slot *x = (const rugp_text_slot *)a, *y = (const rugp_text_slot *)b;
    return x->payload_offset < y->payload_offset ? -1 : x->payload_offset > y->payload_offset ? 1 : 0;
}

static int rugp_ct_pyint_cmp(const void *a, const void *b) {
    return rugp_pyint_cmp((const rugp_pyint *)a, (const rugp_pyint *)b);
}

static int rugp_ct_is_exact(const rugp_text_slot *slot) {
    return strcmp(slot->evidence, "cvmmsg3_exact_reference") == 0 || strcmp(slot->evidence, "inline_length_record") == 0;
}

static void rugp_ct_vm(const uint8_t *p, size_t len, rugp_ct_map *map, rugp_ct_warnings *warnings,
                       rugp_text_report *out) {
    rugp_cvm_commands commands = {NULL, 0};
    rugp_err error = RUGP_ERR_INIT;
    if (rugp_cvm_find_message_commands(p, len, &commands, &error) < 0) {
        rugp_ct_warn(warnings, rugp_strprintf("cvmmsg3_command_stream_unresolved:%s", error.msg));
        rugp_err_clear(&error);
        return;
    }
    out->vm_command_count = commands.count;
    if (!commands.count) return;
    size_t nnative = map->count;
    size_t *native = (size_t *)rugp_xmalloc((nnative ? nnative : 1) * sizeof(size_t));
    for (size_t i = 0; i < nnative; i++) native[i] = map->items[i].payload_offset;
    qsort(native, nnative, sizeof(size_t), rugp_ct_size_cmp);
    int found = 0;
    size_t base = 0;
    char *anchored = NULL, *structural = NULL;
    if (nnative) {
        if (rugp_ct_derive_pool_base(p, len, &commands, native, nnative, 0, &base, &error) == 0) found = 1;
        else anchored = rugp_xstrdup(error.msg);
        rugp_err_clear(&error);
    }
    if (!found) {
        if (rugp_cvm_infer_pool_base(p, len, &commands, &base, &error) == 0) {
            found = 1;
        } else {
            char *first = rugp_xstrdup(error.msg);
            rugp_err_clear(&error);
            structural = rugp_xstrdup(first);
            if (rugp_cvm_infer_direct_pool_base(p, len, &commands, &base, &error) == 0) {
                found = 1;
            } else {
                free(structural);
                structural = rugp_strprintf("%s; direct=%s", first, error.msg);
                rugp_err_clear(&error);
                if (nnative) {
                    if (rugp_ct_derive_pool_base(p, len, &commands, native, nnative, 1, &base, &error) == 0) {
                        found = 1;
                    } else {
                        char *combined = rugp_strprintf("%s; display_anchors=%s", structural, error.msg);
                        free(structural);
                        structural = combined;
                    }
                    rugp_err_clear(&error);
                }
            }
            free(first);
        }
        rugp_err_clear(&error);
    }
    free(native);
    if (!found)
        rugp_ct_warn(warnings, rugp_strprintf("cvmmsg3_pool_unresolved:anchored=%s;structural=%s",
                                              anchored ? anchored : "no independent source anchors",
                                              structural ? structural : "None"));
    free(anchored);
    free(structural);
    if (found) {
        out->has_vm_pool_base = 1;
        out->vm_pool_base = base;
        rugp_cvm_direct_pool layout;
        if (rugp_cvm_parse_direct_pool(p, len, &commands, (int64_t)base, &layout, &error) < 0) {
            rugp_ct_warn(warnings, rugp_strprintf("cvmmsg3_pool_parse_failed:%s", error.msg));
            rugp_err_clear(&error);
        } else {
            for (size_t s = 0; s < layout.count; s++) {
                const rugp_cvm_slot *source = &layout.slots[s][0], *translation = &layout.slots[s][1];
                size_t source_text = source->offset + source->prefix_size;
                size_t source_len = source->raw_len - 2 - source->prefix_size;
                size_t translation_text = translation->offset + translation->prefix_size;
                size_t translation_len = translation->raw_len - 2 - translation->prefix_size;
                if (!(rugp_ct_has_visible(p, source_text, source_len) ||
                      rugp_ct_printable_nonspace(p, translation_text, translation_len)))
                    continue;
                rugp_text_slot slot;
                memset(&slot, 0, sizeof slot);
                slot.payload_offset = source_text;
                slot.source_end = source_text + source_len;
                slot.has_translation_offset = 1;
                slot.translation_offset = translation_text;
                slot.source_off = source_text;
                slot.source_len = source_len;
                slot.translation_off = translation_text;
                slot.translation_len = translation_len;
                slot.slot_kind = "cvmmsg3_indexed_pool";
                slot.evidence = "cvmmsg3_exact_reference";
                slot.control_codes = rugp_ct_controls(p, source_text, source_len);
                slot.identity_start = source->offset;
                slot.identity_end = translation->offset + translation->raw_len;
                rugp_ct_add(p, map, warnings, &slot);
            }
            rugp_cvm_direct_pool_free(&layout);
        }
    }
    rugp_cvm_commands_free(&commands);
}

int rugp_crsa_extract_text_slots(const uint8_t *p, size_t len, const rugp_pyint *known, size_t nknown,
                                 rugp_text_report *out, rugp_err *err) {
    memset(out, 0, sizeof *out);
    rugp_ct_map map = {NULL, 0, 0};
    rugp_ct_warnings warnings = {NULL, 0};
    rugp_ct_candidates candidates;
    rugp_ct_scan_strings(p, len, &candidates);
    rugp_ct_structural(p, len, &candidates, &map, &warnings);

    rugp_pyint *seeds = (rugp_pyint *)rugp_xmalloc((nknown ? nknown : 1) * sizeof(rugp_pyint));
    size_t nseeds = 0;
    for (size_t i = 0; i < nknown; i++) seeds[i] = known[i]; /* shallow copies, not freed */
    if (nknown) qsort(seeds, nknown, sizeof(rugp_pyint), rugp_ct_pyint_cmp);
    for (size_t i = 0; i < nknown; i++)
        if (nseeds == 0 || rugp_pyint_cmp(&seeds[nseeds - 1], &seeds[i]) != 0) seeds[nseeds++] = seeds[i];
    if (nseeds) {
        rugp_ct_pairs pairs;
        if (rugp_ct_expand_seeded(p, len, seeds, nseeds, &pairs, err) < 0) {
            free(seeds);
            free(candidates.items);
            free(map.items);
            for (size_t i = 0; i < warnings.count; i++) free(warnings.items[i]);
            free(warnings.items);
            return -1;
        }
        for (size_t i = 0; i < pairs.count; i++) {
            const rugp_ct_pair *pair = &pairs.items[i];
            rugp_text_slot slot;
            memset(&slot, 0, sizeof slot);
            slot.payload_offset = pair->start;
            slot.source_end = pair->source_end;
            slot.has_translation_offset = 1;
            slot.translation_offset = pair->translation_start;
            slot.source_off = pair->start;
            slot.source_len = pair->source_end - pair->start;
            slot.translation_off = pair->translation_start;
            slot.translation_len = pair->translation_end - pair->translation_start;
            slot.slot_kind = "seeded_adjacent_utf16_pair";
            slot.evidence = "seeded_adjacent_pair";
            slot.control_codes = rugp_ct_controls(p, slot.source_off, slot.source_len);
            slot.identity_start = pair->start;
            slot.identity_end = pair->translation_end + 2;
            rugp_ct_add(p, &map, &warnings, &slot);
        }
        free(pairs.items);
        /* All seeds are <= len here: parse_text_slots rejected larger ones. */
        size_t *known_sizes = (size_t *)rugp_xmalloc(nseeds * sizeof(size_t));
        for (size_t i = 0; i < nseeds; i++) known_sizes[i] = (size_t)seeds[i].small;
        rugp_ct_strings strings;
        rugp_ct_recover(p, len, known_sizes, nseeds, &strings);
        for (size_t i = 0; i < strings.count; i++) {
            const rugp_ct_string *item = &strings.items[i];
            rugp_text_slot slot;
            memset(&slot, 0, sizeof slot);
            slot.payload_offset = item->start;
            slot.source_end = item->end;
            slot.source_off = item->start;
            slot.source_len = item->end - item->start;
            slot.translation_off = item->end;
            slot.translation_len = 0;
            slot.slot_kind = "seeded_source_chain";
            slot.evidence = "recovered_between_source_anchors";
            slot.control_codes = rugp_ct_controls(p, slot.source_off, slot.source_len);
            slot.identity_start = item->start;
            slot.identity_end = item->end + 2;
            rugp_ct_add(p, &map, &warnings, &slot);
        }
        free(strings.items);
        free(known_sizes);
    }
    free(seeds);

    rugp_ct_inline(p, len, &map, &warnings);
    rugp_ct_vm(p, len, &map, &warnings, out);

    /* contained_suffix_removed */
    char *removed = (char *)rugp_xcalloc(map.count ? map.count : 1, 1);
    for (size_t i = 0; i < map.count; i++) {
        const rugp_text_slot *slot = &map.items[i];
        if (rugp_ct_is_exact(slot)) continue;
        for (size_t j = 0; j < map.count; j++) {
            const rugp_text_slot *owner = &map.items[j];
            if (!rugp_ct_is_exact(owner)) continue;
            if (owner->payload_offset < slot->payload_offset && slot->source_end <= owner->source_end) {
                rugp_ct_warn(&warnings, rugp_strprintf("contained_suffix_removed:0x%llX->0x%llX",
                                                       (unsigned long long)slot->payload_offset,
                                                       (unsigned long long)owner->payload_offset));
                removed[i] = 1;
                break;
            }
        }
    }
    out->slots = (rugp_text_slot *)rugp_xmalloc((map.count ? map.count : 1) * sizeof(rugp_text_slot));
    for (size_t i = 0; i < map.count; i++)
        if (!removed[i]) out->slots[out->count++] = map.items[i];
    free(removed);
    free(map.items);
    qsort(out->slots, out->count, sizeof(rugp_text_slot), rugp_ct_slot_cmp);
    out->warnings = warnings.items;
    out->warning_count = warnings.count;
    out->ambiguous_ascii_pairs = rugp_ct_ambiguous_pairs(p, &candidates);
    free(candidates.items);
    return 0;
}

void rugp_text_report_free(rugp_text_report *report) {
    free(report->slots);
    for (size_t i = 0; i < report->warning_count; i++) free(report->warnings[i]);
    free(report->warnings);
    memset(report, 0, sizeof *report);
}
