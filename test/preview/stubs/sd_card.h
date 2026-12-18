#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#ifndef SD_MOUNT_POINT
#define SD_MOUNT_POINT "/tmp/35mp3_mock_sd"
#endif
esp_err_t sd_card_mount(void);
esp_err_t sd_card_unmount(void);
bool sd_card_is_mounted(void);
esp_err_t sd_card_last_error(void);
bool sd_card_free_bytes(uint64_t *total_bytes, uint64_t *free_bytes);
