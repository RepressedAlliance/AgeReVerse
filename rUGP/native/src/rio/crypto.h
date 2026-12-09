/* Port of the parts of rUGP/formats/rio/crypto.py that the CRsa writeback
 * tools use. Errors are RUGP_E_RIO_REBUILD (RioRebuildError) with Python's text.
 *
 * rugp_rio_round_up(value, alignment)        round_up for valid arguments.
 * rugp_rio_decode_extent_offset(raw, unit)  ((raw - bias) & 0xFFFFFFFF) * unit.
 * rugp_rio_encode_extent_offset(off, unit, &raw, err)
 * rugp_rio_decode_extent_size(raw)
 * rugp_rio_encode_extent_size(size, &raw, err)
 * rugp_rio_decode_encrypted_block(data, n, key, &plaintext, &consumed, err)
 *     the GARbro-compatible reader: checks only full 0x20-byte chunks.
 */
#ifndef RUGP_RIO_CRYPTO_H
#define RUGP_RIO_CRYPTO_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"

#define RUGP_RIO_EXTENT_OFFSET_BIAS 0xA2FB6AD1u
#define RUGP_RIO_EXTENT_SIZE_BIAS 0xE7B5D9F8u

uint64_t rugp_rio_round_up(uint64_t value, uint64_t alignment);
uint64_t rugp_rio_decode_extent_offset(uint32_t raw_offset, uint64_t unit_size);
int rugp_rio_encode_extent_offset(uint64_t byte_offset, uint64_t unit_size, uint32_t *raw, rugp_err *err);
uint32_t rugp_rio_decode_extent_size(uint32_t raw_size);
int rugp_rio_encode_extent_size(uint64_t size, uint32_t *raw, rugp_err *err);
uint32_t rugp_rio_advance_key(uint32_t key);
int rugp_rio_decode_encrypted_block(const uint8_t *data, size_t len, uint32_t key, rugp_sb *plaintext, size_t *consumed,
                                    rugp_err *err);

#endif
