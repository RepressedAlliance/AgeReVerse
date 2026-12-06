/* Private real payloads/PNGs with synthetic native objects and decoder writes. */
#if defined(PHOTON_BUILD_PM)
#include "photon_v6_pm_native_runtime.c"
#else
#include "photon_v6_pf_native_runtime.c"
#endif
#include "photon_v6_exact_rgba_sidecar_loader.h"
#include <stdio.h>
void pf_shared_fixture_reset(int);
void pf_shared_fixture_expire(void);
int pf_shared_fixture_leases_empty(void);
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1; } } while(0)
#include "shared_surface_fixture_helpers.h"
int wmain(int argc,wchar_t **argv) {
    CHECK(argc==7 || argc==11);
    unsigned n=wcstoul(argv[3],NULL,10),w=wcstoul(argv[4],NULL,10),h=wcstoul(argv[5],NULL,10),codec=wcstoul(argv[6],NULL,10);
    CHECK(codec==1 || codec==2);
    unsigned left=0,top=0,draw_width=w,draw_height=h;
    if (argc==11) {
        CHECK(codec==1);
        left=wcstoul(argv[7],NULL,10);
        top=wcstoul(argv[8],NULL,10);
        draw_width=wcstoul(argv[9],NULL,10);
        draw_height=wcstoul(argv[10],NULL,10);
        CHECK(left<=w && top<=h && draw_width && draw_height &&
              draw_width<=w-left && draw_height<=h-top);
    }
    const uint32_t lt=left|(top<<16);
    const uint32_t rb=(left+draw_width)|((top+draw_height)<<16);
    FILE *file=_wfopen(argv[2],L"rb");CHECK(file);
    BYTE *payload=HeapAlloc(GetProcessHeap(),0,n+4);CHECK(payload);
    CHECK(fread(payload,1,n,file)==n && fgetc(file)==EOF);fclose(file);memset(payload+n,0x9b,4);
    CHECK(wcslen(argv[1])<ARRAYSIZE(ordinary_root));wcscpy(ordinary_root,argv[1]);
    PhotonV6ExactRgbaImage source={0};
    CHECK(photon_v6_exact_rgba_sidecar_load(argv[1],(PhotonV6ExactRgbaGame)PHOTON_NATIVE_ROUTE_GAME,n,fnv1a64(payload,n),&source)==0);
    CHECK(source.width==w && source.height==h);
    InitializeCriticalSection(&state_lock);lock_ready=1;
    BYTE object[0x80]={0};*(void **)(object+0x18)=payload;*(void **)(object+0x20)=object+0x60;*(uint32_t *)(object+0x58)=n;
    unsigned positive_count=codec==1?32:24,total=36,failures=0;
#if defined(PHOTON_BUILD_PM)
    CHECK(codec == 2);
    /* Five denial/mutation paths on both entries, with 0, 2 and 3 tail bytes. */
    total = positive_count + 5 * 2 * 3;
#endif
    puts("{\"cases\":[");
    for(unsigned test=0;test<total;test++) {
        int positive=test<positive_count,variant=0,active=0,alt=0,compose=0,sign=1;
        unsigned slack=0,extra=0;
        if(positive && codec==1) {
            active=test&1;alt=(test>>1)&1;compose=(test>>2)&1;
            sign=(test&8)?-1:1;slack=(test&16)?16:0;
        } else if(positive) {
            unsigned config=test/3,ext=test%3;extra=ext?ext+1:0;
            alt=config&1;sign=(config&2)?-1:1;slack=(config&4)?16:0;
        } else if(codec==1)variant=(int)(test-positive_count)+1;
        else {
            unsigned negative = test - positive_count;
#if defined(PHOTON_BUILD_PM)
            variant = (int)(negative / 6) + 1;
            alt = (negative / 3) % 2;
#else
            variant = (int)(negative / 3) + 1;
#endif
            unsigned ext=(test-positive_count)%3;extra=ext?ext+1:0;
        }
        int state=variant==1?0:variant==2?-1:1;
        pf_shared_fixture_reset(state);
        initialized=1;shutting_down=0;fatal_latch=0;native_semantic_gate_disabled=0;
        memset(bindings,0,sizeof(bindings));memset(active_bindings,0,sizeof(active_bindings));
        size_t row=w*4+slack,span=row*h;
        BYTE *memory=HeapAlloc(GetProcessHeap(),0,span+256);CHECK(memory);memset(memory,0x5a,span+256);
        BYTE *zero=memory+128+(sign<0?(h-1)*row:0);int stride=sign*(int)row;
        void *prepared=NULL;
        if(variant==5)payload[n-1]^=1;
        if(codec==1) {
            bind_object(object,payload,n,fnv1a64(payload,n),1,0,NULL,NULL,NULL);
            ObjectBinding binding;CHECK(find_binding(object,&binding));
            if(active)CHECK(push_active(&binding));
            BYTE metadata[10]={0};metadata[7]=(BYTE)compose;
            prepared=alt?photon_v6_pf_alt_decode_prepare(object+0x60,metadata,(uint32_t)(uintptr_t)zero,(uint32_t)-stride,lt,rb):photon_v6_pf_decode_prepare(object+0x60,(uint32_t)(uintptr_t)zero,(uint32_t)-stride,lt,rb,lt,rb,compose?0:1);
        } else {
            prepared=alt?photon_v6_pf_crip008_direct_decode_prepare(payload,n+extra,NULL,zero,-stride,0,rb):photon_v6_pf_crip008_decode_prepare(payload,n+extra,NULL,zero,-stride,0,rb,0,rb,1);
        }
        if(variant==5)payload[n-1]^=1;
        int before=filled(memory,span+256,0x5a);
        for(unsigned y=0;y<h;y++)memset(zero+(intptr_t)y*stride,0x33,w*4);
        if(variant==3)pf_shared_fixture_expire();
        if(variant==4)payload[n-1]^=1;
        if(prepared) {
            if(codec==1)photon_v6_pf_decode_commit(prepared);
            else photon_v6_pf_crip008_decode_commit(prepared);
        }
        if(variant==4)payload[n-1]^=1;
        if(active)pop_active();
        int pixels=1;
        for(unsigned y=0;y<h && pixels;y++) {
            BYTE *dst=zero+(intptr_t)y*stride;const BYTE *src=source.pixels+(size_t)y*source.stride;
            for(unsigned x=0;x<w && pixels;x++)for(unsigned c=0;c<4;c++) {
                unsigned channel=c==0?2:c==2?0:c;
                int inside=x>=left && x<left+draw_width && y>=top && y<top+draw_height;
                BYTE expected=positive && inside?(codec==1?expected_channel(src+x*4,channel,compose):src[x*4+channel]):0x33;
                if(dst[x*4+c]!=expected){pixels=0;break;}
            }
            if(!filled(dst+w*4,slack,0x5a))pixels=0;
        }
        int guards=filled(memory,128,0x5a)&&filled(memory+128+span,128,0x5a);
        int empty=pf_shared_fixture_leases_empty();
        int good=before&&pixels&&guards&&empty&&((prepared!=NULL)==(positive||variant==3||variant==4));
        if(positive && fatal_latch)good=0;
        if(!good)failures++;
        printf("%s{\"case\":%u,\"variant\":%d,\"state\":%d,\"active\":%d,\"alternate\":%d,\"compose\":%d,\"stride_sign\":%d,\"slack\":%u,\"extra_bytes\":%u,\"prepared\":%s,\"pixels_ok\":%s,\"guards_ok\":%s,\"lease_released\":%s,\"before_clean\":%s,\"passed\":%s}",test?",\n":"",test,variant,state,active,alt,compose,sign,slack,extra,prepared?"true":"false",pixels?"true":"false",guards?"true":"false",empty?"true":"false",before?"true":"false",good?"true":"false");
        HeapFree(GetProcessHeap(),0,memory);
    }
    printf("\n],\"required_failures\":%u}\n",failures);
    photon_v6_exact_rgba_image_free(&source);HeapFree(GetProcessHeap(),0,payload);DeleteCriticalSection(&state_lock);return failures?1:0;
}
