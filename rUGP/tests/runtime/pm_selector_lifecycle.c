/* Replay the real language flag and the lookalike written during album entry. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include "../../runtime/src/photon_v6_pm_selector_adapter.c"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static int ignore_store;
static unsigned calls;
static uintptr_t __attribute__((thiscall)) store_value(void *self, uint32_t value) {
    ++calls;
    if (!ignore_store) ((uint32_t *)self)[4] = value;
    return UINT32_C(0x12345678);
}
typedef struct TestFlag {
    uint32_t object[5];
    uint32_t owner[11];
    uint32_t vm[7];
} TestFlag;

static void init_flag(TestFlag *flag, uint32_t archive_key, uint32_t command) {
    static const WCHAR marker[] = L"_$unrefix";
    flag->object[0] = (uint32_t)(uintptr_t)(main_base + PM_CINT_VTABLE_RVA);
    flag->object[1] = (uint32_t)(uintptr_t)flag->owner;
    flag->object[3] = (uint32_t)(uintptr_t)(main_base + PM_CINT_TYPE_METADATA_RVA);
    flag->owner[0] = (uint32_t)(uintptr_t)flag->object;
    flag->owner[2] = (uint32_t)(uintptr_t)marker;
    flag->owner[5] = (uint32_t)(uintptr_t)(main_base + PM_CINT_OWNER_DESCRIPTOR_RVA);
    flag->owner[7] = UINT32_C(0xC1080300);
    flag->owner[8] = archive_key;
    flag->owner[9] = UINT32_C(0xE7B699FE);
    flag->vm[0] = (uint32_t)(uintptr_t)(main_base + PM_CVM_FLAG_OP_VTABLE_RVA);
    flag->vm[2] = command;
    flag->vm[4] = flag->object[1];
}

static uintptr_t write_flag(TestFlag *flag, uint32_t value) {
    return hook_cint_setter_dispatch(flag->object, value, (uintptr_t)flag->vm);
}

int main(void) {
    TestFlag language = {0}, album = {0};
    uint32_t *meta;
    uint32_t token = 0, generation = 0;
    uint32_t allow = 0, owner_marker;
    int32_t observed;
    LONG old_generation;
    main_base = VirtualAlloc(NULL, PM_SIZE_OF_IMAGE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    CHECK(main_base);
    *(uint32_t *)(main_base + PM_CVM_FLAG_OP_VTABLE_RVA + 0x1c) =
        (uint32_t)(uintptr_t)(main_base + PM_CVM_FLAG_OP_EXEC_RVA);
    meta = (uint32_t *)(main_base + PM_CINT_TYPE_METADATA_RVA);
    meta[1] = 4;
    meta[2] = UINT32_C(0x96000000);
    init_flag(&language, UINT32_C(0xA2FD964A), 0x22);
    init_flag(&album, UINT32_C(0xB6D5E2D3), 0x237);
    reset_state();
    initialized = 1;
    real_cint_setter = store_value;
    CHECK(write_flag(&album, 0) == 0x12345678);
    CHECK(language_state == PHOTON_V6_PF_SELECTOR_LANGUAGE_UNKNOWN && !language_cint_this);
    CHECK(write_flag(&language, 1) == 0x12345678);
    CHECK(language_cint_this == language.object && language_state == 1 && !fatal_latch);
    old_generation = language_state_sequence;
    /* Actual album entry makes two writes with the same CInt layout. */
    CHECK(write_flag(&album, 0) == 0x12345678);
    album.vm[2] = 312;
    CHECK(write_flag(&album, 0) == 0x12345678);
    CHECK(language_state == 1 && language_state_sequence == old_generation);
    CHECK(photon_v6_pf_selector_adapter_ordinary_lease_acquire(&token, &generation));
    photon_v6_pf_selector_adapter_ordinary_lease_release(token, generation);
    /* A malformed store against the real archive flag still closes the gate. */
    meta[2] = UINT32_C(0x96000001);
    CHECK(write_flag(&language, 0) == 0x12345678);
    CHECK(language.object[4] == 0 && calls == 5 && !fatal_latch);
    CHECK(!language_cint_this && !language_cint_owner && !language_transition_inflight);
    CHECK(language_state == PHOTON_V6_PF_SELECTOR_LANGUAGE_UNKNOWN);
    CHECK(language_state_sequence > old_generation);
    CHECK(!photon_v6_pf_selector_adapter_ordinary_lease_acquire(&token, &generation));
    /* Reopen the language control: exact Japanese/Translation actions work. */
    meta[2] = UINT32_C(0x96000000);
    language.vm[2] = 0x237;
    CHECK(write_flag(&language, 0) == 0x12345678);
    CHECK(language_state == 0 && !fatal_latch);
    CHECK(!photon_v6_pf_selector_adapter_ordinary_lease_acquire(&token, &generation));
    CHECK(write_flag(&language, 1) == 0x12345678);
    CHECK(language_state == 1 && !fatal_latch);
    CHECK(photon_v6_pf_selector_adapter_ordinary_lease_acquire(&token, &generation));
    photon_v6_pf_selector_adapter_ordinary_lease_release(token, generation);
    CHECK(!fatal_latch);
    /* The original engine changes these owner flags as part of the store. */
    language.owner[7] ^= UINT32_C(0x00000100);
    CHECK(write_flag(&language, 0) == 0x12345678 && language_state == 0);
    CHECK(write_flag(&language, 1) == 0x12345678 && language_state == 1);
    owner_marker = language.owner[2];
    language.owner[2] = 0;
    CHECK(write_flag(&language, 0) == 0x12345678 && !fatal_latch);
    CHECK(language_state == PHOTON_V6_PF_SELECTOR_LANGUAGE_UNKNOWN);
    language.owner[2] = owner_marker;
    CHECK(write_flag(&language, 1) == 0x12345678 && language_state == 1);
    /* Exact identity plus a failed engine write still fails closed. */
    ignore_store = 1;
    (void)write_flag(&language, 0);
    CHECK(fatal_latch && language.object[4] == 1);
    /* An owned lease must prevent revocation/store, rather than deadlocking. */
    reset_state();
    initialized = 1;
    ignore_store = 0;
    (void)write_flag(&language, 1);
    CHECK(photon_v6_pf_selector_adapter_ordinary_lease_acquire(&token, &generation));
    meta[2] = UINT32_C(0x96000001);
    calls = 0;
    (void)write_flag(&language, 0);
    CHECK(fatal_latch && language.object[4] == 1 && calls == 0);

    /* Saved settings may already be present when the hook is installed. */
    meta[2] = UINT32_C(0x96000000);
    reset_state();
    initialized = 1;
    CHECK(photon_v6_pf_selector_adapter_language_query(&observed, &generation, &allow));
    CHECK(observed == 1 && generation == 1 && allow == 1 && language_cint_this == language.object);

    reset_state();
    initialized = 1;
    language.object[4] = 0;
    photon_test_image_language = UINT32_MAX;
    CHECK(!photon_v6_pf_selector_adapter_language_query(&observed, &generation, &allow));
    CHECK(observed == 0 && generation == 1 && allow == 0 && language_cint_this == language.object);
    CHECK(photon_v6_saved_route_language() == 1 && language.object[4] == 1);
    CHECK(photon_v6_pf_selector_adapter_language_query(&observed, &generation, &allow));
    CHECK(observed == 1 && generation == 2 && allow == 1);
    CHECK(write_flag(&language, 0) == 0x12345678);
    CHECK(photon_v6_saved_route_language() == 0 && language.object[4] == 0);

    /* An explicit Japanese choice survives a new selector session. A native
     * startup assignment consumes it without writing a new preference. */
    CHECK(photon_test_image_language == 0);
    reset_state();
    initialized = 1;
    language.vm[2] = 0x22;
    language.vm[3] = 0x06;
    CHECK(write_flag(&language, 1) == 0x12345678);
    CHECK(language.object[4] == 0 && language_state == 0);
    CHECK(photon_v6_saved_route_language() == 0 && photon_test_image_language == 0);

    language.vm[2] = 0x237;
    CHECK(write_flag(&language, 1) == 0x12345678);
    CHECK(photon_test_image_language == 1);
    reset_state();
    initialized = 1;
    language.object[4] = 0;
    CHECK(photon_v6_saved_route_language() == 1 && language.object[4] == 1);

    reset_state();
    initialized = 1;
    CHECK(write_flag(&language, 0) == 0x12345678);
    CHECK(photon_v6_saved_route_language() == 0 && language.object[4] == 0);

    reset_state();
    initialized = 1;
    album.owner[8] = PM_IMAGE_LANGUAGE_ARCHIVE_KEY;
    album.object[4] = 1;
    CHECK(!photon_v6_pf_selector_adapter_language_query(&observed, &generation, &allow));
    CHECK(observed == PHOTON_V6_PF_SELECTOR_LANGUAGE_UNKNOWN && generation == 0 && allow == 0);

    reset_state();
    initialized = 1;
    album.object[4] = 99;
    CHECK(!photon_v6_pf_selector_adapter_language_query(&observed, &generation, &allow));
    CHECK(observed == PHOTON_V6_PF_SELECTOR_LANGUAGE_UNKNOWN && generation == 0 && allow == 0);
    puts("{\"passed\":true,\"album_flag_ignored\":true,\"unknown_denies_translation\":true,\"exact_rebind\":true,\"mutable_owner_flags\":true,\"invalid_owner_marker_denied\":true,\"failed_store_rejected\":true,\"owned_lease_rejected\":true,\"cold_chinese\":true,\"cold_japanese\":true,\"ambiguous_owner_rejected\":true}");
    return 0;
}
