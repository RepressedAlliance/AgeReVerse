/*
 * Steam PF/PM CMessBox, save format >= 9. The load path restores the
 * Japanese and Translation caches before the first refresh. The script
 * replacement only runs when a new message is evaluated.
 */
#define PHOTON_SAVE_DIALOGUE_LANGUAGE_OFFSET 0xc250
#define PHOTON_SAVE_DIALOGUE_JAPANESE_OFFSET 0xc258
#define PHOTON_SAVE_DIALOGUE_TRANSLATION_OFFSET 0xc280
#define PHOTON_SAVE_DIALOGUE_DEFAULT_STYLE 1

typedef struct SavedDialoguePosition {
    int64_t number;
    uint32_t visible;
    uint32_t end;
} SavedDialoguePosition;

typedef struct SavedDialogueBank {
    BYTE *ring;
    int64_t newest;
    int64_t oldest;
    SavedDialoguePosition *position;
} SavedDialogueBank;

typedef struct SavedDialogueEntry {
    uint64_t japanese;
    uint64_t translation;
    uint32_t offset;
    uint16_t units;
    uint16_t legacy_wraps;
} SavedDialogueEntry;

#include "photon_saved_dialogue.generated.h"

_Static_assert(offsetof(SavedDialogueBank, newest) == 8 &&
               offsetof(SavedDialogueBank, position) == 0x18,
               "CMessBox cache ABI");

static uint16_t **saved_dialogue_active(SavedDialogueBank *bank) {
    if (!range_readable(bank, sizeof(*bank)) ||
        !range_readable(bank->position, sizeof(*bank->position)) ||
        bank->position->number < bank->oldest ||
        bank->position->number > bank->newest || !bank->ring)
        return NULL;
    size_t index = (size_t)bank->position->number & 511U;
    uint16_t **slot = (uint16_t **)(bank->ring + index * 0x34 + 0x28);
    return range_readable(slot, sizeof(*slot)) ? slot : NULL;
}

/* Formatting (initial layout/speaker operands and row breaks) is separate
 * from the text identity. Unrecognized controls are ineligible. */
static uint64_t saved_dialogue_key(const uint16_t *vector, uint16_t *prefix) {
    if (!range_readable(vector, 4) || !vector[0] ||
        !range_readable(vector, 4 + (size_t)vector[0] * 2))
        return 0;
    const uint16_t *text = vector + 2;
    uint16_t n = vector[0];
#if defined(PHOTON_SPEAKER_COLOR_CANDIDATE)
    /* The native archive also stores records with an initial 0 before the
     * layout and speaker operands. Keep it in the vector, out of the key. */
    uint16_t start = text[0] == 0;
    *prefix = start;
    if (n - start >= 4 && text[start] == 0x0a && text[start + 2] == 0x0b)
        *prefix += 4;
    else if (n - start >= 2 && text[start] == 0x0b)
        *prefix += 2;
#else
    *prefix = 0;
    if (n >= 4 && text[0] == 0x0a && text[2] == 0x0b)
        *prefix = 4;
    else if (n >= 2 && text[0] == 0x0b)
        *prefix = 2;
#endif
    uint64_t key = UINT64_C(14695981039346656037);
    for (uint16_t i = *prefix; i < n; ++i) {
        uint16_t unit = text[i];
        if (unit == 5 || (unit == 1 && i + 1 < n)) continue;
        if (unit < 0x20 && (unit != 2 || i + 1 != n)) return 0;
        key ^= unit;
        key *= UINT64_C(1099511628211);
    }
    return key;
}

static const SavedDialogueEntry *saved_dialogue_find(uint64_t jp, uint64_t en) {
    size_t lo = 0;
    size_t hi = sizeof(photon_saved_dialogue_entries) /
                sizeof(photon_saved_dialogue_entries[0]);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const SavedDialogueEntry *entry = &photon_saved_dialogue_entries[mid];
        if (entry->japanese == jp && entry->translation == en) return entry;
        if (entry->japanese < jp ||
            (entry->japanese == jp && entry->translation < en))
            lo = mid + 1;
        else
            hi = mid;
    }
    return NULL;
}

static uint32_t saved_dialogue_cursor(uint32_t cursor, uint16_t prefix,
                                      uint16_t old_size, uint16_t new_size) {
    if (cursor == UINT32_MAX || cursor <= prefix) return cursor;
    if (cursor >= old_size) return new_size;
    return prefix + (cursor - prefix) * (new_size - prefix) /
                    (old_size - prefix);
}

/* Older patch versions saved forced Chinese breaks as optional breaks.
 * Leave native Chinese records alone unless this exact old form matches. */
static BOOL saved_dialogue_legacy_wraps(const uint16_t *old_text,
                                       const uint16_t *new_text,
                                       uint16_t units) {
    BOOL changed = FALSE;
    for (uint16_t i = 0; i < units; ++i) {
        if (old_text[i] == new_text[i]) continue;
        if (old_text[i] != 5 || new_text[i] != 1) return FALSE;
        changed = TRUE;
    }
    return changed;
}

static void saved_dialogue_update_speaker(uint16_t *text, uint16_t prefix,
                                          uint16_t units) {
    if (prefix < 2 || text[prefix - 2] != 0x0b || !units ||
        text[prefix] != 0x3010)
        return;
    uint16_t speaker[33];
    uint16_t length = 0;
    while (length < 32 && length + 1 < units) {
        uint16_t unit = text[prefix + 1 + length];
        if (unit == 0x3011) break;
        if (unit < 0x20) return;
        speaker[length++] = unit;
    }
    if (!length || length + 1 >= units ||
        text[prefix + 1 + length] != 0x3011)
        return;
    speaker[length] = 0;
    const BYTE *fn = (const BYTE *)main_base + PHOTON_SAVE_DIALOGUE_SPEAKER_RVA;
    const BYTE prologue[] = {0x55, 0x8b, 0xec, 0x6a, 0xff, 0x68};
    const BYTE seh[] = {0x64, 0xa1, 0, 0, 0, 0, 0x50, 0x83, 0xec, 0x08};
    if (!range_readable(fn, 20) || memcmp(fn, prologue, sizeof(prologue)) ||
        memcmp(fn + 10, seh, sizeof(seh)))
        return;
    typedef uint16_t (__stdcall *NativeSpeaker)(const uint16_t **);
    const uint16_t *name = speaker;
    text[prefix - 1] = ((NativeSpeaker)fn)(&name);
}

#if defined(PHOTON_SPEAKER_COLOR_CANDIDATE)
static void saved_dialogue_restore_styles(uint16_t *vector) {
    if (!range_readable(vector, 4) || !vector[0] ||
        !range_readable(vector, 4 + (size_t)vector[0] * 2))
        return;

    uint16_t *text = vector + 2;
    uint16_t units = vector[0];
    uint16_t i = text[0] == 0;
    /* A combined message can have several leading layout operands and
     * another speaker operand after each hard break. */
    while (units - i >= 2 && text[i] == 0x0a) i += 2;
    while (units - i >= 3 && text[i] == 0x0b && text[i + 2] == 0x3010) {
        if (text[i + 1] == PHOTON_SAVE_DIALOGUE_DEFAULT_STYLE)
            saved_dialogue_update_speaker(text + i, 2, units - i - 2);
        i += 2;
        for (; i < units; ++i) {
            if (text[i] >= 0x20 || text[i] == 5) continue;
            if (text[i] != 1) return;
            if (i + 1 < units && text[i + 1] == 0x0b) {
                ++i;
                break;
            }
        }
    }
}
#endif

static void __attribute__((noinline,used)) refresh_saved_dialogue(BYTE *box) {
#if defined(PHOTON_SPEAKER_COLOR_CANDIDATE)
    /* Both banks survive a language switch. Refresh the Translation cache
     * even if Japanese is selected when the archive is loaded. */
    if (!native_semantics_enabled()) return;
#else
    if (!native_semantics_enabled() ||
        safe_u32(box, PHOTON_SAVE_DIALOGUE_LANGUAGE_OFFSET) != 1)
        return;
#endif
    SavedDialogueBank *jp = (SavedDialogueBank *)(box + PHOTON_SAVE_DIALOGUE_JAPANESE_OFFSET);
    SavedDialogueBank *en = (SavedDialogueBank *)(box + PHOTON_SAVE_DIALOGUE_TRANSLATION_OFFSET);
    uint16_t **jp_slot = saved_dialogue_active(jp);
    uint16_t **en_slot = saved_dialogue_active(en);
    if (!jp_slot || !en_slot || !*en_slot || *jp_slot == *en_slot) return;

#if defined(PHOTON_SPEAKER_COLOR_CANDIDATE)
    /* Recover cached styles even when the text needs no replacement. */
    saved_dialogue_restore_styles(*en_slot);
#endif
    uint16_t jp_prefix, en_prefix;
#if defined(PHOTON_SPEAKER_COLOR_CANDIDATE)
    en_prefix = 0;
#endif
    uint64_t jp_key = saved_dialogue_key(*jp_slot, &jp_prefix);
    uint64_t en_key = saved_dialogue_key(*en_slot, &en_prefix);
    if (!jp_key || !en_key) return;
    const SavedDialogueEntry *entry = saved_dialogue_find(jp_key, en_key);
    if (!entry) return;

    uint16_t old_size = (*en_slot)[0];
    if (entry->units > UINT16_MAX - en_prefix) return;
    uint16_t new_size = en_prefix + entry->units;
    const uint16_t *replacement = photon_saved_dialogue_text + entry->offset;
    if (entry->legacy_wraps &&
        (old_size != new_size ||
         !saved_dialogue_legacy_wraps(*en_slot + 2 + en_prefix,
                                      replacement, entry->units)))
        return;
    typedef void *(__cdecl *NativeRealloc)(void *, size_t);
    NativeRealloc resize = (NativeRealloc)safe_pointer(main_base, PHOTON_SAVE_DIALOGUE_REALLOC_RVA);
    if (!resize) return;
    /* Use the same CRT as the archive reader and the record destructor. */
    uint16_t *vector = resize(*en_slot, 4 + (size_t)new_size * 2);
    if (!vector) return;
    vector[0] = new_size;
    memcpy(vector + 2 + en_prefix, replacement, (size_t)entry->units * 2);
    saved_dialogue_update_speaker(vector + 2, en_prefix, entry->units);
    *en_slot = vector;
    en->position->visible = saved_dialogue_cursor(en->position->visible,
                                                 en_prefix, old_size, new_size);
    en->position->end = saved_dialogue_cursor(en->position->end,
                                             en_prefix, old_size, new_size);
}
