/* Port of rUGP/formats/rio/crsa_text.py as reached by extract_text_slots:
 * adjacent NUL-terminated source/translation strings, seeded slot expansion
 * and recovery, serialized counted Unicode strings, CVMMsg3 indexed pools,
 * conflict/containment resolution and ambiguous ASCII display pairs.
 *
 * Every text the Python code keeps is a contiguous, strictly decoded UTF-16LE
 * range of the payload, so slots store byte spans instead of decoded strings
 * (equal spans <=> equal Python strings). Control codes are kept as a bit set
 * because the tool only prints sorted(set(control_codes)).
 *
 * rugp_crsa_extract_text_slots(payload, len, known, nknown, &report, err)
 *   known = known_text_offsets (Python ints, any order, duplicates allowed).
 *   Fails only where Python raises ValueError (invalid seeds); the message is
 *   the Python text.
 */
#ifndef RUGP_CRSA_TEXT_H
#define RUGP_CRSA_TEXT_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"
#include "../../include/rugp/pyint.h"

typedef struct rugp_text_slot {
    size_t payload_offset;
    size_t source_end;
    int has_translation_offset;
    size_t translation_offset;
    size_t source_off, source_len;           /* source_text span */
    size_t translation_off, translation_len; /* existing_translation_text span */
    const char *slot_kind;
    const char *evidence;
    uint32_t control_codes; /* bit n set when U+00nn (< 0x20) occurs */
    size_t identity_start;
    size_t identity_end;
} rugp_text_slot;

typedef struct rugp_text_report {
    rugp_text_slot *slots;
    size_t count;
    char **warnings;
    size_t warning_count;
    size_t ambiguous_ascii_pairs;
    size_t vm_command_count;
    int has_vm_pool_base;
    size_t vm_pool_base;
} rugp_text_report;

int rugp_crsa_extract_text_slots(const uint8_t *payload, size_t len, const rugp_pyint *known, size_t nknown,
                                 rugp_text_report *out, rugp_err *err);
void rugp_text_report_free(rugp_text_report *report);

#endif
