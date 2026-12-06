#ifndef PHOTON_SLOT_CHAPTER_NAMES_H
#define PHOTON_SLOT_CHAPTER_NAMES_H

#include <stddef.h>
#include <wchar.h>

typedef struct {
    const wchar_t *stock;
    const wchar_t *localized;
} PhotonSlotChapter;

#define SLOT_CHAPTER(jp, en, zh) {L##jp L"\\|" L##en, L##jp L"\\|" L##zh}
static const PhotonSlotChapter photon_slot_chapters[] = {
#if defined(PHOTON_BUILD_PM)
    SLOT_CHAPTER("クロニクルズ～憧憬～", "Adoration", "编年史～憧憬～"),
    SLOT_CHAPTER("クロニクルズ～再誕～", "Resurrection", "编年史～再诞～"),
    SLOT_CHAPTER("かがやく時空が消えぬ間に", "Altered Fable", "时空的欠片"),
#elif defined(PHOTON_BUILD_PF)
    SLOT_CHAPTER("桜の花が咲くまえに", "Cherry Blossoms", "樱花盛开之前"),
    SLOT_CHAPTER("タケルちゃんといっしょ！", "Best Friends Forever!", "和小武在一起！"),
    SLOT_CHAPTER("たけるさんのしっぽ", "The Missing Tail", "小武哥的尾巴"),
    SLOT_CHAPTER("白銀君ちょっとッ！！", "Never Judge a Book", "白银同学，等一下！！"),
    SLOT_CHAPTER("白銀……食べてる？", "The Yakisoba Festival", "白银……在吃吗？"),
    SLOT_CHAPTER("其の名はタケル", "Learning to Love", "其名为武"),
    SLOT_CHAPTER("我が名は冥夜", "Learning to Lead", "我名为冥夜"),
    SLOT_CHAPTER("クロニクルズ～贖罪～", "Atonement", "编年史～赎罪～"),
    SLOT_CHAPTER("レイン・ダンサーズ", "Rain Dancers", "雨舞者"),
    SLOT_CHAPTER("クロニクルズ～告白～", "Confessions", "编年史～告白～"),
    SLOT_CHAPTER("クロニクルズ～継承～", "Inheritance", "编年史～继承～"),
    SLOT_CHAPTER("チキン・ダイバーズ", "Chicken Divers", "小鸡潜降兵"),
#else
#error Photon slot chapter table requires PF or PM
#endif
};
#undef SLOT_CHAPTER

#define PHOTON_SLOT_TITLE_CAPACITY 128

/* Match the entire serialized title. Preserve rUGP's trailing padding and
 * control characters, and leave user/profile text and current saves alone. */
static int photon_slot_localize(const wchar_t *input,
                                wchar_t output[PHOTON_SLOT_TITLE_CAPACITY]) {
    if (!input) return 0;
    for (size_t i = 0; i < sizeof(photon_slot_chapters) / sizeof(photon_slot_chapters[0]); ++i) {
        const PhotonSlotChapter *chapter = &photon_slot_chapters[i];
        size_t old_length = wcslen(chapter->stock);
        if (wcsncmp(input, chapter->stock, old_length) != 0) continue;
        const wchar_t *suffix = input + old_length;
        const wchar_t *end = suffix;
        while (*end == 0x2060 || *end == 2) ++end;
        size_t suffix_length = (size_t)(end - suffix);
        size_t new_length = wcslen(chapter->localized);
        if (*end || new_length + suffix_length >= PHOTON_SLOT_TITLE_CAPACITY) return 0;
        wmemcpy(output, chapter->localized, new_length);
        wmemcpy(output + new_length, suffix, suffix_length + 1);
        return 1;
    }
    return 0;
}

#endif
