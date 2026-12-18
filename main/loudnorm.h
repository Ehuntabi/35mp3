/* Normalización de volumen entre canciones (AGC lento con limitador de pico).
 *
 * Objetivo: que todas las pistas tiendan a la misma sonoridad percibida sin
 * pumping audible. Se mide la potencia RMS por bloques (un frame MP3) con una
 * envolvente lenta (ataque rápido, caída lenta), se calcula una ganancia hacia
 * un RMS objetivo y se limita el pico para no recortar. La ganancia se rampa
 * dentro de cada bloque para evitar clics.
 *
 * C puro para poder probarlo en el PC (test/test_loudnorm.c).
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    float target_rms;   /* RMS objetivo en escala int16 (0..32767) */
    float peak_limit;   /* pico máximo que se deja pasar, en escala int16 */
    float min_gain;
    float max_gain;
    float env_power;    /* potencia RMS suavizada (media de x^2) */
    float gain;         /* ganancia de normalización aplicada al final del bloque */
    bool primed;
} loudnorm_t;

void loudnorm_init(loudnorm_t *n);
void loudnorm_reset(loudnorm_t *n);
/* Aplica la normalización EN SITIO a un bloque mono. */
void loudnorm_apply(loudnorm_t *n, int16_t *mono, int frames, uint32_t sample_rate);
