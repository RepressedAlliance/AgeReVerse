/* Port of the read-only functions of rUGP/formats/rio/crsa_vm_pool.py that
 * the CRsa text extractor reaches (CVMMsg3 command stream and string pool).
 * The file is not named crsa_vm_pool.c because src/rio/crsa_vm_* belongs to
 * other work in progress.
 *
 * rugp_cvm_find_message_commands   find_vm_message_commands (an empty list when
 *                                  the payload has no CVMMsg3 declaration).
 * rugp_cvm_parse_direct_pool       parse_direct_pool (+ extract_direct_slot).
 * rugp_cvm_parse_pool              parse_pool (validation only; the layout is
 *                                  not needed by the extractor).
 * rugp_cvm_infer_direct_pool_base  infer_direct_pool_base.
 * rugp_cvm_infer_pool_base         infer_pool_base.
 * Errors are RUGP_E_CVM_POOL (CvmPoolError) with the Python messages.
 */
#ifndef RUGP_CVM_MSG3_POOL_H
#define RUGP_CVM_MSG3_POOL_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"

typedef struct rugp_cvm_command {
    int64_t object_offset;
    size_t body_offset;
    size_t end_offset;
    int has_class_reference;
    uint32_t class_reference;
    uint32_t command_offset;
    uint32_t flags;
    uint32_t string_group;
    uint32_t string_index;
    uint32_t source_index;      /* first_records[0][0] */
    uint32_t translation_index; /* first_records[1][0] */
} rugp_cvm_command;

typedef struct rugp_cvm_commands {
    rugp_cvm_command *items;
    size_t count;
} rugp_cvm_commands;

/* DirectSlot: raw = payload[offset : offset + raw_len];
 * text = payload[offset + prefix_size : offset + raw_len - 2]. */
typedef struct rugp_cvm_slot {
    uint32_t index;
    size_t offset;
    size_t prefix_size;
    size_t raw_len;
} rugp_cvm_slot;

typedef struct rugp_cvm_direct_pool {
    size_t base;
    uint32_t declared_units;
    uint64_t end;
    rugp_cvm_slot (*slots)[2];
    size_t count;
} rugp_cvm_direct_pool;

int rugp_cvm_find_message_commands(const uint8_t *payload, size_t len, rugp_cvm_commands *out, rugp_err *err);
void rugp_cvm_commands_free(rugp_cvm_commands *commands);
int rugp_cvm_parse_direct_pool(const uint8_t *payload, size_t len, const rugp_cvm_commands *commands, int64_t base,
                               rugp_cvm_direct_pool *out, rugp_err *err);
void rugp_cvm_direct_pool_free(rugp_cvm_direct_pool *pool);
int rugp_cvm_parse_pool(const uint8_t *payload, size_t len, const rugp_cvm_commands *commands, int64_t base,
                        rugp_err *err);
int rugp_cvm_infer_direct_pool_base(const uint8_t *payload, size_t len, const rugp_cvm_commands *commands,
                                    size_t *base, rugp_err *err);
int rugp_cvm_infer_pool_base(const uint8_t *payload, size_t len, const rugp_cvm_commands *commands, size_t *base,
                             rugp_err *err);

#endif
