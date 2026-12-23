/* Receptor BLE del audio que manda el movil (ver ble_proto.h).
 *
 * Esta capa solo se encarga del GATT y del anillo de bytes ADPCM. La tarea
 * del reproductor (player.c) es la unica que decodifica y escribe en I2S:
 * llama a ble_stream_read() mientras su estado es PLAYER_STREAMING.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t ble_stream_init(void);

/* Copia hasta `max` bytes del anillo. Devuelve los bytes copiados. */
size_t ble_stream_read(uint8_t *out, size_t max);

/* Bytes pendientes en el anillo. */
size_t ble_stream_available(void);

/* Vacia el anillo (se llama desde la tarea del reproductor al entrar/salir). */
void ble_stream_reset(void);

/* Marca si se aceptan escrituras de audio (puesto por player.c). */
void ble_stream_set_streaming(bool active);
bool ble_stream_is_streaming(void);

/* Instante (esp_timer) de la ultima escritura de audio aceptada, en us. */
int64_t ble_stream_last_write_us(void);

/* Notificaciones hacia el movil. No hacen nada si no hay conexion. */
void ble_stream_notify_started(uint32_t rate);
void ble_stream_notify_stopped(void);
void ble_stream_send_key(uint8_t key);

/* Bytes descartados por anillo lleno (diagnostico). */
uint32_t ble_stream_dropped(void);

/* Bytes aceptados en el anillo desde el ultimo reset (diagnostico). */
uint32_t ble_stream_rx_bytes(void);
