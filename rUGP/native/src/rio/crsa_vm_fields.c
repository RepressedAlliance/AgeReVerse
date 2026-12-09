/* Port of rUGP/formats/rio/crsa_vm_fields.py; see crsa_vm_fields.h. */
#ifndef RUGP_RIO_CRSA_VM_FIELDS_C
#define RUGP_RIO_CRSA_VM_FIELDS_C

#include "crsa_vm_fields.h"

int crsa_vm_u16_contains(const uint16_t *haystack, size_t n, const uint16_t *needle, size_t m) {
    if (m == 0) return 1;
    if (m > n) return 0;
    for (size_t i = 0; i + m <= n; i++)
        if (haystack[i] == needle[0] && memcmp(haystack + i, needle, m * sizeof *needle) == 0) return 1;
    return 0;
}

ptrdiff_t crsa_vm_parse_annotation(const uint16_t *text, size_t n, crsa_vm_annotation_pair **pairs) {
    *pairs = NULL;
    if (n == 0) return -1;
    for (size_t i = 0; i < n; i++)
        if (text[i] < 32) return -1;
    size_t count = 0, cap = 0;
    crsa_vm_annotation_pair *result = NULL;
    size_t start = 0;
    for (size_t i = 0; i <= n; i++) {
        if (i < n && text[i] != ';') continue;
        size_t item_len = i - start;
        if (item_len) {
            size_t colon = start;
            while (colon < i && text[colon] != ':') colon++;
            if (colon == i || colon == start || colon + 1 == i) {
                free(result);
                return -1;
            }
            if (count == cap) {
                cap = cap ? cap * 2 : 4;
                result = (crsa_vm_annotation_pair *)rugp_xrealloc(result, cap * sizeof *result);
            }
            result[count].key_start = start;
            result[count].key_len = colon - start;
            result[count].value_start = colon + 1;
            result[count].value_len = i - colon - 1;
            count++;
        }
        start = i + 1;
    }
    if (!count) {
        free(result);
        return -1;
    }
    *pairs = result;
    return (ptrdiff_t)count;
}

const crsa_vm_cell *crsa_vm_cell_at(const crsa_vm_inventory *inventory, uint64_t offset) {
    size_t lo = 0, hi = inventory->cell_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (inventory->cells[mid].offset < offset) lo = mid + 1;
        else hi = mid;
    }
    return lo < inventory->cell_count && inventory->cells[lo].offset == offset ? &inventory->cells[lo] : NULL;
}

/* cells[bisect_right(starts, offset) - 1] */
static const crsa_vm_cell *crsa_vm_cell_owner(const crsa_vm_inventory *inventory, uint64_t offset) {
    size_t lo = 0, hi = inventory->cell_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (offset < inventory->cells[mid].offset) hi = mid;
        else lo = mid + 1;
    }
    return lo ? &inventory->cells[lo - 1] : &inventory->cells[inventory->cell_count - 1];
}

static void crsa_vm_issue(crsa_vm_inventory *inventory, size_t *cap, char *issue) {
    if (inventory->issue_count == *cap) {
        *cap = *cap ? *cap * 2 : 8;
        inventory->issues = (char **)rugp_xrealloc(inventory->issues, *cap * sizeof *inventory->issues);
    }
    inventory->issues[inventory->issue_count++] = issue;
}

void crsa_vm_inventory_free(crsa_vm_inventory *inventory) {
    free(inventory->units);
    free(inventory->cells);
    free(inventory->refs);
    for (size_t i = 0; i < inventory->annotation_count; i++) {
        free(inventory->annotations[i].entries);
        free(inventory->annotations[i].keys_in_message);
    }
    free(inventory->annotations);
    free(inventory->unclaimed);
    for (size_t i = 0; i < inventory->issue_count; i++) free(inventory->issues[i]);
    free(inventory->issues);
    memset(inventory, 0, sizeof *inventory);
}

int crsa_vm_inventory_build(const uint8_t *payload, size_t size, const crsa_vm_message_command *commands,
                            size_t command_count, uint64_t base, crsa_vm_inventory *out, rugp_err *err) {
    memset(out, 0, sizeof *out);
    if (!(4 <= base && base <= size)) return rugp_fail(err, RUGP_E_CVM_POOL, "invalid pool base");
    if (command_count) {
        uint64_t max_end = 0;
        for (size_t i = 0; i < command_count; i++)
            if (commands[i].end_offset > max_end) max_end = commands[i].end_offset;
        if (max_end > base - 4) return rugp_fail(err, RUGP_E_CVM_POOL, "pool overlaps the message stream");
    }
    uint32_t units = rugp_le32(payload + base - 4);
    uint64_t end = base + (uint64_t)units * 2;
    if (end > size) return rugp_fail(err, RUGP_E_CVM_POOL, "declared pool exceeds the payload");
    out->base = base;
    out->end = end;
    out->declared_units = units;
    out->units = (uint16_t *)rugp_xmalloc(((size_t)units + 1) * sizeof *out->units);
    for (size_t i = 0; i < units; i++) out->units[i] = rugp_le16(payload + base + 2 * i);

    size_t cell_cap = 0;
    uint64_t cursor = base;
    while (cursor < end) {
        uint64_t start = cursor;
        while (cursor + 2 <= end && !(payload[cursor] == 0 && payload[cursor + 1] == 0)) cursor += 2;
        if (cursor + 2 > end) {
            crsa_vm_inventory_free(out);
            return rugp_fail(err, RUGP_E_CVM_POOL, "pool cell at %llu lacks a NUL terminator", (unsigned long long)start);
        }
        const uint16_t *text = out->units + (start - base) / 2;
        size_t text_len = (size_t)((cursor - start) / 2);
        if (!rugp_utf16le_valid(payload + start, (size_t)(cursor - start))) {
            crsa_vm_inventory_free(out);
            return rugp_fail(err, RUGP_E_CVM_POOL, "pool cell at %llu is invalid UTF-16LE", (unsigned long long)start);
        }
        if (out->cell_count == cell_cap) {
            cell_cap = cell_cap ? cell_cap * 2 : 1024;
            out->cells = (crsa_vm_cell *)rugp_xrealloc(out->cells, cell_cap * sizeof *out->cells);
        }
        crsa_vm_cell *cell = &out->cells[out->cell_count++];
        cell->index = (start - base) / 2;
        cell->offset = start;
        cell->end = cursor + 2;
        cell->text = text;
        cell->text_len = text_len;
        cursor += 2;
    }

    size_t ref_cap = 0, issue_cap = 0;
    size_t *message_of = NULL; /* per ref: index of its (order, language) message ref */
    for (size_t c = 0; c < command_count; c++) {
        const crsa_vm_message_command *command = &commands[c];
        for (size_t language = 0; language < command->first_count; language++) {
            size_t message_index = out->ref_count;
            for (int field = 0; field < 3; field++) {
                uint32_t index = command->first_records[language][field];
                if (field && index == 0) continue;
                uint64_t offset = base + 2 * (uint64_t)index;
                uint64_t field_offset = command->body_offset + 14 + language * 12 + (uint64_t)field * 4;
                const crsa_vm_cell *owner = NULL;
                const char *error = NULL;
                int has_text = 0;
                const uint16_t *text = NULL;
                size_t text_len = 0;
                if (!(base <= offset && offset < end)) {
                    error = "outside_declared_pool";
                } else {
                    owner = crsa_vm_cell_owner(out, offset);
                    text = out->units + (offset - base) / 2;
                    text_len = (size_t)((owner->end - 2 - offset) / 2);
                    if (text_len && text[0] >= 0xDC00 && text[0] <= 0xDFFF) {
                        error = "invalid_utf16_reference";
                        text = NULL;
                        text_len = 0;
                    } else {
                        has_text = 1;
                    }
                    if (offset != owner->offset && !error) error = "interior_string_reference";
                }
                if (error)
                    crsa_vm_issue(out, &issue_cap, rugp_strprintf("command_%llu:language_%llu:%s:%s",
                        (unsigned long long)(c + 1), (unsigned long long)language, crsa_vm_field_roles[field], error));
                if (out->ref_count == ref_cap) {
                    ref_cap = ref_cap ? ref_cap * 2 : 256;
                    out->refs = (crsa_vm_field_ref *)rugp_xrealloc(out->refs, ref_cap * sizeof *out->refs);
                    message_of = (size_t *)rugp_xrealloc(message_of, ref_cap * sizeof *message_of);
                }
                crsa_vm_field_ref *ref = &out->refs[out->ref_count];
                message_of[out->ref_count] = message_index;
                out->ref_count++;
                ref->command_order = c + 1;
                ref->command_object_offset = command->object_offset;
                ref->command_offset = command->command_offset;
                ref->language = (int)language;
                ref->role = field;
                ref->index = index;
                ref->index_field_offset = field_offset;
                ref->offset = offset;
                ref->cell = owner;
                ref->at_cell_start = owner != NULL && owner->offset == offset;
                ref->has_text = has_text;
                ref->text = text;
                ref->text_len = text_len;
                ref->error = error;
            }
        }
    }

    unsigned char *claimed = (unsigned char *)rugp_xcalloc(out->cell_count ? out->cell_count : 1, 1);
    for (size_t i = 0; i < out->ref_count; i++) {
        const crsa_vm_field_ref *ref = &out->refs[i];
        if ((ref->role == 0 || ref->role == 2) && ref->at_cell_start) claimed[ref->cell - out->cells] = 1;
    }
    size_t annotation_cap = 0;
    for (size_t i = 0; i < out->ref_count; i++) {
        const crsa_vm_field_ref *ref = &out->refs[i];
        if (ref->role != 1) continue;
        const crsa_vm_field_ref *message_ref = &out->refs[message_of[i]];
        const crsa_vm_cell *message = crsa_vm_cell_at(out, message_ref->offset);
        const crsa_vm_cell *direct = crsa_vm_cell_at(out, ref->offset);
        const crsa_vm_cell *neighbor = message ? crsa_vm_cell_at(out, message->end) : NULL;
        crsa_vm_annotation_pair *direct_entries = NULL, *neighbor_entries = NULL;
        ptrdiff_t direct_count = direct ? crsa_vm_parse_annotation(direct->text, direct->text_len, &direct_entries) : -1;
        ptrdiff_t neighbor_count = neighbor ? crsa_vm_parse_annotation(neighbor->text, neighbor->text_len, &neighbor_entries) : -1;
        const crsa_vm_cell *selected;
        crsa_vm_annotation_pair *entries;
        ptrdiff_t entry_count;
        const char *binding;
        if (direct_count > 0) {
            if (neighbor_count > 0 && direct->offset != neighbor->offset)
                crsa_vm_issue(out, &issue_cap, rugp_strprintf(
                    "command_%llu:language_%d:annotation:native_reference_conflicts_with_adjacent_annotation",
                    (unsigned long long)ref->command_order, ref->language));
            selected = direct;
            entries = direct_entries;
            entry_count = direct_count;
            binding = "exact_native_reference";
            free(neighbor_entries);
        } else if (neighbor_count > 0 && !claimed[neighbor - out->cells]) {
            selected = neighbor;
            entries = neighbor_entries;
            entry_count = neighbor_count;
            binding = "adjacent_to_owned_message_stale_index";
            free(direct_entries);
        } else {
            crsa_vm_issue(out, &issue_cap, rugp_strprintf("command_%llu:language_%d:annotation:unresolved_cell",
                                                          (unsigned long long)ref->command_order, ref->language));
            free(direct_entries);
            free(neighbor_entries);
            continue;
        }
        if (out->annotation_count == annotation_cap) {
            annotation_cap = annotation_cap ? annotation_cap * 2 : 64;
            out->annotations = (crsa_vm_annotation *)rugp_xrealloc(out->annotations, annotation_cap * sizeof *out->annotations);
        }
        crsa_vm_annotation *annotation = &out->annotations[out->annotation_count++];
        annotation->cell = selected;
        annotation->command_order = ref->command_order;
        annotation->language = ref->language;
        annotation->native_index = ref->index;
        annotation->native_offset = ref->offset;
        annotation->index_field_offset = ref->index_field_offset;
        annotation->binding = binding;
        annotation->entries = entries;
        annotation->entry_count = (size_t)entry_count;
        annotation->keys_in_message = (int *)rugp_xmalloc((size_t)entry_count * sizeof(int));
        for (ptrdiff_t k = 0; k < entry_count; k++) {
            const uint16_t *message_text = message_ref->has_text ? message_ref->text : NULL;
            size_t message_len = message_ref->has_text ? message_ref->text_len : 0;
            annotation->keys_in_message[k] = crsa_vm_u16_contains(message_text, message_len,
                selected->text + entries[k].key_start, entries[k].key_len);
        }
        claimed[selected - out->cells] = 1;
    }
    out->unclaimed = (const crsa_vm_cell **)rugp_xmalloc((out->cell_count ? out->cell_count : 1) * sizeof *out->unclaimed);
    for (size_t i = 0; i < out->cell_count; i++)
        if (out->cells[i].text_len && !claimed[i]) out->unclaimed[out->unclaimed_count++] = &out->cells[i];
    free(claimed);
    free(message_of);
    return 0;
}

#endif
