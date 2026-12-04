/* Test-only state setup; all load/surface/decode decisions use production logic. */
#include "photon_v6_pm_selector_adapter.c"
void shared_fixture_selector_reset(BYTE *base,int state) {
    reset_state();main_base=base;initialized=1;
    language_state=state;language_state_sequence=7;
}
void shared_fixture_selector_expire(void) { ++language_state_sequence; }
