/* Port of rUGP/formats/rio/crsa_vm_edit.py (hash-bound native field edits).
 *
 * crsa_vm_edit_native_fields(payload, n, game, entries, expected_sha256, &result, err)
 *     edit_native_fields(payload, game, entries, expected_payload_sha256).
 *     game, entries and expected_sha256 are the raw json.loads values from the
 *     spec; every lookup, comparison and type error follows the Python
 *     expression it ports. On success result.payload holds the edited CRsa
 *     plaintext and result.report the EditResult.report dict (key order as in
 *     Python). Release with crsa_vm_edit_result_free.
 *
 * Helpers shared with the tools:
 *   crsa_vm_digest(data, n, hex)        digest(): SHA-256, upper-case hex.
 *   crsa_vm_u16_digest(units, n, hex)   text_digest() of a UTF-16 unit string.
 *   crsa_vm_require_hash(actual, expected, label, err)
 *                                       require_hash(): expected.upper()
 *                                       (AttributeError for a non-str value).
 *   crsa_vm_utf16_encode(text, len, &units, &n, err)
 *                                       str.encode("utf-16le", "strict") of a
 *                                       WTF-8 string as code units.
 *
 * Record steps shared by the build_crsa_native_* tools:
 *   crsa_vm_read_record_at(path, offset, &record, err)
 *       read_crsa_record(path, offset) where offset is a json.loads value: a
 *       float, an out-of-range int or a negative int fails after the file is
 *       opened, with the error stream.seek(offset) raises.
 *   crsa_vm_identity_check(record, err)
 *       header + encode_crsa_encrypted(plaintext, template_header=...) must
 *       give the record back ("identity reencode mismatch").
 *   crsa_vm_reencode(record, payload, n, &out, err)
 *       encode the edited payload with the record's encrypted header, read it
 *       back with the strict and the GARbro-compatible decoder, and return
 *       header + encrypted.
 */
#ifndef RUGP_RIO_CRSA_VM_EDIT_H
#define RUGP_RIO_CRSA_VM_EDIT_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"
#include "../../include/rugp/json.h"
#include "crsa.h"

typedef struct crsa_vm_edit_result {
    rugp_sb payload;
    rugp_json *report;
} crsa_vm_edit_result;

int crsa_vm_edit_native_fields(const uint8_t *payload, size_t size, const rugp_json *game, const rugp_json *entries,
                               const rugp_json *expected_sha256, crsa_vm_edit_result *result, rugp_err *err);
void crsa_vm_edit_result_free(crsa_vm_edit_result *result);

void crsa_vm_digest(const void *data, size_t size, char hex[65]);
void crsa_vm_u16_digest(const uint16_t *units, size_t n, char hex[65]);
int crsa_vm_require_hash(const char *actual, const rugp_json *expected, const char *label, rugp_err *err);
int crsa_vm_utf16_encode(const char *text, size_t len, uint16_t **units, size_t *n, rugp_err *err);

int crsa_vm_read_record_at(const char *path, const rugp_json *offset, rugp_crsa_record *record, rugp_err *err);
int crsa_vm_identity_check(const rugp_crsa_record *record, rugp_err *err);
int crsa_vm_reencode(const rugp_crsa_record *record, const uint8_t *payload, size_t size, rugp_sb *out, rugp_err *err);

#endif
