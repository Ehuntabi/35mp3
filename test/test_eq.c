/* Prueba de host del ecualizador del altavoz (respuesta y estabilidad). */
#include <stdio.h>
#include <math.h>
#include <string.h>
#include "eq.h"

static int fallos;
static void check(int cond, const char *msg)
{
    if (!cond) { printf("FALLO: %s\n", msg); fallos++; }
}

static double gain_db(int mode, uint32_t fs, float f)
{
    eq_state_t s;
    eq_configure(&s, mode, fs);
    int n = (int)fs;
    int skip = (int)(fs / 5);
    double in = 0, out = 0;
    for (int i = 0; i < n; i++) {
        float x = 10000.0f * sinf(2.0f * 3.14159265358979f * f * (float)i / (float)fs);
        float y = eq_process(&s, x);
        if (i >= skip) { in += (double)x * x; out += (double)y * y; }
    }
    return 10.0 * log10(out / in + 1e-20);
}

int main(void)
{
    printf("== test_eq ==\n");
    for (int r = 0; r < 2; r++) {
        uint32_t fs = r ? 48000 : 44100;
        double g100 = gain_db(EQ_MODE_ALTAVOZ, fs, 100.0f);
        double g1400 = gain_db(EQ_MODE_ALTAVOZ, fs, 1400.0f);
        double g4600 = gain_db(EQ_MODE_ALTAVOZ, fs, 4600.0f);
        double g8000 = gain_db(EQ_MODE_ALTAVOZ, fs, 8000.0f);
        printf("  %lu Hz: 100=%.1f dB 1400=%+.1f dB 4600=%+.1f dB 8000=%+.1f dB\n",
               (unsigned long)fs, g100, g1400, g4600, g8000);
        check(g100 < -8.0, "paso alto en 100 Hz");
        check(g1400 > 0.0 && g1400 < 3.0, "realce en 1,4 kHz");
        check(g4600 < -1.5 && g4600 > -5.0, "corte suave en 4,6 kHz");
        check(g8000 > -2.0, "8 kHz casi sin tocar");
        double p = gain_db(EQ_MODE_PLANO, fs, 1000.0f);
        check(fabs(p) < 0.05, "Plano = 0 dB");
    }
    /* Estabilidad: impulso y silencio, sin NaN ni salida disparada. */
    eq_state_t s;
    eq_configure(&s, EQ_MODE_ALTAVOZ, 44100);
    float maxout = 0.0f;
    int finite = 1;
    for (int i = 0; i < 44100; i++) {
        float x = (i == 0) ? 30000.0f : 0.0f;
        float y = eq_process(&s, x);
        if (!(y == y) || y > 32767.0f || y < -32768.0f) finite = 0;
        if (fabsf(y) > maxout) maxout = fabsf(y);
    }
    check(finite, "estabilidad/salida finita");
    check(maxout < 32767.0f, "el impulso no recorta");
    eq_reset(&s);
    check(s.hp.z1 == 0.0f && s.p2.z2 == 0.0f, "reset de estados");
    /* Frecuencias por debajo de Nyquist (48 k y 32 k). */
    eq_state_t s32;
    eq_configure(&s32, EQ_MODE_ALTAVOZ, 32000);
    check(s32.enabled, "32 kHz activa");
    for (int i = 0; i < 1000; i++) {
        float y = eq_process(&s32, sinf(2.0f * 3.14159265f * 1000.0f * i / 32000.0f) * 5000.0f);
        check(y == y, "32 kHz finito");
    }
    if (fallos) { printf("test_eq: %d FALLOS\n", fallos); return 1; }
    printf("test_eq: OK\n");
    return 0;
}
