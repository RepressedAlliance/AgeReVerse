/* Tests for the CRsa VM stream parser and the CVmMsg3 pool inventory
 * (rUGP/tests/formats/rio/test_crsa_vm_stream.py and test_crsa_vm_fields.py).
 *
 * crsa_vm_unit.json: every payload those Python tests build (three language
 * columns, CStrings and the object cache, unknown commands, padding and trailing
 * bytes, the archive preamble, geometry buffers, the MFC easing cache, the
 * inventory fixtures with stale, conflicting, exact and zero indexes, bad pools),
 * plus the edit fixtures under both schemas, truncations and cp932 CStrings.
 * A case with "game" is parsed; Python's summary (counts, offsets, command names,
 * strings as [width, raw hex, role]) or its exception line is compared, then
 * native_message_commands() against "commands". The inventory (cells, references,
 * annotations, unclaimed cells, issues) or its exception line is compared for
 * every case that has one, with the commands given in the case.
 */

static void rugp_test_vm_u16_text(rugp_sb *out, const uint16_t *units, size_t n) {
    for (size_t i = 0; i < n; i++) {
        uint32_t c = units[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && units[i + 1] >= 0xDC00 && units[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (units[i + 1] - 0xDC00);
            i++;
        }
        rugp_utf8_append(out, c);
    }
}

static rugp_json *rugp_test_vm_u16(const uint16_t *units, size_t n) {
    rugp_sb sb;
    rugp_sb_init(&sb);
    rugp_test_vm_u16_text(&sb, units, n);
    rugp_json *value = rugp_json_new_strn(sb.data ? sb.data : "", sb.len);
    rugp_sb_free(&sb);
    return value;
}

static rugp_json *rugp_test_vm_int(uint64_t value) {
    return rugp_json_new_int((int64_t)value);
}

static rugp_json *rugp_test_vm_messages(const crsa_vm_message_command *commands, size_t count) {
    rugp_json *list = rugp_json_new_array();
    for (size_t i = 0; i < count; i++) {
        const crsa_vm_message_command *m = &commands[i];
        rugp_json *row = rugp_json_new_object();
        rugp_json_obj_set(row, "object_offset", rugp_test_vm_int(m->object_offset));
        rugp_json_obj_set(row, "body_offset", rugp_test_vm_int(m->body_offset));
        rugp_json_obj_set(row, "end_offset", rugp_test_vm_int(m->end_offset));
        rugp_json_obj_set(row, "command_offset", rugp_test_vm_int(m->command_offset));
        rugp_json_obj_set(row, "flags", rugp_test_vm_int(m->flags));
        rugp_json_obj_set(row, "string_group", rugp_test_vm_int(m->string_group));
        rugp_json_obj_set(row, "string_index", rugp_test_vm_int(m->string_index));
        rugp_json *first = rugp_json_new_array(), *second = rugp_json_new_array();
        for (size_t k = 0; k < m->first_count; k++) {
            rugp_json *record = rugp_json_new_array();
            for (int j = 0; j < 3; j++) rugp_json_arr_push(record, rugp_test_vm_int(m->first_records[k][j]));
            rugp_json_arr_push(first, record);
        }
        for (size_t k = 0; k < m->second_count; k++) {
            rugp_json *record = rugp_json_new_array();
            for (int j = 0; j < 6; j++) rugp_json_arr_push(record, rugp_test_vm_int(m->second_records[k][j]));
            rugp_json_arr_push(second, record);
        }
        rugp_json_obj_set(row, "first_records", first);
        rugp_json_obj_set(row, "second_records", second);
        rugp_json_arr_push(list, row);
    }
    return list;
}

/* The "commands" of a case as crsa_vm_message_command rows (arrays owned by the caller). */
static crsa_vm_message_command *rugp_test_vm_commands(const rugp_json *list, size_t *count) {
    *count = list ? list->u.array.len : 0;
    crsa_vm_message_command *commands =
        (crsa_vm_message_command *)rugp_xcalloc(*count ? *count : 1, sizeof(crsa_vm_message_command));
    for (size_t i = 0; i < *count; i++) {
        const rugp_json *row = list->u.array.items[i];
        crsa_vm_message_command *m = &commands[i];
        m->object_offset = (uint64_t)rugp_test_int(row, "object_offset");
        m->body_offset = (uint64_t)rugp_test_int(row, "body_offset");
        m->end_offset = (uint64_t)rugp_test_int(row, "end_offset");
        m->command_offset = (uint32_t)rugp_test_int(row, "command_offset");
        m->flags = (uint32_t)rugp_test_int(row, "flags");
        m->string_group = (uint16_t)rugp_test_int(row, "string_group");
        m->string_index = (uint16_t)rugp_test_int(row, "string_index");
        const rugp_json *first = rugp_json_get(row, "first_records"), *second = rugp_json_get(row, "second_records");
        m->first_count = first->u.array.len;
        m->second_count = second->u.array.len;
        m->first_records = (uint32_t(*)[3])rugp_xcalloc(m->first_count + 1, sizeof *m->first_records);
        m->second_records = (uint16_t(*)[6])rugp_xcalloc(m->second_count + 1, sizeof *m->second_records);
        for (size_t k = 0; k < m->first_count; k++)
            for (int j = 0; j < 3; j++)
                m->first_records[k][j] = (uint32_t)first->u.array.items[k]->u.array.items[j]->u.integer.value;
        for (size_t k = 0; k < m->second_count; k++)
            for (int j = 0; j < 6; j++)
                m->second_records[k][j] = (uint16_t)second->u.array.items[k]->u.array.items[j]->u.integer.value;
    }
    return commands;
}

static void rugp_test_vm_commands_free(crsa_vm_message_command *commands, size_t count) {
    for (size_t i = 0; i < count; i++) {
        free(commands[i].first_records);
        free(commands[i].second_records);
    }
    free(commands);
}

static rugp_json *rugp_test_vm_parse_summary(const crsa_vm_parsed *parsed) {
    rugp_json *row = rugp_json_new_object();
    rugp_json_obj_set(row, "command_count", rugp_test_vm_int(parsed->command_count));
    rugp_json_obj_set(row, "pool_base", rugp_test_vm_int(parsed->pool_base));
    rugp_json_obj_set(row, "pool_end", rugp_test_vm_int(parsed->pool_end));
    rugp_json_obj_set(row, "suffix_refs", rugp_test_vm_int(parsed->suffix_refs));
    rugp_json_obj_set(row, "zero_padding", rugp_test_vm_int(parsed->zero_padding));
    rugp_json_obj_set(row, "cache_entries", rugp_test_vm_int(parsed->cache_entries));
    rugp_json *names = rugp_json_new_array();
    for (size_t i = 0; i < parsed->info_count; i++) rugp_json_arr_push(names, rugp_json_new_str(parsed->infos[i].name));
    rugp_json_obj_set(row, "names", names);
    rugp_json *strings = rugp_json_new_array();
    crsa_vv **items = (crsa_vv **)parsed->strings->u.seq.items;
    for (size_t i = 0; i < parsed->strings->u.seq.count; i++) {
        const crsa_vv *text = crsa_vv_get(items[i], "text"), *width = crsa_vv_get(items[i], "width"),
                      *role = crsa_vv_get(items[i], "role");
        rugp_sb hex;
        rugp_sb_init(&hex);
        for (size_t k = 0; k < text->u.str.len; k++)
            rugp_sb_printf(&hex, "%02x", (unsigned)(unsigned char)text->u.str.data[k]);
        rugp_json *entry = rugp_json_new_array();
        rugp_json_arr_push(entry, rugp_json_new_int(width->u.num));
        rugp_json_arr_push(entry, rugp_json_new_strn(hex.data ? hex.data : "", hex.len));
        rugp_json_arr_push(entry, rugp_json_new_strn(role->u.str.data, role->u.str.len));
        rugp_json_arr_push(strings, entry);
        rugp_sb_free(&hex);
    }
    rugp_json_obj_set(row, "strings", strings);
    return row;
}

static rugp_json *rugp_test_vm_inventory_summary(const crsa_vm_inventory *inv) {
    rugp_json *row = rugp_json_new_object();
    rugp_json_obj_set(row, "base", rugp_test_vm_int(inv->base));
    rugp_json_obj_set(row, "end", rugp_test_vm_int(inv->end));
    rugp_json_obj_set(row, "declared_units", rugp_test_vm_int(inv->declared_units));
    rugp_json *cells = rugp_json_new_array();
    for (size_t i = 0; i < inv->cell_count; i++) {
        const crsa_vm_cell *cell = &inv->cells[i];
        rugp_json *entry = rugp_json_new_array();
        rugp_json_arr_push(entry, rugp_test_vm_int(cell->index));
        rugp_json_arr_push(entry, rugp_test_vm_int(cell->offset));
        rugp_json_arr_push(entry, rugp_test_vm_int(cell->end));
        rugp_json_arr_push(entry, rugp_test_vm_u16(cell->text, cell->text_len));
        rugp_json_arr_push(cells, entry);
    }
    rugp_json_obj_set(row, "cells", cells);
    rugp_json *refs = rugp_json_new_array();
    for (size_t i = 0; i < inv->ref_count; i++) {
        const crsa_vm_field_ref *ref = &inv->refs[i];
        rugp_json *entry = rugp_json_new_array();
        rugp_json_arr_push(entry, rugp_test_vm_int(ref->command_order));
        rugp_json_arr_push(entry, rugp_json_new_int(ref->language));
        rugp_json_arr_push(entry, rugp_json_new_str(crsa_vm_field_roles[ref->role]));
        rugp_json_arr_push(entry, rugp_test_vm_int(ref->index));
        rugp_json_arr_push(entry, rugp_test_vm_int(ref->index_field_offset));
        rugp_json_arr_push(entry, rugp_test_vm_int(ref->offset));
        rugp_json_arr_push(entry, ref->cell ? rugp_test_vm_int(ref->cell->offset) : rugp_json_new_null());
        rugp_json_arr_push(entry, rugp_json_new_bool(ref->at_cell_start));
        rugp_json_arr_push(entry, ref->has_text ? rugp_test_vm_u16(ref->text, ref->text_len) : rugp_json_new_null());
        rugp_json_arr_push(entry, ref->error ? rugp_json_new_str(ref->error) : rugp_json_new_null());
        rugp_json_arr_push(refs, entry);
    }
    rugp_json_obj_set(row, "refs", refs);
    rugp_json *annotations = rugp_json_new_array();
    for (size_t i = 0; i < inv->annotation_count; i++) {
        const crsa_vm_annotation *a = &inv->annotations[i];
        rugp_json *entry = rugp_json_new_array();
        rugp_json_arr_push(entry, rugp_test_vm_int(a->cell->offset));
        rugp_json_arr_push(entry, rugp_test_vm_int(a->command_order));
        rugp_json_arr_push(entry, rugp_json_new_int(a->language));
        rugp_json_arr_push(entry, rugp_test_vm_int(a->native_index));
        rugp_json_arr_push(entry, rugp_test_vm_int(a->native_offset));
        rugp_json_arr_push(entry, rugp_test_vm_int(a->index_field_offset));
        rugp_json_arr_push(entry, rugp_json_new_str(a->binding));
        rugp_json *pairs = rugp_json_new_array(), *keys = rugp_json_new_array();
        for (size_t k = 0; k < a->entry_count; k++) {
            const crsa_vm_annotation_pair *p = &a->entries[k];
            rugp_json *pair = rugp_json_new_array();
            rugp_json_arr_push(pair, rugp_test_vm_u16(a->cell->text + p->key_start, p->key_len));
            rugp_json_arr_push(pair, rugp_test_vm_u16(a->cell->text + p->value_start, p->value_len));
            rugp_json_arr_push(pairs, pair);
            rugp_json_arr_push(keys, rugp_json_new_bool(a->keys_in_message[k]));
        }
        rugp_json_arr_push(entry, pairs);
        rugp_json_arr_push(entry, keys);
        rugp_json_arr_push(annotations, entry);
    }
    rugp_json_obj_set(row, "annotations", annotations);
    rugp_json *unclaimed = rugp_json_new_array();
    for (size_t i = 0; i < inv->unclaimed_count; i++) rugp_json_arr_push(unclaimed, rugp_test_vm_int(inv->unclaimed[i]->offset));
    rugp_json_obj_set(row, "unclaimed", unclaimed);
    rugp_json *issues = rugp_json_new_array();
    for (size_t i = 0; i < inv->issue_count; i++) rugp_json_arr_push(issues, rugp_json_new_str(inv->issues[i]));
    rugp_json_obj_set(row, "issues", issues);
    return row;
}

/* Compares json.dumps(expected, ensure_ascii=True) with the same dump of the C summary. */
static void rugp_test_vm_compare(const char *label, const rugp_json *expected, const rugp_json *actual) {
    rugp_json_dump_opts opts = {1, 0, -1};
    rugp_sb a, b;
    rugp_sb_init(&a);
    rugp_sb_init(&b);
    rugp_json_dump(&a, expected, &opts);
    rugp_json_dump(&b, actual, &opts);
    rugp_test_check_bytes(__FILE__, __LINE__, label, a.data, a.len, b.data, b.len);
    rugp_sb_free(&a);
    rugp_sb_free(&b);
}

static void rugp_test_vm_exception(const char *label, const char *expected, size_t expected_len, int status,
                                   const rugp_err *err) {
    rugp_sb actual;
    rugp_sb_init(&actual);
    if (status < 0) {
        rugp_sb_printf(&actual, "%s: ", rugp_err_kind_name(err->kind));
        if (err->msg) rugp_sb_put(&actual, err->msg, err->len);
    } else {
        rugp_sb_printf(&actual, "(no exception)");
    }
    rugp_test_check_bytes(__FILE__, __LINE__, label, expected, expected_len, actual.data, actual.len);
    rugp_sb_free(&actual);
}

static void rugp_test_vm_case(const rugp_json *c) {
    const char *name = rugp_test_str(c, "name");
    rugp_sb payload;
    rugp_sb_init(&payload);
    rugp_test_hex(rugp_test_str(c, "payload"), &payload);
    const uint8_t *data = (const uint8_t *)(payload.data ? payload.data : "");
    const rugp_json *expected_parse = rugp_json_get(c, "parse");
    const char *exception = rugp_test_str(c, "exception");
    crsa_vm_parsed parsed;
    int have_parsed = 0;
    char *label = rugp_strprintf("crsa_vm_unit/%s", name);
    if (rugp_test_str(c, "game")) {
        rugp_err err = RUGP_ERR_INIT;
        memset(&parsed, 0, sizeof parsed);
        int status = crsa_vm_parse(data, payload.len, rugp_test_str(c, "game"), &parsed, &err);
        if (!expected_parse) {
            rugp_test_vm_exception(label, exception, rugp_test_strlen(c, "exception"), status, &err);
            if (status == 0) crsa_vm_parsed_free(&parsed);
            rugp_err_clear(&err);
            goto done;
        }
        RUGP_CHECK(status == 0, "%s: unexpected %s: %s", label, rugp_err_kind_name(err.kind), err.msg ? err.msg : "");
        rugp_err_clear(&err);
        if (status < 0) goto done;
        have_parsed = 1;
        rugp_json *summary = rugp_test_vm_parse_summary(&parsed);
        char *sub = rugp_strprintf("%s parse", label);
        rugp_test_vm_compare(sub, expected_parse, summary);
        free(sub);
        rugp_json_free(summary);
        const rugp_json *want_commands = rugp_json_get(c, "commands");
        if (want_commands) {
            rugp_json *messages = rugp_test_vm_messages(parsed.messages, parsed.message_count);
            sub = rugp_strprintf("%s commands", label);
            rugp_test_vm_compare(sub, want_commands, messages);
            free(sub);
            rugp_json_free(messages);
        }
    }
    const rugp_json *expected_inventory = rugp_json_get(c, "inventory");
    if (expected_inventory || (exception && (expected_parse || !rugp_test_str(c, "game")))) {
        size_t count = 0;
        crsa_vm_message_command *commands = rugp_test_vm_commands(rugp_json_get(c, "commands"), &count);
        crsa_vm_inventory inv;
        memset(&inv, 0, sizeof inv);
        rugp_err err = RUGP_ERR_INIT;
        int status = crsa_vm_inventory_build(data, payload.len, commands, count, (uint64_t)rugp_test_int(c, "base"), &inv,
                                             &err);
        char *sub = rugp_strprintf("%s inventory", label);
        if (expected_inventory) {
            RUGP_CHECK(status == 0, "%s: unexpected %s: %s", sub, rugp_err_kind_name(err.kind), err.msg ? err.msg : "");
            if (status == 0) {
                rugp_json *summary = rugp_test_vm_inventory_summary(&inv);
                rugp_test_vm_compare(sub, expected_inventory, summary);
                rugp_json_free(summary);
            }
        } else {
            rugp_test_vm_exception(sub, exception, rugp_test_strlen(c, "exception"), status, &err);
        }
        if (status == 0) crsa_vm_inventory_free(&inv);
        free(sub);
        rugp_err_clear(&err);
        rugp_test_vm_commands_free(commands, count);
    }
done:
    if (have_parsed) crsa_vm_parsed_free(&parsed);
    free(label);
    rugp_sb_free(&payload);
}

void rugp_test_crsa_vm_stream(void) {
    rugp_test_use_data(RUGP_TEST_WRITEBACK_DATA, RUGP_TEST_WRITEBACK_TMP);
    rugp_json *doc = rugp_test_load("crsa_vm_unit.json");
    if (doc) {
        const rugp_json *cases = rugp_json_get(doc, "cases");
        for (size_t i = 0; i < cases->u.array.len; i++) rugp_test_vm_case(cases->u.array.items[i]);
        rugp_json_free(doc);
    }
    rugp_test_use_data(NULL, NULL);
}
