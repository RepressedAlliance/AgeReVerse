#define WIN32_LEAN_AND_MEAN
#include "photon_empty_slot_label.h"

static const wchar_t *drawn;
static int drawn_length;

static void __thiscall draw(void *renderer, const wchar_t *text, int length) {
    if (renderer != &drawn) return;
    drawn = text;
    drawn_length = length;
}

int main(void) {
    static const wchar_t label[] = L"\x65e0\x6570\x636e";
    static const wchar_t title[] = L"\x65e0\x6570\x636e\x8bb0";
    static const wchar_t date[] = L"2026/12/10 06:00:00";
    (void)photon_install_empty_slot_label;
    photon_archive_text = draw;

    photon_empty_slot_text(&drawn, NULL, title, 4);
    if (drawn != title || drawn_length != 4) return 1;
    photon_empty_slot_text(&drawn, NULL, date, 19);
    if (drawn != date || drawn_length != 19) return 2;

    photon_empty_slot_text(&drawn, NULL, label, 3);
    if (drawn_length != 7 || wcscmp(drawn, L"NO DATA")) return 3;
    photon_empty_slot_text(&drawn, NULL, label, 2);
    if (drawn != label || drawn_length != 2) return 4;
    return 0;
}
