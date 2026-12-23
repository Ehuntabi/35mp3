#include "prefs.h"

#include "nvs.h"
#include "nvs_flash.h"
#include "esp_log.h"

static const char *TAG = "PREFS";
#define NS "mp3"

void prefs_load(mp3_prefs_t *p)
{
    if (!p) return;
    p->volume = 70;
    p->shuffle = false;
    p->repeat = 0;
    p->fade = false;
    p->eq = 1; /* por defecto, perfil Altavoz */

    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return;
    uint8_t v = 0;
    if (nvs_get_u8(h, "volume", &v) == ESP_OK && v <= 100) p->volume = v;
    if (nvs_get_u8(h, "shuffle", &v) == ESP_OK) p->shuffle = v != 0;
    if (nvs_get_u8(h, "repeat", &v) == ESP_OK && v <= 2) p->repeat = v;
    if (nvs_get_u8(h, "fade", &v) == ESP_OK) p->fade = v != 0;
    if (nvs_get_u8(h, "eq", &v) == ESP_OK && v <= 1) p->eq = v;
    nvs_close(h);
}

void prefs_save(const mp3_prefs_t *p)
{
    if (!p) return;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "nvs_open: %s", esp_err_to_name(err));
        return;
    }
    nvs_set_u8(h, "volume", p->volume);
    nvs_set_u8(h, "shuffle", p->shuffle ? 1 : 0);
    nvs_set_u8(h, "repeat", p->repeat);
    nvs_set_u8(h, "fade", p->fade ? 1 : 0);
    nvs_set_u8(h, "eq", p->eq ? 1 : 0);
    err = nvs_commit(h);
    if (err != ESP_OK) ESP_LOGW(TAG, "nvs_commit: %s", esp_err_to_name(err));
    nvs_close(h);
}
