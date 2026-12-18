#include "sd_card.h"
#include <string.h>
esp_err_t sd_card_mount(void) { return ESP_OK; }
esp_err_t sd_card_unmount(void) { return ESP_OK; }
bool sd_card_is_mounted(void) { return true; }
esp_err_t sd_card_last_error(void) { return ESP_OK; }
bool sd_card_free_bytes(uint64_t *total, uint64_t *freeb) {
    if (total) *total = 16ULL * 1024 * 1024 * 1024;
    if (freeb) *freeb = 7ULL * 1024 * 1024 * 1024 + 300ULL * 1024 * 1024;
    return true;
}
const char *esp_err_to_name(esp_err_t e) { return e == 0 ? "ESP_OK" : "ESP_ERR_TIMEOUT"; }
