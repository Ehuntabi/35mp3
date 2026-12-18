#include "sd_card.h"

#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

static const char *TAG = "SD";

/* microSD de la JC3248W535 en modo SPI (esquema V1.0 p1, TF1):
 *   CS=IO10  MOSI/CMD=IO11  CLK=IO12  MISO/DAT0=IO13
 * El display QSPI usa SPI2_HOST; la tarjeta va en SPI3_HOST. */
#define SD_PIN_CS    GPIO_NUM_10
#define SD_PIN_MOSI  GPIO_NUM_11
#define SD_PIN_CLK   GPIO_NUM_12
#define SD_PIN_MISO  GPIO_NUM_13

static sdmmc_card_t *s_card;
static bool s_bus_ready;
static bool s_mounted;
static esp_err_t s_last_err = ESP_ERR_INVALID_STATE;

esp_err_t sd_card_mount(void)
{
    if (s_mounted) return ESP_OK;

    if (!s_bus_ready) {
        spi_bus_config_t bus = {
            .mosi_io_num = SD_PIN_MOSI,
            .miso_io_num = SD_PIN_MISO,
            .sclk_io_num = SD_PIN_CLK,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .max_transfer_sz = 4096,
        };
        esp_err_t err = spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "spi_bus_initialize(SPI3): %s", esp_err_to_name(err));
            s_last_err = err;
            return err;
        }
        s_bus_ready = true;
    }

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI3_HOST;
    host.max_freq_khz = 20000; /* 20 MHz; baja a 10 MHz si el cableado da problemas */

    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = SPI3_HOST;
    slot.gpio_cs = SD_PIN_CS;

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 8,
        .allocation_unit_size = 16 * 1024,
    };

    esp_err_t err = esp_vfs_fat_sdspi_mount(SD_MOUNT_POINT, &host, &slot, &mount_cfg, &s_card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "no se pudo montar la tarjeta: %s", esp_err_to_name(err));
        s_card = NULL;
        s_last_err = err;
        return err;
    }

    s_mounted = true;
    s_last_err = ESP_OK;
    ESP_LOGI(TAG, "tarjeta montada en %s: %s, %llu MB",
             SD_MOUNT_POINT, s_card->cid.name,
             (unsigned long long)s_card->csd.capacity * 512ULL / (1024ULL * 1024ULL));
    uint64_t total = 0, freeb = 0;
    if (esp_vfs_fat_info(SD_MOUNT_POINT, &total, &freeb) == ESP_OK) {
        ESP_LOGI(TAG, "FAT: %llu MB libres de %llu MB",
                 (unsigned long long)(freeb / (1024ULL * 1024ULL)),
                 (unsigned long long)(total / (1024ULL * 1024ULL)));
    }
    return ESP_OK;
}

esp_err_t sd_card_unmount(void)
{
    if (!s_mounted || !s_card) {
        s_mounted = false;
        return ESP_OK;
    }
    esp_err_t err = esp_vfs_fat_sdcard_unmount(SD_MOUNT_POINT, s_card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "unmount: %s", esp_err_to_name(err));
    }
    s_card = NULL;
    s_mounted = false;
    return err;
}

bool sd_card_is_mounted(void)
{
    return s_mounted;
}

esp_err_t sd_card_last_error(void)
{
    return s_last_err;
}

bool sd_card_free_bytes(uint64_t *total_bytes, uint64_t *free_bytes)
{
    if (!s_mounted) return false;
    uint64_t total = 0, freeb = 0;
    if (esp_vfs_fat_info(SD_MOUNT_POINT, &total, &freeb) != ESP_OK) return false;
    if (total_bytes) *total_bytes = total;
    if (free_bytes) *free_bytes = freeb;
    return true;
}
