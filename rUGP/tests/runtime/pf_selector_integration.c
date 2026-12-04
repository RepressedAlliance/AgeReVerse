#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "photon_v6_cpu_surface_rgba.h"
#include "photon_v6_exact_rgba_sidecar_loader.h"
#include "photon_v6_pf_native_runtime.h"
#include "photon_v6_pf_selector_adapter.h"
#include "photon_v6_special57_sidecar_loader.h"
#include "photon_v6_special57_table.generated.h"
#include "photon_v6_pf_exact_rgba_table.generated.h"

void photon_v6_native_test_set_main_base(void *base);
void photon_v6_native_test_selector_bypass_lifecycle(LONG enabled);
void photon_v6_native_test_set_no_hot_lifecycle(LONG enabled);
void photon_v6_native_test_fail_write_at(LONG ordinal);
void photon_v6_native_test_force_selector_fatal_before_publish(LONG enabled);
void photon_v6_native_test_force_selector_benign_before_publish(LONG enabled);
void photon_v6_native_test_force_selector_query_drift(LONG mode);
int photon_v6_native_test_set_special_root(const wchar_t *root);
LONG photon_v6_native_test_ordinary_gate_count(void);
void __attribute__((cdecl)) photon_v6_pf_decode_apply(
    void *, uint32_t, uint32_t, uint32_t, uint32_t,
    uint32_t, uint32_t, uint32_t);
int photon_v6_native_test_selector_decode(
    void *object, uint32_t payload_bytes, uint64_t payload_fnv1a64,
    const PhotonV6PfSelectorDecision *load_identity,
    uint8_t *bgra_surface, uint32_t width, uint32_t height,
    uint32_t decoder_flags,
    PhotonV6PfSelectorDecision *decoded_identity);
int photon_v6_native_test_selector_decision_allows(
    const PhotonV6PfSelectorDecision *decision, void *object,
    uint32_t payload_bytes, uint64_t payload_fnv1a64,
    const uint8_t expected_payload_sha256[32],
    const char *expected_source_asset_id,
    const char *expected_context_identity_key, uint32_t special_tracked);
int photon_v6_native_test_selector_decision_same(
    const PhotonV6PfSelectorDecision *left,
    const PhotonV6PfSelectorDecision *right);
int photon_v6_native_test_selector_decision_is_special(
    const PhotonV6PfSelectorDecision *decision);

enum {
    IMAGE_BYTES = 0x00380000,
    LOAD_SLOT = 0x00239E04,
    LOAD_TARGET = 0x0017DEE0,
    SURFACE_SLOT = 0x00239E84,
    SURFACE_TARGET = 0x0017E590,
    RECT_SLOT = 0x00239E8C,
    RECT_TARGET = 0x0017E7A0,
    DECODE_SITE = 0x0017F09E,
    DECODE_TARGET = 0x0017CF30,
    ALT_DECODE_SITE0 = 0x0017ECEC,
    ALT_DECODE_SITE1 = 0x0017EDD9,
    CRIP008_DECODE_SITE = 0x00179810,
    CRIP008_DIRECT_DECODE_SITE0 = 0x001775D8,
    CRIP008_DIRECT_DECODE_SITE1 = 0x001776B1,
    SAVE_LANGUAGE_SITE = 0x001E398A,
    SAVE_GRAPH_SITE = 0x0003C00C,
    COOKIE = 0x0026D014,
    RECORD_PAYLOAD_OFFSET = 44,
    RECORD_OVERHEAD_BYTES = 46
};

static int checks;
#define CHECK(value) do { \
    ++checks; \
    if (!(value)) { \
        fprintf(stderr,"CHECK_FAIL line=%d expression=%s\n",__LINE__,#value); \
        return __LINE__; \
    } \
} while (0)

static const BYTE decode_prefix[] = {0x55,0x8B,0xEC,0x83,0xEC,0x14,0xA1};
static const BYTE decode_suffix[] = {
    0x33,0xC5,0x89,0x45,0xFC,0x0F,0xBF,0x45,0x14,0x8B,0xD1,
    0x0F,0xBF,0x4D,0x10,0x53,0x2B,0xC1,0x56,0x57,0x3D
};
static const BYTE call_bytes[] = {0xE8,0x8D,0xDE,0xFF,0xFF};
static const BYTE alt_call_bytes0[] = {0xE8,0x0F,0xDB,0xFF,0xFF};
static const BYTE alt_call_bytes1[] = {0xE8,0x22,0xDA,0xFF,0xFF};
static const BYTE crip008_call_bytes[] = {0xE8,0x2B,0x00,0x00,0x00};
static const BYTE crip008_direct_call_bytes0[] = {0xE8,0x13,0x15,0x00,0x00};
static const BYTE crip008_direct_call_bytes1[] = {0xE8,0x3A,0x14,0x00,0x00};
static const BYTE save_language_bytes[] = {
    0x8B,0x46,0x30,0x8B,0x00,0x89,0x47,0x10,0x83,0x46,0x30,0x04
};
static const BYTE save_graph_bytes[] = {0xE8,0xFF,0x09,0x18,0x00};

static void synthesize_native_overlay(BYTE *base) {
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS32 *nt = (IMAGE_NT_HEADERS32 *)(base + 0x100);
    BYTE *decoder = base + DECODE_TARGET;
    dos->e_magic = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x100;
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    nt->FileHeader.TimeDateStamp = 0x5BFBE4FF;
    nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    nt->OptionalHeader.SizeOfImage = IMAGE_BYTES;
    memcpy(decoder, decode_prefix, sizeof(decode_prefix));
    *(uint32_t *)(decoder + sizeof(decode_prefix)) =
        (uint32_t)(uintptr_t)(base + COOKIE);
    memcpy(decoder + sizeof(decode_prefix) + 4,
           decode_suffix, sizeof(decode_suffix));
    *(void **)(base + LOAD_SLOT) = base + LOAD_TARGET;
    *(void **)(base + SURFACE_SLOT) = base + SURFACE_TARGET;
    *(void **)(base + RECT_SLOT) = base + RECT_TARGET;
    memcpy(base + DECODE_SITE, call_bytes, sizeof(call_bytes));
    memcpy(base + ALT_DECODE_SITE0, alt_call_bytes0,
           sizeof(alt_call_bytes0));
    memcpy(base + ALT_DECODE_SITE1, alt_call_bytes1,
           sizeof(alt_call_bytes1));
    memcpy(base + CRIP008_DECODE_SITE, crip008_call_bytes,
           sizeof(crip008_call_bytes));
    memcpy(base + CRIP008_DIRECT_DECODE_SITE0,
           crip008_direct_call_bytes0,
           sizeof(crip008_direct_call_bytes0));
    memcpy(base + CRIP008_DIRECT_DECODE_SITE1,
           crip008_direct_call_bytes1,
           sizeof(crip008_direct_call_bytes1));
    memcpy(base + SAVE_LANGUAGE_SITE, save_language_bytes, sizeof(save_language_bytes));
    memcpy(base + SAVE_GRAPH_SITE, save_graph_bytes, sizeof(save_graph_bytes));
}

static void synthesize(BYTE *base) {
    memset(base,0,IMAGE_BYTES);
    synthesize_native_overlay(base);
}

static uint64_t fnv1a64(const BYTE *data, uint32_t bytes) {
    uint64_t value=UINT64_C(14695981039346656037);
    uint32_t index;
    for (index=0;index<bytes;++index) {
        value^=data[index];
        value*=UINT64_C(1099511628211);
    }
    return value;
}

static BYTE *read_record_payload(const wchar_t *path, uint32_t bytes,
    uint64_t expected_fnv) {
    HANDLE file;
    LARGE_INTEGER size,offset;
    DWORD read=0;
    BYTE *payload=NULL;
    file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,NULL);
    if (file==INVALID_HANDLE_VALUE) return NULL;
    if (!GetFileSizeEx(file,&size) ||
        size.QuadPart!=(LONGLONG)RECORD_OVERHEAD_BYTES+bytes) goto done;
    payload=(BYTE *)malloc(bytes);
    if (!payload) goto done;
    offset.QuadPart=RECORD_PAYLOAD_OFFSET;
    if (!SetFilePointerEx(file,offset,NULL,FILE_BEGIN) ||
        !ReadFile(file,payload,bytes,&read,NULL) || read!=bytes ||
        fnv1a64(payload,bytes)!=expected_fnv) {
        free(payload); payload=NULL;
    }
done:
    CloseHandle(file);
    return payload;
}

static int all_byte(const BYTE *data, size_t bytes, BYTE value) {
    size_t index;
    for (index=0;index<bytes;++index)
        if (data[index]!=value) return 0;
    return 1;
}

static int read_rgba(const BYTE *bgra, uint32_t width, uint32_t height,
    BYTE *output, size_t bytes) {
    PhotonV6CpuSurfaceView view;
    memset(&view,0,sizeof(view));
    view.bounds_base=(BYTE *)bgra; view.bounds_bytes=bytes;
    view.base=(BYTE *)bgra; view.signed_stride=(int32_t)(width*4U);
    view.surface_width=width; view.surface_height=height;
    view.memory_format=PHOTON_V6_CPU_SURFACE_BGRA8_STRAIGHT;
    view.row_orientation=PHOTON_V6_CPU_SURFACE_ROWS_FORWARD;
    return photon_v6_cpu_surface_read_rgba(
        &view,0,0,width,height,output,bytes)==PHOTON_V6_CPU_SURFACE_OK;
}

static int16_t retail_scale_delta_fixture(int16_t delta, BYTE alpha) {
    int32_t product=(int32_t)delta*(int32_t)alpha;
    if (product>=0) return (int16_t)(product/128);
    return (int16_t)(-(((-product)+127)/128));
}

static BYTE clamp_byte_fixture(int32_t value) {
    if (value<0) return 0;
    if (value>255) return 255;
    return (BYTE)value;
}

static BYTE retail_alpha_fixture(BYTE review_alpha) {
    return (BYTE)(((uint32_t)review_alpha*128U+127U)/255U);
}

/* The Cr6Ti retail decoder does not return an independent RGBA bitmap.  It
 * draws into the caller's existing surface using a 7-bit alpha convention.
 * Verify the native hook against that exact contract rather than comparing a
 * translucent source PNG directly with the composited destination. */
static int retail_composed_equals_uniform_background(
    const BYTE *actual, const BYTE *source, size_t bytes, BYTE background) {
    size_t offset;
    if (!actual || !source || !bytes || (bytes&3U)) return 0;
    for (offset=0;offset<bytes;offset+=4) {
        BYTE expected[4];
        BYTE alpha=retail_alpha_fixture(source[offset+3]);
        uint32_t packed=(uint32_t)source[offset] |
            ((uint32_t)source[offset+1]<<8) |
            ((uint32_t)source[offset+2]<<16) |
            ((uint32_t)alpha<<24);
        uint32_t channel;
        if (alpha&0x80U) {
            expected[0]=source[offset];
            expected[1]=source[offset+1];
            expected[2]=source[offset+2];
            expected[3]=alpha;
        } else if (!packed) {
            memset(expected,background,4);
        } else {
            for (channel=0;channel<3;++channel) {
                int16_t delta=(int16_t)((int32_t)source[offset+channel]-
                                        (int32_t)background);
                expected[channel]=clamp_byte_fixture(
                    (int32_t)background+
                    (int32_t)retail_scale_delta_fixture(delta,alpha));
            }
            expected[3]=alpha>background?alpha:background;
        }
        if (memcmp(actual+offset,expected,4)!=0) {
            size_t scan;
            size_t first_source_alpha = bytes;
            size_t first_actual_change = bytes;
            size_t source_alpha_pixels = 0;
            size_t actual_change_pixels = 0;
            for (scan=0;scan<bytes;scan+=4) {
                if (retail_alpha_fixture(source[scan+3])) {
                    if (first_source_alpha==bytes) first_source_alpha=scan;
                    ++source_alpha_pixels;
                }
                if (actual[scan]!=background || actual[scan+1]!=background ||
                    actual[scan+2]!=background || actual[scan+3]!=background) {
                    if (first_actual_change==bytes) first_actual_change=scan;
                    ++actual_change_pixels;
                }
            }
            fprintf(stderr,
                "retail composite mismatch offset=%zu source=%02X,%02X,%02X,%02X "
                "alpha7=%02X background=%02X expected=%02X,%02X,%02X,%02X "
                "actual=%02X,%02X,%02X,%02X first_source_alpha=%zu "
                "first_actual_change=%zu source_alpha_pixels=%zu "
                "actual_change_pixels=%zu\n",
                offset,
                source[offset],source[offset+1],source[offset+2],source[offset+3],
                alpha,background,
                expected[0],expected[1],expected[2],expected[3],
                actual[offset],actual[offset+1],actual[offset+2],actual[offset+3],
                first_source_alpha,first_actual_change,source_alpha_pixels,
                actual_change_pixels);
            return 0;
        }
    }
    return 1;
}

static int retail_direct_equals_source(
    const BYTE *actual, const BYTE *source, size_t bytes) {
    size_t offset;
    if (!actual || !source || !bytes || (bytes&3U)) return 0;
    for (offset=0;offset<bytes;offset+=4) {
        BYTE expected[4];
        BYTE alpha=retail_alpha_fixture(source[offset+3]);
        if (!alpha) {
            memset(expected,0,sizeof(expected));
        } else {
            expected[0]=source[offset];
            expected[1]=source[offset+1];
            expected[2]=source[offset+2];
            expected[3]=alpha;
        }
        if (memcmp(actual+offset,expected,4)!=0) return 0;
    }
    return 1;
}

static const PhotonV6Special57Entry *special_entry(const char *source) {
    size_t index;
    for (index=0;index<PHOTON_V6_SPECIAL57_ENTRY_COUNT;++index)
        if (strcmp(photon_v6_special57_entries[index].source_asset_id,
                   source)==0)
            return &photon_v6_special57_entries[index];
    return NULL;
}

static int gate_adversarial(const PhotonV6PfSelectorDecision *exact,
    void *object, uint32_t bytes, uint64_t hash) {
    PhotonV6PfSelectorDecision changed;
#define REJECT_FIELD(field,value) do { \
    changed=*exact; changed.field=(value); \
    CHECK(!photon_v6_native_test_selector_decision_allows( \
        &changed,object,bytes,hash,exact->payload_sha256, \
        exact->special_source_asset_id,exact->special_context_identity_key,1)); \
} while (0)
    CHECK(photon_v6_native_test_selector_decision_allows(
        exact,object,bytes,hash,exact->payload_sha256,
        exact->special_source_asset_id,exact->special_context_identity_key,1));
    CHECK(photon_v6_native_test_selector_decision_same(exact,exact));
    changed=*exact; changed.object_generation=exact->object_generation+1U;
    CHECK(!photon_v6_native_test_selector_decision_same(exact,&changed));
    CHECK(!photon_v6_native_test_selector_decision_allows(
        exact,object,bytes,hash,exact->payload_sha256,
        exact->special_source_asset_id,exact->special_context_identity_key,0));
    CHECK(!photon_v6_native_test_selector_decision_allows(
        exact,(BYTE *)object+4,bytes,hash,exact->payload_sha256,
        exact->special_source_asset_id,exact->special_context_identity_key,1));
    CHECK(!photon_v6_native_test_selector_decision_allows(
        exact,object,bytes+1,hash,exact->payload_sha256,
        exact->special_source_asset_id,exact->special_context_identity_key,1));
    CHECK(!photon_v6_native_test_selector_decision_allows(
        exact,object,bytes,hash+1,exact->payload_sha256,
        exact->special_source_asset_id,exact->special_context_identity_key,1));
    REJECT_FIELD(struct_size,0);
    REJECT_FIELD(abi_version,0);
    REJECT_FIELD(decision,PHOTON_V6_PF_SELECTOR_REJECT_CAUSAL_IDENTITY);
    REJECT_FIELD(language_state,PHOTON_V6_PF_SELECTOR_LANGUAGE_JAPANESE);
    REJECT_FIELD(language_state_sequence,exact->language_state_sequence+1);
    REJECT_FIELD(language_state_known,0);
    REJECT_FIELD(target_index,exact->target_index==5?4:5);
    REJECT_FIELD(provider_role,PHOTON_V6_PF_SELECTOR_PROVIDER_JAPANESE_PRIMARY);
    if (exact->target_index==5)
        REJECT_FIELD(provider_role,
            PHOTON_V6_PF_SELECTOR_PROVIDER_TRANSLATION_SECONDARY);
    REJECT_FIELD(raw_handle,0);
    REJECT_FIELD(branch_identity_exact,0);
    REJECT_FIELD(target_payload_exact,0);
    REJECT_FIELD(materializer_commit_exact,0);
    REJECT_FIELD(graph_epoch_current,0);
    REJECT_FIELD(surface_scope_exact,0);
    REJECT_FIELD(decode_scope_exact,0);
    REJECT_FIELD(translation_overlay_allowed,0);
    REJECT_FIELD(japanese_overlay_allowed,1);
    REJECT_FIELD(selected_cref_identity_sequence,0);
    REJECT_FIELD(selected_materializer_sequence,0);
    REJECT_FIELD(selected_surface_sequence,0);
    REJECT_FIELD(object_generation,0);
    REJECT_FIELD(graph_root,0);
    REJECT_FIELD(selected_resource_node,0);
    REJECT_FIELD(selected_cr6_object,(uintptr_t)object+4);
    REJECT_FIELD(payload_bytes,bytes+1);
    REJECT_FIELD(payload_fnv1a64,hash+1);
    changed=*exact; changed.payload_sha256[0]^=0x80;
    CHECK(!photon_v6_native_test_selector_decision_allows(
        &changed,object,bytes,hash,exact->payload_sha256,
        exact->special_source_asset_id,exact->special_context_identity_key,1));
    REJECT_FIELD(special_source_asset_id,NULL);
    REJECT_FIELD(special_context_identity_key,NULL);
#undef REJECT_FIELD
    return 0;
}

static int run_special(const wchar_t *special_root,
    const wchar_t *ordinary_root, const wchar_t *primary_record,
    const wchar_t *c07_record, BYTE *base) {
    const PhotonV6Special57Entry *entry=special_entry("pf:rio000:0x1c5e589c");
    const PhotonV6Special57Entry *c07=special_entry("pf:rio000:0x1cc0ea48");
    PhotonV6Special57Image expected,c07_expected;
    PhotonV6PfSelectorDecision commit,decoded,denied;
    PhotonV6PfNativeStatus status;
    BYTE *payload=NULL,*c07_payload=NULL,*bgra=NULL,*rgba=NULL,*c07_bgra=NULL;
    BYTE *c07_rgba=NULL;
    size_t bytes,c07_bytes;
    uint32_t overlays,untargeted;
    void *object;
    memset(&expected,0,sizeof(expected));
    memset(&c07_expected,0,sizeof(c07_expected));
    CHECK(entry!=NULL && c07!=NULL);
    CHECK(entry->payload_bytes==172852U &&
          entry->payload_fnv1a64==UINT64_C(0x9FE1D3D4D915E86C));
    CHECK(c07->payload_bytes==17108U &&
          c07->payload_fnv1a64==UINT64_C(0xBE9B8D604DE639FC));
    payload=read_record_payload(primary_record,entry->payload_bytes,
        entry->payload_fnv1a64);
    c07_payload=read_record_payload(c07_record,c07->payload_bytes,
        c07->payload_fnv1a64);
    CHECK(payload!=NULL && c07_payload!=NULL);
    CHECK(photon_v6_special57_sidecar_load(
        special_root,PHOTON_V6_SPECIAL57_GAME_PF,entry->source_asset_id,
        entry->context_identity_key,entry->payload_bytes,
        entry->payload_fnv1a64,&expected)==PHOTON_V6_SPECIAL57_LOAD_OK);
    CHECK(photon_v6_special57_sidecar_load(
        special_root,PHOTON_V6_SPECIAL57_GAME_PF,c07->source_asset_id,
        c07->context_identity_key,c07->payload_bytes,
        c07->payload_fnv1a64,&c07_expected)==PHOTON_V6_SPECIAL57_LOAD_OK);
    bytes=expected.bytes;
    c07_bytes=c07_expected.bytes;
    CHECK(c07_expected.width==c07->width && c07_expected.height==c07->height &&
          c07_bytes==(size_t)c07->width*c07->height*4U);
    bgra=(BYTE *)malloc(bytes); rgba=(BYTE *)malloc(bytes);
    c07_bgra=(BYTE *)malloc(c07_bytes);
    c07_rgba=(BYTE *)malloc(c07_bytes);
    CHECK(bgra!=NULL && rgba!=NULL && c07_bgra!=NULL && c07_rgba!=NULL);
    synthesize(base);
    photon_v6_native_test_set_main_base(base);
    photon_v6_native_test_selector_bypass_lifecycle(1);
    CHECK(photon_v6_pf_native_runtime_init(ordinary_root)==0);
    CHECK(photon_v6_native_test_set_special_root(special_root));
    CHECK(photon_v6_pf_selector_test_set_language_live(
        PHOTON_V6_PF_SELECTOR_LANGUAGE_TRANSLATION));
    CHECK(photon_v6_pf_selector_test_use_payload(payload,entry->payload_bytes));
    memset(&commit,0,sizeof(commit));
    CHECK(photon_v6_pf_selector_test_run_causal_scenario(0,0,0,0,&commit));
    object=(void *)commit.selected_cr6_object;
    CHECK(object!=NULL && commit.materializer_commit_exact==1 &&
          commit.target_payload_exact==1 && commit.target_index==0);
    memset(bgra,0xA5,bytes); memset(&decoded,0,sizeof(decoded));
    CHECK(photon_v6_native_test_selector_decode(
        object,entry->payload_bytes,entry->payload_fnv1a64,&commit,
        bgra,entry->width,entry->height,0,&decoded));
    CHECK(decoded.decision==
           PHOTON_V6_PF_SELECTOR_ALLOW_SPECIAL57_TRANSLATION &&
           decoded.translation_overlay_allowed==1 &&
           decoded.materializer_commit_exact==1 &&
           decoded.surface_scope_exact==1 && decoded.decode_scope_exact==1);
    CHECK(read_rgba(bgra,entry->width,entry->height,rgba,bytes));
    CHECK(retail_composed_equals_uniform_background(
        rgba,expected.pixels,bytes,0xA5));
    memset(bgra,0x19,bytes); memset(&decoded,0,sizeof(decoded));
    CHECK(photon_v6_native_test_selector_decode(
        object,entry->payload_bytes,entry->payload_fnv1a64,&commit,
        bgra,entry->width,entry->height,1,&decoded));
    CHECK(read_rgba(bgra,entry->width,entry->height,rgba,bytes));
    CHECK(retail_direct_equals_source(rgba,expected.pixels,bytes));
    /* Regression for a real retail ordering: Cr6 Load can return before the
       selector publishes the causal object binding.  Rebinding the same
       object without the load-stage selector snapshot must still be promoted
       by the exact Surface identity and use the special Translation sidecar. */
    memset(bgra,0x6C,bytes); memset(&decoded,0,sizeof(decoded));
    CHECK(photon_v6_native_test_selector_decode(
        object,entry->payload_bytes,entry->payload_fnv1a64,NULL,
        bgra,entry->width,entry->height,0,&decoded));
    CHECK(decoded.decision==
           PHOTON_V6_PF_SELECTOR_ALLOW_SPECIAL57_TRANSLATION &&
          decoded.translation_overlay_allowed==1 &&
          decoded.surface_scope_exact==1 && decoded.decode_scope_exact==1);
    CHECK(read_rgba(bgra,entry->width,entry->height,rgba,bytes));
    CHECK(retail_composed_equals_uniform_background(
        rgba,expected.pixels,bytes,0x6C));
    CHECK(photon_v6_native_test_ordinary_gate_count()==0);
    CHECK(gate_adversarial(&decoded,object,entry->payload_bytes,
        entry->payload_fnv1a64)==0);
    memset(&status,0,sizeof(status));
    photon_v6_pf_native_runtime_query(&status);
    CHECK(status.snapshot_consistent==1 && status.overlay_commits==3 &&
          status.selector_abi_version==PHOTON_V6_PF_SELECTOR_ADAPTER_ABI);
    CHECK(status.selector_materializer_fresh_commits>=1 &&
          status.selector_exact_surface_entries>=1 &&
          status.selector_exact_decode_queries>=2 &&
          status.selector_translation_special57_allows>=1);
    /* These three legacy ABI fields are compatibility aliases of the current
       materializer counters; they no longer remain permanently zero. */
    CHECK(status.selector_vm_execute_identity_events==
              status.selector_materializer_entry_events &&
          status.selector_exact_load_bindings==
              status.selector_materializer_fresh_commits &&
          status.selector_cached_surface_bindings==
              status.selector_materializer_cached_commits);
    overlays=status.overlay_commits; untargeted=status.untargeted_decodes;

    CHECK(photon_v6_pf_selector_test_set_language_live(
        PHOTON_V6_PF_SELECTOR_LANGUAGE_JAPANESE));
    memset(&denied,0,sizeof(denied));
    CHECK(!photon_v6_pf_selector_test_run_causal_scenario(0,0,0,0,&denied));
    CHECK(denied.target_index==0 && denied.translation_overlay_allowed==0);
    memset(bgra,0x5A,bytes);
    CHECK(photon_v6_native_test_selector_decode(
        object,entry->payload_bytes,
        entry->payload_fnv1a64,&denied,bgra,entry->width,entry->height,0,NULL));
    CHECK(all_byte(bgra,bytes,0x5A) &&
          photon_v6_native_test_ordinary_gate_count()==0);
    memset(&status,0,sizeof(status)); photon_v6_pf_native_runtime_query(&status);
    CHECK(status.overlay_commits==overlays &&
          status.untargeted_decodes==untargeted+1 &&
          status.selector_state0_translation_endpoint_rejects>=1);
    untargeted=status.untargeted_decodes;

    photon_v6_pf_selector_test_reset();
    CHECK(photon_v6_pf_selector_test_use_payload(payload,entry->payload_bytes));
    memset(&denied,0,sizeof(denied));
    denied.struct_size=sizeof(denied);
    denied.abi_version=PHOTON_V6_PF_SELECTOR_ADAPTER_ABI;
    denied.decision=PHOTON_V6_PF_SELECTOR_REJECT_CAUSAL_IDENTITY;
    denied.language_state=PHOTON_V6_PF_SELECTOR_LANGUAGE_UNKNOWN;
    denied.target_index=UINT32_MAX;
    memset(bgra,0x3C,bytes);
    CHECK(photon_v6_native_test_selector_decode(
        object,entry->payload_bytes,
        entry->payload_fnv1a64,&denied,bgra,entry->width,entry->height,0,NULL));
    CHECK(all_byte(bgra,bytes,0x3C));
    /* With no selector classification at all the native layer may consult the
       sealed ordinary table once; this special payload is absent there, so the
       attempt must remain an unchanged, untargeted fail-closed result. */
    CHECK(photon_v6_native_test_ordinary_gate_count()==1);
    memset(&status,0,sizeof(status)); photon_v6_pf_native_runtime_query(&status);
    CHECK(status.untargeted_decodes==untargeted+1 && status.fatal_latch==0);
    untargeted=status.untargeted_decodes;

    photon_v6_pf_selector_test_reset();
    CHECK(photon_v6_pf_selector_test_set_language_live(
        PHOTON_V6_PF_SELECTOR_LANGUAGE_TRANSLATION));
    CHECK(photon_v6_pf_selector_test_use_payload(
        c07_payload,c07->payload_bytes));
    memset(&commit,0,sizeof(commit));
    CHECK(photon_v6_pf_selector_test_run_causal_scenario(5,0,0,0,&commit));
    CHECK(commit.target_index==5 && commit.materializer_commit_exact==1 &&
          commit.provider_role==
              PHOTON_V6_PF_SELECTOR_PROVIDER_TRANSLATION_PRIMARY &&
          commit.special_source_asset_id && commit.special_context_identity_key &&
          strcmp(commit.special_source_asset_id,
              "pf:rio000:0x1cc0ea48")==0 &&
          strcmp(commit.special_context_identity_key,
              "0x0000BCD8:0x000009D1:0x0E6B0654:OPTIONS_AUTOPLAY_VM_PRIMARY")==0);
    memset(c07_bgra,0x7C,c07_bytes);
    memset(&decoded,0,sizeof(decoded));
    CHECK(photon_v6_native_test_selector_decode(
        (void *)commit.selected_cr6_object,c07->payload_bytes,
        c07->payload_fnv1a64,&commit,c07_bgra,c07->width,c07->height,0,
        &decoded));
    CHECK(decoded.decision==
              PHOTON_V6_PF_SELECTOR_ALLOW_SPECIAL57_TRANSLATION &&
          decoded.translation_overlay_allowed==1 &&
          decoded.target_index==5 && decoded.provider_role==
              PHOTON_V6_PF_SELECTOR_PROVIDER_TRANSLATION_PRIMARY);
    CHECK(read_rgba(c07_bgra,c07->width,c07->height,c07_rgba,c07_bytes));
    CHECK(retail_composed_equals_uniform_background(
        c07_rgba,c07_expected.pixels,c07_bytes,0x7C));
    CHECK(gate_adversarial(&decoded,(void *)commit.selected_cr6_object,
        c07->payload_bytes,c07->payload_fnv1a64)==0);
    memset(&status,0,sizeof(status)); photon_v6_pf_native_runtime_query(&status);
    CHECK(status.untargeted_decodes==untargeted &&
          status.overlay_commits==overlays+1 && status.fatal_latch==0);
    overlays=status.overlay_commits;

    /* The same physical endpoint in the Japanese image-language state is
       still official content and must never receive the Translation overlay. */
    photon_v6_pf_selector_test_reset();
    CHECK(photon_v6_pf_selector_test_set_language_live(
        PHOTON_V6_PF_SELECTOR_LANGUAGE_JAPANESE));
    CHECK(photon_v6_pf_selector_test_use_payload(c07_payload,c07->payload_bytes));
    memset(&denied,0,sizeof(denied));
    CHECK(!photon_v6_pf_selector_test_run_causal_scenario(5,0,0,0,&denied));
    memset(c07_bgra,0x6D,c07_bytes);
    CHECK(photon_v6_native_test_selector_decode(
        object,c07->payload_bytes,
        c07->payload_fnv1a64,&denied,c07_bgra,c07->width,c07->height,0,NULL));
    CHECK(all_byte(c07_bgra,c07_bytes,0x6D));
    memset(&status,0,sizeof(status)); photon_v6_pf_native_runtime_query(&status);
    CHECK(status.untargeted_decodes==untargeted+1 &&
          status.overlay_commits==overlays &&
          status.selector_state0_translation_endpoint_rejects>=1);
    untargeted=status.untargeted_decodes;

    /* Translation alias and Japanese-provider routes remain fail-closed. */
    {
        uint32_t provider;
        for (provider=1;provider<3;++provider) {
            photon_v6_pf_selector_test_reset();
            CHECK(photon_v6_pf_selector_test_set_language_live(
                PHOTON_V6_PF_SELECTOR_LANGUAGE_TRANSLATION));
            CHECK(photon_v6_pf_selector_test_use_payload(
                c07_payload,c07->payload_bytes));
            memset(&denied,0,sizeof(denied));
            CHECK(!photon_v6_pf_selector_test_run_causal_scenario(
                5,provider,0,0,&denied));
            memset(c07_bgra,0x7C,c07_bytes);
            CHECK(photon_v6_native_test_selector_decode(
                object,c07->payload_bytes,
                c07->payload_fnv1a64,&denied,c07_bgra,c07->width,c07->height,
                0,NULL));
            CHECK(all_byte(c07_bgra,c07_bytes,0x7C));
            memset(&status,0,sizeof(status));
            photon_v6_pf_native_runtime_query(&status);
            CHECK(status.untargeted_decodes==untargeted+1 &&
                  status.selector_c07_all_provider_rejects>=1 &&
                  status.overlay_commits==overlays && status.fatal_latch==0);
            untargeted=status.untargeted_decodes;
        }
    }

    photon_v6_pf_native_runtime_shutdown();
    memset(&status,0,sizeof(status)); photon_v6_pf_native_runtime_query(&status);
    CHECK(status.hooks_installed==0 && status.hooks_restored_exact==1 &&
          status.selector_hooks_installed==0 &&
          status.selector_hooks_restored_exact==1);
    photon_v6_special57_image_free(&c07_expected);
    photon_v6_special57_image_free(&expected);
    free(c07_rgba); free(c07_bgra); free(rgba); free(bgra);
    free(c07_payload); free(payload);
    return 0;
}

static int run_ordinary(const wchar_t *root, BYTE *base) {
    const PhotonV6ExactRgbaEntry *entry=&photon_v6_pf_exact_rgba[0];
    PhotonV6ExactRgbaImage expected;
    PhotonV6PfNativeStatus status;
    PhotonV6PfSelectorDecision classification;
    BYTE object[0x80];
    BYTE *bgra,*rgba;
    size_t bytes=(size_t)entry->width*entry->height*4U;
    uint32_t ordinary_lease_acquires,ordinary_lease_releases;
    memset(&expected,0,sizeof(expected)); memset(object,0,sizeof(object));
    CHECK(photon_v6_exact_rgba_sidecar_load(
        root,PHOTON_V6_EXACT_RGBA_GAME_PF,entry->payload_bytes,
        entry->payload_fnv1a64,&expected)==PHOTON_V6_EXACT_RGBA_LOAD_OK);
    bgra=(BYTE *)malloc(bytes); rgba=(BYTE *)malloc(bytes);
    CHECK(bgra!=NULL && rgba!=NULL);
    synthesize(base); photon_v6_native_test_set_main_base(base);
    CHECK(photon_v6_pf_native_runtime_init(root)==0);
    /* Real note_load output for a readable ordinary/non-target payload and
     * invalid/fatal inputs must preserve the UINT32_MAX sentinel.  The native
     * consumer therefore cannot poison the ordinary path as special57. */
    photon_v6_pf_selector_test_reset();
    CHECK(photon_v6_pf_selector_test_set_language_live(
        PHOTON_V6_PF_SELECTOR_LANGUAGE_TRANSLATION));
    memset(&classification,0,sizeof(classification));
    CHECK(!photon_v6_pf_selector_adapter_note_load(
        object,"abd",3,UINT64_C(0xE71FA71905415FCA),&classification));
    CHECK(classification.target_index==PHOTON_V6_PF_SELECTOR_NO_TARGET &&
          !photon_v6_native_test_selector_decision_is_special(
              &classification));
    memset(&classification,0,sizeof(classification));
    CHECK(!photon_v6_pf_selector_adapter_note_load(
        object,NULL,0,0,&classification));
    CHECK(classification.target_index==PHOTON_V6_PF_SELECTOR_NO_TARGET &&
          !photon_v6_native_test_selector_decision_is_special(
              &classification));
    photon_v6_pf_selector_test_force_fatal();
    memset(&classification,0,sizeof(classification));
    CHECK(!photon_v6_pf_selector_adapter_note_load(
        object,"abc",3,UINT64_C(0xE71FA2190541574B),&classification));
    CHECK(classification.target_index==PHOTON_V6_PF_SELECTOR_NO_TARGET &&
          !photon_v6_native_test_selector_decision_is_special(
              &classification));
    photon_v6_pf_selector_test_reset();
    CHECK(photon_v6_pf_selector_test_set_language_live(
        PHOTON_V6_PF_SELECTOR_LANGUAGE_TRANSLATION));
    {
        uint32_t special_index;
        for (special_index=0;special_index<6;++special_index) {
            photon_v6_pf_selector_test_reset();
            CHECK(photon_v6_pf_selector_test_set_language_live(
                PHOTON_V6_PF_SELECTOR_LANGUAGE_TRANSLATION));
            memset(&classification,0,sizeof(classification));
            CHECK(photon_v6_pf_selector_test_run_causal_scenario(
                special_index,0,0,0,&classification));
            CHECK(classification.target_index==special_index &&
                photon_v6_native_test_selector_decision_is_special(
                    &classification));
        }
        photon_v6_pf_selector_test_reset();
        CHECK(photon_v6_pf_selector_test_set_language_live(
            PHOTON_V6_PF_SELECTOR_LANGUAGE_TRANSLATION));
    }
    CHECK(photon_v6_pf_selector_test_generation_bound_write_lease_predicate());
    CHECK(photon_v6_pf_selector_test_long_lease_setter_barrier_predicate());
    CHECK(photon_v6_pf_selector_test_same_thread_setter_reentry_predicate());
    photon_v6_pf_selector_test_reset();
    CHECK(photon_v6_pf_selector_test_set_language_live(
        PHOTON_V6_PF_SELECTOR_LANGUAGE_TRANSLATION));
    memset(&status,0,sizeof(status)); photon_v6_pf_native_runtime_query(&status);
    ordinary_lease_acquires=status.selector_ordinary_lease_acquires;
    ordinary_lease_releases=status.selector_ordinary_lease_releases;
    memset(bgra,0xA6,bytes);
    CHECK(photon_v6_native_test_selector_decode(
        object,entry->payload_bytes,entry->payload_fnv1a64,NULL,
        bgra,entry->width,entry->height,0,NULL));
    CHECK(read_rgba(bgra,entry->width,entry->height,rgba,bytes));
    CHECK(retail_composed_equals_uniform_background(
              rgba,expected.pixels,bytes,0xA6) &&
          photon_v6_native_test_ordinary_gate_count()==1);
    memset(&status,0,sizeof(status)); photon_v6_pf_native_runtime_query(&status);
    CHECK(status.overlay_commits==1 && status.fatal_latch==0 &&
           status.selector_translation_write_leases_active==0 &&
           status.selector_ordinary_write_leases_active==0 &&
           status.selector_special_write_leases_active==0 &&
           status.selector_ordinary_lease_acquires==ordinary_lease_acquires &&
           status.selector_ordinary_lease_releases==ordinary_lease_releases);
    CHECK(photon_v6_pf_selector_test_set_language_live(
        PHOTON_V6_PF_SELECTOR_LANGUAGE_JAPANESE));
    memset(bgra,0x6A,bytes);
    CHECK(photon_v6_native_test_selector_decode(
        object,entry->payload_bytes,entry->payload_fnv1a64,NULL,
        bgra,entry->width,entry->height,0,NULL));
    CHECK(read_rgba(bgra,entry->width,entry->height,rgba,bytes));
    CHECK(retail_composed_equals_uniform_background(
              rgba,expected.pixels,bytes,0x6A) &&
          photon_v6_native_test_ordinary_gate_count()==2);
    memset(&status,0,sizeof(status)); photon_v6_pf_native_runtime_query(&status);
    CHECK(status.overlay_commits==2 && status.fatal_latch==0 &&
          status.selector_ordinary_lease_acquires==ordinary_lease_acquires &&
          status.selector_ordinary_lease_releases==ordinary_lease_releases);
    photon_v6_pf_selector_test_reset();
    memset(bgra,0x3A,bytes);
    CHECK(photon_v6_native_test_selector_decode(
        object,entry->payload_bytes,entry->payload_fnv1a64,NULL,
        bgra,entry->width,entry->height,0,NULL));
    CHECK(read_rgba(bgra,entry->width,entry->height,rgba,bytes));
    CHECK(retail_composed_equals_uniform_background(
              rgba,expected.pixels,bytes,0x3A) &&
          photon_v6_native_test_ordinary_gate_count()==3);
    memset(&status,0,sizeof(status)); photon_v6_pf_native_runtime_query(&status);
    CHECK(status.overlay_commits==3 && status.fatal_latch==0 &&
          status.selector_ordinary_lease_acquires==ordinary_lease_acquires &&
          status.selector_ordinary_lease_releases==ordinary_lease_releases);
    photon_v6_pf_native_runtime_shutdown();
    memset(&status,0,sizeof(status)); photon_v6_pf_native_runtime_query(&status);
    CHECK(status.hooks_installed==0 && status.hooks_restored_exact==1);
    photon_v6_exact_rgba_image_free(&expected);
    free(rgba); free(bgra);
    return 0;
}

static int run_selector_fatal_before_native_publish(
    const wchar_t *root, BYTE *base) {
    PhotonV6PfNativeStatus status,before;
    int init_result;
    CHECK(photon_v6_pf_selector_test_synthesize_image(base,IMAGE_BYTES));
    synthesize_native_overlay(base);
    photon_v6_native_test_set_main_base(base);
    photon_v6_native_test_selector_bypass_lifecycle(0);
    photon_v6_pf_selector_test_set_no_hot_lifecycle(1);
    photon_v6_native_test_set_no_hot_lifecycle(1);
    photon_v6_native_test_force_selector_fatal_before_publish(1);
    init_result=photon_v6_pf_native_runtime_init(root);
    CHECK(init_result==-7);
    memset(&status,0,sizeof(status)); status.struct_size=sizeof(status);
    photon_v6_pf_native_runtime_query(&status);
    CHECK(status.native_initialized==0 && status.native_initializing==0 &&
          status.native_hooks_installed==11 && status.hooks_installed==15 &&
          status.fatal_latch==1 && status.semantic_gate_disabled==1 &&
          status.selector_fatal_latch==1 &&
          status.selector_semantic_gate_disabled==1 &&
          status.selector_lifecycle_admission_revoked==1 &&
          status.hooks_retained_until_process_exit==1 &&
          status.selector_hooks_retained_until_process_exit==1 &&
          status.unload_safe==0);
    before=status;
    photon_v6_pf_decode_apply(NULL,0,0,0,0,0,0,0);
    memset(&status,0,sizeof(status)); status.struct_size=sizeof(status);
    photon_v6_pf_native_runtime_query(&status);
    CHECK(status.exact_payload_loads==before.exact_payload_loads &&
          status.overlay_commits==before.overlay_commits &&
          status.untargeted_decodes==before.untargeted_decodes &&
          status.rejected_decodes==before.rejected_decodes);
    CHECK(photon_v6_pf_native_runtime_init(root)==-1);
    return 0;
}

static int run_benign_selector_activity_before_native_publish(
    const wchar_t *root, BYTE *base) {
    PhotonV6PfNativeStatus status;
    CHECK(photon_v6_pf_selector_test_synthesize_image(base,IMAGE_BYTES));
    synthesize_native_overlay(base);
    photon_v6_native_test_set_main_base(base);
    photon_v6_native_test_selector_bypass_lifecycle(0);
    photon_v6_pf_selector_test_set_no_hot_lifecycle(1);
    photon_v6_native_test_set_no_hot_lifecycle(1);
    photon_v6_native_test_force_selector_benign_before_publish(1);
    CHECK(photon_v6_pf_native_runtime_init(root)==0);
    memset(&status,0,sizeof(status)); status.struct_size=sizeof(status);
    photon_v6_pf_native_runtime_query(&status);
    CHECK(status.native_initialized==1 && status.native_initializing==0 &&
          status.native_hooks_installed==11 && status.hooks_installed==15 &&
          status.fatal_latch==0 && status.semantic_gate_disabled==0 &&
          status.selector_initialized==1 && status.selector_fatal_latch==0 &&
          status.selector_semantic_gate_disabled==0 &&
          status.selector_lifecycle_admission_revoked==0 &&
          status.selector_cref_identity_rejects>=1 &&
          status.snapshot_consistent==1);
    photon_v6_pf_native_runtime_shutdown();
    memset(&status,0,sizeof(status)); status.struct_size=sizeof(status);
    photon_v6_pf_native_runtime_query(&status);
    CHECK(status.native_initialized==0 &&
          status.semantic_gate_disabled==1 &&
          status.selector_semantic_gate_disabled==1 &&
          status.selector_lifecycle_admission_revoked==1 &&
          status.hooks_installed==15 && status.unload_safe==0);
    return 0;
}

static int run_selector_query_drift(
    const wchar_t *root, BYTE *base, LONG mode) {
    PhotonV6PfNativeStatus status;
    CHECK(mode>=1 && mode<=3);
    CHECK(photon_v6_pf_selector_test_synthesize_image(base,IMAGE_BYTES));
    synthesize_native_overlay(base);
    photon_v6_native_test_set_main_base(base);
    photon_v6_native_test_selector_bypass_lifecycle(0);
    photon_v6_pf_selector_test_set_no_hot_lifecycle(1);
    photon_v6_native_test_set_no_hot_lifecycle(1);
    CHECK(photon_v6_pf_native_runtime_init(root)==0);
    photon_v6_native_test_force_selector_query_drift(mode);
    memset(&status,0,sizeof(status)); status.struct_size=sizeof(status);
    photon_v6_pf_native_runtime_query(&status);
    if (mode==1) {
        CHECK(status.snapshot_consistent==1 &&
              status.selector_snapshot_consistent==1 &&
              status.fatal_latch==0 && status.native_initialized==1);
        memset(&status,0,sizeof(status)); status.struct_size=sizeof(status);
        photon_v6_pf_native_runtime_query(&status);
        CHECK(status.snapshot_consistent==1 &&
              status.selector_snapshot_consistent==1 &&
              status.selector_cref_identity_rejects>=1);
    } else {
        CHECK(status.snapshot_consistent==0 &&
              status.selector_snapshot_consistent==0);
        if (mode==2) CHECK(status.fatal_latch==1);
        memset(&status,0,sizeof(status)); status.struct_size=sizeof(status);
        photon_v6_pf_native_runtime_query(&status);
        CHECK(status.snapshot_consistent==1 &&
              (status.fatal_latch==1 ||
               (status.selector_semantic_gate_disabled==1 &&
                status.selector_lifecycle_admission_revoked==1)));
    }
    photon_v6_pf_native_runtime_shutdown();
    return 0;
}

static int run_no_hot_lifecycle(const wchar_t *root, BYTE *base,
    int partial_native) {
    PhotonV6PfNativeStatus status,before;
    uint32_t expected_native=partial_native?2U:11U;
    uint32_t expected_total=expected_native+4U;
    int init_result;
    CHECK(photon_v6_pf_selector_test_synthesize_image(base,IMAGE_BYTES));
    synthesize_native_overlay(base);
    photon_v6_native_test_set_main_base(base);
    photon_v6_native_test_selector_bypass_lifecycle(0);
    photon_v6_pf_selector_test_set_no_hot_lifecycle(1);
    photon_v6_native_test_set_no_hot_lifecycle(1);
    if (partial_native) photon_v6_native_test_fail_write_at(3);
    init_result=photon_v6_pf_native_runtime_init(root);
    CHECK(init_result==(partial_native?-5:0));
    memset(&status,0,sizeof(status)); status.struct_size=sizeof(status);
    photon_v6_pf_native_runtime_query(&status);
    CHECK(status.hooks_installed==expected_total &&
          status.selector_hooks_installed==4 &&
          status.no_hot_lifecycle==1 && status.module_pinned==1 &&
          status.hooks_retained_until_process_exit==1 &&
          status.selector_no_hot_lifecycle==1 &&
          status.selector_module_pinned==1 &&
          status.selector_hooks_retained_until_process_exit==1 &&
          status.hooks_restored_exact==0 && status.unload_safe==0);
    photon_v6_pf_native_runtime_shutdown();
    photon_v6_pf_native_runtime_shutdown();
    memset(&status,0,sizeof(status)); status.struct_size=sizeof(status);
    photon_v6_pf_native_runtime_query(&status);
    CHECK(status.hooks_installed==expected_total &&
          status.semantic_gate_disabled==1 &&
          status.selector_semantic_gate_disabled==1 &&
          status.hooks_restored_exact==0 && status.unload_safe==0);
    before=status;
    photon_v6_pf_decode_apply(NULL,0,0,0,0,0,0,0);
    memset(&status,0,sizeof(status)); status.struct_size=sizeof(status);
    photon_v6_pf_native_runtime_query(&status);
    CHECK(status.exact_payload_loads==before.exact_payload_loads &&
          status.overlay_commits==before.overlay_commits &&
          status.untargeted_decodes==before.untargeted_decodes &&
          status.rejected_decodes==before.rejected_decodes);
    CHECK(photon_v6_pf_native_runtime_init(root)==-1);
    return 0;
}

/* CI uses the selector's existing synthetic "abc" payload override. It still
 * builds a causal graph/materializer/Surface chain and writes an authenticated
 * PNG through the real native transaction; no retail files are required. */
static int run_synthetic_order(const wchar_t *root, BYTE *base) {
    const char *ids[]={"pf:rio000:0x1c5e589c","pf:rio000:0x1cc0ea48"};
    const uint32_t targets[]={0,5};
    synthesize(base);
    photon_v6_native_test_set_main_base(base);
    photon_v6_native_test_selector_bypass_lifecycle(1);
    CHECK(photon_v6_pf_native_runtime_init(root)==0);
    CHECK(photon_v6_native_test_set_special_root(root));
    for (unsigned i=0;i<2;++i) {
        PhotonV6Special57Image expected;
        PhotonV6PfSelectorDecision commit,decoded;
        const PhotonV6Special57Entry *entry=special_entry(ids[i]);
        BYTE bgra[8*6*4],rgba[8*6*4];
        CHECK(entry && entry->payload_bytes==3 && entry->width==8 && entry->height==6);
        memset(&expected,0,sizeof(expected));
        CHECK(photon_v6_special57_sidecar_load(root,PHOTON_V6_SPECIAL57_GAME_PF,
            entry->source_asset_id,entry->context_identity_key,entry->payload_bytes,
            entry->payload_fnv1a64,&expected)==PHOTON_V6_SPECIAL57_LOAD_OK);
        for (unsigned cached=0;cached<2;++cached) {
            photon_v6_pf_selector_test_reset();
            CHECK(photon_v6_pf_selector_test_set_language_live(
                PHOTON_V6_PF_SELECTOR_LANGUAGE_TRANSLATION));
            memset(&commit,0,sizeof(commit));
            CHECK(photon_v6_pf_selector_test_run_causal_scenario(
                targets[i],0,cached,0,&commit));
            memset(bgra,0x6C,sizeof(bgra));
            CHECK(photon_v6_native_test_selector_decode(
                (void *)commit.selected_cr6_object,entry->payload_bytes,
                entry->payload_fnv1a64,NULL,bgra,8,6,0,&decoded));
            CHECK(read_rgba(bgra,8,6,rgba,sizeof(rgba)));
            CHECK(retail_composed_equals_uniform_background(
                rgba,expected.pixels,sizeof(rgba),0x6C));
            CHECK(gate_adversarial(&decoded,(void *)commit.selected_cr6_object,
                entry->payload_bytes,entry->payload_fnv1a64)==0);
        }
        photon_v6_special57_image_free(&expected);
    }
    CHECK(photon_v6_native_test_ordinary_gate_count()==0);
    photon_v6_pf_native_runtime_shutdown();
    printf("PASS_SYNTHETIC_PF_LOAD_ORDER fresh_and_cached=1 recap_and_autoread=1 checks=%d\n",checks);
    return 0;
}

int wmain(int argc, wchar_t **argv) {
    BYTE *base;
    int result;
    if (argc!=5 && argc!=6) return 2;
    base=(BYTE *)VirtualAlloc(NULL,IMAGE_BYTES,
        MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);
    if (!base) return 3;
    if (argc==6 && wcscmp(argv[5],L"synthetic-order")==0)
        return run_synthetic_order(argv[1],base);
    if (argc==6 && wcscmp(argv[5],L"no-hot-success")==0) {
        result=run_no_hot_lifecycle(argv[2],base,0);
        if (!result) printf("PASS_PF_SELECTOR_COMBINED_NO_HOT_FIXTURE "
            "partial_native=0 module_pinned=1 retained_hooks=15 "
            "late_decode_stable=1 retry_rejected=1 unload_safe=0\n");
        return result;
    }
    if (argc==6 && wcscmp(argv[5],L"no-hot-native-partial")==0) {
        result=run_no_hot_lifecycle(argv[2],base,1);
        if (!result) printf("PASS_PF_SELECTOR_COMBINED_NO_HOT_FIXTURE "
            "partial_native=1 module_pinned=1 retained_hooks=6 "
            "late_decode_stable=1 retry_rejected=1 unload_safe=0\n");
        return result;
    }
    if (argc==6 &&
        wcscmp(argv[5],L"selector-fatal-before-native-publish")==0) {
        result=run_selector_fatal_before_native_publish(argv[2],base);
        if (!result) printf("PASS_PF_SELECTOR_COMBINED_FINAL_PUBLISH_REJECT "
            "selector_fatal=1 native_initialized=0 retained_hooks=15 "
            "late_decode_stable=1 retry_rejected=1 unload_safe=0\n");
        return result;
    }
    if (argc==6 &&
        wcscmp(argv[5],L"selector-benign-before-native-publish")==0) {
        result=run_benign_selector_activity_before_native_publish(
            argv[2],base);
        if (!result) printf("PASS_PF_SELECTOR_COMBINED_FINAL_PUBLISH_ALLOW "
            "benign_telemetry_drift=1 native_initialized=1 "
            "retained_shutdown=1 unload_safe=0\n");
        return result;
    }
    if (argc==6 && wcscmp(argv[5],L"selector-query-benign")==0) {
        result=run_selector_query_drift(argv[2],base,1);
        if (!result) printf("PASS_PF_SELECTOR_NATIVE_QUERY_DRIFT "
            "mode=benign snapshot_consistent=1\n");
        return result;
    }
    if (argc==6 && wcscmp(argv[5],L"selector-query-fatal")==0) {
        result=run_selector_query_drift(argv[2],base,2);
        if (!result) printf("PASS_PF_SELECTOR_NATIVE_QUERY_DRIFT "
            "mode=fatal snapshot_consistent=0\n");
        return result;
    }
    if (argc==6 && wcscmp(argv[5],L"selector-query-gate")==0) {
        result=run_selector_query_drift(argv[2],base,3);
        if (!result) printf("PASS_PF_SELECTOR_NATIVE_QUERY_DRIFT "
            "mode=gate snapshot_consistent=0\n");
        return result;
    }
    if (argc!=5) return 2;
    result=run_special(argv[1],argv[2],argv[3],argv[4],base);
    if (!result) result=run_ordinary(argv[2],base);
    VirtualFree(base,0,MEM_RELEASE);
    if (result) return result;
    printf("PASS_PF_SELECTOR_COMBINED_MATERIALIZER_FIXTURE checks=%d "
           "special_private_commit=1 japanese_no_fallback=1 "
           "unknown_no_fallback=1 c07_primary_exact=1 "
           "c07_alias_no_fallback=1 "
           "ordinary_identity_sealed=1 joint_lease_drain=1 "
           "decision_adversarial=1 "
           "shutdown_restored_exact=1\n",checks);
    return 0;
}
