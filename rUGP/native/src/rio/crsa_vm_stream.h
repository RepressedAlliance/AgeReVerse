/* Sequential, read-only CRsa v18 VM stream parser (port of rUGP/formats/rio/crsa_vm_stream.py).
 *
 * crsa_vm_parse(payload, size, game, &parsed, err) parses the whole payload or fails
 * with Python's message (VmStreamError text "0x1a command_3:CVmCall: ..."); it never
 * returns partial success. Errors: RUGP_E_VM_STREAM (VmStreamError), UnicodeDecodeError
 * for non-ASCII names, KeyError 'fields', RecursionError past crsa_vm_depth_limit nested
 * objects, and the schema errors below.
 *
 * Schema: the descriptors are read at run time from crsa_vm_schema.json, once per
 * process, on the first parse (Python reads it on every parse; the file does not
 * change during a run). The path is $RUGP_CRSA_VM_SCHEMA when set and non-empty,
 * otherwise ../../formats/rio/crsa_vm_schema.json next to the executable
 * (rUGP/native/build/ -> rUGP/formats/rio/); crsa_vm_schema_path() returns it.
 * Python's checks are kept: format_version == 1 and the game present, else
 * ValueError "unsupported CRsa schema: <game>"; integer descriptor keys; every type
 * address present (KeyError). An unreadable file is an OSError naming the path and
 * the variable; a row whose values do not have the bundled file's types is a
 * ValueError "invalid CRsa VM schema ...".
 *
 * The parse result mirrors the Python dict:
 *   archive_version, archive_flags, version, allocation, command_count, metadata,
 *   pool_base, pool_end, pool_units, suffix_refs, zero_padding, cache_entries;
 *   commands / strings - Python-shaped value trees (crsa_vv), kept so that
 *   crsa_vv_semantic_equal() can reproduce crsa_vm_edit._semantic(...) comparisons,
 *   including shared (cached) objects;
 *   infos[i] - per command name/target/offsets and the CVmMsg3 records.
 * crsa_vm_native_message_commands() is native_message_commands(): the CVmMsg3
 * commands in order. crsa_vm_parsed_free() releases everything (one arena).
 *
 * Text values are UTF-8, except width-1 CStrings, which keep their cp932 bytes
 * (flag cp932 = 1); equal bytes mean equal decoded text for the comparisons used.
 * The resource_references list of the Python result is not built (no caller uses it).
 */
#ifndef RUGP_RIO_CRSA_VM_STREAM_H
#define RUGP_RIO_CRSA_VM_STREAM_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"

typedef struct crsa_vv_arena_block {
    struct crsa_vv_arena_block *next;
    size_t used, size;
    unsigned char data[];
} crsa_vv_arena_block;

typedef struct crsa_vv_arena {
    crsa_vv_arena_block *head;
} crsa_vv_arena;

typedef enum crsa_vv_kind {
    CRSA_VV_NONE,
    CRSA_VV_BOOL,
    CRSA_VV_INT,
    CRSA_VV_STR,
    CRSA_VV_DICT,
    CRSA_VV_LIST,
    CRSA_VV_TUPLE
} crsa_vv_kind;

typedef struct crsa_vm_model crsa_vm_model;
typedef struct crsa_vv crsa_vv;
typedef struct crsa_vv_pair {
    const char *key;
    crsa_vv *value;
} crsa_vv_pair;

struct crsa_vv {
    crsa_vv_kind kind;
    int cp932;           /* CRSA_VV_STR holding raw cp932 bytes */
    unsigned char visit; /* crsa_vv_semantic_check state */
    union {
        int64_t num;
        struct {
            const char *data;
            size_t len;
        } str;
        struct {
            void *items; /* crsa_vv_pair* for dicts, crsa_vv** for lists/tuples */
            size_t count, cap;
        } seq;
    } u;
};

typedef struct crsa_vm_command_info {
    const char *name;
    uint32_t target, flags;
    uint64_t offset, body, end;
    int is_msg3;
    uint16_t group, index;
    size_t first_count, second_count;
    crsa_vv **first_records; /* CVmMsg3: tuples of three ints inside the commands tree */
    uint16_t (*second_records)[6];
} crsa_vm_command_info;

typedef struct crsa_vm_message_command {
    uint64_t object_offset, body_offset, end_offset;
    uint32_t command_offset, flags;
    uint16_t string_group, string_index;
    size_t first_count, second_count;
    uint32_t (*first_records)[3];
    uint16_t (*second_records)[6];
} crsa_vm_message_command;

typedef struct crsa_vm_parsed {
    crsa_vv_arena arena;
    uint32_t archive_version, archive_flags, version, allocation, command_count, metadata;
    uint64_t pool_base, pool_end;
    uint32_t pool_units;
    uint64_t suffix_refs, zero_padding, cache_entries;
    crsa_vv *commands;
    crsa_vv *strings;
    crsa_vm_command_info *infos;
    size_t info_count;
    crsa_vm_message_command *messages;
    size_t message_count;
} crsa_vm_parsed;

int crsa_vm_parse(const uint8_t *payload, size_t size, const char *game, crsa_vm_parsed *out, rugp_err *err);
void crsa_vm_parsed_free(crsa_vm_parsed *parsed);

/* Python `_semantic(a) == _semantic(b)` from crsa_vm_edit.py (positions removed).
 * Call crsa_vv_semantic_check on both trees first. */
int crsa_vv_semantic_equal(const crsa_vv *a, const crsa_vv *b);
/* _semantic(value) recursion: a value that contains itself (a native object whose
 * field refers back to it through the cache) is RecursionError, as in Python. */
int crsa_vv_semantic_check(crsa_vv *value, rugp_err *err);
char *crsa_vm_schema_path(void);
extern int crsa_vm_depth_limit;
/* Python Counter equality of command class names between two parses. */
int crsa_vm_classes_equal(const crsa_vm_parsed *a, const crsa_vm_parsed *b);
/* Append repr(value) as Python prints it. */
void crsa_vv_repr(rugp_sb *out, const crsa_vv *value);

#endif
