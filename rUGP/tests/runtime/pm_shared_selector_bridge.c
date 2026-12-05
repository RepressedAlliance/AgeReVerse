/* Test-only state setup; all load/surface/decode decisions use production logic. */
#include "photon_v6_pm_selector_adapter.c"
void shared_fixture_selector_reset(BYTE *base,int state) {
    reset_state();main_base=base;initialized=1;
    language_state=state;language_state_sequence=7;
}
void shared_fixture_selector_expire(void) { ++language_state_sequence; }

void pf_shared_fixture_reset(int state) { shared_fixture_selector_reset(NULL, state); }
void pf_shared_fixture_expire(void) { shared_fixture_selector_expire(); }
int pf_shared_fixture_leases_empty(void) {
    return !ordinary_write_lease_count && !translation_write_leases &&
        lease_census_exact_locked();
}
