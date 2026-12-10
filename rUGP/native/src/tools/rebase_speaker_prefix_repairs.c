/* rebase-speaker-prefix-repairs: port of
 * rUGP/tools/text/rebase_speaker_prefix_repairs.py (rebase_delimiters and
 * rebind_entries) behind a small command line, because the Python module has
 * none. The reference command line used for comparison is
 * verify/writeback/pyref/rebase_speaker_prefix_repairs_cli.py:
 *
 *   --record-file PATH   RIO volume or RUO holding the CRsa record
 *   --block-offset N     record offset (int(N, 0))
 *   --game GAME          pf or pm
 *   --entries PATH       reviewed entries (a JSON list)
 *   --output PATH        new JSON file for the rebound entries
 *
 * It prints {"entries": ..., "rebound": ..., "payload_sha256": ...}. Nothing is
 * caught: failures exit 1 with one internal-error line.
 *
 * The two regular expressions of the module are matched by hand on code
 * points (re.S, fullmatch); see rspr_malformed and rspr_normal.
 */
#include "../../include/rugp/args.h"
#include "../../include/rugp/fileio.h"
#include "../../include/rugp/io.h"
#include "../../include/rugp/json.h"
#include "../../include/rugp/path.h"
#include "../../include/rugp/pyjson.h"
#include "../../include/rugp/utf.h"
#include "../rio/crsa.h"
#include "../rio/crsa_vm_edit.h"
#include "../rio/crsa_vm_fields.h"
#include "../rio/crsa_vm_stream.h"

#define RUGP_RSPR_PROG "rebase_speaker_prefix_repairs.py"

/* ---------- code-point strings ---------- */

typedef struct rspr_text {
    uint32_t *c;
    size_t n;
} rspr_text;

static void rspr_push(rspr_text *t, uint32_t c) {
    t->c = (uint32_t *)rugp_xrealloc(t->c, (t->n + 1) * sizeof *t->c);
    t->c[t->n++] = c;
}

static void rspr_append(rspr_text *t, const uint32_t *c, size_t n) {
    for (size_t i = 0; i < n; i++) rspr_push(t, c[i]);
}

static void rspr_from_wtf8(rspr_text *t, const char *text, size_t len) {
    size_t i = 0;
    while (i < len) rspr_push(t, rugp_wtf8_next(text, len, &i));
}

static void rspr_from_u16(rspr_text *t, const uint16_t *units, size_t n) {
    for (size_t i = 0; i < n; i++) {
        uint32_t c = units[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && units[i + 1] >= 0xDC00 && units[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (units[i + 1] - 0xDC00);
            i++;
        }
        rspr_push(t, c);
    }
}

static void rspr_to_wtf8(const rspr_text *t, rugp_sb *out) {
    for (size_t i = 0; i < t->n; i++) rugp_utf8_append(out, t->c[i]);
}

static int rspr_equal(const uint32_t *a, size_t an, const uint32_t *b, size_t bn) {
    return an == bn && (an == 0 || memcmp(a, b, an * sizeof *a) == 0);
}

static int rspr_ctl(uint32_t c) {
    return c >= 0x01 && c <= 0x1F;
}

/* text.replace("\x03", "").replace("\n", "") */
static void rspr_without_layout(const rspr_text *t, rspr_text *out) {
    for (size_t i = 0; i < t->n; i++)
        if (t->c[i] != 0x03 && t->c[i] != 0x0A) rspr_push(out, t->c[i]);
}

typedef struct rspr_match {
    size_t start[4], end[4];
} rspr_match;

#define RSPR_OPEN_LENTICULAR 0x3010u  /* 【 */
#define RSPR_CLOSE_LENTICULAR 0x3011u /* 】 */
#define RSPR_OPEN_CORNER 0x300Cu      /* 「 */
#define RSPR_CLOSE_CORNER 0x300Du     /* 」 */

/* the last `close` with only controls after it, or n when there is none */
static size_t rspr_last_close(const rspr_text *s, uint32_t close) {
    size_t c = s->n;
    while (c > 0 && rspr_ctl(s->c[c - 1])) c--;
    if (c == 0 || s->c[c - 1] != close) return s->n;
    return c - 1;
}

/* MALFORMED = ^([\x01-\x1f]*)([^【】「」\r\n]+)【(.*)】([\x01-\x1f]*)$ (re.S, fullmatch).
 * Group 1 backtracks from the longest control run; group 2 must stop at a 【;
 * group 3 ends at the last 】 that only controls follow. */
static int rspr_malformed(const rspr_text *s, rspr_match *m) {
    size_t lead = 0;
    while (lead < s->n && rspr_ctl(s->c[lead])) lead++;
    size_t a = lead + 1, b = 0;
    int found = 0;
    while (a-- > 0 && !found) {
        b = a;
        while (b < s->n) {
            uint32_t c = s->c[b];
            if (c == RSPR_OPEN_LENTICULAR || c == RSPR_CLOSE_LENTICULAR || c == RSPR_OPEN_CORNER || c == RSPR_CLOSE_CORNER ||
                c == '\r' || c == '\n')
                break;
            b++;
        }
        found = b > a && b < s->n && s->c[b] == RSPR_OPEN_LENTICULAR;
        if (found) break;
    }
    if (!found) return 0;
    size_t c = rspr_last_close(s, RSPR_CLOSE_LENTICULAR);
    if (c == s->n || c < b + 1) return 0;
    m->start[0] = 0, m->end[0] = a;
    m->start[1] = a, m->end[1] = b;
    m->start[2] = b + 1, m->end[2] = c;
    m->start[3] = c + 1, m->end[3] = s->n;
    return 1;
}

/* NORMAL = ^([\x01-\x1f]*)【([^】]+)】「(.*)」([\x01-\x1f]*)$ (re.S, fullmatch). */
static int rspr_normal(const rspr_text *s, rspr_match *m) {
    size_t lead = 0;
    while (lead < s->n && rspr_ctl(s->c[lead])) lead++;
    if (lead >= s->n || s->c[lead] != RSPR_OPEN_LENTICULAR) return 0;
    size_t d = lead + 1;
    while (d < s->n && s->c[d] != RSPR_CLOSE_LENTICULAR) d++;
    if (d >= s->n || d < lead + 2 || d + 1 >= s->n || s->c[d + 1] != RSPR_OPEN_CORNER) return 0;
    size_t e = rspr_last_close(s, RSPR_CLOSE_CORNER);
    if (e == s->n || e < d + 2) return 0;
    m->start[0] = 0, m->end[0] = lead;
    m->start[1] = lead + 1, m->end[1] = d;
    m->start[2] = d + 2, m->end[2] = e;
    m->start[3] = e + 1, m->end[3] = s->n;
    return 1;
}

static void rspr_group(rspr_text *out, const rspr_text *s, const rspr_match *m, int group) {
    rspr_append(out, s->c + m->start[group - 1], m->end[group - 1] - m->start[group - 1]);
}

static int rspr_group_equal(const rspr_text *a, const rspr_match *ma, int ga, const rspr_text *b, const rspr_match *mb, int gb) {
    return rspr_equal(a->c + ma->start[ga - 1], ma->end[ga - 1] - ma->start[ga - 1], b->c + mb->start[gb - 1],
                      mb->end[gb - 1] - mb->start[gb - 1]);
}

static int rspr_no_replace(const rugp_json *value, rugp_err *err) {
    return rugp_fail(err, RUGP_E_ATTRIBUTE, "'%s' object has no attribute 'replace'", rugp_py_type_name(value));
}

/* rebase_delimiters(current, before, target); current is display.text (NULL for None). */
static int rspr_rebase(const rspr_text *current, const rugp_json *before_json, const rugp_json *target_json, rspr_text *out,
                       rugp_err *err) {
    if (!current) return rspr_no_replace(NULL, err);
    if (!target_json || target_json->type != RUGP_JSON_STRING) return rspr_no_replace(target_json, err);
    rspr_text bare_current = {NULL, 0}, bare_target = {NULL, 0}, bare_before = {NULL, 0};
    rspr_text target = {NULL, 0}, before = {NULL, 0}, expected = {NULL, 0};
    int status = -1;
    rspr_from_wtf8(&target, target_json->u.string.data, target_json->u.string.len);
    rspr_without_layout(current, &bare_current);
    rspr_without_layout(&target, &bare_target);
    if (rspr_equal(bare_current.c, bare_current.n, bare_target.c, bare_target.n)) {
        rspr_append(out, current->c, current->n);
        status = 0;
        goto done;
    }
    if (!before_json || before_json->type != RUGP_JSON_STRING) {
        rspr_no_replace(before_json, err);
        goto done;
    }
    rspr_from_wtf8(&before, before_json->u.string.data, before_json->u.string.len);
    rspr_without_layout(&before, &bare_before);
    if (!rspr_equal(bare_current.c, bare_current.n, bare_before.c, bare_before.n)) {
        rugp_fail(err, RUGP_E_VALUE, "wording or non-layout controls changed; review speaker repair again");
        goto done;
    }
    rspr_match desired, old, now;
    if (!rspr_normal(&target, &desired)) {
        rugp_fail(err, RUGP_E_VALUE, "reviewed target has no native speaker prefix");
        goto done;
    }
    int has_old = rspr_malformed(&before, &old);
    int has_now = rspr_malformed(current, &now);
    if (has_old) {
        int changed = !has_now || !rspr_group_equal(&before, &old, 2, &target, &desired, 2);
        if (!changed) {
            rspr_group(&expected, &before, &old, 1);
            rspr_group(&expected, &before, &old, 2);
            rspr_push(&expected, RSPR_OPEN_LENTICULAR);
            rspr_group(&expected, &target, &desired, 3);
            rspr_push(&expected, RSPR_CLOSE_LENTICULAR);
            rspr_group(&expected, &before, &old, 4);
            changed = !rspr_equal(before.c, before.n, expected.c, expected.n);
        }
        if (changed) {
            rugp_fail(err, RUGP_E_VALUE, "speaker repair changes more than delimiters");
            goto done;
        }
        rspr_group(out, current, &now, 1);
        rspr_push(out, RSPR_OPEN_LENTICULAR);
        rspr_group(out, current, &now, 2);
        rspr_push(out, RSPR_CLOSE_LENTICULAR);
        rspr_push(out, RSPR_OPEN_CORNER);
        rspr_group(out, current, &now, 3);
        rspr_push(out, RSPR_CLOSE_CORNER);
        rspr_group(out, current, &now, 4);
        status = 0;
        goto done;
    }
    rspr_group(&expected, &target, &desired, 1);
    rspr_group(&expected, &target, &desired, 3);
    rspr_group(&expected, &target, &desired, 4);
    if (!rspr_equal(before.c, before.n, expected.c, expected.n)) {
        rugp_fail(err, RUGP_E_VALUE, "missing-prefix repair changes the body");
        goto done;
    }
    /* lead = re.match(r"^[\x01-\x1f]*", current)[0]; tail = re.search(r"[\x01-\x1f]*$", current)[0] */
    size_t lead = 0, tail = 0;
    while (lead < current->n && rspr_ctl(current->c[lead])) lead++;
    while (tail < current->n && rspr_ctl(current->c[current->n - 1 - tail])) tail++;
    size_t stop = tail ? current->n - tail : current->n;
    rspr_append(out, current->c, lead);
    rspr_push(out, RSPR_OPEN_LENTICULAR);
    rspr_group(out, &target, &desired, 2);
    rspr_push(out, RSPR_CLOSE_LENTICULAR);
    rspr_push(out, RSPR_OPEN_CORNER);
    if (stop > lead) rspr_append(out, current->c + lead, stop - lead);
    rspr_push(out, RSPR_CLOSE_CORNER);
    rspr_append(out, current->c + current->n - tail, tail);
    status = 0;
done:
    free(bare_current.c);
    free(bare_target.c);
    free(bare_before.c);
    free(target.c);
    free(before.c);
    free(expected.c);
    return status;
}

/* ---------- rebind_entries ---------- */

static const crsa_vm_field_ref *rspr_message_ref(const crsa_vm_inventory *inv, size_t order, int language) {
    const crsa_vm_field_ref *found = NULL;
    for (size_t i = 0; i < inv->ref_count; i++)
        if (inv->refs[i].command_order == order && inv->refs[i].language == language && inv->refs[i].role == 0)
            found = &inv->refs[i];
    return found;
}

/* parsed["commands"][value - 1] */
static int rspr_command_index(const rugp_json *value, size_t count, size_t *index, rugp_err *err) {
    rugp_json_type type = value ? value->type : RUGP_JSON_NULL;
    if (type != RUGP_JSON_BOOL && type != RUGP_JSON_INT && type != RUGP_JSON_FLOAT)
        return rugp_fail(err, RUGP_E_TYPE, "unsupported operand type(s) for -: '%s' and 'int'", rugp_py_type_name(value));
    if (type == RUGP_JSON_FLOAT) return rugp_fail(err, RUGP_E_TYPE, "list indices must be integers or slices, not float");
    int64_t position;
    if (type == RUGP_JSON_BOOL) {
        position = value->u.boolean ? 0 : -1;
    } else if (value->u.integer.big) {
        /* value - 1 needs more than 64 bits, except 2**63 - 1, which is out of range */
        if (strcmp(value->u.integer.big, "9223372036854775808") == 0)
            return rugp_fail(err, RUGP_E_INDEX, "list index out of range");
        return rugp_fail(err, RUGP_E_INDEX, "cannot fit 'int' into an index-sized integer");
    } else if (value->u.integer.value == INT64_MIN) {
        return rugp_fail(err, RUGP_E_INDEX, "cannot fit 'int' into an index-sized integer");
    } else {
        position = value->u.integer.value - 1;
    }
    if (position < -(int64_t)count || position >= (int64_t)count) return rugp_fail(err, RUGP_E_INDEX, "list index out of range");
    *index = (size_t)(position < 0 ? position + (int64_t)count : position);
    return 0;
}

static int rspr_rebind(const uint8_t *payload, size_t size, const char *game, const rugp_json *reviewed, rugp_json *result,
                       rugp_err *err) {
    crsa_vm_parsed parsed;
    if (crsa_vm_parse(payload, size, game, &parsed, err) < 0) return -1;
    crsa_vm_inventory inv;
    if (crsa_vm_inventory_build(payload, size, parsed.messages, parsed.message_count, parsed.pool_base, &inv, err) < 0) {
        crsa_vm_parsed_free(&parsed);
        return -1;
    }
    size_t *message_order_of = (size_t *)rugp_xcalloc(parsed.info_count + 1, sizeof *message_order_of);
    for (size_t i = 0, m = 0; i < parsed.info_count; i++)
        if (parsed.infos[i].is_msg3) message_order_of[i] = ++m;
    rugp_pj_iter it;
    int status = rugp_pj_iter_of(reviewed, &it, err);
    for (size_t i = 0; status == 0 && i < it.len; i++) {
        const rugp_json *entry = it.items[i];
        rugp_json *order_value, *value, *before, *target_json;
        size_t index = 0;
        status = -1;
        if (rugp_pj_sub(entry, "command_order", &order_value, err) < 0 ||
            rspr_command_index(order_value, parsed.info_count, &index, err) < 0)
            break;
        const crsa_vm_command_info *command = &parsed.infos[index];
        int changed = !command->is_msg3;
        if (!changed) {
            if (rugp_pj_sub(entry, "command_target", &value, err) < 0) break;
            changed = !rugp_json_eq_int(value, command->target);
        }
        if (changed) {
            rugp_fail(err, RUGP_E_VALUE, "native command identity changed");
            break;
        }
        /* orders[entry["command_order"]]: the key is the command's own 1-based order */
        int64_t key = order_value->type == RUGP_JSON_BOOL ? (order_value->u.boolean ? 1 : 0) : order_value->u.integer.value;
        if (key < 1 || (size_t)key > parsed.info_count || !message_order_of[key - 1]) {
            rugp_sb sb;
            rugp_sb_init(&sb);
            rugp_py_repr(&sb, order_value);
            rugp_fail_sb(err, RUGP_E_KEY, &sb);
            break;
        }
        size_t order = message_order_of[key - 1];
        const crsa_vm_field_ref *source = rspr_message_ref(&inv, order, 0);
        const crsa_vm_field_ref *display = rspr_message_ref(&inv, order, 1);
        if (!source->has_text) {
            rugp_fail(err, RUGP_E_ATTRIBUTE, "'NoneType' object has no attribute 'encode'");
            break;
        }
        char hex[65];
        crsa_vm_u16_digest(source->text, source->text_len, hex);
        if (rugp_pj_sub(entry, "source_message_sha256", &value, err) < 0) break;
        if (!rugp_pj_eq_str(value, hex)) {
            rugp_fail(err, RUGP_E_VALUE, "source identity changed");
            break;
        }
        if (rugp_pj_sub(entry, "before_text", &before, err) < 0 || rugp_pj_sub(entry, "target_text", &target_json, err) < 0)
            break;
        rspr_text current = {NULL, 0}, target = {NULL, 0};
        if (display->has_text) rspr_from_u16(&current, display->text, display->text_len);
        if (rspr_rebase(display->has_text ? &current : NULL, before, target_json, &target, err) < 0) {
            free(current.c);
            free(target.c);
            break;
        }
        if (!rspr_equal(target.c, target.n, current.c, current.n)) {
            rugp_json *row = rugp_pj_copy(entry);
            rugp_json_obj_set(row, "source_message_index", rugp_json_new_int(source->index));
            rugp_json_obj_set(row, "display_message_index", rugp_json_new_int(display->index));
            crsa_vm_u16_digest(display->text, display->text_len, hex);
            rugp_json_obj_set(row, "display_message_sha256", rugp_json_new_str(hex));
            rugp_sb text;
            rugp_sb_init(&text);
            rspr_to_wtf8(&target, &text);
            rugp_json_obj_set(row, "target_text", rugp_json_new_strn(text.data ? text.data : "", text.len));
            rugp_sb_free(&text);
            rugp_json_arr_push(result, row);
        }
        free(current.c);
        free(target.c);
        status = 0;
    }
    rugp_pj_iter_free(&it);
    free(message_order_of);
    crsa_vm_inventory_free(&inv);
    crsa_vm_parsed_free(&parsed);
    return status;
}

/* len(reviewed) */
static int64_t rspr_len(const rugp_json *value) {
    switch (value->type) {
    case RUGP_JSON_ARRAY: return (int64_t)value->u.array.len;
    case RUGP_JSON_OBJECT: return (int64_t)value->u.object.len;
    case RUGP_JSON_STRING: {
        int64_t count = 0;
        size_t i = 0;
        while (i < value->u.string.len) {
            rugp_wtf8_next(value->u.string.data, value->u.string.len, &i);
            count++;
        }
        return count;
    }
    default: return 0;
    }
}

int rugp_cmd_rebase_speaker_prefix_repairs(int argc, char **argv) {
    static const rugp_arg_spec specs[] = {
        {RUGP_ARG_STORE, "--record-file", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--block-offset", NULL, 1, "<lambda>", rugp_args_check_int0, NULL},
        {RUGP_ARG_STORE, "--game", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--entries", NULL, 1, NULL, NULL, NULL},
        {RUGP_ARG_STORE, "--output", NULL, 1, NULL, NULL, NULL},
    };
    rugp_argparser parser = {RUGP_RSPR_PROG,
                             "Rebind reviewed speaker delimiters to current CRsa text after layout edits.", specs,
                             sizeof specs / sizeof specs[0], NULL};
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
    rugp_json *reviewed = NULL, *offset = NULL, *result = rugp_json_new_array();
    rugp_crsa_record record;
    memset(&record, 0, sizeof record);
    rugp_sb_init(&record.plaintext);
    rugp_sb_init(&record.record);
    int exit_code = 1;
    rugp_pyint block_offset = RUGP_PYINT_INIT;
    rugp_pyint_parse(v[1].value, strlen(v[1].value), 0, &block_offset);
    offset = rugp_json_new_pyint(&block_offset);
    rugp_pyint_free(&block_offset);
    char *entries_path = rugp_path_display(v[3].value);
    char *output_path = rugp_path_display(v[4].value);
    char *record_path = rugp_path_display(v[0].value);
    int exists = 0;
    if (rugp_read_text_utf8_py(entries_path, &text, &err) < 0 ||
        rugp_json_parse(text.data ? text.data : "", text.len, &reviewed, &err) < 0 ||
        (exists = rugp_exists_py(output_path, &err)) < 0) {
        exit_code = rugp_uncaught(RUGP_RSPR_PROG, &err);
        goto done;
    }
    if (exists) {
        rugp_fail(&err, RUGP_E_VALUE, "output must be a new file");
        exit_code = rugp_uncaught(RUGP_RSPR_PROG, &err);
        goto done;
    }
    if (crsa_vm_read_record_at(record_path, offset, &record, &err) < 0 ||
        rspr_rebind((const uint8_t *)record.plaintext.data, record.plaintext.len, v[2].value, reviewed, result, &err) < 0) {
        exit_code = rugp_uncaught(RUGP_RSPR_PROG, &err);
        goto done;
    }
    rugp_json_dump_opts pretty = {0, 0, 2};
    rugp_json_dump(&out, result, &pretty);
    rugp_sb_putc(&out, '\n');
    if (rugp_write_text_py(output_path, out.data, out.len, &err) < 0) {
        exit_code = rugp_uncaught(RUGP_RSPR_PROG, &err);
        goto done;
    }
    char hex[65];
    crsa_vm_digest(record.plaintext.data ? record.plaintext.data : "", record.plaintext.len, hex);
    rugp_json *summary = rugp_json_new_object();
    rugp_json_obj_set(summary, "entries", rugp_json_new_int(rspr_len(reviewed)));
    rugp_json_obj_set(summary, "rebound", rugp_json_new_int((int64_t)result->u.array.len));
    rugp_json_obj_set(summary, "payload_sha256", rugp_json_new_str(hex));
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
    free(entries_path);
    free(output_path);
    free(record_path);
    if (reviewed) rugp_json_free(reviewed);
    rugp_json_free(offset);
    rugp_json_free(result);
    rugp_crsa_record_free(&record);
    rugp_sb_free(&text);
    rugp_sb_free(&out);
    rugp_err_clear(&err);
    rugp_args_free(&parser);
    return exit_code;
}
