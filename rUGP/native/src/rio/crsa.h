/* Port of the read path of rUGP/formats/rio/crsa.py (CRsa records).
 *
 * rugp_crsa_decode_encrypted_header  decode_encrypted_header (8 bytes -> size).
 * rugp_crsa_storage_size             crsa_encrypted_storage_size.
 * rugp_crsa_decode_encrypted         decode_crsa_encrypted with chunk checksums.
 * rugp_crsa_read_record              read_crsa_record(path, block_offset): reads
 *                                    the 11-byte header, the encrypted header and
 *                                    only the declared encrypted extent. When the
 *                                    file is shorter, the "truncated" error is
 *                                    produced from the file size without reading
 *                                    past it (Python reads the short tail).
 * rugp_crsa_encode_encrypted         encode_crsa_encrypted(plaintext, key, template_header):
 *                                    template_header (8 bytes or NULL) keeps its low three
 *                                    size-field bits; every chunk, partial or not, gets a checksum.
 * rugp_crsa_decode_count             _decode_count (8/16/32-bit length field).
 * rugp_crsa_parse_unicode_string_at  parse_unicode_string_at.
 * Errors are RUGP_E_CRSA (CrsaRebuildError) with the Python messages, or
 * RUGP_E_OS for open failures.
 */
#ifndef RUGP_CRSA_H
#define RUGP_CRSA_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"

#define RUGP_CRSA_HEADER_SIZE 11
#define RUGP_RIO_KEY 0x7E6B8CE2u

extern const uint8_t rugp_crsa_prefix[6];
extern const uint8_t rugp_crsa_unicode_marker[3];

typedef struct rugp_crsa_record {
    uint8_t header[RUGP_CRSA_HEADER_SIZE];
    rugp_sb plaintext;
    rugp_sb record; /* header + encrypted extent */
} rugp_crsa_record;

typedef struct rugp_unicode_string_record {
    size_t marker_offset;
    size_t text_offset;
    size_t end_offset;
    uint64_t code_units;
    size_t length_field_size;
} rugp_unicode_string_record;

int rugp_crsa_decode_encrypted_header(const uint8_t *header, size_t len, uint32_t *size, rugp_err *err);
int rugp_crsa_storage_size(uint64_t plain_size, uint64_t *out, rugp_err *err);
int rugp_crsa_decode_encrypted(const uint8_t *data, size_t len, uint32_t key, rugp_sb *plaintext, size_t *consumed,
                               rugp_err *err);
int rugp_crsa_read_record(const char *path, int64_t block_offset, rugp_crsa_record *out, rugp_err *err);
void rugp_crsa_record_free(rugp_crsa_record *record);
int rugp_crsa_encode_encrypted(const uint8_t *plaintext, size_t size, uint32_t key, const uint8_t *template_header,
                               rugp_sb *out, rugp_err *err);
int rugp_crsa_decode_count(const uint8_t *data, size_t len, size_t offset, uint64_t *value, size_t *size,
                           rugp_err *err);
int rugp_crsa_parse_unicode_string_at(const uint8_t *data, size_t len, size_t marker_offset,
                                      rugp_unicode_string_record *out, rugp_err *err);

#endif
