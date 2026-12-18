/* Prueba de host de la bolsa de barajado (sin ESP-IDF).
 *   gcc -O2 -Wall -Wextra -I main test/test_shuffle.c main/shuffle_bag.c -o /tmp/test_shuffle
 */
#include <stdio.h>
#include <string.h>
#include "shuffle_bag.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FALLO %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t seed = 1;
static uint32_t prng(void)
{
    seed = seed * 1664525u + 1013904223u;
    return seed;
}

static uint32_t zero_rng(void) { return 0; }

int main(void)
{
    /* 1) Una pasada de 10 pistas: todas una vez, sin repetir, y la actual no sale. */
    shuffle_bag_t b;
    shuffle_bag_reset(&b, 4, 10);
    CHECK(shuffle_bag_remaining(&b) == 9, "remaining inicial %d", shuffle_bag_remaining(&b));
    int seen[10] = {0};
    int n = 0;
    int last = -1;
    for (;;) {
        int x = shuffle_bag_next(&b, prng);
        if (x < 0) break;
        CHECK(x >= 0 && x < 10, "indice %d", x);
        CHECK(x != 4, "salió la pista actual");
        CHECK(!seen[x], "repetida %d", x);
        seen[x] = 1;
        n++;
        last = x;
    }
    CHECK(n == 9, "salieron %d (esperaba 9)", n);
    CHECK(shuffle_bag_next(&b, prng) == -1, "debería estar vacía");
    for (int i = 0; i < 10; i++) {
        if (i != 4) CHECK(seen[i] == 1, "falta %d", i);
    }

    /* 2) Rebarajar evitando la última: reset(last,10) nunca devuelve last primero. */
    for (int k = 0; k < 50; k++) {
        shuffle_bag_reset(&b, last, 10);
        int x = shuffle_bag_next(&b, prng);
        CHECK(x >= 0 && x < 10, "indice tras reset: %d", x);
        CHECK(x != last, "repite la última (%d) al rebarajar", last);
        last = x;
    }

    /* 3) RNG que siempre devuelve 0: los 8192 rechazos y el respaldo
       determinista deben encontrar el primer hueco (1) sin colgarse. */
    shuffle_bag_reset(&b, 0, 3);
    int x = shuffle_bag_next(&b, zero_rng);
    CHECK(x == 1, "respaldo con RNG constante devolvió %d (esperaba 1)", x);
    x = shuffle_bag_next(&b, zero_rng);
    CHECK(x == 2, "segundo con RNG constante devolvió %d (esperaba 2)", x);
    CHECK(shuffle_bag_next(&b, zero_rng) == -1, "debería agotarse");

    /* 4) Un solo elemento: reset lo marca usado y no hay siguiente. */
    shuffle_bag_reset(&b, 0, 1);
    CHECK(shuffle_bag_next(&b, prng) == -1, "count=1 no debe devolver nada");

    printf("test_shuffle: %s\n", fails ? "FALLOS" : "OK");
    return fails ? 1 : 0;
}
