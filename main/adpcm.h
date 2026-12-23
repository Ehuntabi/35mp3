/* Decodificador IMA ADPCM (4 bits/muestra) para el audio que llega por BLE.
 *
 * Formato del flujo (lo genera la app del movil):
 *   - 4 bytes de cabecera al principio del flujo:
 *       [0..1] predictor inicial (int16 little-endian)
 *       [2]    indice de paso (0..88; fuera de rango se recorta)
 *       [3]    reservado (0)
 *     El predictor de la cabecera ES la primera muestra de audio.
 *   - Despues, cada byte lleva dos muestras de 4 bits: primero el nibble bajo
 *     y luego el alto. El estado (predictor, indice) es continuo entre
 *     paquetes: los cortes de paquete BLE no reinician el decodificador.
 *
 * `adpcm_dec_feed` produce como maximo 2*n + 1 muestras por llamada, asi que
 * quien llama debe reservar ese tamano en `out` (p. ej. 512 bytes -> 1025
 * muestras). */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ADPCM_HEADER_LEN 4
#define ADPCM_MAX_FRAMES_PER_BYTES(n) (2 * (n) + 1)

typedef struct {
    int32_t pred;
    int32_t step_index;
    uint8_t hdr[ADPCM_HEADER_LEN];
    uint8_t hdr_n;
    bool hdr_ok;
} adpcm_dec_t;

void adpcm_dec_init(adpcm_dec_t *d);

/* Decodifica `in` (n bytes) y escribe muestras mono en `out` (capacidad
 * out_cap). Devuelve el numero de muestras escritas. Consume todos los bytes
 * de `in`; si `out_cap` no llega para 2*n+1 muestras, el resultado es parcial
 * (el llamante debe pasar siempre capacidad suficiente). */
int adpcm_dec_feed(adpcm_dec_t *d, const uint8_t *in, size_t n,
                   int16_t *out, int out_cap);
