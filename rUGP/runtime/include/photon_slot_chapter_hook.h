#ifndef PHOTON_SLOT_CHAPTER_HOOK_H
#define PHOTON_SLOT_CHAPTER_HOOK_H

#include "photon_slot_chapter_names.h"
#include <stdint.h>
#include <string.h>
#include <windows.h>

#if defined(PHOTON_BUILD_PM)
enum { SLOT_READ_RVA = 0x1c5f9f, SLOT_WRITE_RVA = 0x1c60aa,
       SLOT_SERIALIZE_RVA = 0x1c5740, SLOT_ASSIGN_IAT_RVA = 0x218b1c };
#else
enum { SLOT_READ_RVA = 0x1c42ff, SLOT_WRITE_RVA = 0x1c440a,
       SLOT_SERIALIZE_RVA = 0x1c3aa0, SLOT_ASSIGN_IAT_RVA = 0x216b04 };
#endif

typedef void (__thiscall *PhotonSlotSerialize)(void *, void *);
typedef void *(__thiscall *PhotonSlotAssign)(void *, const wchar_t *);
static PhotonSlotSerialize photon_slot_serialize;
static PhotonSlotAssign photon_slot_assign;

static void photon_slot_normalize_header(void *header) {
    const wchar_t **title = (const wchar_t **)((BYTE *)header + 0x14);
    wchar_t localized[PHOTON_SLOT_TITLE_CAPACITY];
    if (photon_slot_localize(*title, localized)) photon_slot_assign(title, localized);
}

/* The original member function takes ECX and one stack argument. The fastcall
 * bridge uses the same stack layout, with an unused EDX argument. */
static void __fastcall photon_slot_read(void *header, void *edx, void *archive) {
    (void)edx;
    photon_slot_serialize(header, archive);
    photon_slot_normalize_header(header);
}

static void __fastcall photon_slot_write(void *header, void *edx, void *archive) {
    (void)edx;
    photon_slot_normalize_header(header);
    photon_slot_serialize(header, archive);
}

static void photon_slot_redirect(BYTE *call, uintptr_t target) {
    uint32_t displacement = (uint32_t)(target - (uintptr_t)(call + 5));
    memcpy(call + 1, &displacement, sizeof(displacement));
}

/* Called during proxy initialization after the on-disk host SHA-256 check.
 * Validate both full call contexts before changing either call. */
static int photon_install_slot_chapter_hook(void) {
    static const BYTE read_site[] = {
        0x5d, 0xc2, 0x08, 0x00, 0x57, 0x8b, 0xcb, 0xe8,
        0x9c, 0xf7, 0xff, 0xff, 0xbb, 0x01, 0x00, 0x00, 0x00
    };
    static const BYTE write_site[] = {
        0x8b, 0xcf, 0x56, 0xc6, 0x45, 0xfc, 0x02, 0xe8,
        0x91, 0xf6, 0xff, 0xff, 0xc7, 0x45, 0xfc, 0x05, 0x00
    };
    BYTE *host = (BYTE *)GetModuleHandleW(NULL);
    BYTE *read_call = host + SLOT_READ_RVA;
    BYTE *write_call = host + SLOT_WRITE_RVA;
    SIZE_T span = (SIZE_T)(write_call + 5 - read_call);
    DWORD previous, ignored;
    if (memcmp(read_call - 7, read_site, sizeof(read_site)) != 0 ||
        memcmp(write_call - 7, write_site, sizeof(write_site)) != 0)
        return 0;
    photon_slot_serialize = (PhotonSlotSerialize)(host + SLOT_SERIALIZE_RVA);
    photon_slot_assign = *(PhotonSlotAssign *)(host + SLOT_ASSIGN_IAT_RVA);
    if (!photon_slot_assign ||
        !VirtualProtect(read_call, span, PAGE_EXECUTE_READWRITE, &previous))
        return 0;
    photon_slot_redirect(read_call, (uintptr_t)photon_slot_read);
    photon_slot_redirect(write_call, (uintptr_t)photon_slot_write);
    BOOL flushed = FlushInstructionCache(GetCurrentProcess(), read_call, span);
    BOOL restored = VirtualProtect(read_call, span, previous, &ignored);
    return flushed && restored;
}

#endif
