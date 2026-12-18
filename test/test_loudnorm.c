/* Prueba de host de la normalización de volumen.
 *   gcc -O2 -Wall -Wextra -I main test/test_loudnorm.c main/loudnorm.c -lm -o /tmp/test_loudnorm
 */
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "loudnorm.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FALLO %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define SR 44100
#define BLK 1152
#define PI 3.14159265358979323846

static double block_rms(const int16_t *x, int n)
{
    double s = 0;
    for (int i = 0; i < n; i++) s += (double)x[i] * x[i];
    return sqrt(s / n);
}

static int peak_of(const int16_t *x, int n)
{
    int p = 0;
    for (int i = 0; i < n; i++) {
        int a = x[i] < 0 ? -x[i] : x[i];
        if (a > p) p = a;
    }
    return p;
}

/* Genera un seno de amplitud dada que continúa en fase. */
static void make_sine(int16_t *x, int n, double amp, uint64_t *phase)
{
    for (int i = 0; i < n; i++) {
        double t = (double)(*phase + (uint64_t)i) / SR;
        x[i] = (int16_t)(amp * sin(2 * PI * 440.0 * t));
    }
    *phase += (uint64_t)n;
}

/* Procesa `seconds` de un tono y devuelve el RMS de los últimos 2 s y el pico. */
static double run_tone(loudnorm_t *ln, double amp, double seconds, int *peak)
{
    int blocks = (int)(seconds * SR / BLK);
    int16_t buf[BLK];
    uint64_t phase = 0;
    double last_sq = 0;
    int last_n = 0;
    *peak = 0;
    for (int b = 0; b < blocks; b++) {
        make_sine(buf, BLK, amp, &phase);
        loudnorm_apply(ln, buf, BLK, SR);
        int p = peak_of(buf, BLK);
        if (p > *peak) *peak = p;
        if (b >= blocks - (2 * SR / BLK)) {
            for (int i = 0; i < BLK; i++) last_sq += (double)buf[i] * buf[i];
            last_n += BLK;
        }
    }
    return sqrt(last_sq / last_n);
}

int main(void)
{
    loudnorm_t ln;
    loudnorm_init(&ln);

    /* 1) Tres niveles muy distintos deben converger al mismo RMS objetivo. */
    const double amps[3] = {2000.0, 8000.0, 20000.0};
    double rms_out[3];
    for (int k = 0; k < 3; k++) {
        int peak = 0;
        double r = run_tone(&ln, amps[k], 8.0, &peak);
        rms_out[k] = r;
        printf("amplitud %.0f -> RMS %.0f (objetivo 7000), pico %d\n", amps[k], r, peak);
        CHECK(r > 6000 && r < 7800, "RMS fuera de rango para amplitud %.0f: %.0f", amps[k], r);
        CHECK(peak <= 31600, "pico %d supera el limitador", peak);
    }
    /* 2) El mismo AGC sin reset entre pistas: las tres deben quedar cerca. */
    double maxr = rms_out[0], minr = rms_out[0];
    for (int k = 1; k < 3; k++) {
        if (rms_out[k] > maxr) maxr = rms_out[k];
        if (rms_out[k] < minr) minr = rms_out[k];
    }
    CHECK(minr > 0 && (maxr / minr) < 1.25, "niveles dispares: %.0f / %.0f", maxr, minr);

    /* 3) Ataque fuerte tras silencio: no debe recortar. */
    int16_t silence[BLK];
    memset(silence, 0, sizeof(silence));
    for (int b = 0; b < 40; b++) loudnorm_apply(&ln, silence, BLK, SR);
    int peak = 0;
    double r = run_tone(&ln, 32000.0, 1.0, &peak);
    printf("ataque fuerte tras silencio -> RMS %.0f, pico %d\n", r, peak);
    CHECK(peak <= 31600, "ataque fuerte: pico %d", peak);
    CHECK(isfinite(r) && r > 0, "RMS inválido tras silencio");

    /* 4) Señal de silencio: salida cero, sin NaN. */
    memset(silence, 0, sizeof(silence));
    loudnorm_apply(&ln, silence, BLK, SR);
    CHECK(peak_of(silence, BLK) == 0, "el silencio salió con ruido");

    /* 5) Bloques cortos (fin de frame) no rompen nada. */
    int16_t small[37];
    uint64_t phase = 0;
    make_sine(small, 37, 5000.0, &phase);
    loudnorm_apply(&ln, small, 37, SR);
    CHECK(peak_of(small, 37) <= 31600, "bloque pequeño");
    CHECK(isfinite(block_rms(small, 37)), "bloque pequeño no finito");

    printf("test_loudnorm: %s\n", fails ? "FALLOS" : "OK");
    return fails ? 1 : 0;
}
