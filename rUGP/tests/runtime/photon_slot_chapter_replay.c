/* Replay the production x86 read and write bridges with a fake MFC archive. */
#include "photon_slot_chapter_hook.h"
#include <fcntl.h>
#include <io.h>
#include <stdio.h>

typedef struct {
    BYTE prefix[0x14];
    const wchar_t *title;
    wchar_t storage[PHOTON_SLOT_TITLE_CAPACITY];
} TestHeader;

static int assignments;

static void *__thiscall assign_title(void *field, const wchar_t *value) {
    TestHeader *header = (TestHeader *)((BYTE *)field - offsetof(TestHeader, title));
    wcscpy(header->storage, value);
    header->title = header->storage;
    ++assignments;
    return field;
}

static void __thiscall read_archive(void *header, void *input) {
    ((TestHeader *)header)->title = input;
}

static void __thiscall write_archive(void *header, void *output) {
    wcscpy(output, ((TestHeader *)header)->title);
}

static int replay(const wchar_t *input, wchar_t *read, wchar_t *written) {
    TestHeader header = {0};
    photon_slot_assign = assign_title;
    photon_slot_serialize = read_archive;
    photon_slot_read(&header, NULL, (void *)input);
    wcscpy(read, header.title);

    /* Force the original persisted state into the snapshot again. This checks
     * the writer on its own, including engines that retain a separate string. */
    header.title = input;
    photon_slot_serialize = write_archive;
    photon_slot_write(&header, NULL, written);
    return wcscmp(read, written) == 0;
}

int main(void) {
    (void)photon_install_slot_chapter_hook;
    _Static_assert(offsetof(TestHeader, title) == 0x14, "wrong UUC field layout");
    _Static_assert(sizeof(wchar_t) == 2, "Windows UTF-16 is required");
    if (_setmode(_fileno(stdin), _O_BINARY) < 0 ||
        _setmode(_fileno(stdout), _O_BINARY) < 0) return 1;

    for (size_t i = 0; i < sizeof(photon_slot_chapters) / sizeof(photon_slot_chapters[0]); ++i) {
        wchar_t input[PHOTON_SLOT_TITLE_CAPACITY];
        wchar_t expected[PHOTON_SLOT_TITLE_CAPACITY];
        wchar_t read[PHOTON_SLOT_TITLE_CAPACITY];
        wchar_t written[PHOTON_SLOT_TITLE_CAPACITY];
        const PhotonSlotChapter *chapter = &photon_slot_chapters[i];
        wcscpy(input, chapter->stock);
        wcscat(input, L"\u2060\002\002");
        wcscpy(expected, chapter->localized);
        wcscat(expected, L"\u2060\002\002");
        assignments = 0;
        if (!replay(input, read, written) || wcscmp(read, expected) || assignments != 2) return 2;
        assignments = 0;
        if (!replay(expected, read, written) || wcscmp(read, expected) || assignments != 0) return 3;
        wcscat(input, L" user text");
        if (!replay(input, read, written) || wcscmp(read, input) || assignments != 0) return 4;
    }

    wchar_t input[PHOTON_SLOT_TITLE_CAPACITY];
    wchar_t read[PHOTON_SLOT_TITLE_CAPACITY];
    wchar_t written[PHOTON_SLOT_TITLE_CAPACITY];
    uint16_t size;
    while (fread(&size, sizeof(size), 1, stdin) == 1) {
        if (size >= PHOTON_SLOT_TITLE_CAPACITY || fread(input, sizeof(*input), size, stdin) != size)
            return 5;
        input[size] = 0;
        if (!replay(input, read, written)) return 6;
        if (fwrite(read, sizeof(*read), wcslen(read) + 1, stdout) != wcslen(read) + 1 ||
            fwrite(written, sizeof(*written), wcslen(written) + 1, stdout) != wcslen(written) + 1)
            return 7;
    }
    return ferror(stdin) || fflush(stdout) != 0;
}
