/* Authenticate the same generated table contract used before selector init. */
#include "photon_v6_pm_selector_adapter.c"
#include <stdio.h>

int main(void) {
    int valid = pm_special_table_valid();
    printf("{\"valid\":%d,\"target_count\":%u,\"witness_first\":%u,"
           "\"witness_count\":%u}\n", valid,
           (unsigned)PHOTON_V6_PM_SPECIAL_CR6_TARGET_COUNT,
           (unsigned)PHOTON_V6_PM_TRANSLATION_WITNESS_FIRST_INDEX,
           (unsigned)PHOTON_V6_PM_TRANSLATION_WITNESS_COUNT);
    return valid ? 0 : 1;
}
