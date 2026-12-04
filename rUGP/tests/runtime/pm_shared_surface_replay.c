/* Actual C load/surface/prepare/commit path; retail decoder and state setup simulated. */
#include "photon_v6_pm_native_runtime.c"
#include "photon_v6_special57_table.generated.h"
#include <stdio.h>
void shared_fixture_selector_reset(BYTE *,int);
void shared_fixture_selector_expire(void);
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
static uint32_t width,height;
static BYTE *zero;
static int stride,alternate,compose,expire;
static int was_prepared,clean_before;
static uintptr_t __attribute__((thiscall)) simulated_load(void *object,void *stream) {
    (void)object;(void)stream;return 1;
}
static uintptr_t __attribute__((thiscall)) simulated_surface(void *secondary,void *a1,uintptr_t a2,uintptr_t a3,void *a4) {
    (void)a1;(void)a2;(void)a3;(void)a4;
    BYTE *object=(BYTE *)secondary-12;
    BYTE metadata[10]={0};metadata[7]=(BYTE)compose;
    uint32_t rb=width|(height<<16);
    void *prepared=alternate ? photon_v6_pf_alt_decode_prepare(object+0x60,metadata,(uint32_t)(uintptr_t)zero,(uint32_t)-stride,0,rb)
        : photon_v6_pf_decode_prepare(object+0x60,(uint32_t)(uintptr_t)zero,(uint32_t)-stride,0,rb,0,rb,compose?0:1);
    was_prepared=prepared!=NULL;clean_before=1;
    for(uint32_t y=0;y<height;y++) {
        BYTE *dst=zero+(intptr_t)y*stride;
        for(uint32_t x=0;x<width*4;x++) if(dst[x]!=0x5a) clean_before=0;
        memset(dst,0x33,width*4);
    }
    if(expire)shared_fixture_selector_expire();
    if(prepared)photon_v6_pf_decode_commit(prepared);
    return 1;
}
static int filled(const BYTE *p,size_t n,BYTE value) {
    for(size_t i=0;i<n;i++)if(p[i]!=value)return 0;
    return 1;
}
static BYTE expected_channel(const BYTE *s,unsigned channel,int mode) {
    unsigned a=((unsigned)s[3]*128+127)/255;
    if(!mode)return a ? (channel==3 ? (BYTE)a : s[channel]) : 0;
    if(channel==3)return (BYTE)(a>90?a:90);
    if(a==128)return s[channel];
    int product=((int)s[channel]-90)*(int)a;
    return (BYTE)(90+(product>=0 ? product/128 : -((-product+127)/128)));
}

static int check_pm_provider_identities(void) {
    for (uint32_t index = 0; index < PHOTON_V6_PM_SPECIAL_CR6_TARGET_COUNT; ++index) {
        const PhotonV6PmSpecialCr6Target *target = &photon_v6_pm_special_cr6_targets[index];
        PhotonV6PfSelectorDecision decision = {0};
        decision.target_index = index;
        decision.provider_role = PHOTON_V6_PF_SELECTOR_PROVIDER_TRANSLATION_PRIMARY;
        decision.raw_handle = target->stable_identity;
        decision.special_source_asset_id = target->source_asset_id;
        decision.special_context_identity_key = target->context_identity_key;
        /* PM menu targets at indices 5 and 6 must use the same PM identity
         * contract as the rest of the table. PF reserves those indices. */
        if (!selector_translation_provider_exact(&decision)) return 0;
        decision.raw_handle ^= UINT32_C(1);
        if (selector_translation_provider_exact(&decision)) return 0;
        decision.raw_handle = target->stable_identity;
        decision.special_source_asset_id = "pf:rio000:0x1cc0ea48";
        if (selector_translation_provider_exact(&decision)) return 0;
        decision.special_source_asset_id = target->source_asset_id;
        decision.special_context_identity_key = "invalid fixture context";
        if (selector_translation_provider_exact(&decision)) return 0;
        decision.special_context_identity_key = target->context_identity_key;
        decision.provider_role = PHOTON_V6_PF_SELECTOR_PROVIDER_TRANSLATION_SECONDARY;
        if (selector_translation_provider_exact(&decision)) return 0;
    }
    return 1;
}

int wmain(int argc,wchar_t **argv) {
    CHECK(argc==10);
    CHECK(check_pm_provider_identities());
    unsigned index=wcstoul(argv[3],NULL,10),n=wcstoul(argv[6],NULL,10);
    width=wcstoul(argv[4],NULL,10);height=wcstoul(argv[5],NULL,10);
    CHECK(index<PHOTON_V6_PM_SPECIAL_CR6_TARGET_COUNT);
    const PhotonV6PmSpecialCr6Target *target=&photon_v6_pm_special_cr6_targets[index];
    CHECK(target->stable_identity==index+1);
    const int translation_witness = index >= PHOTON_V6_PM_TRANSLATION_WITNESS_FIRST_INDEX &&
        index - PHOTON_V6_PM_TRANSLATION_WITNESS_FIRST_INDEX < PHOTON_V6_PM_TRANSLATION_WITNESS_COUNT;
    char asset[256],context[512];
    CHECK(wcstombs(asset,argv[7],sizeof(asset))<sizeof(asset));
    CHECK(wcstombs(context,argv[8],sizeof(context))<sizeof(context));
    CHECK(!strcmp(target->source_asset_id,asset));
    CHECK(!strcmp(target->context_identity_key,context));
    const PhotonV6Special57Entry *entry=NULL;
    for(size_t i=0;i<PHOTON_V6_SPECIAL57_ENTRY_COUNT;i++) {
        if(photon_v6_special57_entries[i].game==PHOTON_V6_SPECIAL57_GAME_PM &&
           !strcmp(photon_v6_special57_entries[i].source_asset_id,asset) &&
           !strcmp(photon_v6_special57_entries[i].context_identity_key,context)) {
            entry=&photon_v6_special57_entries[i];break;
        }
    }
    CHECK(entry && !wcscmp(entry->relative_path,argv[9]));
    FILE *file=_wfopen(argv[2],L"rb");CHECK(file);
    BYTE *payload=HeapAlloc(GetProcessHeap(),0,n);CHECK(payload);
    CHECK(fread(payload,1,n,file)==n && fgetc(file)==EOF);fclose(file);
    CHECK(n==target->payload_bytes && fnv1a64(payload,n)==target->payload_fnv1a64);
    CHECK(wcslen(argv[1])<ARRAYSIZE(ordinary_root));wcscpy(ordinary_root,argv[1]);
    PhotonV6Special57Image source={0};
    CHECK(photon_v6_special57_sidecar_load(argv[1],PHOTON_V6_SPECIAL57_GAME_PM,target->source_asset_id,target->context_identity_key,n,target->payload_fnv1a64,&source)==PHOTON_V6_SPECIAL57_LOAD_OK);
    CHECK(source.width==width && source.height==height);
    BYTE *base=VirtualAlloc(NULL,0x386000,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);CHECK(base);
    BYTE object[0x80]={0};
    *(uintptr_t *)(object+0)=(uintptr_t)(base+0x23C320);
    *(uintptr_t *)(object+12)=(uintptr_t)(base+0x23C2E4);
    *(void **)(object+0x18)=payload;*(void **)(object+0x20)=object+0x60;*(uint32_t *)(object+0x58)=n;
    InitializeCriticalSection(&state_lock);lock_ready=1;real_load=simulated_load;
    unsigned failures=0;
    puts("{\"cases\":[");
    for(unsigned test=0;test<19;test++) {
        int positive=test<16;int state=test==16?0:test==17?-1:1;
        const int should_draw = positive || (test == 17 && translation_witness);
        alternate=positive?(test&1):0;compose=positive?((test>>1)&1):0;
        int sign=positive && (test&4)?-1:1;unsigned slack=positive && (test&8)?16:0;
        expire=test==18;
        shared_fixture_selector_reset(base,state);
        initialized=1;shutting_down=0;fatal_latch=0;native_semantic_gate_disabled=0;
        size_t row=width*4+slack,span=row*height;
        BYTE *memory=HeapAlloc(GetProcessHeap(),0,span+256);CHECK(memory);memset(memory,0x5a,span+256);
        zero=memory+128+(sign<0?(height-1)*row:0);stride=sign*(int)row;
        InterlockedIncrement(&photon_v6_pf_hook_inflight);
        CHECK(photon_v6_pf_hook_load_impl(object,NULL,NULL)==1);
        CHECK(surface_common(simulated_surface,object+12,NULL,0,0,NULL)==1);
        int pixels=1;
        for(uint32_t y=0;y<height && pixels;y++) {
            BYTE *dst=zero+(intptr_t)y*stride;const BYTE *src=source.pixels+(size_t)y*source.stride;
            for(uint32_t x=0;x<width && pixels;x++)for(unsigned c=0;c<4;c++) {
                BYTE expected=should_draw?expected_channel(src+x*4,c==0?2:c==2?0:c,compose):0x33;
                if(dst[x*4+c]!=expected){pixels=0;break;}
            }
            if(!filled(dst+width*4,slack,0x5a))pixels=0;
        }
        int guards=filled(memory,128,0x5a)&&filled(memory+128+span,128,0x5a);
        int good=pixels&&guards&&clean_before&&(was_prepared==(should_draw||expire));
        if(should_draw && fatal_latch)good=0;
        if(!good)failures++;
        printf("%s{\"case\":%u,\"state\":%d,\"alt\":%d,\"compose\":%d,\"sign\":%d,\"slack\":%u,\"expired_before_commit\":%s,\"prepared\":%s,\"pixels_ok\":%s,\"guards_ok\":%s,\"before_clean\":%s,\"passed\":%s}",test?",\n":"",test,state,alternate,compose,sign,slack,expire?"true":"false",was_prepared?"true":"false",pixels?"true":"false",guards?"true":"false",clean_before?"true":"false",good?"true":"false");
        HeapFree(GetProcessHeap(),0,memory);
    }
    printf("\n],\"required_failures\":%u}\n",failures);
    photon_v6_special57_image_free(&source);HeapFree(GetProcessHeap(),0,payload);
    DeleteCriticalSection(&state_lock);VirtualFree(base,0,MEM_RELEASE);return failures?1:0;
}
