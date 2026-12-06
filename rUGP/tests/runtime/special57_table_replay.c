/* Replay every context-specific PNG through the production loader. */
#include <stdio.h>
#include <wchar.h>

#include "photon_v6_special57_sidecar_loader.h"
#include "photon_v6_special57_table.generated.h"

int wmain(int argc, wchar_t **argv) {
    if (argc != 3 || (wcscmp(argv[1], L"PF") && wcscmp(argv[1], L"PM"))) return 2;
    PhotonV6Special57Game game = !wcscmp(argv[1], L"PF")
        ? PHOTON_V6_SPECIAL57_GAME_PF : PHOTON_V6_SPECIAL57_GAME_PM;
    unsigned entries = 0, decoded = 0, wrong_context_accepted = 0;
    for (size_t index = 0; index < PHOTON_V6_SPECIAL57_ENTRY_COUNT; ++index) {
        const PhotonV6Special57Entry *entry = &photon_v6_special57_entries[index];
        if (entry->game != (uint32_t)game) continue;
        ++entries;
        PhotonV6Special57Image image = {0};
        PhotonV6Special57LoadStatus status = photon_v6_special57_sidecar_load(
            argv[2], game, entry->source_asset_id, entry->context_identity_key,
            entry->payload_bytes, entry->payload_fnv1a64, &image);
        if (status == PHOTON_V6_SPECIAL57_LOAD_OK &&
            image.width == entry->width && image.height == entry->height) {
            ++decoded;
        } else {
            fprintf(stderr, "%s, %s: %d\n", entry->source_asset_id,
                    entry->context_identity_key, (int)status);
        }
        photon_v6_special57_image_free(&image);
        status = photon_v6_special57_sidecar_load(
            argv[2], game, entry->source_asset_id, "invalid test context",
            entry->payload_bytes, entry->payload_fnv1a64, &image);
        if (status != PHOTON_V6_SPECIAL57_LOAD_CONTEXT_MISMATCH)
            ++wrong_context_accepted;
        photon_v6_special57_image_free(&image);
    }
    printf("{\"entries\":%u,\"decoded\":%u,\"wrong_context_accepted\":%u}\n",
           entries, decoded, wrong_context_accepted);
    return !entries || decoded != entries || wrong_context_accepted;
}
