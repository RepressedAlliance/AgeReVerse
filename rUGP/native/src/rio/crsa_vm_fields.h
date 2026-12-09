/* CVmMsg3 pool inventory (port of inventory_vm_pool / parse_annotation in
 * rUGP/formats/rio/crsa_vm_fields.py).
 *
 * crsa_vm_inventory_build(payload, size, messages, count, base, &inv, err) walks every
 * NUL-terminated UTF-16 cell of the declared pool and every message/annotation/directive
 * field of each CVmMsg3 command, with Python's CvmPoolError messages on failure
 * ("invalid pool base", "pool cell at 123 lacks a NUL terminator", ...).
 *
 * Text is kept as UTF-16 code units (host order): inv.units is a copy of the pool and
 * cell/reference texts point into it. A cell's raw length in bytes is 2*(text_len+1).
 * References: role 0 message, 1 annotation, 2 directive (crsa_vm_field_roles[]); cell is
 * the owning cell or NULL (Python None); has_text = 0 when text is None; error is NULL
 * or the Python issue word. Annotations bind a cell to its message with
 * binding "exact_native_reference" or "adjacent_to_owned_message_stale_index".
 * crsa_vm_inventory_free releases the inventory.
 *
 * crsa_vm_parse_annotation(text, n, &pairs) returns the pair count, or -1 for Python
 * None; pairs index into text (key/value start and length in code units).
 */
#ifndef RUGP_RIO_CRSA_VM_FIELDS_H
#define RUGP_RIO_CRSA_VM_FIELDS_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"
#include "crsa_vm_stream.h"

typedef struct crsa_vm_cell {
    uint64_t index;
    uint64_t offset;
    uint64_t end;
    const uint16_t *text;
    size_t text_len;
} crsa_vm_cell;

typedef struct crsa_vm_field_ref {
    size_t command_order;
    uint64_t command_object_offset;
    uint32_t command_offset;
    int language;
    int role;
    uint32_t index;
    uint64_t index_field_offset;
    uint64_t offset;
    const crsa_vm_cell *cell;
    int at_cell_start;
    int has_text;
    const uint16_t *text;
    size_t text_len;
    const char *error;
} crsa_vm_field_ref;

typedef struct crsa_vm_annotation_pair {
    size_t key_start, key_len, value_start, value_len;
} crsa_vm_annotation_pair;

typedef struct crsa_vm_annotation {
    const crsa_vm_cell *cell;
    size_t command_order;
    int language;
    uint32_t native_index;
    uint64_t native_offset;
    uint64_t index_field_offset;
    const char *binding;
    crsa_vm_annotation_pair *entries;
    size_t entry_count;
    int *keys_in_message;
} crsa_vm_annotation;

typedef struct crsa_vm_inventory {
    uint64_t base, end;
    uint32_t declared_units;
    uint16_t *units;
    crsa_vm_cell *cells;
    size_t cell_count;
    crsa_vm_field_ref *refs;
    size_t ref_count;
    crsa_vm_annotation *annotations;
    size_t annotation_count;
    const crsa_vm_cell **unclaimed;
    size_t unclaimed_count;
    char **issues;
    size_t issue_count;
} crsa_vm_inventory;

static const char *const crsa_vm_field_roles[3] = {"message", "annotation", "directive"};

int crsa_vm_inventory_build(const uint8_t *payload, size_t size, const crsa_vm_message_command *commands,
                            size_t command_count, uint64_t base, crsa_vm_inventory *out, rugp_err *err);
void crsa_vm_inventory_free(crsa_vm_inventory *inventory);
ptrdiff_t crsa_vm_parse_annotation(const uint16_t *text, size_t n, crsa_vm_annotation_pair **pairs);
/* Python `needle in haystack` on UTF-16 code units. */
int crsa_vm_u16_contains(const uint16_t *haystack, size_t n, const uint16_t *needle, size_t m);
const crsa_vm_cell *crsa_vm_cell_at(const crsa_vm_inventory *inventory, uint64_t offset);

#endif
