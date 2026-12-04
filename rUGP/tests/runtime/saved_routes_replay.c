#include <stdio.h>

#include "photon_v6_saved_routes.h"

#if PHOTON_V6_SAVED_ROUTE_COUNT < 2
#error "Replay requires a generated table with routes in both directions"
#endif

static int check_reference(const PhotonV6SavedRoute *entry, const char *name, int rewrite) {
    uint8_t body[48] = {0x16, 0, 0, 0};
    uint8_t *record = body + 8;
    if (name) {
        size_t length = strlen(name);
        record[0] = record[1] = 0xFF;
        record[2] = 4;
        record[4] = (uint8_t)length;
        memcpy(record + 6, name, length);
        record += 6 + length;
    } else {
        record[0] = 0x04;
        record[1] = 0x80;
        record += 2;
    }
    record[0] = 0x08;
    record[1] = 0xC1;
    uint8_t *pair = record + 2;
    memcpy(pair, &entry->key, sizeof(entry->key));
    memcpy(pair + 4, &entry->extent, sizeof(entry->extent));
    /* A locator without its class/reference marker is not an object field. */
    memcpy(body + 36, pair, 8);
    uint8_t expected[sizeof(body)];
    memcpy(expected, body, sizeof(body));
    photon_v6_rewrite_saved_routes(body, sizeof(body), 2);
    if (memcmp(body, expected, sizeof(body)) != 0) return 0;
    if (rewrite) {
        memcpy(expected + (pair - body), &entry->peer_key, sizeof(entry->peer_key));
        memcpy(expected + (pair - body) + 4, &entry->peer_extent, sizeof(entry->peer_extent));
    }
    photon_v6_rewrite_saved_routes(body, sizeof(body), entry->language);
    return memcmp(body, expected, sizeof(body)) == 0;
}

int main(void) {
    static const char *const names[] = {NULL, "Cr6Ti", "CRip008", "CRip007"};
    unsigned seen[2] = {0, 0};
    for (size_t i = 0; i < PHOTON_V6_SAVED_ROUTE_COUNT; ++i) {
        const PhotonV6SavedRoute *route = &photon_v6_saved_routes[i];
        if (route->language > 1 || route->codec < 1 || route->codec > 3 ||
            !check_reference(route, NULL, 1) ||
            !check_reference(route, names[route->codec], 1) ||
            !check_reference(route, route->codec == 1 ? "CRip008" : "Cr6Ti", 0)) return 1;
        ++seen[route->language];
    }
    printf("{\"japanese\":%u,\"translation\":%u}\n", seen[0], seen[1]);
    return !(seen[0] && seen[1]);
}
