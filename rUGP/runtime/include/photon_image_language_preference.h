#ifndef PHOTON_IMAGE_LANGUAGE_PREFERENCE_H
#define PHOTON_IMAGE_LANGUAGE_PREFERENCE_H

#if defined(PHOTON_V6_PF_SELECTOR_TEST_HOOKS) || \
    defined(PHOTON_V6_PM_SELECTOR_TEST_HOOKS)
static uint32_t photon_test_image_language = UINT32_MAX;

static inline uint32_t photon_image_language_preference(
    const wchar_t *game, uint32_t fallback) {
    (void)game;
    return photon_test_image_language <= 1U ? photon_test_image_language : fallback;
}

static inline void photon_remember_image_language(const wchar_t *game, uint32_t value) {
    (void)game;
    photon_test_image_language = value;
}
#else
/* Keep the in-game choice available before Steam loads the system data.
 * Each title owns one value. A missing or invalid value keeps its native
 * startup behavior, including the Chinese default of the patched release. */
#define PHOTON_IMAGE_PREFERENCE_KEY L"Software\\AgeReVerse\\Photon"

static inline uint32_t photon_image_language_preference(
    const wchar_t *game, uint32_t fallback) {
    DWORD value, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, PHOTON_IMAGE_PREFERENCE_KEY, game,
            RRF_RT_REG_DWORD, NULL, &value, &size) != ERROR_SUCCESS ||
        size != sizeof(value) || value > 1U)
        return fallback;
    return value;
}

static inline void photon_remember_image_language(const wchar_t *game, uint32_t value) {
    HKEY key;
    DWORD stored = value;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, PHOTON_IMAGE_PREFERENCE_KEY, 0, NULL,
            REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(key, game, 0, REG_DWORD, (const BYTE *)&stored, sizeof(stored));
    RegCloseKey(key);
}

#endif
#endif
