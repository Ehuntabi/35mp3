#include "esp_bsp.h"
#include "prefs.h"
bool lvgl_port_lock(uint32_t timeout_ms) { (void)timeout_ms; return true; }
void lvgl_port_unlock(void) {}
void prefs_save(const mp3_prefs_t *p) { (void)p; }

#include "esp_random.h"
uint32_t esp_random(void) { return 123456789u; }

esp_err_t bsp_display_brightness_set(int brightness_percent) { (void)brightness_percent; return ESP_OK; }

#include "ble_stream.h"
void ble_stream_send_key(uint8_t key) { (void)key; }

#include "audio.h"
void audio_set_eq_mode(uint8_t mode) { (void)mode; }
