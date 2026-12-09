#include "cvm_msg3_pool.h"
#include "../../include/rugp/utf.h"

static const uint8_t rugp_cvm_declaration[10] = {0xFF, 0xFF, 0x15, 0x00, 0x05, 0x6A, 0xDA, 0x31, 0x7D, 0xFF};

#define RUGP_CVM_FIXED_SIZE 14 /* struct.calcsize("<IIHHBB") */

/* _parse_message_body; returns 1 when a command was parsed. */
static int rugp_cvm_parse_body(const uint8_t *payload, size_t len, size_t body, rugp_cvm_command *out) {
    if (body + RUGP_CVM_FIXED_SIZE > len) return 0;
    uint32_t command = rugp_le32(payload + body);
    uint32_t flags = rugp_le32(payload + body + 4);
    uint32_t group = rugp_le16(payload + body + 8);
    uint32_t index = rugp_le16(payload + body + 10);
    uint32_t first_count = payload[body + 12];
    uint32_t second_count = payload[body + 13];
    if (command % 4 != 0 || command > 0x40000000u || group != 1 || first_count != 2 || second_count > 16) return 0;
    size_t first_base = body + RUGP_CVM_FIXED_SIZE;
    size_t second_base = first_base + first_count * 12;
    size_t end = second_base + second_count * 10;
    if (end > len) return 0;
    uint32_t source = rugp_le32(payload + first_base);
    uint32_t translation = rugp_le32(payload + first_base + 12);
    if (!(source == 0 && translation == 0) && !(source < translation && (uint64_t)translation * 2 < len)) return 0;
    memset(out, 0, sizeof *out);
    out->object_offset = -1;
    out->body_offset = body;
    out->end_offset = end;
    out->command_offset = command;
    out->flags = flags;
    out->string_group = group;
    out->string_index = index;
    out->source_index = source;
    out->translation_index = translation;
    return 1;
}

static long long rugp_cvm_find(const uint8_t *data, size_t len, const uint8_t *needle, size_t n) {
    if (n > len) return -1;
    for (size_t i = 0; i + n <= len; i++)
        if (data[i] == needle[0] && memcmp(data + i, needle, n) == 0) return (long long)i;
    return -1;
}

void rugp_cvm_commands_free(rugp_cvm_commands *commands) {
    free(commands->items);
    commands->items = NULL;
    commands->count = 0;
}

typedef struct rugp_cvm_group {
    uint32_t class_reference;
    rugp_cvm_command *items;
    size_t count, cap;
} rugp_cvm_group;

int rugp_cvm_find_message_commands(const uint8_t *payload, size_t len, rugp_cvm_commands *out, rugp_err *err) {
    out->items = NULL;
    out->count = 0;
    long long declaration = rugp_cvm_find(payload, len, rugp_cvm_declaration, sizeof rugp_cvm_declaration);
    if (declaration < 0) return 0;
    rugp_cvm_command first;
    if (!rugp_cvm_parse_body(payload, len, (size_t)declaration + sizeof rugp_cvm_declaration, &first))
        return rugp_fail(err, RUGP_E_CVM_POOL, "invalid first CVMMsg3 declaration body");
    first.object_offset = declaration;

    rugp_cvm_group *groups = NULL;
    size_t ngroups = 0;
    int32_t *group_of = (int32_t *)rugp_xmalloc(0x8000 * sizeof(int32_t));
    for (size_t i = 0; i < 0x8000; i++) group_of[i] = -1;
    if (len >= 37) {
        for (size_t body = first.end_offset + 2; body < len - 37; body++) {
            uint32_t reference = rugp_le16(payload + body - 2);
            if ((reference & 0x8000u) == 0 || reference == 0xFFFFu) continue;
            rugp_cvm_command command;
            if (!rugp_cvm_parse_body(payload, len, body, &command)) continue;
            command.object_offset = (int64_t)body - 2;
            command.has_class_reference = 1;
            command.class_reference = reference;
            int32_t g = group_of[reference & 0x7FFFu];
            if (g < 0) {
                groups = (rugp_cvm_group *)rugp_xrealloc(groups, (ngroups + 1) * sizeof(rugp_cvm_group));
                memset(&groups[ngroups], 0, sizeof(rugp_cvm_group));
                groups[ngroups].class_reference = reference;
                g = (int32_t)ngroups++;
                group_of[reference & 0x7FFFu] = g;
            }
            rugp_cvm_group *group = &groups[g];
            if (group->count == group->cap) {
                group->cap = group->cap ? group->cap * 2 : 8;
                group->items = (rugp_cvm_command *)rugp_xrealloc(group->items, group->cap * sizeof(rugp_cvm_command));
            }
            group->items[group->count++] = command;
        }
    }
    free(group_of);
    /* Lists are already sorted by object_offset (ascending body offsets). */
    size_t largest = 0, matches_at_largest = 0, best = 0;
    for (size_t g = 0; g < ngroups; g++) {
        uint32_t previous = first.command_offset;
        int increasing = 1;
        for (size_t i = 0; i < groups[g].count && increasing; i++) {
            increasing = previous < groups[g].items[i].command_offset;
            previous = groups[g].items[i].command_offset;
        }
        if (!increasing) continue;
        if (matches_at_largest == 0 || groups[g].count > largest) {
            largest = groups[g].count;
            matches_at_largest = 1;
            best = g;
        } else if (groups[g].count == largest) {
            matches_at_largest++;
        }
    }
    int result = 0;
    if (matches_at_largest == 0) {
        out->items = (rugp_cvm_command *)rugp_xmalloc(sizeof(rugp_cvm_command));
        out->items[0] = first;
        out->count = 1;
    } else if (matches_at_largest != 1) {
        result = rugp_fail(err, RUGP_E_CVM_POOL, "ambiguous cached CVMMsg3 class stream");
    } else {
        out->count = 1 + groups[best].count;
        out->items = (rugp_cvm_command *)rugp_xmalloc(out->count * sizeof(rugp_cvm_command));
        out->items[0] = first;
        memcpy(out->items + 1, groups[best].items, groups[best].count * sizeof(rugp_cvm_command));
    }
    for (size_t g = 0; g < ngroups; g++) free(groups[g].items);
    free(groups);
    return result;
}

/* ---------- direct pool ---------- */

static int rugp_cvm_extract_direct_slot(const uint8_t *payload, size_t len, size_t base, uint32_t declared,
                                        uint32_t index, rugp_cvm_slot *out, rugp_err *err) {
    uint64_t pool_end = (uint64_t)base + (uint64_t)declared * 2;
    uint64_t offset = (uint64_t)base + (uint64_t)index * 2;
    if (!(offset >= base && offset < pool_end))
        return rugp_fail(err, RUGP_E_CVM_POOL, "direct slot index %lu is outside the declared pool",
                         (unsigned long)index);
    size_t prefix = offset + 2 <= len && payload[offset] == 0x10 && payload[offset + 1] == 0x00 ? 2 : 0;
    uint64_t cursor = offset + prefix;
    while (cursor + 1 < pool_end && !(payload[cursor] == 0 && payload[cursor + 1] == 0)) cursor += 2;
    if (cursor + 1 >= pool_end)
        return rugp_fail(err, RUGP_E_CVM_POOL, "direct slot index %lu has no UTF-16 NUL terminator",
                         (unsigned long)index);
    if (!rugp_utf16le_valid(payload + offset + prefix, (size_t)(cursor - offset - prefix)))
        return rugp_fail(err, RUGP_E_CVM_POOL, "direct slot index %lu is invalid UTF-16LE", (unsigned long)index);
    out->index = index;
    out->offset = (size_t)offset;
    out->prefix_size = prefix;
    out->raw_len = (size_t)(cursor + 2 - offset);
    return 0;
}

void rugp_cvm_direct_pool_free(rugp_cvm_direct_pool *pool) {
    free(pool->slots);
    pool->slots = NULL;
    pool->count = 0;
}

static size_t rugp_cvm_max_end(const rugp_cvm_commands *commands) {
    size_t max_end = 0;
    for (size_t i = 0; i < commands->count; i++)
        if (commands->items[i].end_offset > max_end) max_end = commands->items[i].end_offset;
    return max_end;
}

int rugp_cvm_parse_direct_pool(const uint8_t *payload, size_t len, const rugp_cvm_commands *commands, int64_t base,
                               rugp_cvm_direct_pool *out, rugp_err *err) {
    memset(out, 0, sizeof *out);
    if (base < 4 || (uint64_t)base > len) return rugp_fail(err, RUGP_E_CVM_POOL, "pool base is outside the payload");
    if (commands->count && (int64_t)rugp_cvm_max_end(commands) > base - 4)
        return rugp_fail(err, RUGP_E_CVM_POOL, "pool overlaps the CVMMsg3 command stream");
    uint32_t declared = rugp_le32(payload + base - 4);
    uint64_t end = (uint64_t)base + (uint64_t)declared * 2;
    if (end > len) return rugp_fail(err, RUGP_E_CVM_POOL, "declared pool extends beyond the payload");
    out->base = (size_t)base;
    out->declared_units = declared;
    out->end = end;
    out->slots = (rugp_cvm_slot(*)[2])rugp_xmalloc((commands->count ? commands->count : 1) * sizeof(rugp_cvm_slot[2]));
    for (size_t i = 0; i < commands->count; i++) {
        const rugp_cvm_command *command = &commands->items[i];
        if (command->source_index == 0 && command->translation_index == 0) continue;
        if (!(command->source_index < command->translation_index && command->translation_index < declared)) {
            rugp_cvm_direct_pool_free(out);
            return rugp_fail(err, RUGP_E_CVM_POOL, "command %llu has indices outside the declared pool",
                             (unsigned long long)(i + 1));
        }
        rugp_cvm_slot source, translation;
        if (rugp_cvm_extract_direct_slot(payload, len, (size_t)base, declared, command->source_index, &source, err) <
                0 ||
            rugp_cvm_extract_direct_slot(payload, len, (size_t)base, declared, command->translation_index, &translation,
                                         err) < 0) {
            rugp_cvm_direct_pool_free(out);
            return -1;
        }
        out->slots[out->count][0] = source;
        out->slots[out->count][1] = translation;
        out->count++;
    }
    return 0;
}

/* ---------- contiguous pool ---------- */

typedef struct rugp_cvm_pairs {
    uint32_t (*items)[2];
    size_t count;
    rugp_err_kind kind; /* RUGP_OK when the pairs are valid */
    char *message;
} rugp_cvm_pairs;

static int rugp_cvm_pair_cmp(const void *a, const void *b) {
    const uint32_t *x = (const uint32_t *)a, *y = (const uint32_t *)b;
    if (x[0] != y[0]) return x[0] < y[0] ? -1 : 1;
    if (x[1] != y[1]) return x[1] < y[1] ? -1 : 1;
    return 0;
}

/* Base-independent part of parse_pool: text commands, unique monotonic pairs. */
static void rugp_cvm_build_pairs(const rugp_cvm_commands *commands, rugp_cvm_pairs *pairs) {
    memset(pairs, 0, sizeof *pairs);
    pairs->items = (uint32_t(*)[2])rugp_xmalloc((commands->count ? commands->count : 1) * sizeof(uint32_t[2]));
    for (size_t i = 0; i < commands->count; i++) {
        const rugp_cvm_command *command = &commands->items[i];
        if (command->source_index == 0 && command->translation_index == 0) continue;
        size_t k;
        for (k = 0; k < pairs->count && pairs->items[k][0] != command->source_index; k++) {
        }
        if (k < pairs->count) {
            if (pairs->items[k][1] != command->translation_index && !pairs->message) {
                pairs->kind = RUGP_E_CVM_POOL;
                pairs->message = rugp_strprintf("source index %lu has conflicting translation indices",
                                                (unsigned long)command->source_index);
            }
            continue;
        }
        pairs->items[pairs->count][0] = command->source_index;
        pairs->items[pairs->count][1] = command->translation_index;
        pairs->count++;
    }
    if (pairs->message) return;
    if (pairs->count == 0) {
        pairs->kind = RUGP_E_CVM_POOL;
        pairs->message = rugp_xstrdup("CVMMsg3 stream has no text commands");
        return;
    }
    qsort(pairs->items, pairs->count, sizeof(uint32_t[2]), rugp_cvm_pair_cmp);
    for (size_t i = 0; i + 1 < pairs->count; i++) {
        uint32_t source = pairs->items[i][0], translation = pairs->items[i][1], following = pairs->items[i + 1][0];
        if (!(source < translation && translation <= following)) {
            pairs->kind = RUGP_E_CVM_POOL;
            pairs->message = rugp_xstrdup("unique CVMMsg3 pool pairs are not monotonic");
            return;
        }
    }
}

static void rugp_cvm_pairs_free(rugp_cvm_pairs *pairs) {
    free(pairs->items);
    free(pairs->message);
}

static int rugp_cvm_validate_slot(const uint8_t *payload, uint64_t start, uint64_t stop, size_t order,
                                  const char *what, rugp_err *err) {
    size_t n = (size_t)(stop - start);
    if (n == 0 || n % 2 || payload[stop - 2] != 0 || payload[stop - 1] != 0)
        return rugp_fail(err, RUGP_E_CVM_POOL, "command %llu %s is not a NUL-terminated UTF-16LE slot",
                         (unsigned long long)order, what);
    if (!rugp_utf16le_valid(payload + start, n))
        return rugp_fail(err, RUGP_E_CVM_POOL, "command %llu %s is invalid UTF-16LE", (unsigned long long)order, what);
    return 0;
}

static int rugp_cvm_parse_pool_with(const uint8_t *payload, size_t len, const rugp_cvm_commands *commands,
                                    const rugp_cvm_pairs *pairs, int64_t base, rugp_err *err) {
    if (!commands->count) return rugp_fail(err, RUGP_E_CVM_POOL, "payload has no CVMMsg3 commands");
    if (base < 4 || (uint64_t)base > len) return rugp_fail(err, RUGP_E_CVM_POOL, "pool base is outside the payload");
    if ((int64_t)rugp_cvm_max_end(commands) > base - 4)
        return rugp_fail(err, RUGP_E_CVM_POOL, "pool overlaps the CVMMsg3 command stream");
    uint32_t declared = rugp_le32(payload + base - 4);
    uint64_t end = (uint64_t)base + (uint64_t)declared * 2;
    if (end > len) return rugp_fail(err, RUGP_E_CVM_POOL, "declared pool extends beyond the payload");
    if (pairs->message) return rugp_fail(err, pairs->kind, "%s", pairs->message);
    if (pairs->items[pairs->count - 1][1] >= declared)
        return rugp_fail(err, RUGP_E_CVM_POOL, "last translation index is outside the declared pool");
    for (size_t order = 0; order < pairs->count; order++) {
        uint64_t source_start = (uint64_t)base + (uint64_t)pairs->items[order][0] * 2;
        uint64_t translation_start = (uint64_t)base + (uint64_t)pairs->items[order][1] * 2;
        uint64_t translation_end =
            order + 1 < pairs->count ? (uint64_t)base + (uint64_t)pairs->items[order + 1][0] * 2 : end;
        if (rugp_cvm_validate_slot(payload, source_start, translation_start, order + 1, "source", err) < 0) return -1;
        if (rugp_cvm_validate_slot(payload, translation_start, translation_end, order + 1, "translation", err) < 0)
            return -1;
    }
    return 0;
}

int rugp_cvm_parse_pool(const uint8_t *payload, size_t len, const rugp_cvm_commands *commands, int64_t base,
                        rugp_err *err) {
    rugp_cvm_pairs pairs;
    rugp_cvm_build_pairs(commands, &pairs);
    int result = rugp_cvm_parse_pool_with(payload, len, commands, &pairs, base, err);
    rugp_cvm_pairs_free(&pairs);
    return result;
}

/* ---------- inference ---------- */

static void rugp_cvm_candidates_text(rugp_sb *out, const size_t *candidates, size_t count) {
    rugp_sb_putc(out, '[');
    for (size_t i = 0; i < count && i < 20; i++) {
        if (i) rugp_sb_puts(out, ", ");
        rugp_sb_printf(out, "%llu", (unsigned long long)candidates[i]);
    }
    rugp_sb_putc(out, ']');
}

static int rugp_cvm_text_minimum(const rugp_cvm_commands *commands, uint64_t *minimum) {
    int any = 0;
    uint64_t max_translation = 0;
    for (size_t i = 0; i < commands->count; i++) {
        const rugp_cvm_command *command = &commands->items[i];
        if (command->source_index == 0 && command->translation_index == 0) continue;
        if (!any || command->translation_index > max_translation) max_translation = command->translation_index;
        any = 1;
    }
    *minimum = max_translation + 1;
    return any;
}

static int rugp_cvm_finish_inference(size_t *candidates, size_t count, const char *what, size_t *base, rugp_err *err) {
    if (count == 1) {
        *base = candidates[0];
        free(candidates);
        return 0;
    }
    rugp_sb text;
    rugp_sb_init(&text);
    rugp_cvm_candidates_text(&text, candidates, count);
    free(candidates);
    int result = rugp_fail(err, RUGP_E_CVM_POOL, "expected one %s pool base, found %s", what, text.data);
    rugp_sb_free(&text);
    return result;
}

int rugp_cvm_infer_direct_pool_base(const uint8_t *payload, size_t len, const rugp_cvm_commands *commands,
                                    size_t *base, rugp_err *err) {
    uint64_t minimum = 0;
    if (!rugp_cvm_text_minimum(commands, &minimum))
        return rugp_fail(err, RUGP_E_CVM_POOL, "cannot infer a pool without text commands");
    size_t *candidates = NULL, count = 0;
    rugp_err ignored = RUGP_ERR_INIT;
    for (size_t b = rugp_cvm_max_end(commands) + 4; b < len; b++) {
        uint32_t units = rugp_le32(payload + b - 4);
        if (units < minimum || (uint64_t)b + (uint64_t)units * 2 > len) continue;
        rugp_cvm_direct_pool pool;
        if (rugp_cvm_parse_direct_pool(payload, len, commands, (int64_t)b, &pool, &ignored) < 0) continue;
        rugp_cvm_direct_pool_free(&pool);
        candidates = (size_t *)rugp_xrealloc(candidates, (count + 1) * sizeof(size_t));
        candidates[count++] = b;
    }
    rugp_err_clear(&ignored);
    return rugp_cvm_finish_inference(candidates, count, "direct CVMMsg3", base, err);
}

int rugp_cvm_infer_pool_base(const uint8_t *payload, size_t len, const rugp_cvm_commands *commands, size_t *base,
                             rugp_err *err) {
    uint64_t minimum = 0;
    if (!rugp_cvm_text_minimum(commands, &minimum))
        return rugp_fail(err, RUGP_E_CVM_POOL, "cannot infer a pool without text commands");
    rugp_cvm_pairs pairs;
    rugp_cvm_build_pairs(commands, &pairs);
    size_t *candidates = NULL, count = 0;
    rugp_err ignored = RUGP_ERR_INIT;
    if (!pairs.message) {
        /* parse_pool fails for every base below max(end_offset) + 4 (overlap). */
        size_t start = rugp_cvm_max_end(commands) + 4;
        for (size_t b = start > 4 ? start : 4; b < len; b++) {
            uint32_t units = rugp_le32(payload + b - 4);
            if (units < minimum || (uint64_t)b + (uint64_t)units * 2 > len) continue;
            if (rugp_cvm_parse_pool_with(payload, len, commands, &pairs, (int64_t)b, &ignored) < 0) continue;
            candidates = (size_t *)rugp_xrealloc(candidates, (count + 1) * sizeof(size_t));
            candidates[count++] = b;
        }
    }
    rugp_err_clear(&ignored);
    rugp_cvm_pairs_free(&pairs);
    return rugp_cvm_finish_inference(candidates, count, "CVMMsg3", base, err);
}
