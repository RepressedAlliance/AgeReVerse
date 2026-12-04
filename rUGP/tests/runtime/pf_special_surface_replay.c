/* Final payload/PNG through production PF causal selector and native commit.
 * Native object/state setup and original decoder writes remain synthetic. */
#include "photon_v6_pf_native_runtime.c"
#include "photon_v6_special57_table.generated.h"
#include <stdio.h>
#include "shared_surface_fixture_helpers.h"
int pf_special_fixture_route(unsigned,const char *,const char *,const BYTE *,unsigned);
void *pf_special_fixture_begin(unsigned,unsigned,unsigned,const BYTE *,unsigned,int,PhotonV6PfSelectorDecision *);
void pf_special_fixture_wrong_owner(void);
void pf_shared_fixture_expire(void);
int pf_shared_fixture_leases_empty(void);
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1; } } while(0)
int wmain(int argc,wchar_t **argv) {
    CHECK(argc==10);
    unsigned target=wcstoul(argv[3],NULL,10),w=wcstoul(argv[4],NULL,10),h=wcstoul(argv[5],NULL,10),n=wcstoul(argv[6],NULL,10);
    char asset[256],context[512];
    CHECK(wcstombs(asset,argv[7],sizeof(asset))<sizeof(asset));
    CHECK(wcstombs(context,argv[8],sizeof(context))<sizeof(context));
    FILE *file=_wfopen(argv[2],L"rb");CHECK(file);
    BYTE *payload=HeapAlloc(GetProcessHeap(),0,n);CHECK(payload);
    CHECK(fread(payload,1,n,file)==n && fgetc(file)==EOF);fclose(file);
    int provider=pf_special_fixture_route(target,asset,context,payload,n);CHECK(provider>=0);
    CHECK(wcslen(argv[1])<ARRAYSIZE(ordinary_root));wcscpy(ordinary_root,argv[1]);
    PhotonV6Special57Image source={0};
    CHECK(photon_v6_special57_sidecar_load(argv[1],PHOTON_V6_SPECIAL57_GAME_PF,asset,context,n,fnv1a64(payload,n),&source)==PHOTON_V6_SPECIAL57_LOAD_OK);
    CHECK(source.width==w && source.height==h);
    const PhotonV6Special57Entry *entry=NULL;
    for(unsigned i=0;i<PHOTON_V6_SPECIAL57_ENTRY_COUNT;i++) {
        const PhotonV6Special57Entry *candidate=&photon_v6_special57_entries[i];
        if(candidate->game==PHOTON_V6_SPECIAL57_GAME_PF &&
           !strcmp(candidate->source_asset_id,asset) && !strcmp(candidate->context_identity_key,context)) {
            CHECK(!entry);entry=candidate;
        }
    }
    CHECK(entry && !wcscmp(entry->relative_path,argv[9]));
    InitializeCriticalSection(&state_lock);lock_ready=1;
    unsigned failures=0;puts("{\"cases\":[");
    for(unsigned test=0;test<40;test++) {
        int positive=test<32,state=test==32?-1:test==33?0:1;
        int active=positive?(test&1):0,alt=positive?((test>>1)&1):0,compose=positive?((test>>2)&1):0;
        int sign=positive&&(test&8)?-1:1;unsigned slack=positive&&(test&16)?16:0;
        PhotonV6PfSelectorDecision committed={0},surface={0};
        unsigned wrong_provider=target==5?1:target==6?0:2;
        unsigned selected_provider=test==39?wrong_provider:(unsigned)provider;
        void *object=pf_special_fixture_begin(target,selected_provider,positive?(test&1):0,payload,n,state,&committed);CHECK(object);
        initialized=1;shutting_down=0;fatal_latch=0;native_semantic_gate_disabled=0;
        memset(bindings,0,sizeof(bindings));memset(active_bindings,0,sizeof(active_bindings));
        bind_object(object,payload,n,fnv1a64(payload,n),1,1,committed.payload_sha256,asset,context);
        int scoped=photon_v6_pf_selector_adapter_surface_enter(object,&surface)==1;
        ObjectBinding binding;CHECK(find_binding(object,&binding));
        if(scoped)(void)refresh_selector_special_binding(&binding,&surface);
        if(test==34)pf_special_fixture_wrong_owner();
        BYTE wrong_object[0x80]={0};
        if(test==38) {
            *(void **)(wrong_object+0x18)=payload;*(void **)(wrong_object+0x20)=wrong_object+0x60;*(uint32_t *)(wrong_object+0x58)=n;
            bind_object(wrong_object,payload,n,fnv1a64(payload,n),1,1,committed.payload_sha256,asset,context);
        }
        if(active)CHECK(push_active(&binding));
        size_t row=w*4+slack,span=row*h;
        BYTE *memory=HeapAlloc(GetProcessHeap(),0,span+256);CHECK(memory);memset(memory,0x5a,span+256);
        BYTE *zero=memory+128+(sign<0?(h-1)*row:0);int stride=sign*(int)row;uint32_t rb=w|(h<<16);
        BYTE metadata[10]={0};metadata[7]=(BYTE)compose;
        void *decoder=test==38?wrong_object+0x60:(BYTE *)object+0x60;
        void *prepared=alt?photon_v6_pf_alt_decode_prepare(decoder,metadata,(uint32_t)(uintptr_t)zero,(uint32_t)-stride,0,rb):photon_v6_pf_decode_prepare(decoder,(uint32_t)(uintptr_t)zero,(uint32_t)-stride,0,rb,0,rb,compose?0:1);
        CHECK(!prepared || ((PhotonV6PfPreparedDecode *)prepared)->kind==PHOTON_V6_PF_PREPARED_SPECIAL57);
        int before=filled(memory,span+256,0x5a);
        for(unsigned y=0;y<h;y++)memset(zero+(intptr_t)y*stride,0x33,w*4);
        if(test==35)pf_shared_fixture_expire();
        if(test==36)pf_special_fixture_wrong_owner();
        if(test==37)payload[n-1]^=1;
        if(prepared)photon_v6_pf_decode_commit(prepared);
        if(test==37)payload[n-1]^=1;
        if(active)pop_active();
        if(scoped)photon_v6_pf_selector_adapter_surface_leave(object);
        int pixels=1;
        for(unsigned y=0;y<h&&pixels;y++) {
            BYTE *dst=zero+(intptr_t)y*stride;const BYTE *src=source.pixels+(size_t)y*source.stride;
            for(unsigned x=0;x<w&&pixels;x++)for(unsigned c=0;c<4;c++) {
                BYTE expected=positive?expected_channel(src+x*4,c==0?2:c==2?0:c,compose):0x33;
                if(dst[x*4+c]!=expected){pixels=0;break;}
            }
            if(!filled(dst+w*4,slack,0x5a))pixels=0;
        }
        int guards=filled(memory,128,0x5a)&&filled(memory+128+span,128,0x5a);
        int empty=pf_shared_fixture_leases_empty();
        int good=before&&pixels&&guards&&empty&&((prepared!=NULL)==(positive||(test>=35&&test<=37)));
        if(positive&&fatal_latch)good=0;
        if(!good)failures++;
        printf("%s{\"case\":%u,\"state\":%d,\"provider\":%u,\"active\":%d,\"alternate\":%d,\"compose\":%d,\"stride_sign\":%d,\"slack\":%u,\"prepared\":%s,\"pixels_ok\":%s,\"guards_ok\":%s,\"lease_released\":%s,\"before_clean\":%s,\"passed\":%s}",test?",\n":"",test,state,selected_provider,active,alt,compose,sign,slack,prepared?"true":"false",pixels?"true":"false",guards?"true":"false",empty?"true":"false",before?"true":"false",good?"true":"false");
        HeapFree(GetProcessHeap(),0,memory);
    }
    printf("\n],\"provider\":%d,\"target_index\":%u,\"required_failures\":%u}\n",provider,target,failures);
    photon_v6_special57_image_free(&source);HeapFree(GetProcessHeap(),0,payload);DeleteCriticalSection(&state_lock);return failures?1:0;
}
