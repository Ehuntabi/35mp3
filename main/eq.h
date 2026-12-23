/* Ecualizador del altavoz del 35mp3 (mono, antes del volumen de usuario).
 *
 * Perfil medido con el movil (ver test/medicion/RESULTADO.md):
 *   - paso alto 170 Hz (Q 0.707): protege el cono de la caja sellada
 *   - +3 dB en 1,4 kHz (Q 1.0): compensa el valle medido en 1,25-1,6 kHz
 *   - -8 dB en 4,6 kHz (Q 1.2): corta el pico de presencia de 4-5 kHz
 *   - atenuacion global -1,5 dB para no recortar al subir el volumen
 * Todo se calcula para la frecuencia de muestreo actual (biquads RBJ). */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define EQ_MODE_PLANO    0
#define EQ_MODE_ALTAVOZ  1

typedef struct {
    float b0, b1, b2, a1, a2;
    float z1, z2;
} eq_biquad_t;

typedef struct {
    bool enabled;
    eq_biquad_t hp;
    eq_biquad_t p1;
    eq_biquad_t p2;
    float trim;
} eq_state_t;

void eq_configure(eq_state_t *s, int mode, uint32_t sample_rate);
void eq_reset(eq_state_t *s);
/* Procesa una muestra (float, aprox -32768..32767). */
float eq_process(eq_state_t *s, float x);
