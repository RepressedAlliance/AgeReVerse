/* Read-only rUGP directory inventory: the parts of build_inventory() in
 * rUGP/tools/catalog/rio_inventory.py that audit-crsa-display-gaps reaches.
 * That Python module is itself a port of GARbro ArcFormats/rUGP/ArcRIO.cs;
 * rio_inventory.c carries the GARbro (morkt, MIT) notice.
 *
 * rio_build_inventory(ici, main_rio, volumes, nvolumes, caller_frames, &report, err)
 *   build_inventory(ici=ici, main_rio=main_rio, volumes=[...]) with the extra
 *   volumes given as paths that are matched to the ICI by file name. Paths are
 *   display strings (str(pathlib.Path)); the report omits them. report is the
 *   returned dict as a rugp_json tree (keys in Python order).
 *   caller_frames is the number of Python frames active when build_inventory
 *   is called (2 for `python audit_crsa_display_gaps.py`: <module> and
 *   audit()). It places the RecursionError that CPython 3.12 raises (recursion
 *   limit 1000) for deeply nested RIO references; the C reader stops there too.
 * Errors carry the Python message text. Kinds: InventoryError -> RUGP_E_VALUE,
 * EOFError -> RUGP_E_EOF, NotImplementedError -> RUGP_E_RUNTIME,
 * FileNotFoundError and other OSError -> RUGP_E_OS, RecursionError ->
 * RUGP_E_RECURSION. Every file is opened read-only.
 */
#ifndef RUGP_RIO_INVENTORY_H
#define RUGP_RIO_INVENTORY_H

#include "../../include/rugp/base.h"
#include "../../include/rugp/error.h"
#include "../../include/rugp/json.h"

int rio_build_inventory(const char *ici, const char *main_rio, char *const *volumes, size_t nvolumes,
                        int caller_frames, rugp_json **report, rugp_err *err);

#endif
