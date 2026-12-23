/* Salida I2S del reproductor (MAX98357A de la placa JC3248W535).
 *
 * Pines según esquema JC3248W535 V1.0 p2:
 *   DIN  = IO41
 *   LRCLK= IO2
 *   BCLK = IO42
 *
 * El amplificador es mono y el altavoz va en el conector P6 (JST 1.25 2P).
 * Por eso la salida se mezcla a mono y se MANDAN LAS DOS RANURAS IGUALES:
 * así suena con cualquiera de los modos L / R / (L+R)/2 del amplificador.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

esp_err_t audio_init(void);

/* Flujo PCM mono ya normalizado (un frame o un bloque de mezcla). Aplica el
 * volumen de usuario con rampa y lo manda duplicado a las dos ranuras I2S. */
esp_err_t audio_output_mono(const int16_t *mono, int frames, uint8_t *level_out);

/* Vacía la cola DMA (cambio de pista / seek). El siguiente dato empieza de cero. */
void audio_flush(void);

/* Ajusta la frecuencia de muestreo y vacía la cola DMA si cambia. */
esp_err_t audio_prepare(uint32_t sample_rate);

void audio_set_volume(uint8_t volume); /* 0..100, seguro desde otra tarea */
uint8_t audio_get_volume(void);

/* Ecualizador del altavoz: 0 = Plano, 1 = Altavoz (ver eq.h). */
void audio_set_eq_mode(uint8_t mode); /* seguro desde otra tarea */
uint8_t audio_get_eq_mode(void);

uint32_t audio_get_sample_rate(void);
bool audio_is_ready(void);
