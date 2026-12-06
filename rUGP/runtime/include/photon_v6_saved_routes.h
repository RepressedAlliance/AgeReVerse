#ifndef PHOTON_V6_SAVED_ROUTES_H
#define PHOTON_V6_SAVED_ROUTES_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

typedef struct PhotonV6SavedRoute {
    uint32_t language;
    uint32_t key, extent;
    uint32_t peer_key, peer_extent;
    uint32_t codec;
} PhotonV6SavedRoute;

#if __has_include("photon_v6_saved_route_table.generated.h")
#include "photon_v6_saved_route_table.generated.h"
#else
#define PHOTON_V6_SAVED_ROUTE_COUNT 0
#endif

#if PHOTON_V6_SAVED_ROUTE_COUNT > 0
static uint16_t saved_route_word(const uint8_t *data) {
    uint16_t value;
    memcpy(&value, data, sizeof(value));
    return value;
}

static uint32_t saved_route_dword(const uint8_t *data) {
    uint32_t value;
    memcpy(&value, data, sizeof(value));
    return value;
}

static const PhotonV6SavedRoute *saved_route_lookup(
        uint32_t language, const uint8_t *pair) {
    uint32_t key = saved_route_dword(pair), extent = saved_route_dword(pair + 4);
    size_t first = 0, end = PHOTON_V6_SAVED_ROUTE_COUNT;
    while (first < end) {
        size_t middle = first + (end - first) / 2;
        const PhotonV6SavedRoute *route = &photon_v6_saved_routes[middle];
        if (route->language == language && route->key == key && route->extent == extent)
            return route;
        if (route->language < language || (route->language == language &&
                (route->key < key || (route->key == key && route->extent < extent))))
            first = middle + 1;
        else
            end = middle;
    }
    return NULL;
}

static int saved_route_declared_class(const uint8_t *data, size_t flags, const char *name) {
    size_t n = strlen(name);
    if (flags < n + 6 || memcmp(data + flags - n, name, n) != 0) return 0;
    const uint8_t *declaration = data + flags - n - 6;
    return saved_route_word(declaration) == 0xFFFF &&
           saved_route_word(declaration + 4) == n;
}

static int saved_route_class_tag(const uint8_t *data, size_t flags, uint32_t codec) {
    uint16_t tag = saved_route_word(data + flags - 2);
    if (tag >= 0x8001 && tag < 0xFFFF) return 1;  /* Previously introduced class. */
    /* First use carries the class tag, schema, name length and concrete name. */
    switch (codec) {
    case 1: return saved_route_declared_class(data, flags, "Cr6Ti");
    case 2: return saved_route_declared_class(data, flags, "CRip008") ||
                   saved_route_declared_class(data, flags, "CRip");
    case 3: return saved_route_declared_class(data, flags, "CRip007") ||
                   saved_route_declared_class(data, flags, "CRip");
    default: return 0;
    }
}

static void photon_v6_rewrite_saved_routes(uint8_t *data, size_t size, uint32_t language) {
    /* This is the validated, decoded gameplay block, before the native
     * CObject graph reader takes ownership. Thumbnail/metadata is separate. */
    if (size < 16 || saved_route_dword(data) != 0x16 || language > 1) return;
    for (size_t offset = 6; offset <= size - 10; ++offset) {
        uint8_t *flags = data + offset, *pair = flags + 2;
        if (saved_route_word(flags) != 0xC108) continue;
        const PhotonV6SavedRoute *route = saved_route_lookup(language, pair);
        if (!route || !saved_route_class_tag(data, offset, route->codec)) continue;
        memcpy(pair, &route->peer_key, sizeof(route->peer_key));
        memcpy(pair + 4, &route->peer_extent, sizeof(route->peer_extent));
        offset += 9;
    }
}
#endif

#endif
