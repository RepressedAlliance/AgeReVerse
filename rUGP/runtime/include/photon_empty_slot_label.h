#ifndef PHOTON_EMPTY_SLOT_LABEL_H
#define PHOTON_EMPTY_SLOT_LABEL_H

#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#if defined(PHOTON_BUILD_PF)
enum { EMPTY_LABEL_CALL_RVA = 0x189001, TEXT_LANGUAGE_RVA = 0x2be850 };
#else
enum { EMPTY_LABEL_CALL_RVA = 0x18ac51, TEXT_LANGUAGE_RVA = 0x2c4018 };
#endif

typedef void (__thiscall *PhotonArchiveText)(void *, const wchar_t *, int);
static PhotonArchiveText photon_archive_text;
/* CAges3Stg_nLanguageIndex is the same live setting the host's own archive
 * renderer stores with the display string. Japanese is index zero. */
static const volatile uint32_t *photon_archive_text_language;

/* The host has stripped the archive's `\\A` prefix. The renderer owns both
 * its padded buffer and its CString copy, so pass the new length and text
 * before either is built. The VM scratch string is never written here. */
static void __fastcall photon_empty_slot_text(void *renderer, void *unused,
                                              const wchar_t *text, int length) {
    static const wchar_t chinese[] = L"\x65e0\x6570\x636e";
    static const wchar_t japanese[] = L"NO DATA";
    (void)unused;
    if (text && length == 3 && wmemcmp(text, chinese, 3) == 0 &&
        *photon_archive_text_language == 0) {
        text = japanese;
        length = (int)(sizeof(japanese) / sizeof(japanese[0]) - 1);
    }
    photon_archive_text(renderer, text, length);
}

/* The proxy has verified the Steam executable's SHA-256. Check the entire
 * call context again and keep the existing behavior if the site is unavailable. */
static void photon_install_empty_slot_label(void) {
    static const BYTE context[] = {
        0x8b, 0x0f, 0x8b, 0x41, 0xf4, 0x83, 0xe8, 0x02, 0x50, 0x8d,
        0x41, 0x04, 0x8b, 0xcb, 0x50, 0xe8, 0x4a, 0x02, 0x00, 0x00,
        0x8b, 0x4d, 0xf4, 0x64, 0x89, 0x0d, 0x00, 0x00, 0x00, 0x00,
    };
    BYTE *host = (BYTE *)GetModuleHandleW(NULL);
    if (!host) return;
    BYTE *call = host + EMPTY_LABEL_CALL_RVA;
    if (memcmp(call - 15, context, sizeof(context)) != 0) return;

    DWORD previous, ignored;
    if (!VirtualProtect(call + 1, sizeof(uint32_t), PAGE_EXECUTE_READWRITE, &previous))
        return;
    photon_archive_text = (PhotonArchiveText)(call + 5 + 0x24a);
    photon_archive_text_language = (const volatile uint32_t *)(host + TEXT_LANGUAGE_RVA);
    uint32_t displacement = (uint32_t)((uintptr_t)photon_empty_slot_text -
                                        (uintptr_t)(call + 5));
    memcpy(call + 1, &displacement, sizeof(displacement));
    FlushInstructionCache(GetCurrentProcess(), call, 5);
    VirtualProtect(call + 1, sizeof(uint32_t), previous, &ignored);
}

#endif
