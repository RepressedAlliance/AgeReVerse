/* Language diagnostics must describe committed state after releasing its lock. */
#include "photon_v6_pm_selector_adapter.c"
#include <stdio.h>

static unsigned records;
static int callback_lock_free = 1;
static int32_t captured_state;
static uint32_t captured_generation, captured_target;
static const char *captured_event;

void photon_v6_native_diagnostic_pm_language(const char *event,
    int32_t state, uint32_t generation, uintptr_t self, uintptr_t owner,
    uint32_t target_index) {
    (void)self; (void)owner;
    if (TryAcquireSRWLockExclusive(&state_lock))
        ReleaseSRWLockExclusive(&state_lock);
    else callback_lock_free = 0;
    ++records;
    captured_event = event;
    captured_state = state;
    captured_generation = generation;
    captured_target = target_index;
}

/* The setter trace is linked through the adapter but unused in this test. */
void photon_v6_native_diagnostic_pm_language_store(
    const PhotonV6PmLanguageStoreTrace *trace) {
    (void)trace;
}

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void) {
    BYTE self[32] = {0}, owner[32] = {0};
    reset_state();
    initialized = 1;
    CHECK(begin_language_transition(1));
    CHECK(finish_language_transition(1, 1, self, owner));
    CHECK(records == 1 && callback_lock_free && captured_state == 1);
    CHECK(captured_generation == (uint32_t)language_state_sequence);
    CHECK(strcmp(captured_event, "pm_language_identity_bound") == 0);
    CHECK(begin_language_transition(0));
    CHECK(revoke_language_binding());
    CHECK(records == 2 && callback_lock_free && captured_state == -1);
    CHECK(captured_generation == (uint32_t)language_state_sequence);
    CHECK(strcmp(captured_event, "pm_language_binding_revoked") == 0);
    LONG previous_generation = InterlockedCompareExchange(&language_state_sequence, 0, 0);
    CHECK(!bootstrap_language(NULL, NULL, 0, previous_generation));
    CHECK(records == 2 && language_state == -1);
    CHECK(language_state_sequence == previous_generation);
    CHECK(bootstrap_language(NULL, NULL, 39, previous_generation));
    CHECK(language_state_sequence == previous_generation + 1);
    CHECK(records == 3 && callback_lock_free && captured_state == 1 && language_state == 1);
    CHECK(captured_target == 39 && captured_generation == (uint32_t)language_state_sequence);
    CHECK(strcmp(captured_event, "pm_language_translation_witness") == 0);
    printf("{\"passed\":true,\"callbacks\":%u,\"callbacks_outside_lock\":true}\n", records);
    return 0;
}
