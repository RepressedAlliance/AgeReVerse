/* Synthetic state setup only; acquire/validate/release use production code. */
#include "photon_v6_pf_selector_adapter.c"
void pf_shared_fixture_reset(int state) {
    reset_runtime_state();initialized=1;shutting_down=0;semantic_gate_disabled=0;
    language_state=state;language_state_sequence=7;
}
void pf_shared_fixture_expire(void) { ++language_state_sequence; }
int pf_shared_fixture_leases_empty(void) {
    return !ordinary_write_leases && !translation_write_leases &&
        lease_census_exact_locked();
}
/* Reuse the production selector's existing causal test-input machinery. The
 * supplied payload must match a target by full native identity;
 * routes, not the broader special57 PNG table, decide which endpoint is live. */
int pf_special_fixture_route(unsigned target,const char *asset,const char *context,
    const BYTE *payload,unsigned bytes) {
    BYTE digest[32];
    if(target>=sizeof(targets)/sizeof(targets[0]))return -1;
    sha256_digest(payload,bytes,digest);
    if(bytes!=targets[target].payload_bytes ||
       fnv1a64(payload,bytes)!=targets[target].payload_fnv1a64 ||
       !digest_matches_hex(digest,targets[target].payload_sha256))return -1;
    for(unsigned i=0;i<sizeof(routes)/sizeof(routes[0]);i++) {
        const RouteDef *r=&routes[i];
        if(r->target_index==(int)target && r->source_asset_id &&
           !strcmp(r->source_asset_id,asset) && r->context_identity_key &&
           !strcmp(r->context_identity_key,context) &&
           route_is_translation_provider(r,(int)target))
            return r->role==ROUTE_TRANSLATION_SECONDARY?1:0;
    }
    return -1;
}
void *pf_special_fixture_begin(unsigned target,unsigned provider,unsigned cached,
    const BYTE *payload,unsigned bytes,int state,PhotonV6PfSelectorDecision *decision) {
    photon_v6_pf_selector_test_reset();
    if(state!=-1 && !photon_v6_pf_selector_test_set_language_live(state))return NULL;
    if(!photon_v6_pf_selector_test_use_payload(payload,bytes))return NULL;
    test_write_pointer(test_object,0x20,(uintptr_t)((BYTE *)test_object+0x60));
    (void)photon_v6_pf_selector_test_run_causal_scenario(target,provider,cached,0,decision);
    return test_object;
}
void pf_special_fixture_wrong_owner(void) {
    if(language_cint_owner)*(uint32_t *)((BYTE *)language_cint_owner+0x20)^=1;
}
