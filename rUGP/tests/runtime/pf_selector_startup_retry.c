#include <stdio.h>

#include "photon_v6_pf_selector_adapter.h"

static int require_exact(const char *name, int exact) {
    if (exact) {
        printf("PASS %s\n", name);
        return 1;
    }
    fprintf(stderr, "FAIL %s\n", name);
    return 0;
}

int main(void) {
    int exact = 1;

    exact &= require_exact(
        "initial_unknown_cref_retry",
        photon_v6_pf_selector_test_initial_unknown_cref_retry_predicate());
    exact &= require_exact(
        "bootstrap_identity_accepts_exact",
        photon_v6_pf_selector_test_bootstrap_predicate(0));
    exact &= require_exact(
        "bootstrap_identity_rejects_drift",
        !photon_v6_pf_selector_test_bootstrap_predicate(1));
    exact &= require_exact(
        "known_route_ambiguity_still_rejected",
        photon_v6_pf_selector_test_route_ambiguity_predicate());
    exact &= require_exact(
        "known_node_aba_still_rejected",
        photon_v6_pf_selector_test_node_aba_predicate());
    exact &= require_exact(
        "known_language_identity_drift_still_rejected",
        photon_v6_pf_selector_test_known_language_identity_drift_predicate());

    return exact ? 0 : 1;
}
