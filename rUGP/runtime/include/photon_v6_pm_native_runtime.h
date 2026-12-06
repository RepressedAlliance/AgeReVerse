#ifndef PHOTON_V6_PM_NATIVE_RUNTIME_H
#define PHOTON_V6_PM_NATIVE_RUNTIME_H

#include "photon_v6_pf_native_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

/* PF and PM deliberately share one status ABI.  PM now exposes the selector
 * lifecycle and identity counters as well, so truncating this structure to
 * the pre-selector PM layout would make readiness checks read past the end. */
typedef PhotonV6PfNativeStatus PhotonV6PmNativeStatus;

int photon_v6_pm_native_runtime_init(const wchar_t *ordinary_bundle_root);
void photon_v6_pm_native_runtime_shutdown(void);
void photon_v6_pm_native_runtime_query(PhotonV6PmNativeStatus *status);

#if defined(PHOTON_V6_NATIVE_DIAGNOSTIC_TRACE)
typedef struct PhotonV6PmLanguageStoreTrace {
    uintptr_t object;
    uintptr_t owner;
    uint32_t owner_descriptor_rva;
    uint32_t owner_archive_key;
    uint32_t owner_archive_extent;
    uint32_t owner_has_object;
    uint32_t object_descriptor_rva;
    uint32_t object_type;
    uint32_t vm_command;
    uint32_t vm_source;
    uint32_t vm_opcode;
    uint32_t vm_targets_owner;
    uint32_t previous;
    uint32_t requested;
    uint32_t stored;
    int32_t language_before;
    uint32_t binding_revoked;
} PhotonV6PmLanguageStoreTrace;

/* Selector events carry snapshots and never read back into selector state. */
void photon_v6_native_diagnostic_pm_language(const char *event,
    int32_t state, uint32_t generation, uintptr_t self, uintptr_t owner,
    uint32_t target_index);
void photon_v6_native_diagnostic_pm_language_store(
    const PhotonV6PmLanguageStoreTrace *trace);
#endif

#ifdef __cplusplus
}
#endif

#endif
