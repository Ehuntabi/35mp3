#include "shuffle_bag.h"

#include <string.h>

void shuffle_bag_reset(shuffle_bag_t *b, int current, int count)
{
    if (!b) return;
    if (count < 0) count = 0;
    if (count > SHUFFLE_BAG_MAX) count = SHUFFLE_BAG_MAX;
    memset(b->used, 0, sizeof(b->used));
    b->count = count;
    b->used_count = 0;
    if (count > 0 && current >= 0 && current < count) {
        b->used[current] = 1;
        b->used_count = 1;
    }
}

int shuffle_bag_remaining(const shuffle_bag_t *b)
{
    if (!b) return 0;
    int left = b->count - b->used_count;
    return left > 0 ? left : 0;
}

int shuffle_bag_next(shuffle_bag_t *b, uint32_t (*rng)(void))
{
    if (!b || !rng || b->count <= 0) return -1;
    if (b->used_count >= b->count) return -1;

    /* Rechazo sobre el índice: uniforme entre las pistas que quedan. Cerca del
     * final hay que intentarlo varias veces; el tope evita un bucle sin fin
     * si el RNG devolviera siempre lo mismo. */
    int pick = -1;
    for (int tries = 0; tries < 8192; tries++) {
        uint32_t r = rng() % (uint32_t)b->count;
        if (!b->used[r]) { pick = (int)r; break; }
    }
    if (pick < 0) {
        /* Respaldo determinista: primer hueco libre. */
        for (int i = 0; i < b->count; i++) {
            if (!b->used[i]) { pick = i; break; }
        }
    }
    if (pick < 0) return -1;
    b->used[pick] = 1;
    b->used_count++;
    return pick;
}
