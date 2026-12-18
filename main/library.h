/* Índice global de MP3 de toda la microSD (recursivo).
 *
 * Se usa para "aleatorio de toda la SD": no depende de la carpeta que se
 * esté viendo en la biblioteca. Los ficheros se ordenan por ruta para que la
 * cola sea reproducible cuando el aleatorio está desactivado.
 */
#pragma once

#include <stdbool.h>

#define LIBRARY_MAX_TRACKS 8192

/* Reescanea /sdcard completo. Devuelve el número de pistas guardadas. */
int library_scan_all(void);

int library_all_count(void);
bool library_all_truncated(void);
/* Array de punteros (nulo si no hay pistas) para player_play_queue(). */
const char *const *library_all_paths(void);
