/* 35mp3 — reproductor MP3 autónomo para la pantalla de 3,5" (JC3248W535).
 *
 * Solo reproduce MP3 desde la microSD de la propia placa, con portada ID3,
 * carátula, cola, biblioteca por carpetas, búsqueda, volumen, aleatorio y
 * repetición. No usa Wi-Fi, ni la P4, ni telemetría.
 */
#include <stdio.h>
#include <string.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_check.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#include "esp_bsp.h"
#include "display.h"
#include "lv_port.h"
#include "audio.h"
#include "sd_card.h"
#include "prefs.h"
#include "player.h"
#include "cover_art.h"
#include "library.h"
#include "ble_stream.h"
#include "ui/ui.h"

static const char *TAG = "35MP3";

/* La pantalla es nativa 320x480 (vertical); LVGL la rota 90° a 480x320. */

static void heartbeat_task(void *arg)
{
    (void)arg;
    /* Estructura estática: player_status_t ronda 800 B y copiarla en la pila
     * de esta tarea (junto al formateo del log) provocaba stack overflow a los
     * pocos minutos. Además se formatea uptime en 32 bits, sin %llu. */
    static player_status_t st;
    for (;;) {
        player_get_status(&st);
        unsigned long uptime_s = (unsigned long)(esp_timer_get_time() / 1000000ULL);
        ESP_LOGI("HB", "uptime=%lus heap_int=%u psram=%u estado=%d pista=%d/%d pila_min=%u",
                 uptime_s,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                 (int)st.state, st.queue_index, st.queue_count,
                 (unsigned)uxTaskGetStackHighWaterMark(NULL));
        vTaskDelay(pdMS_TO_TICKS(30000));
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    esp_reset_reason_t rr = esp_reset_reason();
    const char *rr_name = "desconocido";
    switch (rr) {
    case ESP_RST_POWERON: rr_name = "poweron"; break;
    case ESP_RST_EXT: rr_name = "externo"; break;
    case ESP_RST_SW: rr_name = "software"; break;
    case ESP_RST_PANIC: rr_name = "panic"; break;
    case ESP_RST_INT_WDT: rr_name = "int_wdt"; break;
    case ESP_RST_TASK_WDT: rr_name = "task_wdt"; break;
    case ESP_RST_WDT: rr_name = "wdt"; break;
    case ESP_RST_DEEPSLEEP: rr_name = "deepsleep"; break;
    case ESP_RST_BROWNOUT: rr_name = "brownout"; break;
    case ESP_RST_SDIO: rr_name = "sdio"; break;
    case ESP_RST_USB: rr_name = "usb"; break;
    case ESP_RST_JTAG: rr_name = "jtag"; break;
    case ESP_RST_EFUSE: rr_name = "efuse"; break;
    case ESP_RST_PWR_GLITCH: rr_name = "pwr_glitch"; break;
    case ESP_RST_CPU_LOCKUP: rr_name = "cpu_lockup"; break;
    default: break;
    }
    ESP_LOGI(TAG, "reset: %s (%d)", rr_name, (int)rr);

    mp3_prefs_t prefs;
    prefs_load(&prefs);
    ESP_LOGI(TAG, "preferencias: volumen=%u aleatorio=%d repeticion=%u fade=%d eq=%u",
             (unsigned)prefs.volume, (int)prefs.shuffle, (unsigned)prefs.repeat,
             (int)prefs.fade, (unsigned)prefs.eq);

    ESP_LOGI(TAG, "iniciando pantalla...");
    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size   = EXAMPLE_LCD_QSPI_H_RES * EXAMPLE_LCD_QSPI_V_RES,
        .rotate        = LV_DISP_ROT_90,
    };
    lv_disp_t *disp = bsp_display_start_with_config(&cfg);
    if (!disp) {
        ESP_LOGE(TAG, "no se pudo iniciar la pantalla");
        return;
    }
    err = audio_init();
    if (err != ESP_OK) ESP_LOGE(TAG, "audio_init: %s", esp_err_to_name(err));
    audio_set_eq_mode(prefs.eq);

    err = player_init(&prefs);
    if (err != ESP_OK) ESP_LOGE(TAG, "player_init: %s", esp_err_to_name(err));

    cover_art_init();
    err = ble_stream_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ble_stream_init: %s", esp_err_to_name(err));
    }
    ui_init(&prefs);

    /* Pantalla de arranque con la furgoneta y ambiente musical. El montaje de
     * la SD y el primer escaneo ocurren detrás, sin que se vea la espera. */
    ui_splash_start(2200);
    ESP_LOGI(TAG, "pantalla encendida");
    bsp_display_brightness_set(UI_BACKLIGHT_NORMAL_PCT);

    err = sd_card_mount();
    if (err == ESP_OK) {
        ui_set_sd_state(true, NULL);
        int n = library_scan_all();
        ESP_LOGI(TAG, "biblioteca global: %d pistas MP3%s", n,
                 library_all_truncated() ? " (lista truncada)" : "");
        if (n > 0) {
            /* Directo al reproductor, con toda la SD en aleatorio y en pausa
             * hasta que alguien pulse play en la pantalla. */
            ui_play_all_random(false, false);
        } else {
            ui_show_tab(0);
        }
    } else {
        char detail[160];
        snprintf(detail, sizeof(detail),
                 "No se pudo montar la tarjeta (%s).\nComprueba que está bien insertada y en FAT32.",
                 esp_err_to_name(err));
        ui_set_sd_state(false, detail);
    }

    xTaskCreate(heartbeat_task, "hb", 5120, NULL, 1, NULL);
}
