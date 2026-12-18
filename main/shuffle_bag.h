/* Bolsa de barajado: elige pistas al azar SIN repetir hasta que se hayan
 * gastado todas; entonces se rebaraja (y se evita repetir la última).
 * C puro, con RNG inyectable, para poder probarlo en el PC.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>

#define SHUFFLE_BAG_MAX 8192

typedef struct {
    uint8_t used[SHUFFLE_BAG_MAX];
    int count;
    int used_count;
} shuffle_bag_t;

/* Vacía la bolsa y marca `current` como ya usada (la pista que está sonando).
 * Con count<=1 la bolsa queda sin pistas disponibles. */
void shuffle_bag_reset(shuffle_bag_t *b, int current, int count);

/* Siguiente índice sin usar, marcándolo como usado. -1 si no queda ninguno. */
int shuffle_bag_next(shuffle_bag_t *b, uint32_t (*rng)(void));

/* Cuántas pistas quedan sin usar en la bolsa. */
int shuffle_bag_remaining(const shuffle_bag_t *b);
