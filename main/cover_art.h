/* Portada del MP3: lee el frame APIC (JPEG) del SD, lo decodifica con
 * esp_jpeg a RGB565, lo recorta en cuadrado y lo escala a 144x144.
 * Corre en su propia tarea para no cortar el audio mientras decodifica.
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"

void cover_art_init(void);
void cover_art_request(const char *path, uint32_t offset, uint32_t size, uint32_t gen);
void cover_art_cancel(void);
