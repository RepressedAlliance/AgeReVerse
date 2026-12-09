/* build-crsa-display-increment: port of rUGP/tools/text/build_crsa_display_increment.py.
 * Builds a hash-bound cumulative candidate RUO from reviewed display-slot
 * increments: only exact CVMMsg3 translation references change; the original
 * pool bytes, source slots, command metadata and every unrelated inherited
 * route stay identical. The Python tool catches nothing, so every failure is an
 * uncaught exception: exit 1 with one internal-error line.
 *
 * spec["unit_size"] is used as Python uses it: ints (and True) are unit sizes;
 * a float or another type fails where Python's arithmetic first fails. An int
 * unit size above 16 MiB raises MemoryError where Python allocates the alignment
 * padding (Python fails the same way once that padding exceeds memory, but
 * succeeds for sizes it can still allocate).
 */
#include "../../include/rugp/args.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/io.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/pyjson.h"
#include "../../include/rugp/sha256.h"
#include "../../include/rugp/utf.h"
#include "../rio/crsa.h"
#include "../rio/crsa_vm_edit.h"
#include "../rio/crypto.h"
#include "../rio/cvm_msg3_pool.h"
#include "../rio/ruo.h"

#include <errno.h>
#include <math.h>

#define RUGP_BCDI_PROG "build_crsa_display_increment.py"
#define RUGP_BCDI_MAX_UNIT (INT64_C(1) << 24)

/* ---------- spec["unit_size"] ---------- */

enum { BCDI_INT, BCDI_FLOAT, BCDI_OTHER };

typedef struct bcdi_unit {
    const rugp_json *value;
    int kind;
    rugp_pyint i; /* BCDI_INT (a bool as 0 or 1) */
    double f;     /* BCDI_FLOAT */
} bcdi_unit;

static void bcdi_unit_init(bcdi_unit *u, const rugp_json *value) {
    memset(u, 0, sizeof *u);
    u->value = value;
    if (value->type == RUGP_JSON_BOOL || value->type == RUGP_JSON_INT) {
        rugp_err err = RUGP_ERR_INIT;
        rugp_json_to_pyint(value, &u->i, &err);
        rugp_err_clear(&err);
        u->kind = BCDI_INT;
    } else if (value->type == RUGP_JSON_FLOAT) {
        u->kind = BCDI_FLOAT;
        u->f = value->u.number;
    } else {
        u->kind = BCDI_OTHER;
    }
}

/* `unit_size <= 0` raising kind/message when true (TypeError for a non-number). */
static int bcdi_unit_positive(const bcdi_unit *u, rugp_err_kind kind, const char *message, rugp_err *err) {
    int nonpositive;
    if (u->kind == BCDI_INT) nonpositive = rugp_pyint_cmp_i64(&u->i, 0) <= 0;
    else if (u->kind == BCDI_FLOAT) nonpositive = u->f <= 0;
    else
        return rugp_fail(err, RUGP_E_TYPE, "'<=' not supported between instances of '%s' and 'int'",
                         rugp_py_type_name(u->value));
    return nonpositive ? rugp_fail(err, kind, "%s", message) : 0;
}

/* v * units for an int v > 0 */
static void bcdi_mul_u32(const rugp_pyint *v, uint32_t units, rugp_pyint *out) {
    rugp_pyint acc = RUGP_PYINT_INIT, addend = RUGP_PYINT_INIT;
    rugp_pyint_copy(&addend, v);
    for (uint32_t rest = units; rest; rest >>= 1) {
        if (rest & 1) rugp_pyint_add(&acc, &addend, &acc);
        rugp_pyint_add(&addend, &addend, &addend);
    }
    rugp_pyint_free(&addend);
    *out = acc;
}

/* decode_extent_offset(raw_offset, unit_size) as a new json number. */
static int bcdi_decode_offset(const bcdi_unit *u, uint32_t raw, rugp_json **out, rugp_err *err) {
    *out = NULL;
    if (bcdi_unit_positive(u, RUGP_E_RIO_REBUILD, "unit_size must be positive", err) < 0) return -1;
    uint32_t units = (uint32_t)(raw - RUGP_RIO_EXTENT_OFFSET_BIAS);
    if (u->kind == BCDI_FLOAT) {
        *out = rugp_json_new_float((double)units * u->f);
        return 0;
    }
    rugp_pyint product = RUGP_PYINT_INIT;
    bcdi_mul_u32(&u->i, units, &product);
    *out = rugp_json_new_pyint(&product);
    rugp_pyint_free(&product);
    return 0;
}

/* read_footer(path, unit_size) */
static int bcdi_read_footer(const char *path, const bcdi_unit *u, uint64_t *table_offset, rugp_ruo_redirect **out,
                            size_t *count, rugp_err *err) {
    *out = NULL;
    *count = 0;
    rugp_stat_info info;
    if (rugp_stat_py(path, &info, err) < 0) return -1;
    uint64_t size = info.size;
    if (size < 4) return rugp_fail(err, RUGP_E_VALUE, "RUO is too short for a footer count");
    FILE *file = rugp_fopen(path, "rb");
    if (!file) return rugp_oserror_errno(err, errno, path);
    uint8_t raw[4] = {0, 0, 0, 0};
    size_t got = rugp_fseek64(file, (int64_t)size - 4) == 0 ? fread(raw, 1, 4, file) : 0;
    if (got != 4) {
        fclose(file);
        return rugp_fail(err, RUGP_E_STRUCT, "unpack requires a buffer of 4 bytes");
    }
    uint32_t n = rugp_le32(raw);
    if (n >= 0x20000) {
        fclose(file);
        return rugp_fail(err, RUGP_E_VALUE, "RUO redirect count 0x%lX is rejected by the game loader", (unsigned long)n);
    }
    uint64_t table_size = (uint64_t)n * 12;
    if (size - 4 < table_size) {
        fclose(file);
        return rugp_fail(err, RUGP_E_VALUE, "RUO footer count points before the start of the file");
    }
    uint64_t offset = size - 4 - table_size;
    uint8_t *table = (uint8_t *)rugp_xmalloc(table_size ? (size_t)table_size : 1);
    got = rugp_fseek64(file, (int64_t)offset) == 0 ? fread(table, 1, (size_t)table_size, file) : 0;
    fclose(file);
    if (got != table_size) {
        free(table);
        return rugp_fail(err, RUGP_E_STRUCT, "iterative unpacking requires a buffer of a multiple of 12 bytes");
    }
    rugp_ruo_redirect *items = (rugp_ruo_redirect *)rugp_xmalloc((n ? n : 1) * sizeof *items);
    for (uint32_t i = 0; i < n; i++) {
        items[i].source_raw_offset = rugp_le32(table + 12 * i);
        items[i].ruo_raw_offset = rugp_le32(table + 12 * i + 4);
        items[i].replacement_raw_size = rugp_le32(table + 12 * i + 8);
    }
    free(table);
    for (uint32_t i = 0; i < n; i++) {
        rugp_json *destination;
        if (bcdi_decode_offset(u, items[i].ruo_raw_offset, &destination, err) < 0) {
            free(items);
            return -1;
        }
        uint32_t extent = rugp_rio_decode_extent_size(items[i].replacement_raw_size);
        int overlaps;
        rugp_pyint at = RUGP_PYINT_INIT;
        if (destination->type == RUGP_JSON_FLOAT) {
            overlaps = destination->u.number + (double)extent > (double)offset;
        } else {
            rugp_err ignored = RUGP_ERR_INIT;
            rugp_json_to_pyint(destination, &at, &ignored);
            rugp_err_clear(&ignored);
            overlaps = rugp_pyint_cmp_i64(&at, (int64_t)offset - (int64_t)extent) > 0;
        }
        if (overlaps) {
            int is_float = destination->type == RUGP_JSON_FLOAT;
            rugp_json_free(destination);
            free(items);
            if (is_float) return rugp_fail(err, RUGP_E_VALUE, "Unknown format code 'X' for object of type 'float'");
            rugp_sb sb;
            rugp_sb_init(&sb);
            rugp_sb_puts(&sb, "replacement extent 0x");
            rugp_pyint_format(&sb, &at, 1);
            rugp_sb_printf(&sb, "+0x%lX overlaps the footer", (unsigned long)extent);
            rugp_pyint_free(&at);
            return rugp_fail_sb(err, RUGP_E_VALUE, &sb);
        }
        rugp_pyint_free(&at);
        rugp_json_free(destination);
    }
    *table_offset = offset;
    *out = items;
    *count = n;
    return 0;
}

/* ---------- append_translations ---------- */

/* decode_controls: re.sub(r'<([0-1][0-9A-F])>', chr(int(group, 16)), text) */
static int bcdi_decode_controls(const rugp_json *text, rugp_sb *out, rugp_err *err) {
    if (text->type != RUGP_JSON_STRING)
        return rugp_fail(err, RUGP_E_TYPE, "expected string or bytes-like object, got '%s'", rugp_py_type_name(text));
    const char *s = text->u.string.data;
    size_t n = text->u.string.len;
    rugp_sb_put(out, "", 0);
    for (size_t i = 0; i < n; i++) {
        char hi = i + 3 < n ? s[i + 1] : 0, lo = i + 3 < n ? s[i + 2] : 0;
        int digit = lo >= '0' && lo <= '9' ? lo - '0' : (lo >= 'A' && lo <= 'F' ? lo - 'A' + 10 : -1);
        if (s[i] == '<' && i + 3 < n && (hi == '0' || hi == '1') && digit >= 0 && s[i + 3] == '>') {
            rugp_sb_putc(out, (char)((hi - '0') * 16 + digit));
            i += 3;
        } else {
            rugp_sb_putc(out, s[i]);
        }
    }
    return 0;
}

/* `n in container` for the json value pool_base: Python's checks before unpacking. */
static int bcdi_pool_base(const rugp_json *base, const rugp_cvm_commands *commands, size_t len, int64_t *out,
                          rugp_err *err) {
    if (base->type == RUGP_JSON_BOOL) {
        *out = base->u.boolean;
        return 0;
    }
    if (base->type == RUGP_JSON_INT) {
        if (base->u.integer.big) return rugp_fail(err, RUGP_E_CVM_POOL, "pool base is outside the payload");
        *out = base->u.integer.value;
        return 0;
    }
    if (base->type != RUGP_JSON_FLOAT)
        return rugp_fail(err, RUGP_E_TYPE, "'<' not supported between instances of '%s' and 'int'",
                         rugp_py_type_name(base));
    double f = base->u.number;
    if (f < 4 || f > (double)len) return rugp_fail(err, RUGP_E_CVM_POOL, "pool base is outside the payload");
    size_t max_end = 0;
    for (size_t i = 0; i < commands->count; i++)
        if (commands->items[i].end_offset > max_end) max_end = commands->items[i].end_offset;
    if (commands->count && (double)max_end > f - 4)
        return rugp_fail(err, RUGP_E_CVM_POOL, "pool overlaps the CVMMsg3 command stream");
    return rugp_fail(err, RUGP_E_TYPE, "'float' object cannot be interpreted as an integer");
}

typedef struct bcdi_target {
    const rugp_json *order;
    size_t index; /* commands.items[index] */
    uint32_t new_index;
    rugp_sb raw;
} bcdi_target;

typedef struct bcdi_append {
    rugp_cvm_commands commands, after;
    rugp_cvm_direct_pool layout, after_layout;
    size_t *nonzero; /* command index of layout.slots[k] */
    bcdi_target *targets;
    size_t ntargets;
} bcdi_append;

static void bcdi_append_free(bcdi_append *a) {
    rugp_cvm_commands_free(&a->commands);
    rugp_cvm_commands_free(&a->after);
    rugp_cvm_direct_pool_free(&a->layout);
    rugp_cvm_direct_pool_free(&a->after_layout);
    free(a->nonzero);
    for (size_t i = 0; i < a->ntargets; i++) rugp_sb_free(&a->targets[i].raw);
    free(a->targets);
}

static int bcdi_slot_equal(const uint8_t *a_data, const rugp_cvm_slot *a, const uint8_t *b_data, const rugp_cvm_slot *b) {
    return a->index == b->index && a->offset == b->offset && a->prefix_size == b->prefix_size &&
           a->raw_len == b->raw_len && memcmp(a_data + a->offset, b_data + b->offset, a->raw_len) == 0;
}

/* The code units below 32 of the slot text, decoded from UTF-16LE (validated by the parser). */
static void bcdi_slot_controls(const uint8_t *payload, const rugp_cvm_slot *slot, rugp_sb *out) {
    const uint8_t *p = payload + slot->offset + slot->prefix_size;
    size_t units = (slot->raw_len - slot->prefix_size - 2) / 2;
    for (size_t i = 0; i < units; i++) {
        uint16_t unit = (uint16_t)(p[2 * i] | (p[2 * i + 1] << 8));
        if (unit < 32) rugp_sb_putc(out, (char)unit);
    }
}

static int bcdi_ne_int(const rugp_json *value, uint64_t n) {
    return !rugp_json_eq_int(value, (int64_t)n);
}

static int bcdi_append_translations(const uint8_t *payload, size_t len, const rugp_json *pool_base,
                                    const rugp_json *entries, rugp_sb *rebuilt, rugp_err *err) {
    bcdi_append a;
    memset(&a, 0, sizeof a);
    rugp_pj_iter it = {NULL, 0, NULL};
    rugp_sb prefix, pool, target, controls, expected_controls, message;
    rugp_sb_init(&prefix);
    rugp_sb_init(&pool);
    rugp_sb_init(&target);
    rugp_sb_init(&controls);
    rugp_sb_init(&expected_controls);
    rugp_sb_init(&message);
    rugp_json *one = rugp_json_new_int(1), *count = NULL;
    int64_t base = 0;
    int status = -1;
    if (rugp_cvm_find_message_commands(payload, len, &a.commands, err) < 0) goto done;
    if (bcdi_pool_base(pool_base, &a.commands, len, &base, err) < 0 ||
        rugp_cvm_parse_direct_pool(payload, len, &a.commands, base, &a.layout, err) < 0)
        goto done;
    a.nonzero = (size_t *)rugp_xmalloc((a.commands.count ? a.commands.count : 1) * sizeof *a.nonzero);
    for (size_t i = 0, k = 0; i < a.commands.count; i++)
        if (a.commands.items[i].source_index || a.commands.items[i].translation_index) a.nonzero[k++] = i;
    rugp_sb_put(&prefix, payload, (size_t)base - 4);
    rugp_sb_put(&pool, payload + base, (size_t)(a.layout.end - (uint64_t)base));
    count = rugp_json_new_int((int64_t)a.commands.count);
    a.targets = NULL;
    if (rugp_pj_iter_of(entries, &it, err) < 0) goto done;
    a.targets = (bcdi_target *)rugp_xmalloc((it.len ? it.len : 1) * sizeof *a.targets);
    for (size_t e = 0; e < it.len; e++) {
        const rugp_json *entry = it.items[e];
        rugp_json *order, *value;
        int in_range = 0;
        if (rugp_pj_sub(entry, "command_order", &order, err) < 0 || rugp_pj_cmp_le_lt(one, order, 0, &in_range, err) < 0)
            goto done;
        if (in_range && rugp_pj_cmp_le_lt(order, count, 0, &in_range, err) < 0) goto done;
        if (!in_range) {
            rugp_fail(err, RUGP_E_VALUE, "target command order is outside the message stream");
            goto done;
        }
        if (rugp_pj_hashable(order, err) < 0) goto done;
        for (size_t t = 0; t < a.ntargets; t++) {
            if (rugp_pj_same(a.targets[t].order, order)) {
                rugp_fail(err, RUGP_E_VALUE, "duplicate target command");
                goto done;
            }
        }
        if (order->type == RUGP_JSON_FLOAT) {
            rugp_fail(err, RUGP_E_TYPE, "tuple indices must be integers or slices, not float");
            goto done;
        }
        size_t index = (size_t)((order->type == RUGP_JSON_BOOL ? order->u.boolean : order->u.integer.value) - 1);
        const rugp_cvm_command *command = &a.commands.items[index];
        size_t k = 0;
        while (k < a.layout.count && a.commands.items[a.nonzero[k]].object_offset != command->object_offset) k++;
        if (k == a.layout.count) {
            rugp_fail(err, RUGP_E_KEY, "%lld", (long long)command->object_offset);
            goto done;
        }
        const rugp_cvm_slot *source = &a.layout.slots[k][0], *translation = &a.layout.slots[k][1];
        char hex[65];
        int changed;
        if (rugp_pj_sub(entry, "command_offset", &value, err) < 0) goto done;
        changed = bcdi_ne_int(value, command->command_offset);
        if (!changed) {
            if (rugp_pj_sub(entry, "source_offset", &value, err) < 0) goto done;
            changed = bcdi_ne_int(value, source->offset + source->prefix_size);
        }
        if (!changed) {
            if (rugp_pj_sub(entry, "translation_offset", &value, err) < 0) goto done;
            changed = bcdi_ne_int(value, translation->offset + translation->prefix_size);
        }
        if (!changed) {
            rugp_sha256_hex_upper(payload + source->offset, source->raw_len, hex);
            if (rugp_pj_sub(entry, "source_slot_sha256", &value, err) < 0) goto done;
            changed = !rugp_pj_eq_str(value, hex);
        }
        if (!changed) {
            rugp_sha256_hex_upper(payload + translation->offset, translation->raw_len, hex);
            if (rugp_pj_sub(entry, "display_slot_sha256", &value, err) < 0) goto done;
            changed = !rugp_pj_eq_str(value, hex);
        }
        if (changed) {
            rugp_sb_puts(&message, "command ");
            rugp_py_str(&message, order);
            rugp_sb_puts(&message, ": source/display binding changed");
            rugp_fail_sb(err, RUGP_E_VALUE, &message);
            goto done;
        }
        target.len = 0;
        if (rugp_pj_sub(entry, "target_text", &value, err) < 0 || bcdi_decode_controls(value, &target, err) < 0) goto done;
        int visible = 0;
        size_t i = 0;
        controls.len = 0;
        while (i < target.len) {
            uint32_t c = rugp_wtf8_next(target.data, target.len, &i);
            if (rugp_uc_isprintable(c) && !rugp_uc_isspace(c)) visible = 1;
            if (c < 32) rugp_sb_putc(&controls, (char)c);
        }
        if (memchr(target.data, 0, target.len) || !visible) {
            rugp_fail(err, RUGP_E_VALUE, "target must contain visible text and no embedded NUL");
            goto done;
        }
        expected_controls.len = 0;
        bcdi_slot_controls(payload, translation, &expected_controls);
        if (controls.len != expected_controls.len ||
            (controls.len && memcmp(controls.data, expected_controls.data, controls.len) != 0)) {
            rugp_fail(err, RUGP_E_VALUE, "target changes the display control sequence");
            goto done;
        }
        size_t field = command->body_offset + 26;
        if (field + 4 > prefix.len) {
            rugp_fail(err, RUGP_E_VALUE, "command is not before pool");
            goto done;
        }
        uint64_t new_index = pool.len / 2;
        rugp_sb_putc(&target, '\0');
        uint16_t *units = NULL;
        size_t nunits = 0;
        if (crsa_vm_utf16_encode(target.data, target.len, &units, &nunits, err) < 0) goto done;
        bcdi_target *slot = &a.targets[a.ntargets];
        rugp_sb_init(&slot->raw);
        rugp_sb_put(&slot->raw, payload + translation->offset, translation->prefix_size);
        for (size_t u = 0; u < nunits; u++) {
            rugp_sb_putc(&slot->raw, (char)(units[u] & 0xFF));
            rugp_sb_putc(&slot->raw, (char)(units[u] >> 8));
        }
        free(units);
        if (new_index > 0xFFFFFFFFu) {
            rugp_sb_free(&slot->raw);
            rugp_fail(err, RUGP_E_STRUCT, "'I' format requires 0 <= number <= 4294967295");
            goto done;
        }
        rugp_sb_put(&pool, slot->raw.data, slot->raw.len);
        uint8_t *at = (uint8_t *)prefix.data + field;
        for (int b = 0; b < 4; b++) at[b] = (uint8_t)(new_index >> (8 * b));
        slot->order = order;
        slot->index = index;
        slot->new_index = (uint32_t)new_index;
        a.ntargets++;
    }
    /* rebuilt = prefix + <I len(pool)//2> + pool + payload[layout.end:] */
    rugp_sb_put(rebuilt, prefix.data, prefix.len);
    uint8_t declared[4];
    for (int b = 0; b < 4; b++) declared[b] = (uint8_t)((pool.len / 2) >> (8 * b));
    rugp_sb_put(rebuilt, declared, 4);
    rugp_sb_put(rebuilt, pool.data, pool.len);
    rugp_sb_put(rebuilt, payload + a.layout.end, (size_t)(len - a.layout.end));
    const uint8_t *r = (const uint8_t *)rebuilt->data;
    size_t rlen = rebuilt->len;
    if (rugp_cvm_find_message_commands(r, rlen, &a.after, err) < 0) goto done;
    if (a.after.count != a.commands.count) {
        rugp_fail(err, RUGP_E_VALUE, "command count changed");
        goto done;
    }
    for (size_t i = 0; i < a.commands.count; i++) {
        const rugp_cvm_command *before = &a.commands.items[i], *now = &a.after.items[i];
        const bcdi_target *patched = NULL;
        for (size_t t = 0; t < a.ntargets; t++)
            if (a.targets[t].index == i) patched = &a.targets[t];
        int same = before->object_offset == now->object_offset && before->body_offset == now->body_offset &&
                   before->end_offset == now->end_offset && before->has_class_reference == now->has_class_reference &&
                   (!before->has_class_reference || before->class_reference == now->class_reference);
        for (size_t at = before->body_offset; same && at < before->end_offset; at++) {
            uint8_t expected = payload[at];
            if (patched && at >= before->body_offset + 26 && at < before->body_offset + 30)
                expected = (uint8_t)(patched->new_index >> (8 * (at - before->body_offset - 26)));
            same = r[at] == expected;
        }
        if (!same) {
            rugp_fail(err, RUGP_E_VALUE, "command metadata changed at %llu", (unsigned long long)(i + 1));
            goto done;
        }
    }
    if (rugp_cvm_parse_direct_pool(r, rlen, &a.after, base, &a.after_layout, err) < 0) goto done;
    for (size_t k = 0; k < a.layout.count && k < a.after_layout.count; k++) {
        const rugp_cvm_slot *old_source = &a.layout.slots[k][0], *old_translation = &a.layout.slots[k][1];
        const rugp_cvm_slot *new_source = &a.after_layout.slots[k][0], *new_translation = &a.after_layout.slots[k][1];
        const uint8_t *expected = payload + old_translation->offset;
        size_t expected_len = old_translation->raw_len;
        for (size_t t = 0; t < a.ntargets; t++) {
            if (a.targets[t].index == a.nonzero[k]) {
                expected = (const uint8_t *)a.targets[t].raw.data;
                expected_len = a.targets[t].raw.len;
            }
        }
        if (!bcdi_slot_equal(r, new_source, payload, old_source) || new_translation->raw_len != expected_len ||
            memcmp(r + new_translation->offset, expected, expected_len) != 0) {
            rugp_fail(err, RUGP_E_VALUE, "source or translation readback mismatch");
            goto done;
        }
    }
    if (memcmp(r + base, payload + base, (size_t)(a.layout.end - (uint64_t)base)) != 0) {
        rugp_fail(err, RUGP_E_VALUE, "original pool changed");
        goto done;
    }
    if (rlen - a.after_layout.end != len - a.layout.end ||
        memcmp(r + a.after_layout.end, payload + a.layout.end, (size_t)(len - a.layout.end)) != 0) {
        rugp_fail(err, RUGP_E_VALUE, "suffix changed");
        goto done;
    }
    status = 0;
done:
    rugp_pj_iter_free(&it);
    rugp_json_free(one);
    if (count) rugp_json_free(count);
    rugp_sb_free(&prefix);
    rugp_sb_free(&pool);
    rugp_sb_free(&target);
    rugp_sb_free(&controls);
    rugp_sb_free(&expected_controls);
    rugp_sb_free(&message);
    bcdi_append_free(&a);
    return status;
}

/* ---------- build ---------- */

typedef struct bcdi_state {
    char *source, *base, *output;
    rugp_sb base_bytes, built_bytes, rebuilt, record, encrypted, plain, compatible;
    rugp_crsa_record original, actual;
    rugp_ruo_redirect *inherited, *after;
    size_t inherited_count, after_count;
    bcdi_unit unit;
    rugp_pyint key;
    rugp_json *report;
} bcdi_state;

static void bcdi_free(bcdi_state *s) {
    free(s->source);
    free(s->base);
    free(s->output);
    rugp_sb_free(&s->base_bytes);
    rugp_sb_free(&s->built_bytes);
    rugp_sb_free(&s->rebuilt);
    rugp_sb_free(&s->record);
    rugp_sb_free(&s->encrypted);
    rugp_sb_free(&s->plain);
    rugp_sb_free(&s->compatible);
    rugp_crsa_record_free(&s->original);
    rugp_crsa_record_free(&s->actual);
    free(s->inherited);
    free(s->after);
    rugp_pyint_free(&s->unit.i);
    rugp_pyint_free(&s->key);
    if (s->report) rugp_json_free(s->report);
}

static int bcdi_resolve(const char *arg, char **out, rugp_err *err) {
    char *display = rugp_path_display(arg);
    int status = rugp_resolve_py(display, 0, out, err);
    free(display);
    return status;
}

/* path.read_bytes() into an empty buffer sized from stat, so a large RUO is held once rather than in a
 * doubling buffer. Errors come from rugp_read_file_py exactly as before. */
static int bcdi_read_whole(const char *path, rugp_sb *out, rugp_err *err) {
    rugp_stat_info info;
    rugp_err ignored = RUGP_ERR_INIT;
    if (!out->data && rugp_stat_py(path, &info, &ignored) == 0 && info.size > 0 &&
        (uint64_t)info.size < SIZE_MAX / 2) {
        /* exact capacity: rugp_sb_reserve would round up to a power of two */
        out->cap = (size_t)info.size + 1;
        out->data = (char *)rugp_xmalloc(out->cap);
        out->len = 0;
        out->data[0] = '\0';
    }
    rugp_err_clear(&ignored);
    return rugp_read_file_py(path, out, err);
}

/* base_ruo.read_bytes() != base_bytes, compared in chunks instead of reading the base a third time. */
static int bcdi_base_unchanged(const char *path, const rugp_sb *base_bytes, int *same, rugp_err *err) {
    FILE *file = rugp_fopen(path, "rb");
    if (!file) return rugp_oserror_errno(err, errno, path);
    enum { CHUNK = 1 << 20 };
    char *buffer = (char *)rugp_xmalloc(CHUNK);
    size_t offset = 0, n;
    *same = 1;
    while ((n = fread(buffer, 1, CHUNK, file)) > 0) {
        if (*same && (n > base_bytes->len - offset || memcmp(buffer, base_bytes->data + offset, n) != 0)) *same = 0;
        offset += n <= base_bytes->len - offset ? n : base_bytes->len - offset;
    }
    int failed = ferror(file);
    int saved = errno;
    fclose(file);
    free(buffer);
    if (failed) return rugp_oserror_errno(err, saved ? saved : EIO, NULL);
    if (offset != base_bytes->len) *same = 0;
    return 0;
}

/* read_crsa_record(path, decode_extent_offset(raw, unit_size)) */
static int bcdi_read_routed(const char *path, const bcdi_unit *u, uint32_t raw, rugp_crsa_record *record, rugp_err *err) {
    rugp_json *offset;
    if (bcdi_decode_offset(u, raw, &offset, err) < 0) return -1;
    int status = crsa_vm_read_record_at(path, offset, record, err);
    rugp_json_free(offset);
    return status;
}

/* The redirect dict lookup by_key[source]: the last row with that source offset. */
static const rugp_ruo_redirect *bcdi_by_key(const rugp_ruo_redirect *rows, size_t count, const rugp_pyint *key) {
    const rugp_ruo_redirect *found = NULL;
    for (size_t i = 0; i < count; i++)
        if (rugp_pyint_cmp_i64(key, rows[i].source_raw_offset) == 0) found = &rows[i];
    return found;
}

static int bcdi_key_error(const rugp_pyint *key, rugp_err *err) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_pyint_format(&sb, key, 0);
    return rugp_fail_sb(err, RUGP_E_KEY, &sb);
}

/* build_ruo(output, unit_size, [(key, record)], base_ruo=base_ruo) */
static int bcdi_build_ruo(bcdi_state *s, rugp_err *err) {
    const bcdi_unit *u = &s->unit;
    if (bcdi_unit_positive(u, RUGP_E_VALUE, "unit size must be positive", err) < 0) return -1;
    if (u->kind == BCDI_FLOAT && isnan(u->f))
        return rugp_fail(err, RUGP_E_VALUE, "data offset must be non-negative and aligned to unit size");
    int too_large = u->kind == BCDI_INT && rugp_pyint_cmp_i64(&u->i, RUGP_BCDI_MAX_UNIT) > 0;
    if (u->kind == BCDI_FLOAT || too_large) {
        /* Python reads the base again, then fails padding the first record. */
        uint64_t table_offset;
        rugp_ruo_redirect *rows = NULL;
        size_t n = 0;
        if (bcdi_read_footer(s->base, u, &table_offset, &rows, &n, err) < 0) return -1;
        free(rows);
        rugp_sb again;
        rugp_sb_init(&again);
        int status = rugp_read_file_py(s->base, &again, err);
        rugp_sb_free(&again);
        if (status < 0) return -1;
        if (u->kind == BCDI_FLOAT)
            return rugp_fail(err, RUGP_E_TYPE, "can't multiply sequence by non-int of type 'float'");
        if (u->i.mag) return rugp_fail(err, RUGP_E_OVERFLOW, "cannot fit 'int' into an index-sized integer");
        return rugp_fail(err, RUGP_E_MEMORY, "%s", "");
    }
    rugp_ruo_replacement replacement;
    replacement.key = s->key;
    replacement.record = (const uint8_t *)s->record.data;
    replacement.size = s->record.len;
    if (rugp_ruo_build(s->output, (uint64_t)u->i.small, &replacement, 1, s->base, &s->report, err) < 0) return -1;
    if (u->value->type == RUGP_JSON_BOOL) rugp_json_obj_set(s->report, "unit_size", rugp_json_new_bool(1));
    return 0;
}

/* sha(json.dumps(spec, ensure_ascii=False, sort_keys=True).encode("utf-8")) */
static int bcdi_spec_digest(const rugp_json *spec, char hex[65], rugp_err *err) {
    rugp_sb text;
    rugp_sb_init(&text);
    rugp_json_dump_opts opts = {0, 1, -1};
    rugp_json_dump(&text, spec, &opts);
    int status = rugp_py_utf8_encodable(text.data ? text.data : "", text.len, 0, err);
    if (status == 0) rugp_sha256_hex_upper(text.data ? text.data : "", text.len, hex);
    rugp_sb_free(&text);
    return status;
}

static rugp_json *bcdi_validation(size_t inherited) {
    static const char *const names[] = {"identity_reencode",
                                        "strict_all_checksums",
                                        "compatible_plaintext_readback",
                                        "all_vm_commands_reparsed",
                                        "only_target_translation_indices_changed",
                                        "original_pool_preserved",
                                        "all_source_slots_preserved",
                                        "unrelated_display_slots_preserved",
                                        "object_suffix_preserved",
                                        "all_inherited_routes_preserved"};
    rugp_json *validation = rugp_json_new_object();
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        rugp_json_obj_set(validation, names[i], rugp_json_new_bool(1));
    rugp_json_obj_set(validation, "inherited_routes", rugp_json_new_int((int64_t)inherited));
    rugp_json_obj_set(validation, "runtime_tested", rugp_json_new_bool(0));
    rugp_json_obj_set(validation, "installed", rugp_json_new_bool(0));
    return validation;
}

static int bcdi_build(bcdi_state *s, const rugp_json *spec, const char *source_arg, const char *base_arg,
                      const char *output_arg, rugp_err *err) {
    rugp_json *value, *value2;
    char hex[65];
    if (rugp_pj_get(spec, "status", &value, err) < 0) return -1;
    if (value && rugp_pj_eq_str(value, "superseded"))
        return rugp_fail(err, RUGP_E_VALUE, "increment superseded; use its reviewed native-field replacement");
    if (bcdi_resolve(source_arg, &s->source, err) < 0 || bcdi_resolve(base_arg, &s->base, err) < 0 ||
        bcdi_resolve(output_arg, &s->output, err) < 0)
        return -1;
    int exists = rugp_exists_py(s->output, err);
    if (exists < 0) return -1;
    if (exists || rugp_path_equal(s->output, s->source) || rugp_path_equal(s->output, s->base))
        return rugp_fail(err, RUGP_E_VALUE, "output must be a new file distinct from inputs");
    if (bcdi_read_whole(s->base, &s->base_bytes, err) < 0) return -1;
    rugp_sha256_hex_upper(s->base_bytes.data ? s->base_bytes.data : "", s->base_bytes.len, hex);
    if (rugp_pj_sub(spec, "base_ruo_sha256", &value, err) < 0) return -1;
    if (!rugp_pj_eq_str(value, hex))
        return rugp_fail(err, RUGP_E_VALUE, "base RUO has changed; reconcile against current routes first");
    uint64_t table_offset = 0;
    if (rugp_pj_sub(spec, "unit_size", &value, err) < 0) return -1;
    bcdi_unit_init(&s->unit, value);
    if (bcdi_read_footer(s->base, &s->unit, &table_offset, &s->inherited, &s->inherited_count, err) < 0) return -1;
    if (rugp_pj_sub(spec, "source_raw_key", &value, err) < 0 || rugp_pj_int_base0(value, &s->key, err) < 0) return -1;
    uint32_t key_low = rugp_pyint_low_u32(&s->key);
    rugp_json *logical = rugp_json_get(spec, "source_logical_byte_offset");
    if (logical) {
        rugp_json *decoded;
        if (bcdi_decode_offset(&s->unit, key_low, &decoded, err) < 0) return -1;
        int same = rugp_pj_eq(decoded, logical);
        rugp_json_free(decoded);
        if (!same) return rugp_fail(err, RUGP_E_VALUE, "route key does not decode to the declared logical source offset");
    }
    const rugp_ruo_redirect *routed = NULL;
    for (size_t i = 0; i < s->inherited_count && !routed; i++)
        if (rugp_pyint_cmp_i64(&s->key, s->inherited[i].source_raw_offset) == 0) routed = &s->inherited[i];
    if (routed) {
        if (bcdi_read_routed(s->base, &s->unit, routed->ruo_raw_offset, &s->original, err) < 0) return -1;
    } else {
        if (rugp_pj_sub(spec, "block_offset", &value, err) < 0 ||
            crsa_vm_read_record_at(s->source, value, &s->original, err) < 0)
            return -1;
    }
    rugp_sha256_hex_upper(s->original.record.data, s->original.record.len, hex);
    if (rugp_pj_sub(spec, "effective_record_sha256", &value, err) < 0) return -1;
    if (!rugp_pj_eq_str(value, hex))
        return rugp_fail(err, RUGP_E_VALUE, "effective CRsa has changed; cannot overwrite a newer translation");
    if (rugp_pj_sub(spec, "pool_base", &value, err) < 0 || rugp_pj_sub(spec, "entries", &value2, err) < 0) return -1;
    if (bcdi_append_translations((const uint8_t *)s->original.plaintext.data, s->original.plaintext.len, value, value2,
                                 &s->rebuilt, err) < 0)
        return -1;
    if (crsa_vm_identity_check(&s->original, err) < 0) return -1;
    const uint8_t *template_header = (const uint8_t *)s->original.record.data + RUGP_CRSA_HEADER_SIZE;
    if (rugp_crsa_encode_encrypted((const uint8_t *)s->rebuilt.data, s->rebuilt.len, RUGP_RIO_KEY, template_header,
                                   &s->encrypted, err) < 0)
        return -1;
    size_t consumed = 0;
    if (rugp_crsa_decode_encrypted((const uint8_t *)s->encrypted.data, s->encrypted.len, RUGP_RIO_KEY, &s->plain,
                                   &consumed, err) < 0)
        return -1;
    if (s->plain.len != s->rebuilt.len || memcmp(s->plain.data, s->rebuilt.data, s->rebuilt.len) != 0 ||
        consumed != s->encrypted.len)
        return rugp_fail(err, RUGP_E_VALUE, "strict encrypted readback mismatch");
    if (rugp_rio_decode_encrypted_block((const uint8_t *)s->encrypted.data, s->encrypted.len, RUGP_RIO_KEY,
                                        &s->compatible, &consumed, err) < 0)
        return -1;
    if (s->compatible.len != s->rebuilt.len || memcmp(s->compatible.data, s->rebuilt.data, s->rebuilt.len) != 0)
        return rugp_fail(err, RUGP_E_VALUE, "independent compatible reader mismatch");
    rugp_sb_put(&s->record, s->original.header, RUGP_CRSA_HEADER_SIZE);
    rugp_sb_put(&s->record, s->encrypted.data, s->encrypted.len);
    if (bcdi_build_ruo(s, err) < 0) return -1;
    if (bcdi_spec_digest(spec, hex, err) < 0) return -1;
    rugp_json_obj_set(s->report, "increment_spec_sha256", rugp_json_new_str(hex));
    rugp_json *ids = rugp_json_new_array();
    rugp_json_obj_set(s->report, "target_ids", ids);
    rugp_pj_iter it;
    if (rugp_pj_sub(spec, "entries", &value, err) < 0 || rugp_pj_iter_of(value, &it, err) < 0) return -1;
    for (size_t i = 0; i < it.len; i++) {
        if (rugp_pj_sub(it.items[i], "stable_id", &value, err) < 0) {
            rugp_pj_iter_free(&it);
            return -1;
        }
        rugp_json_arr_push(ids, rugp_pj_copy(value));
    }
    rugp_pj_iter_free(&it);
    if (bcdi_read_footer(s->output, &s->unit, &table_offset, &s->after, &s->after_count, err) < 0 ||
        bcdi_read_whole(s->output, &s->built_bytes, err) < 0)
        return -1;
    uint64_t unit = (uint64_t)s->unit.i.small;
    for (size_t i = 0; i < s->inherited_count; i++) {
        const rugp_ruo_redirect *route = &s->inherited[i];
        if (rugp_pyint_cmp_i64(&s->key, route->source_raw_offset) == 0) continue;
        rugp_pyint source = RUGP_PYINT_INIT;
        rugp_pyint_set_i64(&source, route->source_raw_offset);
        const rugp_ruo_redirect *now = bcdi_by_key(s->after, s->after_count, &source);
        if (!now) {
            bcdi_key_error(&source, err);
            rugp_pyint_free(&source);
            return -1;
        }
        rugp_pyint_free(&source);
        if (now->ruo_raw_offset != route->ruo_raw_offset || now->replacement_raw_size != route->replacement_raw_size)
            return rugp_fail(err, RUGP_E_VALUE, "inherited route metadata changed");
        uint64_t start = rugp_rio_decode_extent_offset(route->ruo_raw_offset, unit);
        uint64_t end = start + rugp_rio_decode_extent_size(route->replacement_raw_size);
        size_t a0 = start < s->built_bytes.len ? (size_t)start : s->built_bytes.len;
        size_t a1 = end < s->built_bytes.len ? (size_t)end : s->built_bytes.len;
        size_t b0 = start < s->base_bytes.len ? (size_t)start : s->base_bytes.len;
        size_t b1 = end < s->base_bytes.len ? (size_t)end : s->base_bytes.len;
        if (a1 < a0) a1 = a0;
        if (b1 < b0) b1 = b0;
        if (a1 - a0 != b1 - b0 || (a1 > a0 && memcmp(s->built_bytes.data + a0, s->base_bytes.data + b0, a1 - a0) != 0))
            return rugp_fail(err, RUGP_E_VALUE, "inherited route bytes changed");
    }
    rugp_sb_free(&s->built_bytes); /* only the inherited-route comparison needs the whole output */
    const rugp_ruo_redirect *target = bcdi_by_key(s->after, s->after_count, &s->key);
    if (!target) return bcdi_key_error(&s->key, err);
    if (rugp_crsa_read_record(s->output, (int64_t)rugp_rio_decode_extent_offset(target->ruo_raw_offset, unit),
                              &s->actual, err) < 0)
        return -1;
    if (s->actual.record.len != s->record.len || memcmp(s->actual.record.data, s->record.data, s->record.len) != 0 ||
        rugp_rio_decode_extent_size(target->replacement_raw_size) != s->record.len)
        return rugp_fail(err, RUGP_E_VALUE, "RUO CRsa extent/readback mismatch");
    int same;
    if (bcdi_base_unchanged(s->base, &s->base_bytes, &same, err) < 0) return -1;
    if (!same) return rugp_fail(err, RUGP_E_VALUE, "base changed during build");
    rugp_json_obj_set(s->report, "validation", bcdi_validation(s->inherited_count));
    return 0;
}

int rugp_cmd_build_crsa_display_increment(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_STORE, "--spec", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--source", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--base-ruo", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--output", NULL, 1, NULL, NULL, NULL},
    };
    rugp_argparser parser = {RUGP_BCDI_PROG, "Build a hash-bound cumulative RUO from reviewed display-slot increments.",
                             specs, sizeof specs / sizeof specs[0], NULL};
    int status = 0;
    if (rugp_args_parse(&parser, argc - 1, argv + 1, &status)) {
        rugp_args_free(&parser);
        return status;
    }
    rugp_arg_value *v = parser.values;
    rugp_err err = RUGP_ERR_INIT;
    rugp_sb text, out;
    rugp_sb_init(&text);
    rugp_sb_init(&out);
    rugp_json *spec = NULL;
    bcdi_state state;
    memset(&state, 0, sizeof state);
    int exit_code = 1;
    char *spec_path = rugp_path_display(v[0].value);
    if (rugp_read_text_utf8_py(spec_path, &text, &err) < 0 ||
        rugp_json_parse(text.data ? text.data : "", text.len, &spec, &err) < 0 ||
        bcdi_build(&state, spec, v[1].value, v[2].value, v[3].value, &err) < 0) {
        exit_code = rugp_uncaught(RUGP_BCDI_PROG, &err);
        goto done;
    }
    /* args.output.with_suffix(args.output.suffix + ".json") */
    char *display = rugp_path_display(v[3].value);
    char *report_path = rugp_strprintf("%s.json", display);
    free(display);
    rugp_json_dump_opts pretty = {0, 0, 2};
    rugp_json_dump(&out, state.report, &pretty);
    status = rugp_write_text_py(report_path, out.data ? out.data : "", out.len, &err);
    free(report_path);
    if (status < 0) {
        exit_code = rugp_uncaught(RUGP_BCDI_PROG, &err);
        goto done;
    }
    rugp_json *summary = rugp_json_new_object();
    rugp_json_obj_set(summary, "sha256", rugp_pj_copy(rugp_json_get(state.report, "file_sha256")));
    rugp_json_obj_set(summary, "routes", rugp_pj_copy(rugp_json_get(state.report, "redirect_count")));
    rugp_json_obj_set(summary, "validation", rugp_pj_copy(rugp_json_get(state.report, "validation")));
    rugp_sb line;
    rugp_sb_init(&line);
    rugp_json_dump_opts compact = {1, 0, -1};
    rugp_json_dump(&line, summary, &compact);
    rugp_sb_putc(&line, '\n');
    rugp_io_write(RUGP_STDOUT, line.data, line.len);
    rugp_sb_free(&line);
    rugp_json_free(summary);
    exit_code = 0;
done:
    free(spec_path);
    if (spec) rugp_json_free(spec);
    bcdi_free(&state);
    rugp_sb_free(&text);
    rugp_sb_free(&out);
    rugp_err_clear(&err);
    rugp_args_free(&parser);
    return exit_code;
}
