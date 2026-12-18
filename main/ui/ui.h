#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "prefs.h"

/* Brillo de la retroiluminación: normal y atenuado por reposo. */
#define UI_BACKLIGHT_NORMAL_PCT 90
#define UI_BACKLIGHT_DIM_PCT    15
#define UI_DIM_AFTER_MS         60000

/* Interfaz LVGL del reproductor (480x320). Todas las funciones que tocan
 * LVGL deben llamarse con el lock de LVGL tomado, salvo ui_set_cover /
 * ui_cover_* que toman el lock ellas mismas. */
void ui_init(const mp3_prefs_t *prefs);
/* Pone aleatorio + repetir todo y carga TODA la SD desde una pista al azar
 * (usa library_scan_all()). Con autoplay=false queda en PAUSA esperando al
 * botón play; con true empieza a sonar. */
void ui_play_all_random(bool save_prefs, bool autoplay);
/* Muestra durante duration_ms la pantalla de arranque (furgoneta + música).
 * Se puede llamar antes de montar la SD para que el montaje ocurra detrás. */
void ui_splash_start(uint32_t duration_ms);
void ui_set_sd_state(bool mounted, const char *detail);
bool ui_sd_is_mounted(void);
void ui_show_tab(int tab);

/* Portada: el reproductor avisa del cambio de pista (generación) y la tarea
 * de portadas entrega el RGB565 ya escalado a 144x144. */
void ui_cover_begin(uint32_t gen);
bool ui_cover_is_current(uint32_t gen);
void ui_set_cover(uint32_t gen, const uint16_t *pixels);
