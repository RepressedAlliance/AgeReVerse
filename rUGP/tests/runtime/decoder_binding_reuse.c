/* The retail decoder is pooled: old and new Cr6 objects can share its address.
 * Exercise the real cache lookup with synthetic readable objects, no game. */
#if defined(PHOTON_BUILD_PM)
#include "photon_v6_pm_native_runtime.c"
#else
#include "photon_v6_pf_native_runtime.c"
#endif
#include <stdio.h>

int main(void) {
    BYTE older[128]={0}, newer[128]={0}, shared_decoder=0;
    ObjectBinding result;
    InitializeCriticalSection(&state_lock);
    older[112]=0x31; newer[112]=0x57;
    *(void **)(older+0x18)=older+112;
    *(void **)(newer+0x18)=newer+112;
    *(void **)(older+0x20)=&shared_decoder;
    *(void **)(newer+0x20)=&shared_decoder;
    *(uint32_t *)(older+0x58)=1;
    *(uint32_t *)(newer+0x58)=1;
    bind_object(older,older+112,1,fnv1a64(older+112,1),1,0,NULL,NULL,NULL);
    bind_object(newer,newer+112,1,fnv1a64(newer+112,1),1,0,NULL,NULL,NULL);
    int newest=find_binding_by_decoder(&shared_decoder,&result) &&
        result.object==newer && result.payload==newer+112;
    *(uint32_t *)(older+0x58)=0;
    int stale_skipped=find_binding_by_decoder(&shared_decoder,&result) &&
        result.object==newer && result.payload==newer+112;
    *(uint32_t *)(newer+0x58)=0;
    int all_stale_rejected=!find_binding_by_decoder(&shared_decoder,&result);
    DeleteCriticalSection(&state_lock);
    printf("{\"newest_live\":%d,\"stale_skipped\":%d,\"all_stale_rejected\":%d}\n",
        newest,stale_skipped,all_stale_rejected);
    return newest && stale_skipped && all_stale_rejected ? 0 : 1;
}
