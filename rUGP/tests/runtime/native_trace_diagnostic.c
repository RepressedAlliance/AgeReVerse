/* Exercise the actual diagnostic serializer without a host, selector or game. */
#include "photon_v6_pm_native_runtime.c"
#include <stdio.h>

int wmain(int argc, wchar_t **argv) {
    ObjectBinding binding;
    PhotonV6PfSelectorDecision decision;
    PhotonV6ExactOverlayReport report;
    if (argc != 2 || wcslen(argv[1]) >= ARRAYSIZE(ordinary_root)) return 2;
    wcscpy(ordinary_root, argv[1]);
    memset(&binding, 0, sizeof(binding));
    memset(&decision, 0, sizeof(decision));
    memset(&report, 0, sizeof(report));
    binding.binding_sequence = 17;
    binding.selector_special57_tracked = 1;
    binding.payload_bytes = 44674;
    binding.payload_fnv1a64 = UINT64_C(0xF2294F909433DF9A);
    decision.language_state = 1;
    decision.language_state_sequence = 3;
    decision.language_state_known = 1;
    decision.target_index = 78;
    decision.object_generation = 12;
    decision.selected_surface_sequence = 9;
    decision.payload_bytes = binding.payload_bytes;
    decision.payload_fnv1a64 = binding.payload_fnv1a64;
    decision.payload_sha256[0] = 0xAB;
    decision.special_source_asset_id = "pm:rio003:0x41b74520";
    decision.special_context_identity_key = "context with quote\" and newline\n";
    report.destination_committed = 1;
    report.transaction.requested_rgba_fnv1a64 = UINT64_C(0x1234567890ABCDEF);
    report.transaction.readback_rgba_fnv1a64 = UINT64_C(0x1234567890ABCDEF);
    diagnostic_trace_event("decode_special_commit", &binding, NULL, 1,
        0, 0, 0, 0, 0, 0, 0, &report, 1, &decision);
    decision.special_source_asset_id = "unsafe\"\nidentifier";
    diagnostic_trace_event("unsafe_identifier", &binding, NULL, 1,
        0, 0, 0, 0, 0, 0, 0, NULL, -1, &decision);
    diagnostic_trace_event("no_selector", NULL, NULL, 0,
        0, 0, 0, 0, 0, 0, 0, NULL, -1, NULL);
    photon_v6_native_diagnostic_pm_language("pm_language_setter", 1, 3,
        (uintptr_t)0x1234, (uintptr_t)0x5678, UINT32_MAX);
    InterlockedExchange(&diagnostic_trace_ordinal, 8192);
    diagnostic_trace_event("over_cap", NULL, NULL, 0,
        0, 0, 0, 0, 0, 0, 0, NULL, -1, NULL);
    return 0;
}
