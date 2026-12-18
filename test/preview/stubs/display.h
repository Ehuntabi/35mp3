#pragma once
/* Stub mínimo para el simulador: solo declara el brillo que usa ui.c. */
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t bsp_display_brightness_set(int brightness_percent);

#ifdef __cplusplus
}
#endif
