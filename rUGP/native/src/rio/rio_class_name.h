/* rUGP serialized class names (bit-packed MFC CRuntimeClass names).
 *
 * rio_decode_class_name(encoded, size, out) appends the decoded name to out as
 * UTF-8, exactly like decode_class_name() in rUGP/tools/catalog/rio_inventory.py:
 * reading stops at the end of the input or at a decoded NUL, and an 8-bit escape
 * produces chr(value), which is Latin-1 and is written here as UTF-8. It never
 * fails. Licensing: the C file carries the GARbro (morkt, MIT) notice.
 */
#ifndef RUGP_RIO_CLASS_NAME_H
#define RUGP_RIO_CLASS_NAME_H

#include "../../include/rugp/base.h"

void rio_decode_class_name(const uint8_t *encoded, size_t size, rugp_sb *out);

#endif
