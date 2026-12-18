#include "loudnorm.h"

#include <math.h>
#include <string.h>

/* Ajustes. El objetivo es -13,4 dBFS RMS (7000/32768) y dejar 0,6 dB de
 * margen para el pico; el volumen de usuario (0..100 %) se aplica después. */
#define LN_TARGET_RMS   7000.0f
#define LN_PEAK_LIMIT   31600.0f
#define LN_MIN_GAIN     0.25f
#define LN_MAX_GAIN     6.0f
#define LN_ATTACK_TAU   0.35f   /* segundos: subir la ganancia (bajar el nivel) */
#define LN_RELEASE_TAU  1.20f   /* segundos: bajar la ganancia (subir el nivel) */

void loudnorm_reset(loudnorm_t *n)
{
    if (!n) return;
    n->target_rms = LN_TARGET_RMS;
    n->peak_limit = LN_PEAK_LIMIT;
    n->min_gain = LN_MIN_GAIN;
    n->max_gain = LN_MAX_GAIN;
    n->env_power = LN_TARGET_RMS * LN_TARGET_RMS;
    n->gain = 1.0f;
    n->primed = false;
}

void loudnorm_init(loudnorm_t *n)
{
    loudnorm_reset(n);
}

void loudnorm_apply(loudnorm_t *n, int16_t *mono, int frames, uint32_t sample_rate)
{
    if (!n || !mono || frames <= 0 || sample_rate == 0) return;

    int64_t sum_sq = 0;
    int peak = 0;
    for (int i = 0; i < frames; i++) {
        int32_t v = mono[i];
        sum_sq += (int64_t)v * v;
        int32_t a = v < 0 ? -v : v;
        if (a > peak) peak = a;
    }
    float ms = (float)((double)sum_sq / (double)frames);

    float target_pow = n->target_rms * n->target_rms;
    float dt = (float)frames / (float)sample_rate;
    bool first = !n->primed;

    if (first) {
        /* Primera medida: no arrancar con ganancia absurda si el primer frame
         * es silencio; se parte al menos del objetivo. */
        n->env_power = ms > target_pow ? ms : target_pow;
        n->primed = true;
    } else {
        float tau = (ms > n->env_power) ? LN_ATTACK_TAU : LN_RELEASE_TAU;
        float alpha = 1.0f - expf(-dt / tau);
        n->env_power += (ms - n->env_power) * alpha;
        if (n->env_power < 1.0f) n->env_power = 1.0f;
    }

    float desired = n->target_rms / sqrtf(n->env_power);
    if (desired < n->min_gain) desired = n->min_gain;
    if (desired > n->max_gain) desired = n->max_gain;

    float headroom = (peak > 0) ? (n->peak_limit / (float)peak) : n->max_gain;
    if (headroom > n->max_gain) headroom = n->max_gain;
    float g_end = desired < headroom ? desired : headroom;
    if (g_end < 0.01f) g_end = 0.01f;

    float g_start = first ? g_end : n->gain;
    if (g_start < 0.01f) g_start = g_end;

    float step = (g_end - g_start) / (float)frames;
    float g = g_start;
    for (int i = 0; i < frames; i++) {
        g += step;
        float gi = g;
        /* Nunca por encima del margen de pico de ESTE bloque: así un ataque
         * fuerte no recorta aunque la ganancia anterior fuera más alta. */
        if (gi > headroom) gi = headroom;
        float y = (float)mono[i] * gi;
        int32_t o = (int32_t)(y >= 0.0f ? y + 0.5f : y - 0.5f);
        if (o > 32767) o = 32767;
        if (o < -32768) o = -32768;
        mono[i] = (int16_t)o;
    }
    n->gain = g_end;
}
