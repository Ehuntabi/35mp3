#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
bool lvgl_port_lock(uint32_t timeout_ms);
void lvgl_port_unlock(void);
esp_err_t bsp_display_brightness_set(int brightness_percent);
