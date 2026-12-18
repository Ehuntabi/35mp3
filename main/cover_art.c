#include "cover_art.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "jpeg_decoder.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "ui/ui.h"

static const char *TAG = "COVER";

#define COVER_OUT        144
#define COVER_MAX_JPEG   (2 * 1024 * 1024)
#define COVER_MAX_PIXELS 400000
#define COVER_PATH_MAX   256

typedef struct {
    char path[COVER_PATH_MAX];
    uint32_t offset;
    uint32_t size;
    uint32_t gen;
} cover_req_t;

static SemaphoreHandle_t s_mutex;
static TaskHandle_t s_task;
static cover_req_t s_req;
static bool s_pending;

void cover_art_request(const char *path, uint32_t offset, uint32_t size, uint32_t gen)
{
    if (!s_mutex || !path) return;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    memset(&s_req, 0, sizeof(s_req));
    snprintf(s_req.path, sizeof(s_req.path), "%s", path);
    s_req.offset = offset;
    s_req.size = size;
    s_req.gen = gen;
    s_pending = true;
    xSemaphoreGive(s_mutex);
    if (s_task) xTaskNotifyGive(s_task);
}

void cover_art_cancel(void)
{
    if (!s_mutex) return;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_pending = false;
    xSemaphoreGive(s_mutex);
}

static inline uint16_t rgb565_swap(uint16_t v)
{
    return (uint16_t)((v >> 8) | (v << 8));
}

static inline void rgb565_to_rgb8(uint16_t p, int *r, int *g, int *b)
{
    *r = ((p >> 11) & 0x1F) * 255 / 31;
    *g = ((p >> 5) & 0x3F) * 255 / 63;
    *b = (p & 0x1F) * 255 / 31;
}

/* Escala bilineal con recorte cuadrado centrado y salida en formato LVGL
 * (RGB565 con bytes intercambiados, porque LV_COLOR_16_SWAP=y). */
static void cover_scale(const uint16_t *src, int sw, int sh, uint16_t *dst)
{
    int crop = sw < sh ? sw : sh;
    int sx0 = (sw - crop) / 2;
    int sy0 = (sh - crop) / 2;
    const int out = COVER_OUT;

    for (int oy = 0; oy < out; oy++) {
        int64_t py = ((int64_t)(2 * oy + 1) * crop * 32768) / out - 32768;
        if (py < 0) py = 0;
        int64_t maxp = (int64_t)(crop - 1) * 65536;
        if (py > maxp) py = maxp;
        int y0 = (int)(py >> 16);
        int yf = (int)((py >> 8) & 0xFF);
        int y1 = y0 + 1 < crop ? y0 + 1 : y0;
        const uint16_t *row0 = src + (size_t)(sy0 + y0) * sw;
        const uint16_t *row1 = src + (size_t)(sy0 + y1) * sw;

        for (int ox = 0; ox < out; ox++) {
            int64_t px = ((int64_t)(2 * ox + 1) * crop * 32768) / out - 32768;
            if (px < 0) px = 0;
            if (px > maxp) px = maxp;
            int x0 = (int)(px >> 16);
            int xf = (int)((px >> 8) & 0xFF);
            int x1 = x0 + 1 < crop ? x0 + 1 : x0;

            uint16_t p00 = row0[sx0 + x0], p01 = row0[sx0 + x1];
            uint16_t p10 = row1[sx0 + x0], p11 = row1[sx0 + x1];
            int r00, g00, b00, r01, g01, b01, r10, g10, b10, r11, g11, b11;
            rgb565_to_rgb8(p00, &r00, &g00, &b00);
            rgb565_to_rgb8(p01, &r01, &g01, &b01);
            rgb565_to_rgb8(p10, &r10, &g10, &b10);
            rgb565_to_rgb8(p11, &r11, &g11, &b11);

            int r0 = (r00 * (256 - xf) + r01 * xf) >> 8;
            int g0 = (g00 * (256 - xf) + g01 * xf) >> 8;
            int b0 = (b00 * (256 - xf) + b01 * xf) >> 8;
            int r1 = (r10 * (256 - xf) + r11 * xf) >> 8;
            int g1 = (g10 * (256 - xf) + g11 * xf) >> 8;
            int b1 = (b10 * (256 - xf) + b11 * xf) >> 8;

            int r = (r0 * (256 - yf) + r1 * yf) >> 8;
            int g = (g0 * (256 - yf) + g1 * yf) >> 8;
            int b = (b0 * (256 - yf) + b1 * yf) >> 8;

            uint16_t v = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
            dst[oy * out + ox] = rgb565_swap(v);
        }
    }
}

static void cover_process(const cover_req_t *req, uint16_t *outbuf)
{
    if (req->size == 0 || req->size > COVER_MAX_JPEG) return;
    if (!ui_cover_is_current(req->gen)) return;

    uint8_t *jpg = heap_caps_malloc(req->size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!jpg) {
        ESP_LOGW(TAG, "sin PSRAM para JPEG (%lu B)", (unsigned long)req->size);
        return;
    }
    FILE *f = fopen(req->path, "rb");
    if (!f) {
        ESP_LOGW(TAG, "no se pudo abrir %s", req->path);
        free(jpg);
        return;
    }
    bool ok = fseek(f, (long)req->offset, SEEK_SET) == 0 &&
              fread(jpg, 1, req->size, f) == req->size;
    fclose(f);
    if (!ok || req->size < 4 || jpg[0] != 0xFF || jpg[1] != 0xD8) {
        ESP_LOGW(TAG, "portada no JPEG válida (%s)", req->path);
        free(jpg);
        return;
    }
    if (!ui_cover_is_current(req->gen)) {
        free(jpg);
        return;
    }

    /* Dimensiones originales. */
    esp_jpeg_image_cfg_t info = {
        .indata = jpg,
        .indata_size = req->size,
        .out_format = JPEG_IMAGE_FORMAT_RGB565,
        .out_scale = JPEG_IMAGE_SCALE_0,
    };
    esp_jpeg_image_output_t info_out;
    esp_err_t err = esp_jpeg_get_image_info(&info, &info_out);
    if (err != ESP_OK || info_out.width == 0 || info_out.height == 0) {
        ESP_LOGW(TAG, "JPEG no soportado (¿progresivo?) err=%d", (int)err);
        free(jpg);
        return;
    }
    int ow = info_out.width, oh = info_out.height;
    ESP_LOGI(TAG, "portada %dx%d (%lu B)", ow, oh, (unsigned long)req->size);

    /* Escala de decodificación: buscamos la menor salida cuyo lado corto
     * quede >= 160 px, y luego la reducimos si ocuparía demasiado. */
    static const int divs[4] = {8, 4, 2, 1};
    esp_jpeg_image_scale_t scales[4] = {
        JPEG_IMAGE_SCALE_1_8, JPEG_IMAGE_SCALE_1_4,
        JPEG_IMAGE_SCALE_1_2, JPEG_IMAGE_SCALE_0,
    };
    int sel = 3; /* 1/1 */
    int crop = ow < oh ? ow : oh;
    for (int i = 0; i < 4; i++) {
        if (crop / divs[i] >= 160) { sel = i; break; }
    }
    int dw = ow / divs[sel], dh = oh / divs[sel];
    /* Si aun así ocuparía demasiado (fotos muy panorámicas), reducimos más. */
    while (sel > 0 && (int64_t)dw * dh > COVER_MAX_PIXELS) {
        sel--;
        dw = ow / divs[sel];
        dh = oh / divs[sel];
    }
    if (dw < 8 || dh < 8 || (int64_t)dw * dh > 2500000) {
        ESP_LOGW(TAG, "portada descartada: %dx%d demasiado grande", dw, dh);
        free(jpg);
        return;
    }

    size_t dec_size = (size_t)dw * (size_t)dh * 2;
    uint16_t *dec = heap_caps_malloc(dec_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!dec) {
        ESP_LOGW(TAG, "sin PSRAM para decodificar portada (%u B)", (unsigned)dec_size);
        free(jpg);
        return;
    }
    esp_jpeg_image_cfg_t cfg = {
        .indata = jpg,
        .indata_size = req->size,
        .outbuf = (uint8_t *)dec,
        .outbuf_size = dec_size,
        .out_format = JPEG_IMAGE_FORMAT_RGB565,
        .out_scale = scales[sel],
        .flags = { .swap_color_bytes = 0 },
    };
    esp_jpeg_image_output_t out;
    err = esp_jpeg_decode(&cfg, &out);
    if (err == ESP_OK && out.width > 0 && out.height > 0) {
        cover_scale(dec, out.width, out.height, outbuf);
        if (ui_cover_is_current(req->gen)) {
            ui_set_cover(req->gen, outbuf);
        }
    } else {
        ESP_LOGW(TAG, "fallo al decodificar la portada (%d)", (int)err);
    }
    free(dec);
    free(jpg);
}

static void cover_task(void *arg)
{
    (void)arg;
    uint16_t *outbuf = heap_caps_malloc((size_t)COVER_OUT * COVER_OUT * 2,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!outbuf) {
        ESP_LOGE(TAG, "sin PSRAM para el buffer de portada");
        vTaskDelete(NULL);
        return;
    }
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        for (;;) {
            cover_req_t req;
            bool have = false;
            xSemaphoreTake(s_mutex, portMAX_DELAY);
            if (s_pending) {
                req = s_req;
                s_pending = false;
                have = true;
            }
            xSemaphoreGive(s_mutex);
            if (!have) break;
            if (req.size == 0) continue;
            cover_process(&req, outbuf);
        }
    }
}

void cover_art_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
    xTaskCreate(cover_task, "cover", 10240, NULL, 2, &s_task);
}
