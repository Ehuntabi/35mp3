#include "audio.h"
#include "eq.h"

#include <string.h>
#include <stdatomic.h>
#include <math.h>
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "AUDIO";

#define PIN_BCLK   GPIO_NUM_42
#define PIN_WS     GPIO_NUM_2
#define PIN_DOUT   GPIO_NUM_41

#define I2S_FRAMES_PER_DMA 512
#define I2S_DMA_DESC       16
#define I2S_FRAMES         1152   /* máximo de muestras por canal de un frame MP3 */
#define VOL_MAX            100
#define GAIN_ONE           (1 << 10)

static i2s_chan_handle_t s_tx;
static uint32_t s_rate;
static bool s_ready;
static _Atomic uint8_t s_volume = 70;
static _Atomic uint8_t s_eq_mode = EQ_MODE_PLANO;
static eq_state_t s_eq;
static uint8_t s_eq_cfg_mode = 0xFF;
static uint32_t s_eq_cfg_rate;

/* Buffer de salida estéreo (frames * 2 canales * 16 bits). */
static int16_t s_out[I2S_FRAMES * 2];

/* Ganancia actual en escala 1024; se interpola por bloque para evitar clics. */
static int32_t s_gain_cur = (70 * 70 * GAIN_ONE) / (VOL_MAX * VOL_MAX);

static int32_t volume_to_gain(uint8_t v)
{
    if (v > VOL_MAX) v = VOL_MAX;
    return ((int32_t)v * (int32_t)v * GAIN_ONE) / (VOL_MAX * VOL_MAX);
}

esp_err_t audio_init(void)
{
    if (s_ready) return ESP_OK;

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = I2S_DMA_DESC;
    chan_cfg.dma_frame_num = I2S_FRAMES_PER_DMA;
    chan_cfg.auto_clear_after_cb = true;

    esp_err_t err = i2s_new_channel(&chan_cfg, &s_tx, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s_new_channel: %s", esp_err_to_name(err));
        return err;
    }

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(44100),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,
                                                       I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = PIN_BCLK,
            .ws = PIN_WS,
            .dout = PIN_DOUT,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    err = i2s_channel_init_std_mode(s_tx, &std_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_init_std_mode: %s", esp_err_to_name(err));
        i2s_del_channel(s_tx);
        s_tx = NULL;
        return err;
    }
    err = i2s_channel_enable(s_tx);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_enable: %s", esp_err_to_name(err));
        i2s_del_channel(s_tx);
        s_tx = NULL;
        return err;
    }
    s_rate = 44100;
    s_eq_cfg_mode = 0xFF;
    s_ready = true;
    s_gain_cur = volume_to_gain(atomic_load(&s_volume));
    ESP_LOGI(TAG, "I2S listo: BCLK=%d WS=%d DOUT=%d, 44.1 kHz estéreo 16 bit (mono x2)",
             PIN_BCLK, PIN_WS, PIN_DOUT);
    return ESP_OK;
}

esp_err_t audio_prepare(uint32_t sample_rate)
{
    if (!s_ready) return ESP_ERR_INVALID_STATE;
    esp_err_t err = i2s_channel_disable(s_tx);
    if (err != ESP_OK) return err;

    if (sample_rate != s_rate) {
        i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate);
        err = i2s_channel_reconfig_std_clock(s_tx, &clk_cfg);
        if (err == ESP_OK) {
            s_rate = sample_rate;
            eq_reset(&s_eq);
            ESP_LOGI(TAG, "frecuencia I2S: %lu Hz", (unsigned long)sample_rate);
        } else {
            ESP_LOGE(TAG, "reconfig clock %lu: %s", (unsigned long)sample_rate,
                     esp_err_to_name(err));
        }
    }
    esp_err_t en = i2s_channel_enable(s_tx);
    if (en != ESP_OK) return en;
    return err;
}

void audio_flush(void)
{
    if (!s_ready) return;
    eq_reset(&s_eq);
    i2s_channel_disable(s_tx);
    i2s_channel_enable(s_tx);
}

void audio_set_volume(uint8_t volume)
{
    if (volume > VOL_MAX) volume = VOL_MAX;
    atomic_store(&s_volume, volume);
}

void audio_set_eq_mode(uint8_t mode)
{
    atomic_store(&s_eq_mode, mode == EQ_MODE_ALTAVOZ ? EQ_MODE_ALTAVOZ : EQ_MODE_PLANO);
}

uint8_t audio_get_eq_mode(void)
{
    return atomic_load(&s_eq_mode);
}

uint8_t audio_get_volume(void)
{
    return atomic_load(&s_volume);
}

uint32_t audio_get_sample_rate(void)
{
    return s_rate;
}

bool audio_is_ready(void)
{
    return s_ready;
}

esp_err_t audio_output_mono(const int16_t *mono, int frames, uint8_t *level_out)
{
    if (!s_ready || !mono) return ESP_ERR_INVALID_STATE;
    if (frames <= 0) return ESP_OK;
    if (frames > I2S_FRAMES) frames = I2S_FRAMES;

    /* Rampa de volumen DENTRO del bloque, de la ganancia actual a la del
     * usuario. OJO: antes se hacia step = (target - gain) / frames con enteros;
     * como |target - gain| <= 1024 y frames = 1152, la division daba 0 SIEMPRE
     * y el volumen no cambiaba nunca (el deslizador movia el numero y guardaba
     * la preferencia, pero la ganancia se quedaba en la del arranque). Se
     * interpola con i+1 para que la ultima muestra ya llegue al objetivo. */
    int32_t target = volume_to_gain(atomic_load(&s_volume));
    int32_t gain_start = s_gain_cur;
    int32_t gain_diff = target - gain_start;

    uint8_t eq_mode = atomic_load(&s_eq_mode);
    if (eq_mode != s_eq_cfg_mode || s_rate != s_eq_cfg_rate) {
        eq_configure(&s_eq, eq_mode, s_rate);
        s_eq_cfg_mode = eq_mode;
        s_eq_cfg_rate = s_rate;
    }
    bool eq_on = s_eq.enabled;

    uint32_t peak = 0;
    for (int i = 0; i < frames; i++) {
        int32_t g = gain_start + (gain_diff * (i + 1)) / frames;
        if (g < 0) g = 0;
        if (g > GAIN_ONE) g = GAIN_ONE;

        int32_t x = mono[i];
        if (eq_on) {
            float y = eq_process(&s_eq, (float)x);
            x = (int32_t)y;
            if (x > 32767) x = 32767;
            if (x < -32768) x = -32768;
        }
        int32_t o = (x * g) / GAIN_ONE; /* g <= 1024, no desborda */
        if (o > 32767) o = 32767;
        if (o < -32768) o = -32768;
        int16_t s = (int16_t)o;
        s_out[i * 2] = s;
        s_out[i * 2 + 1] = s;
        uint32_t a = (uint32_t)(s < 0 ? -(int32_t)s : s);
        if (a > peak) peak = a;
    }
    s_gain_cur = target;

    if (level_out) {
        uint32_t lvl = (peak * 100U) / 32768U;
        if (lvl > 100U) lvl = 100U;
        *level_out = (uint8_t)lvl;
    }

    size_t total_bytes = (size_t)frames * 2 * sizeof(int16_t);
    size_t written_total = 0;
    const uint8_t *src = (const uint8_t *)s_out;
    int timeouts = 0;
    while (written_total < total_bytes) {
        size_t w = 0;
        esp_err_t err = i2s_channel_write(s_tx, src + written_total,
                                          total_bytes - written_total, &w,
                                          pdMS_TO_TICKS(200));
        written_total += w;
        if (err != ESP_OK && err != ESP_ERR_TIMEOUT) {
            ESP_LOGE(TAG, "i2s write: %s", esp_err_to_name(err));
            return err;
        }
        if (w == 0) {
            if (++timeouts >= 10) {
                ESP_LOGE(TAG, "i2s write: sin progreso");
                return ESP_ERR_TIMEOUT;
            }
            vTaskDelay(pdMS_TO_TICKS(5));
        } else {
            timeouts = 0;
        }
    }
    return ESP_OK;
}
