#include "player.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdatomic.h>
#include <ctype.h>
#include <math.h>

#include "mp3dec.h"
#include "shuffle_bag.h"
#include "audio.h"
#include "loudnorm.h"
#include "cover_art.h"
#include "ui/ui.h"
#include "ble_stream.h"
#include "ble_proto.h"
#include "adpcm.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

static const char *TAG = "PLAYER";

#define READ_BUF_SIZE 32768
#define PLAYER_HISTORY 32
#define PLAYER_CMD_QUEUE_LEN 12

/* Cada lector de SD tiene su propio anillo. Durante el crossfade conviven dos
 * pistas: la que sale y la que entra. */
#define STREAM_RING_SIZE   32768U   /* potencia de 2; en PSRAM (v1.1) */
#define STREAM_RING_MASK   (STREAM_RING_SIZE - 1U)
#define STREAM_CMD_QUEUE_LEN 4
#define STREAM_IO_CHUNK    16384U
#define VOICE_COUNT        2

/* Crossfade: 2 s de mezcla. La pista siguiente se prepara con 5 s de margen y
 * se predecodifica en su FIFO para que, al llegar a los 2 s finales, no haya
 * que decodificar dos pistas a la vez en tiempo real. */
#define CROSSFADE_MS       2000U
#define CROSSFADE_PREP_MS  5000U
#define CROSSFADE_MARGIN_MS 350U
#define AUDIO_FIFO_SAMPLES 150000U  /* ~3,1 s a 48 kHz; en PSRAM */
#define OUT_FRAMES         1152     /* bloque de salida (muestras por canal) */

typedef enum {
    STREAM_CMD_OPEN = 0,
    STREAM_CMD_SEEK,
    STREAM_CMD_CLOSE,
} stream_cmd_type_t;

typedef struct {
    uint8_t type;
    uint32_t seq;
    uint32_t start;
    uint32_t end;
    char path[PLAYER_PATH_MAX];
} stream_cmd_t;

typedef struct {
    uint8_t *ring;
    QueueHandle_t q;
    SemaphoreHandle_t ack;
    TaskHandle_t task;
    _Atomic uint32_t head;
    _Atomic uint32_t tail;
    _Atomic uint32_t eof;
    _Atomic uint32_t error;
    _Atomic uint32_t ack_seq;
    _Atomic uint32_t ack_ok;
    uint32_t seq;
} stream_t;

typedef struct {
    int stream_id;
    HMP3Decoder dec;
    mp3_meta_t meta;
    loudnorm_t norm;
    bool norm_valid;

    uint8_t *read_buf;
    uint8_t *read_ptr;
    int bytes_left;
    uint32_t file_read_pos;
    bool eof;
    int decode_errors;

    int16_t *fifo;
    uint32_t fifo_cap;
    uint32_t fifo_head;
    uint32_t fifo_count;
    double phase;

    uint32_t rate;
    uint32_t played_ms;
    bool open;
    bool failed;
    char fail_msg[96];
    int index;
} voice_t;

static stream_t s_stream[VOICE_COUNT];
static voice_t s_voice[VOICE_COUNT];
static int s_primary;
static int s_secondary = -1;
static int s_status_voice;
static int16_t *s_pcm;
static int16_t *s_mono_tmp;
static int16_t *s_mixbuf;
static int16_t *s_secbuf;

typedef enum {
    CMD_TOGGLE = 0,
    CMD_PLAY_INDEX,
    CMD_PLAY_INDEX_PAUSED,
    CMD_NEXT,
    CMD_PREV,
    CMD_SEEK,
    CMD_STOP,
    CMD_STREAM_START,
    CMD_STREAM_STOP,
} player_cmd_type_t;

typedef struct {
    uint8_t type;
    uint32_t arg;
} player_cmd_t;

/* Estado compartido con la UI. */
static player_status_t s_status;
static SemaphoreHandle_t s_status_mutex;
static _Atomic bool s_shuffle;
static _Atomic uint8_t s_repeat;
static _Atomic bool s_fade;
static _Atomic bool s_bag_reset_req;
static shuffle_bag_t s_bag;

/* Cola. */
static char (*s_queue)[PLAYER_PATH_MAX];
static int s_queue_count;
static uint32_t s_queue_gen;
static SemaphoreHandle_t s_queue_mutex;

/* Tarea del reproductor. */
static QueueHandle_t s_cmd_q;
static TaskHandle_t s_task;
static player_state_t s_state;
static uint32_t s_out_rate;
static uint32_t s_cover_gen;

/* Preparación del siguiente tema y crossfade. */
static bool s_prep_active;
static bool s_prep_committed;
static bool s_prep_no_next;
static int s_prep_next = -1;
static uint32_t s_prep_target_ms;
static shuffle_bag_t s_prep_bag;
static bool s_prep_bag_reset_req;
static bool s_xfade_active;
static bool s_xfade_fade_only;
static uint32_t s_xfade_ms;
static uint32_t s_xfade_duration_ms;

static int s_history[PLAYER_HISTORY];
static int s_history_len;
static int s_history_pos;

/* Métricas de rendimiento (se registran cada ~6,7 s de audio a 44,1 kHz). */
static uint32_t s_perf_frames;
static uint64_t s_perf_decode_us;
static uint64_t s_perf_audio_us;
static uint64_t s_perf_refill_us;
static uint32_t s_perf_ring_waits;

static void set_status_error(const char *msg);
static void stop_internal(bool keep_track_info);
static void open_track(int index, bool autoplay);
static void do_seek(uint32_t target_ms);
static bool voice_at_end(const voice_t *v);
static bool stream_ctl(int id, uint8_t type, const char *path, uint32_t start, uint32_t end);
static void handle_track_end(void);
static void stream_enter(uint32_t rate);
static void stream_exit(bool notify);
static void stream_step(void);

/* Streaming BLE: estado del decodificador y buffer PCM (solo tarea player). */
static adpcm_dec_t s_adpcm;
static int16_t s_stream_pcm[ADPCM_MAX_FRAMES_PER_BYTES(BLE_AUDIO_CHUNK)];
static int64_t s_stream_enter_us;
static _Atomic bool s_stream_stop_req;
#define STREAM_PREBUFFER_BYTES (24u * 1024u) /* ~1,1 s a 44,1 kHz/4 bits */
static bool s_stream_playing;
static uint32_t s_stream_underruns;
static uint32_t s_stream_frames_out;
static int64_t s_stream_stats_us;
static uint32_t s_stream_stats_frames;
static uint32_t s_stream_stats_rx;

/* ───────────────────────── utilidades ───────────────────────── */

static void status_lock(void) { xSemaphoreTake(s_status_mutex, portMAX_DELAY); }
static void status_unlock(void) { xSemaphoreGive(s_status_mutex); }

static void copy_field(char *dst, size_t dstsz, const char *src)
{
    if (!dst || dstsz == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t len = strlen(src);
    if (len >= dstsz) len = dstsz - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static void title_from_filename(const char *path, char *out, size_t outsz)
{
    if (!out || outsz == 0) return;
    out[0] = '\0';
    if (!path) return;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    size_t len = strlen(base);
    const char *dot = strrchr(base, '.');
    if (dot && dot > base) len = (size_t)(dot - base);
    if (len >= outsz) len = outsz - 1;
    memcpy(out, base, len);
    out[len] = '\0';
}

static void set_state(player_state_t st)
{
    s_state = st;
    status_lock();
    s_status.state = st;
    status_unlock();
}

static void status_set_track(const mp3_meta_t *m, const char *path, int index)
{
    uint32_t gen = ++s_cover_gen;
    char title[MP3_TITLE_MAX];

    if (m->title[0]) snprintf(title, sizeof(title), "%s", m->title);
    else title_from_filename(path, title, sizeof(title));

    status_lock();
    s_status.has_track = true;
    s_status.queue_index = index;
    s_status.duration_ms = m->duration_ms;
    s_status.elapsed_ms = 0;
    s_status.bitrate_kbps = m->bitrate_kbps;
    s_status.sample_rate = m->sample_rate;
    s_status.channels = m->channels;
    s_status.track_num = m->track_num;
    s_status.track_total = m->track_total;
    s_status.level = 0;
    s_status.stream_rate = 0;
    s_status.cover_gen = gen;
    copy_field(s_status.path, sizeof(s_status.path), path);
    copy_field(s_status.title, sizeof(s_status.title), title);
    copy_field(s_status.artist, sizeof(s_status.artist), m->artist);
    copy_field(s_status.album, sizeof(s_status.album), m->album);
    copy_field(s_status.year, sizeof(s_status.year), m->year);
    copy_field(s_status.genre, sizeof(s_status.genre), m->genre);
    s_status.error[0] = '\0';
    status_unlock();

    ui_cover_begin(gen);
    if (m->has_cover) {
        cover_art_request(path, m->cover_offset, m->cover_size, gen);
    }
}

/* ───────────────────────── cola ───────────────────────── */

static bool queue_get(int index, char *out, size_t outsz)
{
    bool ok = false;
    xSemaphoreTake(s_queue_mutex, portMAX_DELAY);
    if (s_queue && index >= 0 && index < s_queue_count) {
        copy_field(out, outsz, s_queue[index]);
        ok = true;
    }
    xSemaphoreGive(s_queue_mutex);
    return ok;
}

static int queue_count_internal(void)
{
    xSemaphoreTake(s_queue_mutex, portMAX_DELAY);
    int n = s_queue_count;
    xSemaphoreGive(s_queue_mutex);
    return n;
}

void player_queue_start(const char *const *paths, int count, int start_index,
                        bool autoplay)
{
    if (!paths || count <= 0) return;
    if (count > PLAYER_QUEUE_MAX) count = PLAYER_QUEUE_MAX;
    if (start_index < 0) start_index = 0;
    if (start_index >= count) start_index = count - 1;

    char (*newq)[PLAYER_PATH_MAX] = heap_caps_malloc((size_t)count * PLAYER_PATH_MAX,
                                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!newq) {
        ESP_LOGE(TAG, "sin memoria para la cola (%d pistas)", count);
        return;
    }
    for (int i = 0; i < count; i++) {
        copy_field(newq[i], PLAYER_PATH_MAX, paths[i]);
    }

    xSemaphoreTake(s_queue_mutex, portMAX_DELAY);
    char (*old)[PLAYER_PATH_MAX] = s_queue;
    s_queue = newq;
    s_queue_count = count;
    s_queue_gen++;
    uint32_t qgen = s_queue_gen;
    xSemaphoreGive(s_queue_mutex);
    if (old) heap_caps_free(old);

    status_lock();
    s_status.queue_count = count;
    s_status.queue_gen = qgen;
    status_unlock();

    s_history_len = 0;
    s_history_pos = 0;

    player_cmd_t cmd = {
        .type = autoplay ? CMD_PLAY_INDEX : CMD_PLAY_INDEX_PAUSED,
        .arg = (uint32_t)start_index,
    };
    xQueueSend(s_cmd_q, &cmd, pdMS_TO_TICKS(50));
}

void player_play_queue(const char *const *paths, int count, int start_index)
{
    player_queue_start(paths, count, start_index, true);
}

int player_queue_count(void)
{
    return queue_count_internal();
}

uint32_t player_queue_generation(void)
{
    status_lock();
    uint32_t g = s_status.queue_gen;
    status_unlock();
    return g;
}

bool player_queue_item(int index, char *out, size_t outsz)
{
    return queue_get(index, out, outsz);
}

/* ───────────────────────── histórico ───────────────────────── */

static void history_push(int idx)
{
    if (idx < 0) return;
    if (s_history_len > 0 && s_history_pos > 0 &&
        s_history[s_history_pos - 1] == idx) {
        return;
    }
    if (s_history_pos < PLAYER_HISTORY) {
        s_history[s_history_pos++] = idx;
    } else {
        memmove(s_history, s_history + 1, (PLAYER_HISTORY - 1) * sizeof(int));
        s_history[PLAYER_HISTORY - 1] = idx;
        s_history_pos = PLAYER_HISTORY;
    }
    s_history_len = s_history_pos;
}

static int history_pop(void)
{
    if (s_history_pos <= 0) return -1;
    return s_history[--s_history_pos];
}

/* ───────────────────────── audio interno ───────────────────────── */

static void voice_fifo_reset(voice_t *v)
{
    if (!v) return;
    v->fifo_head = 0;
    v->fifo_count = 0;
    v->phase = 0.0;
}

static bool voice_fifo_append(voice_t *v, const int16_t *samples, int n)
{
    if (!v || !samples || n <= 0) return true;
    if (v->fifo_count + (uint32_t)n > v->fifo_cap) return false;
    for (int i = 0; i < n; i++) {
        uint32_t idx = (v->fifo_head + v->fifo_count + (uint32_t)i) % v->fifo_cap;
        v->fifo[idx] = samples[i];
    }
    v->fifo_count += (uint32_t)n;
    return true;
}

static int16_t voice_fifo_peek(const voice_t *v, uint32_t i)
{
    return v->fifo[(v->fifo_head + i) % v->fifo_cap];
}

static void voice_fifo_consume(voice_t *v, uint32_t n)
{
    if (!v) return;
    if (n > v->fifo_count) n = v->fifo_count;
    v->fifo_head = (v->fifo_head + n) % v->fifo_cap;
    v->fifo_count -= n;
}

static uint32_t voice_fifo_ms(const voice_t *v)
{
    if (!v || v->rate == 0) return 0;
    return (uint32_t)((uint64_t)v->fifo_count * 1000ULL / v->rate);
}

static void voice_close(voice_t *v)
{
    if (!v) return;
    if (v->open) {
        stream_ctl(v->stream_id, STREAM_CMD_CLOSE, NULL, 0, 0);
    }
    if (v->dec) {
        MP3FreeDecoder(v->dec);
        v->dec = NULL;
    }
    v->open = false;
    v->bytes_left = 0;
    v->eof = true;
    v->read_ptr = v->read_buf;
    v->failed = false;
    v->fail_msg[0] = '\0';
    voice_fifo_reset(v);
}

static void close_all_audio(void)
{
    if (audio_is_ready()) audio_flush();
    for (int i = 0; i < VOICE_COUNT; i++) {
        voice_close(&s_voice[i]);
        if (s_voice[i].dec) {
            MP3FreeDecoder(s_voice[i].dec);
            s_voice[i].dec = NULL;
        }
    }
    s_secondary = -1;
    s_prep_active = false;
    s_prep_committed = false;
    s_prep_no_next = false;
    s_xfade_active = false;
    s_xfade_fade_only = false;
    s_xfade_ms = 0;
    s_status_voice = s_primary;
}

/* Un lector por voz. Cada tarea es dueña de su FILE y de su anillo. */
static void reader_task(void *arg)
{
    stream_t *st = (stream_t *)arg;
    FILE *f = NULL;
    uint32_t pos = 0;
    uint32_t end = 0;
    bool eof = true;
    uint32_t slow_last_ms = 0;

    for (;;) {
        stream_cmd_t cmd;
        if (xQueueReceive(st->q, &cmd, 0) == pdTRUE) {
            bool ok = false;
            switch (cmd.type) {
            case STREAM_CMD_OPEN:
                if (f) {
                    fclose(f);
                    f = NULL;
                }
                eof = true;
                atomic_store(&st->eof, 1);
                atomic_store(&st->error, 0);
                f = fopen(cmd.path, "rb");
                if (f && fseek(f, (long)cmd.start, SEEK_SET) == 0) {
                    pos = cmd.start;
                    end = cmd.end;
                    atomic_store(&st->head, 0);
                    atomic_store(&st->tail, 0);
                    atomic_store(&st->eof, 0);
                    eof = (pos >= end);
                    if (eof) atomic_store(&st->eof, 1);
                    ok = true;
                } else {
                    if (f) {
                        fclose(f);
                        f = NULL;
                    }
                    atomic_store(&st->eof, 1);
                    atomic_store(&st->error, 1);
                    ESP_LOGW(TAG, "lector: no se pudo abrir %s", cmd.path);
                }
                break;
            case STREAM_CMD_SEEK:
                if (f && fseek(f, (long)cmd.start, SEEK_SET) == 0) {
                    pos = cmd.start;
                    atomic_store(&st->head, 0);
                    atomic_store(&st->tail, 0);
                    atomic_store(&st->eof, 0);
                    atomic_store(&st->error, 0);
                    eof = (pos >= end);
                    if (eof) atomic_store(&st->eof, 1);
                    ok = true;
                } else {
                    atomic_store(&st->error, 1);
                    atomic_store(&st->eof, 1);
                }
                break;
            case STREAM_CMD_CLOSE:
                if (f) {
                    fclose(f);
                    f = NULL;
                }
                eof = true;
                atomic_store(&st->eof, 1);
                atomic_store(&st->head, 0);
                atomic_store(&st->tail, 0);
                ok = true;
                break;
            }
            atomic_store(&st->ack_ok, ok ? 1U : 0U);
            atomic_store(&st->ack_seq, cmd.seq);
            xSemaphoreGive(st->ack);
            continue;
        }

        if (!f || eof) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }

        uint32_t head = atomic_load(&st->head);
        uint32_t tail = atomic_load(&st->tail);
        uint32_t used = head - tail;
        if (used >= STREAM_RING_SIZE) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));
            continue;
        }
        if (pos >= end) {
            eof = true;
            atomic_store(&st->eof, 1);
            continue;
        }
        uint32_t free_space = STREAM_RING_SIZE - used;
        uint32_t idx = head & STREAM_RING_MASK;
        uint32_t contig = STREAM_RING_SIZE - idx;
        uint32_t want = free_space;
        if (want > contig) want = contig;
        if (want > end - pos) want = end - pos;
        if (want > STREAM_IO_CHUNK) want = STREAM_IO_CHUNK;

        int64_t t0 = esp_timer_get_time();
        size_t n = fread(st->ring + idx, 1, want, f);
        uint32_t dt_ms = (uint32_t)((esp_timer_get_time() - t0) / 1000);
        if (dt_ms >= 120 && (dt_ms > slow_last_ms * 2 || dt_ms >= 250)) {
            ESP_LOGW(TAG, "lector SD lento: %lu ms para %u B",
                     (unsigned long)dt_ms, (unsigned)want);
        }
        slow_last_ms = dt_ms;
        if (n == 0) {
            eof = true;
            atomic_store(&st->eof, 1);
            if (pos < end) atomic_store(&st->error, 1);
            continue;
        }
        pos += (uint32_t)n;
        atomic_store(&st->head, head + (uint32_t)n);
        if (pos >= end) {
            eof = true;
            atomic_store(&st->eof, 1);
        }
    }
}

static bool stream_ctl(int id, uint8_t type, const char *path, uint32_t start, uint32_t end)
{
    if (id < 0 || id >= VOICE_COUNT) return false;
    stream_t *st = &s_stream[id];
    if (!st->q || !st->task) return false;
    stream_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.type = type;
    cmd.start = start;
    cmd.end = end;
    if (path) copy_field(cmd.path, sizeof(cmd.path), path);
    uint32_t seq = ++st->seq;
    cmd.seq = seq;
    atomic_store(&st->ack_seq, 0);
    if (xQueueSend(st->q, &cmd, pdMS_TO_TICKS(50)) != pdTRUE) {
        ESP_LOGE(TAG, "lector: cola de órdenes llena");
        return false;
    }
    xTaskNotifyGive(st->task);
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(2000);
    for (;;) {
        TickType_t now = xTaskGetTickCount();
        if ((int32_t)(deadline - now) <= 0) {
            ESP_LOGW(TAG, "lector: sin respuesta");
            return false;
        }
        if (xSemaphoreTake(st->ack, deadline - now) != pdTRUE) {
            ESP_LOGW(TAG, "lector: timeout");
            return false;
        }
        if (atomic_load(&st->ack_seq) == seq) {
            return atomic_load(&st->ack_ok) != 0;
        }
    }
}

static void voice_refill(voice_t *v)
{
    if (!v || v->eof) return;
    stream_t *st = &s_stream[v->stream_id];
    if (v->bytes_left > 0) {
        memmove(v->read_buf, v->read_ptr, (size_t)v->bytes_left);
    }
    v->read_ptr = v->read_buf;
    size_t space = READ_BUF_SIZE - (size_t)v->bytes_left;
    if (space == 0) return;

    size_t got = 0;
    while (got < space) {
        uint32_t head = atomic_load(&st->head);
        uint32_t tail = atomic_load(&st->tail);
        uint32_t avail = head - tail;
        if (avail == 0) {
            if (atomic_load(&st->eof)) {
                v->eof = true;
                break;
            }
            /* Si ya tenemos algo de bytes, no esperamos a llenar los 32 KB:
             * el lector seguirá reponiendo el anillo en paralelo. Así una
             * pista secundaria en crossfade no bloquea al reproductor esperando
             * a que su anillo se llene entero. */
            if (got > 0) break;
            s_perf_ring_waits++;
            if (st->task) xTaskNotifyGive(st->task);
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }
        uint32_t idx = tail & STREAM_RING_MASK;
        uint32_t contig = STREAM_RING_SIZE - idx;
        uint32_t take = avail;
        if (take > contig) take = contig;
        if (take > space - got) take = (uint32_t)(space - got);
        memcpy(v->read_buf + v->bytes_left + got, st->ring + idx, take);
        atomic_store(&st->tail, tail + take);
        got += take;
        if (got >= 2 * MAINBUF_SIZE) break;
    }
    if (got > 0) {
        v->bytes_left += (int)got;
        v->file_read_pos += (uint32_t)got;
        if (st->task) xTaskNotifyGive(st->task);
    }
    if (!v->eof && atomic_load(&st->eof)) {
        uint32_t head = atomic_load(&st->head);
        uint32_t tail = atomic_load(&st->tail);
        if (head == tail) v->eof = true;
    }
}

static void voice_reset_reader(voice_t *v, uint32_t offset)
{
    v->file_read_pos = offset;
    v->bytes_left = 0;
    v->read_ptr = v->read_buf;
    v->eof = false;
    v->decode_errors = 0;
    v->failed = false;
    v->fail_msg[0] = '\0';
}

/* Decodifica un frame, lo pasa a mono, le aplica la normalización de esta voz
 * y lo añade a su FIFO. Devuelve frames (>0), 0 al final, -1 si necesita más
 * datos o hay un error recuperable. */
static int voice_decode_one(voice_t *v)
{
    if (!v || !v->open || !v->dec || v->failed) return 0;

    int64_t t_refill0 = esp_timer_get_time();
    if (v->bytes_left < 2 * MAINBUF_SIZE && !v->eof) {
        voice_refill(v);
    }
    int64_t t_refill1 = esp_timer_get_time();
    s_perf_refill_us += (uint64_t)(t_refill1 - t_refill0);
    if (v->bytes_left <= 0) return v->eof ? 0 : -1;

    int off = MP3FindSyncWord(v->read_ptr, v->bytes_left);
    if (off < 0) {
        if (v->eof) return 0;
        if (v->bytes_left > 1) {
            v->read_ptr += v->bytes_left - 1;
            v->bytes_left = 1;
        }
        return -1;
    }
    v->read_ptr += off;
    v->bytes_left -= off;

    int64_t t_dec0 = esp_timer_get_time();
    int err = MP3Decode(v->dec, &v->read_ptr, &v->bytes_left, s_pcm, 0);
    int64_t t_dec1 = esp_timer_get_time();
    s_perf_decode_us += (uint64_t)(t_dec1 - t_dec0);
    if (err != 0) {
        if (err == ERR_MP3_INDATA_UNDERFLOW) {
            return v->eof ? 0 : -1;
        }
        if (err == ERR_MP3_MAINDATA_UNDERFLOW) {
            return -1;
        }
        if (v->bytes_left > 0) {
            v->read_ptr++;
            v->bytes_left--;
        }
        if (++v->decode_errors > 300) {
            v->failed = true;
            copy_field(v->fail_msg, sizeof(v->fail_msg), "MP3 corrupto o formato no soportado");
            return -1;
        }
        return -1;
    }
    v->decode_errors = 0;

    MP3FrameInfo info;
    MP3GetLastFrameInfo(v->dec, &info);
    if (info.outputSamps <= 0 || info.nChans < 1 || info.nChans > 2 ||
        info.samprate <= 0) {
        return -1;
    }
    uint32_t rate = (uint32_t)info.samprate;
    if (rate != v->rate) {
        v->rate = rate;
        voice_fifo_reset(v);
        if (v == &s_voice[s_primary] && !s_xfade_active) {
            s_out_rate = rate;
            audio_prepare(rate);
        }
    }

    int ch = info.nChans;
    int frames = info.outputSamps / ch;
    if (frames > OUT_FRAMES) frames = OUT_FRAMES;
    for (int i = 0; i < frames; i++) {
        if (ch == 1) {
            s_mono_tmp[i] = s_pcm[i];
        } else {
            int32_t l = s_pcm[i * 2];
            int32_t r = s_pcm[i * 2 + 1];
            s_mono_tmp[i] = (int16_t)((l + r) >> 1);
        }
    }
    loudnorm_apply(&v->norm, s_mono_tmp, frames, rate);
    if (!voice_fifo_append(v, s_mono_tmp, frames)) {
        return -1;
    }
    return frames;
}

static bool voice_at_end(const voice_t *v)
{
    return v && v->eof && v->fifo_count == 0;
}

/* Lee n muestras a out_rate del FIFO de la voz, decodificando si hace falta.
 * Devuelve las muestras producidas; si son menos de n, la voz puede estar
 * esperando datos o haber llegado al final (ver voice_at_end()). */
static int voice_read(voice_t *v, int16_t *out, int n, uint32_t out_rate, bool advance_time)
{
    if (!v || !v->open || !out || n <= 0 || out_rate == 0) return 0;
    if (v->rate == 0) v->rate = out_rate;

    int produced = 0;
    if (v->rate == out_rate && v->phase == 0.0) {
        while (produced < n) {
            if (v->fifo_count == 0) {
                int r = voice_decode_one(v);
                if (r == 0) break;
                if (r < 0) { if (v->failed) break; if (produced == 0) return 0; break; }
                continue;
            }
            uint32_t take = v->fifo_count;
            if (take > (uint32_t)(n - produced)) take = (uint32_t)(n - produced);
            uint32_t idx = v->fifo_head;
            uint32_t first = v->fifo_cap - idx;
            if (first > take) first = take;
            memcpy(out + produced, v->fifo + idx, (size_t)first * sizeof(int16_t));
            if (take > first) {
                memcpy(out + produced + first, v->fifo, (size_t)(take - first) * sizeof(int16_t));
            }
            voice_fifo_consume(v, take);
            produced += (int)take;
        }
    } else {
        double step = (double)v->rate / (double)out_rate;
        double pos = v->phase;
        while (produced < n) {
            uint32_t need = (uint32_t)floor(pos) + 2U;
            int guard = 0;
            while (v->fifo_count < need && guard++ < 8) {
                int r = voice_decode_one(v);
                if (r == 0) break;
                if (r < 0) {
                    if (v->failed) break;
                    if (v->fifo_count < need) break;
                }
            }
            if (v->fifo_count <= (uint32_t)floor(pos)) break;
            uint32_t i0 = (uint32_t)floor(pos);
            double frac = pos - (double)i0;
            int32_t a = voice_fifo_peek(v, i0);
            int32_t b = (i0 + 1 < v->fifo_count) ? voice_fifo_peek(v, i0 + 1) : a;
            int32_t val = (int32_t)((double)a + ((double)b - (double)a) * frac);
            if (val > 32767) val = 32767;
            if (val < -32768) val = -32768;
            out[produced++] = (int16_t)val;
            pos += step;
        }
        uint32_t consumed = (uint32_t)floor(pos);
        if (consumed > 0) {
            voice_fifo_consume(v, consumed);
            pos -= (double)consumed;
        }
        v->phase = pos;
    }

    if (advance_time && produced > 0) {
        v->played_ms += (uint32_t)((uint64_t)produced * 1000ULL / out_rate);
    }
    return produced;
}

static bool load_meta_for_path(const char *path, mp3_meta_t *meta)
{
    memset(meta, 0, sizeof(*meta));
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    int r = mp3_meta_parse(f, meta);
    fclose(f);
    return r == 0 && meta->valid;
}


static bool voice_open(voice_t *v, int stream_id, int index, const char *path,
                       const mp3_meta_t *meta, const loudnorm_t *norm_start)
{
    if (!v || stream_id < 0 || stream_id >= VOICE_COUNT || !path || !meta) return false;
    if (v->open) voice_close(v);

    v->stream_id = stream_id;
    v->meta = *meta;
    v->index = index;
    v->rate = meta->sample_rate;
    v->played_ms = 0;
    v->norm_valid = true;
    if (norm_start) v->norm = *norm_start;
    else loudnorm_init(&v->norm);
    voice_fifo_reset(v);
    voice_reset_reader(v, meta->first_frame_offset);

    if (!stream_ctl(stream_id, STREAM_CMD_OPEN, path, meta->first_frame_offset,
                    meta->audio_end)) {
        v->open = false;
        return false;
    }
    v->open = true;
    v->dec = MP3InitDecoder();
    if (!v->dec) {
        ESP_LOGE(TAG, "sin memoria para el decodificador MP3");
        voice_close(v);
        return false;
    }
    return true;
}

/* ───────────────────────── navegación ───────────────────────── */

static bool shuffle_on(void) { return atomic_load(&s_shuffle); }
static int repeat_mode(void) { return atomic_load(&s_repeat); }

static int current_index(void)
{
    status_lock();
    int idx = s_status.queue_index;
    status_unlock();
    return idx;
}

/* La bolsa de barajado guarda qué pistas ya han sonado en esta pasada.
 * reset() marca como usada la pista actual; next() devuelve una pista sin usar
 * y la marca. Cuando no quedan, el llamador decide si rebaraja (repeat all /
 * next manual) o termina (repeat off). */
static void bag_reset_current(int cur, int count)
{
    shuffle_bag_reset(&s_bag, cur, count);
    atomic_store(&s_bag_reset_req, false);
}

static void bag_apply_pending_reset(int count)
{
    if (atomic_exchange(&s_bag_reset_req, false)) {
        shuffle_bag_reset(&s_bag, current_index(), count);
    }
}

static void bag_mark_current(int cur, int count)
{
    if (cur < 0 || cur >= count) return;
    if (cur >= SHUFFLE_BAG_MAX) return;
    if (!s_bag.used[cur]) {
        s_bag.used[cur] = 1;
        s_bag.used_count++;
    }
}

/* Decide la siguiente pista aplicando las mismas reglas que el final de pista.
 * Modifica la bolsa si hace falta; el llamador puede restaurarla con una
 * instantánea si al final no usa la pista (p. ej. si el usuario salta). */
static bool choose_next_index(int *out_next)
{
    int count = queue_count_internal();
    int cur = current_index();
    if (count <= 0 || !out_next) return false;
    int rep = repeat_mode();
    if (rep == PLAYER_REPEAT_ONE) {
        *out_next = cur;
        return true;
    }
    int next = -1;
    if (shuffle_on() && count > 1) {
        bag_apply_pending_reset(count);
        next = shuffle_bag_next(&s_bag, esp_random);
        if (next < 0) {
            if (rep == PLAYER_REPEAT_ALL) {
                shuffle_bag_reset(&s_bag, cur, count);
                next = shuffle_bag_next(&s_bag, esp_random);
            } else {
                return false;
            }
        }
        if (next < 0) return false;
    } else {
        next = cur + 1;
        if (next >= count) {
            if (rep == PLAYER_REPEAT_ALL) next = 0;
            else return false;
        }
    }
    *out_next = next;
    return true;
}

static void advance_manual(int dir)
{
    int count = queue_count_internal();
    if (count <= 0) return;
    bool was_paused = (s_state == PLAYER_PAUSED);
    int cur = current_index();
    if (cur < 0 || cur >= count) cur = 0;
    int next = -1;
    if (shuffle_on() && count > 1) {
        bag_apply_pending_reset(count);
        next = shuffle_bag_next(&s_bag, esp_random);
        if (next < 0) {
            /* Se acabó la pasada: rebarajar sin repetir la pista actual. */
            shuffle_bag_reset(&s_bag, cur, count);
            next = shuffle_bag_next(&s_bag, esp_random);
        }
        if (next < 0) next = (cur + dir + count) % count;
    } else {
        next = (cur + dir + count) % count;
    }
    if (next != cur) history_push(cur);
    open_track(next, !was_paused);
}

/* ───────────────────────── crossfade ───────────────────────── */

static void prep_snapshot_bag(void)
{
    memcpy(&s_prep_bag, &s_bag, sizeof(s_bag));
    s_prep_bag_reset_req = atomic_load(&s_bag_reset_req);
}

static void prep_restore_bag(void)
{
    memcpy(&s_bag, &s_prep_bag, sizeof(s_bag));
    atomic_store(&s_bag_reset_req, s_prep_bag_reset_req);
}

static void cancel_prep(bool restore_bag)
{
    if (s_secondary >= 0) {
        voice_close(&s_voice[s_secondary]);
        s_secondary = -1;
    }
    if (restore_bag && !s_prep_committed) prep_restore_bag();
    s_prep_active = false;
    s_prep_committed = false;
    s_xfade_active = false;
    s_xfade_fade_only = false;
    s_xfade_ms = 0;
    s_xfade_duration_ms = 0;
    s_status_voice = s_primary;
}

static void prepare_secondary(uint32_t remaining_ms)
{
    int next = -1;
    prep_snapshot_bag();
    if (!choose_next_index(&next)) {
        prep_restore_bag();
        s_prep_no_next = true;
        return;
    }
    int sec = 1 - s_primary;
    char path[PLAYER_PATH_MAX];
    if (!queue_get(next, path, sizeof(path))) {
        prep_restore_bag();
        s_prep_no_next = true;
        return;
    }

    mp3_meta_t meta;
    int64_t t0 = esp_timer_get_time();
    bool ok = load_meta_for_path(path, &meta);
    int64_t t_meta = esp_timer_get_time();
    if (!ok) {
        prep_restore_bag();
        s_prep_no_next = true;
        ESP_LOGW(TAG, "crossfade: no pude leer la pista siguiente %s", path);
        return;
    }

    loudnorm_t norm;
    if (s_voice[s_primary].norm_valid) norm = s_voice[s_primary].norm;
    else loudnorm_init(&norm);

    if (s_voice[sec].open) voice_close(&s_voice[sec]);
    if (!voice_open(&s_voice[sec], sec, next, path, &meta, &norm)) {
        prep_restore_bag();
        s_prep_no_next = true;
        ESP_LOGW(TAG, "crossfade: no pude preparar %s", path);
        return;
    }
    int64_t t1 = esp_timer_get_time();
    uint32_t prep_ms = (uint32_t)((t1 - t0) / 1000);
    uint32_t meta_ms = (uint32_t)((t_meta - t0) / 1000);
    s_secondary = sec;
    s_prep_active = true;
    s_prep_committed = false;
    s_prep_no_next = false;
    s_prep_next = next;
    uint32_t target = CROSSFADE_MS + CROSSFADE_MARGIN_MS;
    if (target > remaining_ms) target = remaining_ms;
    s_prep_target_ms = target;
    ESP_LOGI(TAG, "crossfade: preparo [%d] %s (restan %lu ms, meta %lu ms, total %lu ms)",
             next, path, (unsigned long)remaining_ms, (unsigned long)meta_ms,
             (unsigned long)prep_ms);
}

static void commit_secondary(uint32_t duration_ms)
{
    if (!s_prep_active || s_secondary < 0) return;
    int old_cur = current_index();
    if (s_prep_next != old_cur) history_push(old_cur);
    char path[PLAYER_PATH_MAX];
    if (!queue_get(s_prep_next, path, sizeof(path))) return;
    voice_t *sec = &s_voice[s_secondary];
    status_set_track(&sec->meta, path, s_prep_next);
    s_status_voice = s_secondary;
    s_prep_active = false;
    s_prep_committed = true;
    s_xfade_active = true;
    s_xfade_fade_only = false;
    s_xfade_ms = 0;
    s_xfade_duration_ms = duration_ms ? duration_ms : CROSSFADE_MS;
    ESP_LOGI(TAG, "crossfade: inicio [%d] -> [%d] (%lu ms)",
             old_cur, s_prep_next, (unsigned long)s_xfade_duration_ms);
}

/* Cierra la voz vieja y hace primaria la secundaria. Si el fade no había
 * terminado, deja s_xfade_fade_only para completar la subida de la nueva. */
static void promote_secondary(bool finish_fade)
{
    if (s_secondary < 0) return;
    int old = s_primary;
    int neu = s_secondary;
    voice_close(&s_voice[old]);
    s_primary = neu;
    s_secondary = -1;
    s_status_voice = s_primary;
    s_voice[neu].phase = 0.0;
    s_voice[neu].index = s_prep_next;
    if (s_voice[neu].rate != s_out_rate) {
        s_out_rate = s_voice[neu].rate;
        audio_prepare(s_out_rate);
    }
    bool more = s_xfade_active && finish_fade && s_xfade_ms < s_xfade_duration_ms;
    s_prep_active = false;
    s_prep_committed = false;
    if (more) {
        s_xfade_active = true;
        s_xfade_fade_only = true;
    } else {
        s_xfade_active = false;
        s_xfade_fade_only = false;
        s_xfade_ms = 0;
        s_xfade_duration_ms = 0;
        ESP_LOGI(TAG, "crossfade: fin -> [%d]", s_voice[neu].index);
    }
}

/* Antes de una orden que cambia de pista/sección: si el crossfade ya estaba
 * comprometido, la pista entrante pasa a ser la actual; si sólo estaba
 * preparada, se descarta y se restaura la bolsa. */
static void resolve_for_command(void)
{
    if (s_xfade_active && s_secondary >= 0) {
        promote_secondary(false);
    } else if (s_prep_active) {
        cancel_prep(true);
    } else if (s_xfade_active) {
        s_xfade_active = false;
        s_xfade_fade_only = false;
        s_xfade_ms = 0;
        s_xfade_duration_ms = 0;
    }
    s_prep_no_next = false;
}

static void maybe_prepare_secondary(void)
{
    if (!atomic_load(&s_fade)) {
        if (s_prep_active && !s_prep_committed) cancel_prep(true);
        return;
    }
    if (s_xfade_active) return;

    voice_t *pv = &s_voice[s_primary];
    if (!pv->open) return;
    uint32_t duration = pv->meta.duration_ms;
    if (duration == 0) return;
    uint32_t remaining = duration > pv->played_ms ? duration - pv->played_ms : 0;

    if (!s_prep_active) {
        if (s_prep_no_next) return;
        if (remaining > 0 && remaining <= CROSSFADE_PREP_MS) {
            prepare_secondary(remaining);
        }
        return;
    }
    if (s_secondary < 0) return;

    voice_t *sec = &s_voice[s_secondary];
    if (voice_fifo_ms(sec) < s_prep_target_ms) {
        int r = voice_decode_one(sec);
        if (r < 0 && sec->failed) {
            ESP_LOGW(TAG, "crossfade: fallo leyendo la pista siguiente");
            cancel_prep(true);
            s_prep_no_next = true;
            return;
        }
    }

    if (remaining > 0 && remaining <= CROSSFADE_MS) {
        uint32_t need = remaining < CROSSFADE_MS ? remaining : CROSSFADE_MS;
        if (voice_fifo_ms(sec) >= need) {
            commit_secondary(need);
        }
    }
}

/* ───────────────────────── reproducción ───────────────────────── */

static void update_status_progress(uint8_t level)
{
    voice_t *sv = &s_voice[s_status_voice];
    uint32_t elapsed = sv->played_ms;
    status_lock();
    if (s_status.duration_ms > 0 && elapsed > s_status.duration_ms) {
        elapsed = s_status.duration_ms;
    }
    s_status.elapsed_ms = elapsed;
    s_status.level = level;
    s_status.sample_rate = sv->rate;
    s_status.channels = (uint8_t)sv->meta.channels;
    status_unlock();
}

static void perf_tick(int64_t t_audio0, int64_t t_audio1)
{
    s_perf_frames++;
    s_perf_audio_us += (uint64_t)(t_audio1 - t_audio0);
    if (s_perf_frames >= 256) {
        uint32_t n = s_perf_frames;
        ESP_LOGI(TAG, "rendimiento: dec %.2f ms/frame, salida %.2f ms/frame, "
                 "anillo %.2f ms/frame (esperas %lu)",
                 (double)s_perf_decode_us / n / 1000.0,
                 (double)s_perf_audio_us / n / 1000.0,
                 (double)s_perf_refill_us / n / 1000.0,
                 (unsigned long)s_perf_ring_waits);
        s_perf_frames = 0;
        s_perf_decode_us = 0;
        s_perf_audio_us = 0;
        s_perf_refill_us = 0;
        s_perf_ring_waits = 0;
    }
}

typedef enum {
    STEP_OK = 0,
    STEP_AGAIN,
    STEP_END,
    STEP_ERROR,
} step_result_t;

static step_result_t playback_step(void)
{
    if (s_state != PLAYER_PLAYING) return STEP_AGAIN;
    maybe_prepare_secondary();

    voice_t *pv = &s_voice[s_primary];
    if (!pv->open || !pv->dec) return STEP_AGAIN;

    if (pv->failed) {
        set_status_error(pv->fail_msg[0] ? pv->fail_msg : "Error decodificando MP3");
        return STEP_ERROR;
    }

    /* Terminada la pista vieja pero aún subiendo la nueva: sólo queda aplicar
     * la rampa de entrada a la pista que ya es primaria. */
    if (s_xfade_active && s_xfade_fade_only) {
        int got = voice_read(pv, s_mixbuf, OUT_FRAMES, s_out_rate, true);
        if (got <= 0) {
            if (voice_at_end(pv)) {
                s_xfade_active = false;
                s_xfade_fade_only = false;
                handle_track_end();
            }
            return STEP_AGAIN;
        }
        uint32_t block_ms = (uint32_t)((uint64_t)got * 1000ULL / s_out_rate);
        for (int i = 0; i < got; i++) {
            float t = (float)(s_xfade_ms + (uint32_t)((uint64_t)i * 1000ULL / s_out_rate)) /
                      (float)s_xfade_duration_ms;
            if (t > 1.0f) t = 1.0f;
            float g = t;
            int32_t v = (int32_t)((float)s_mixbuf[i] * g);
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            s_mixbuf[i] = (int16_t)v;
        }
        uint8_t level = 0;
        int64_t t_aud0 = esp_timer_get_time();
        esp_err_t aerr = audio_output_mono(s_mixbuf, got, &level);
        int64_t t_aud1 = esp_timer_get_time();
        if (aerr != ESP_OK) {
            set_status_error("Error de salida I2S");
            return STEP_ERROR;
        }
        s_xfade_ms += block_ms;
        if (s_xfade_ms >= s_xfade_duration_ms) {
            s_xfade_active = false;
            s_xfade_fade_only = false;
            s_xfade_ms = 0;
            s_xfade_duration_ms = 0;
            ESP_LOGI(TAG, "crossfade: fin -> [%d]", pv->index);
        }
        update_status_progress(level);
        perf_tick(t_aud0, t_aud1);
        return STEP_OK;
    }

    int got = voice_read(pv, s_mixbuf, OUT_FRAMES, s_out_rate, true);
    if (got <= 0) {
        if (voice_at_end(pv)) {
            if (s_xfade_active) {
                promote_secondary(true);
                return STEP_AGAIN;
            }
            if (s_prep_active && s_secondary >= 0) {
                /* No llegó a tiempo el crossfade: se descarta y se hace el
                 * cambio normal al final de la pista. */
                cancel_prep(true);
            }
            handle_track_end();
            return STEP_AGAIN;
        }
        return STEP_AGAIN;
    }

    uint32_t block_ms = (uint32_t)((uint64_t)got * 1000ULL / s_out_rate);
    if (s_xfade_active) {
        int sec_got = 0;
        if (s_secondary >= 0) {
            sec_got = voice_read(&s_voice[s_secondary], s_secbuf, got, s_out_rate, true);
            if (sec_got < got) {
                memset(s_secbuf + sec_got, 0, (size_t)(got - sec_got) * sizeof(int16_t));
            }
        }
        float t0 = (float)s_xfade_ms / (float)s_xfade_duration_ms;
        float t1 = (float)(s_xfade_ms + block_ms) / (float)s_xfade_duration_ms;
        if (t0 > 1.0f) t0 = 1.0f;
        if (t1 > 1.0f) t1 = 1.0f;
        for (int i = 0; i < got; i++) {
            float t = t0 + (t1 - t0) * ((float)i / (float)(got > 1 ? got - 1 : 1));
            /* Fundido LINEAL: ga + gb = 1. Así la suma de dos pistas
             * normalizadas nunca supera el pico de una sola (el amplificador
             * va justo de corriente al máximo) y no recorta. */
            float ga = 1.0f - t;
            float gb = t;
            int32_t v = (int32_t)((float)s_mixbuf[i] * ga + (float)s_secbuf[i] * gb);
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            s_mixbuf[i] = (int16_t)v;
        }
        s_xfade_ms += block_ms;
        uint8_t level = 0;
        int64_t t_aud0 = esp_timer_get_time();
        esp_err_t aerr = audio_output_mono(s_mixbuf, got, &level);
        int64_t t_aud1 = esp_timer_get_time();
        if (aerr != ESP_OK) {
            set_status_error("Error de salida I2S");
            return STEP_ERROR;
        }
        update_status_progress(level);
        perf_tick(t_aud0, t_aud1);
        /* Si el fundido ya llegó al 100 % pero la pista vieja aún no ha
         * terminado, se sigue reproduciendo la nueva con ganancia 1 y la vieja
         * a 0; cerrar el lector activo aquí podría cortar el audio. El cambio
         * de voz se hace cuando la vieja llega a su final. */
        return STEP_OK;
    }

    uint8_t level = 0;
    int64_t t_aud0 = esp_timer_get_time();
    esp_err_t aerr = audio_output_mono(s_mixbuf, got, &level);
    int64_t t_aud1 = esp_timer_get_time();
    if (aerr != ESP_OK) {
        set_status_error("Error de salida I2S");
        return STEP_ERROR;
    }
    update_status_progress(level);
    perf_tick(t_aud0, t_aud1);
    return STEP_OK;
}

/* ───────────────────────── apertura y parada ───────────────────────── */

static void set_status_error(const char *msg)
{
    close_all_audio();
    s_state = PLAYER_ERROR;
    status_lock();
    s_status.state = PLAYER_ERROR;
    copy_field(s_status.error, sizeof(s_status.error), msg);
    s_status.level = 0;
    status_unlock();
    ESP_LOGW(TAG, "error: %s", msg);
}

static void stop_internal(bool keep_track_info)
{
    close_all_audio();
    s_state = PLAYER_STOPPED;
    status_lock();
    s_status.state = PLAYER_STOPPED;
    s_status.level = 0;
    s_status.stream_rate = 0;
    if (!keep_track_info) {
        s_status.has_track = false;
        s_status.elapsed_ms = 0;
        s_status.error[0] = '\0';
    }
    status_unlock();
}

static void open_track(int index, bool autoplay)
{
    if (s_prep_active) cancel_prep(true);
    if (s_xfade_active) {
        if (s_secondary >= 0) promote_secondary(false);
        else {
            s_xfade_active = false;
            s_xfade_fade_only = false;
        }
    }

    char path[PLAYER_PATH_MAX];
    if (!queue_get(index, path, sizeof(path))) {
        set_status_error("La cola está vacía");
        return;
    }

    loudnorm_t carry;
    bool carry_valid = s_voice[s_primary].norm_valid;
    if (carry_valid) carry = s_voice[s_primary].norm;

    voice_close(&s_voice[s_primary]);
    if (audio_is_ready()) audio_flush();

    status_lock();
    s_status.has_track = true;
    s_status.queue_index = index;
    copy_field(s_status.path, sizeof(s_status.path), path);
    status_unlock();

    mp3_meta_t meta;
    memset(&meta, 0, sizeof(meta));
    FILE *f = fopen(path, "rb");
    if (!f) {
        ESP_LOGW(TAG, "no se pudo abrir: %s", path);
        set_status_error("No se pudo abrir el archivo");
        return;
    }
    int r = mp3_meta_parse(f, &meta);
    fclose(f);
    if (r != 0) {
        status_lock();
        if (meta.title[0]) copy_field(s_status.title, sizeof(s_status.title), meta.title);
        else {
            char title[MP3_TITLE_MAX];
            title_from_filename(path, title, sizeof(title));
            copy_field(s_status.title, sizeof(s_status.title), title);
        }
        copy_field(s_status.artist, sizeof(s_status.artist), meta.artist);
        copy_field(s_status.album, sizeof(s_status.album), meta.album);
        copy_field(s_status.year, sizeof(s_status.year), meta.year);
        copy_field(s_status.genre, sizeof(s_status.genre), meta.genre);
        status_unlock();
        set_status_error("No es un MP3 válido");
        return;
    }

    if (!voice_open(&s_voice[s_primary], s_primary, index, path, &meta,
                    carry_valid ? &carry : NULL)) {
        set_status_error("No se pudo leer el archivo");
        return;
    }
    status_set_track(&meta, path, index);
    s_status_voice = s_primary;
    s_out_rate = meta.sample_rate;
    audio_prepare(s_out_rate);
    s_prep_active = false;
    s_prep_committed = false;
    s_prep_no_next = false;
    s_secondary = -1;
    s_xfade_active = false;
    s_xfade_fade_only = false;
    s_xfade_ms = 0;
    s_xfade_duration_ms = 0;

    s_state = autoplay ? PLAYER_PLAYING : PLAYER_PAUSED;
    status_lock();
    s_status.state = s_state;
    status_unlock();
    ESP_LOGI(TAG, "%s [%d] %s (%lu ms, %lu kbps, %lu Hz, %s)",
             autoplay ? "reproduciendo" : "cargada en pausa", index, path,
             (unsigned long)meta.duration_ms, (unsigned long)meta.bitrate_kbps,
             (unsigned long)meta.sample_rate,
             meta.has_cover ? "con portada" : "sin portada");
}

static void do_seek(uint32_t target_ms)
{
    voice_t *v = &s_voice[s_primary];
    if (!v->open || !v->meta.valid) return;
    if (target_ms > v->meta.duration_ms) target_ms = v->meta.duration_ms;
    uint32_t offset = mp3_meta_seek_offset(&v->meta, target_ms);
    if (offset < v->meta.first_frame_offset) offset = v->meta.first_frame_offset;
    if (offset >= v->meta.audio_end) offset = v->meta.first_frame_offset;

    audio_flush();
    if (v->dec) {
        MP3FreeDecoder(v->dec);
        v->dec = MP3InitDecoder();
        if (!v->dec) {
            set_status_error("Sin memoria para el decodificador MP3");
            return;
        }
    }
    if (!stream_ctl(v->stream_id, STREAM_CMD_SEEK, NULL, offset, 0)) {
        set_status_error("No se pudo reposicionar el archivo");
        return;
    }
    voice_reset_reader(v, offset);
    voice_fifo_reset(v);
    v->played_ms = target_ms;
    status_lock();
    s_status.elapsed_ms = target_ms;
    status_unlock();
    s_prep_active = false;
    s_prep_committed = false;
    s_prep_no_next = false;
    s_secondary = -1;
    s_xfade_active = false;
    s_xfade_fade_only = false;
    s_xfade_ms = 0;
    s_xfade_duration_ms = 0;
    s_status_voice = s_primary;
    ESP_LOGI(TAG, "seek %lu ms -> byte %lu", (unsigned long)target_ms,
             (unsigned long)offset);
}

static void handle_track_end(void)
{
    int count = queue_count_internal();
    int cur = current_index();
    if (count <= 0) {
        stop_internal(true);
        return;
    }
    int next = -1;
    if (!choose_next_index(&next)) {
        stop_internal(true);
        status_lock();
        s_status.elapsed_ms = s_status.duration_ms;
        status_unlock();
        return;
    }
    if (next != cur) history_push(cur);
    open_track(next, true);
}

/* ───────────────────────── streaming BLE ───────────────────────── */

static void stream_enter(uint32_t rate)
{
    /* Si había crossfade en marcha o preparado, se resuelve antes de pausar
     * la SD para no dejar estado a medias al volver. */
    if (s_xfade_active) {
        if (s_secondary >= 0) promote_secondary(false);
        else {
            s_xfade_active = false;
            s_xfade_fade_only = false;
        }
    } else if (s_prep_active) {
        cancel_prep(true);
    }
    ble_stream_reset();
    adpcm_dec_init(&s_adpcm);
    s_stream_enter_us = esp_timer_get_time();
    esp_err_t perr = audio_prepare(rate);
    if (perr != ESP_OK) {
        ESP_LOGE(TAG, "stream BLE: no pude preparar I2S a %lu Hz (%s)",
                 (unsigned long)rate, esp_err_to_name(perr));
        return;
    }
    atomic_store(&s_stream_stop_req, false);
    s_stream_playing = false;
    s_stream_underruns = 0;
    s_stream_frames_out = 0;
    s_stream_stats_us = esp_timer_get_time();
    s_stream_stats_frames = 0;
    s_stream_stats_rx = 0;
    s_state = PLAYER_STREAMING;
    ble_stream_set_streaming(true);
    status_lock();
    s_status.state = PLAYER_STREAMING;
    s_status.stream_rate = rate;
    s_status.level = 0;
    status_unlock();
    ESP_LOGI(TAG, "stream BLE: inicio %lu Hz", (unsigned long)rate);
    ble_stream_notify_started(rate);
}

static void stream_exit(bool notify)
{
    if (s_state != PLAYER_STREAMING) return;
    ESP_LOGI(TAG, "stream BLE: fin rx=%lu bytes, salida=%lu frames, underruns=%u, drop=%lu",
             (unsigned long)ble_stream_rx_bytes(),
             (unsigned long)s_stream_frames_out, (unsigned)s_stream_underruns,
             (unsigned long)ble_stream_dropped());
    ble_stream_set_streaming(false);
    ble_stream_reset();
    esp_err_t perr = audio_prepare(s_out_rate);
    if (perr != ESP_OK) {
        ESP_LOGW(TAG, "stream BLE: no pude restaurar I2S (%s)", esp_err_to_name(perr));
    }
    audio_flush();
    bool voice_ok = s_voice[s_primary].open && s_voice[s_primary].dec != NULL;
    s_state = voice_ok ? PLAYER_PAUSED : PLAYER_STOPPED;
    atomic_store(&s_stream_stop_req, false);
    status_lock();
    s_status.state = s_state;
    s_status.stream_rate = 0;
    s_status.level = 0;
    status_unlock();
    ESP_LOGI(TAG, "stream BLE: fin (vuelvo a %s)",
             s_state == PLAYER_PAUSED ? "pausa" : "detenido");
    if (notify) ble_stream_notify_stopped();
}

static void stream_step(void)
{
    int64_t now = esp_timer_get_time();
    uint8_t in[BLE_AUDIO_CHUNK];

    /* Precarga: no se empieza a sonar hasta tener ~1,1 s en el anillo. Asi la
     * reproduccion no va al ritmo justo de los paquetes BLE y el DMA puede
     * llenarse; sin esto, cualquier rafaga/jitter del movil vacia el DMA y se
     * oye un corte. Si en 3 s no llega, se arranca igual (y se vera en stats). */
    if (!s_stream_playing) {
        size_t avail = ble_stream_available();
        if (avail >= STREAM_PREBUFFER_BYTES || now - s_stream_enter_us > 3000000LL) {
            s_stream_playing = true;
            ESP_LOGI(TAG, "stream BLE: arranco con %u bytes en el anillo",
                     (unsigned)avail);
        } else {
            vTaskDelay(pdMS_TO_TICKS(5));
            return;
        }
    }

    size_t got = ble_stream_read(in, sizeof(in));
    if (got == 0) {
        int64_t last = ble_stream_last_write_us();
        if (last < s_stream_enter_us) last = s_stream_enter_us;
        if (now - last > 3000000LL) {
            ESP_LOGW(TAG, "stream BLE: 3 s sin datos, corto");
            stream_exit(true);
            return;
        }
        s_stream_underruns++;
        vTaskDelay(pdMS_TO_TICKS(2));
        return;
    }
    int frames = adpcm_dec_feed(&s_adpcm, in, got, s_stream_pcm,
                                (int)(sizeof(s_stream_pcm) / sizeof(s_stream_pcm[0])));
    if (frames <= 0) return;
    s_stream_frames_out += (uint32_t)frames;
    s_stream_stats_frames += (uint32_t)frames;
    uint8_t level = 0;
    esp_err_t err = audio_output_mono(s_stream_pcm, frames, &level);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "stream BLE: fallo I2S (%s), corto", esp_err_to_name(err));
        stream_exit(true);
        return;
    }
    status_lock();
    s_status.level = level;
    status_unlock();

    if (now - s_stream_stats_us >= 2000000LL) {
        uint32_t secs10 = (uint32_t)((now - s_stream_stats_us) / 100000); /* decimas */
        if (secs10 == 0) secs10 = 1;
        uint32_t out_fps = (uint32_t)(((uint64_t)s_stream_stats_frames * 10ULL) / secs10);
        uint32_t rx = ble_stream_rx_bytes();
        uint32_t rx_delta = rx - s_stream_stats_rx;
        uint32_t rx_bps = (uint32_t)(((uint64_t)rx_delta * 10ULL) / secs10);
        ESP_LOGI(TAG, "stream BLE: salida=%lu frames/s rx=%lu B/s anillo=%u B drop=%lu underruns=%u",
                 (unsigned long)out_fps, (unsigned long)rx_bps,
                 (unsigned)ble_stream_available(), (unsigned long)ble_stream_dropped(),
                 (unsigned)s_stream_underruns);
        s_stream_stats_us = now;
        s_stream_stats_frames = 0;
        s_stream_stats_rx = rx;
    }
}

static void handle_command(const player_cmd_t *cmd)
{
    if (s_state == PLAYER_STREAMING) {
        if (cmd->type == CMD_STREAM_START) {
            stream_enter(cmd->arg);
            return;
        }
        if (cmd->type == CMD_STREAM_STOP) {
            stream_exit(true);
            return;
        }
        if (cmd->type == CMD_SEEK) return; /* no hay pista SD que mover */
        /* Cualquier otra orden (elegir pista, play de la SD...) deja el
         * streaming y sigue con la SD. */
        stream_exit(true);
    }
    switch (cmd->type) {
    case CMD_TOGGLE:
        if (s_state == PLAYER_PLAYING) {
            set_state(PLAYER_PAUSED);
        } else if (s_state == PLAYER_PAUSED) {
            if (s_voice[s_primary].open && s_voice[s_primary].dec != NULL) {
                set_state(PLAYER_PLAYING);
            } else {
                /* La pista quedó sin voces abiertas (stop/error): reabrir. */
                int count = queue_count_internal();
                if (count <= 0) break;
                int idx = current_index();
                if (idx < 0 || idx >= count) idx = 0;
                open_track(idx, true);
            }
        } else {
            int count = queue_count_internal();
            if (count <= 0) break;
            int idx = current_index();
            if (idx < 0 || idx >= count) idx = 0;
            bag_reset_current(idx, count);
            open_track(idx, true);
        }
        break;
    case CMD_PLAY_INDEX:
        resolve_for_command();
        bag_reset_current((int)cmd->arg, queue_count_internal());
        open_track((int)cmd->arg, true);
        break;
    case CMD_PLAY_INDEX_PAUSED:
        resolve_for_command();
        bag_reset_current((int)cmd->arg, queue_count_internal());
        open_track((int)cmd->arg, false);
        break;
    case CMD_NEXT:
        resolve_for_command();
        advance_manual(1);
        break;
    case CMD_PREV: {
        resolve_for_command();
        int count = queue_count_internal();
        if (count <= 0) break;
        bool was_paused = (s_state == PLAYER_PAUSED);
        int cur = current_index();
        if (cur < 0 || cur >= count) cur = 0;
        if (shuffle_on()) bag_apply_pending_reset(count);
        int next = -1;
        if (shuffle_on() && s_history_len > 0) {
            next = history_pop();
            if (next < 0 || next >= count) next = (cur - 1 + count) % count;
        } else {
            next = (cur - 1 + count) % count;
        }
        if (shuffle_on()) bag_mark_current(next, count);
        if (next != cur) history_push(cur);
        open_track(next, !was_paused);
        break;
    }
    case CMD_SEEK:
        resolve_for_command();
        do_seek(cmd->arg);
        break;
    case CMD_STOP:
        resolve_for_command();
        stop_internal(true);
        break;
    case CMD_STREAM_START:
        stream_enter(cmd->arg);
        break;
    case CMD_STREAM_STOP:
        stream_exit(true);
        break;
    default:
        break;
    }
}

/* ───────────────────────── tarea ───────────────────────── */

static void player_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (s_state == PLAYER_STREAMING) {
            if (atomic_exchange(&s_stream_stop_req, false)) {
                stream_exit(true);
                continue;
            }
            player_cmd_t cmd;
            while (xQueueReceive(s_cmd_q, &cmd, 0) == pdTRUE) {
                handle_command(&cmd);
                if (s_state != PLAYER_STREAMING) break;
            }
            if (s_state == PLAYER_STREAMING) stream_step();
            continue;
        }
        if (s_state != PLAYER_PLAYING) {
            player_cmd_t cmd;
            if (xQueueReceive(s_cmd_q, &cmd, portMAX_DELAY) == pdTRUE) {
                handle_command(&cmd);
            }
            continue;
        }

        player_cmd_t cmd;
        while (xQueueReceive(s_cmd_q, &cmd, 0) == pdTRUE) {
            handle_command(&cmd);
            if (s_state != PLAYER_PLAYING) break;
        }
        if (s_state != PLAYER_PLAYING) continue;

        step_result_t r = playback_step();
        if (r == STEP_END) {
            handle_track_end();
        } else if (r == STEP_ERROR) {
            /* set_status_error ya dejó el estado en ERROR. */
        }
    }
}

/* ───────────────────────── API pública ───────────────────────── */

esp_err_t player_init(const mp3_prefs_t *prefs)
{
    s_status_mutex = xSemaphoreCreateMutex();
    s_queue_mutex = xSemaphoreCreateMutex();
    s_cmd_q = xQueueCreate(PLAYER_CMD_QUEUE_LEN, sizeof(player_cmd_t));
    if (!s_status_mutex || !s_queue_mutex || !s_cmd_q) {
        ESP_LOGE(TAG, "sin memoria para las estructuras del reproductor");
        return ESP_ERR_NO_MEM;
    }

    s_pcm = heap_caps_malloc((size_t)MAX_NCHAN * MAX_NGRAN * MAX_NSAMP * sizeof(int16_t),
                             MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_mono_tmp = heap_caps_malloc((size_t)MAX_NCHAN * MAX_NGRAN * MAX_NSAMP * sizeof(int16_t),
                                  MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_mixbuf = heap_caps_malloc((size_t)OUT_FRAMES * sizeof(int16_t),
                                MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_secbuf = heap_caps_malloc((size_t)OUT_FRAMES * sizeof(int16_t),
                                MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_pcm || !s_mono_tmp || !s_mixbuf || !s_secbuf) {
        ESP_LOGE(TAG, "sin memoria para los buffers de audio del reproductor");
        return ESP_ERR_NO_MEM;
    }

    for (int i = 0; i < VOICE_COUNT; i++) {
        voice_t *v = &s_voice[i];
        memset(v, 0, sizeof(*v));
        v->stream_id = i;
        v->open = false;
        v->eof = true;
        loudnorm_init(&v->norm);
        v->norm_valid = true;
        v->fifo_cap = AUDIO_FIFO_SAMPLES;
        v->fifo = heap_caps_malloc((size_t)v->fifo_cap * sizeof(int16_t),
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!v->fifo) {
            v->fifo = heap_caps_malloc((size_t)v->fifo_cap * sizeof(int16_t),
                                       MALLOC_CAP_DEFAULT);
        }
        if (!v->fifo) {
            ESP_LOGE(TAG, "sin memoria para el FIFO de audio %d", i);
            return ESP_ERR_NO_MEM;
        }
        v->read_buf = heap_caps_malloc(READ_BUF_SIZE,
                                       (i == 0 ? (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
                                               : (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
        if (!v->read_buf) {
            v->read_buf = heap_caps_malloc(READ_BUF_SIZE, MALLOC_CAP_DEFAULT);
        }
        if (!v->read_buf) {
            ESP_LOGE(TAG, "sin memoria para el buffer de lectura %d", i);
            return ESP_ERR_NO_MEM;
        }
        v->read_ptr = v->read_buf;
    }

    for (int i = 0; i < VOICE_COUNT; i++) {
        stream_t *st = &s_stream[i];
        memset(st, 0, sizeof(*st));
        st->q = xQueueCreate(STREAM_CMD_QUEUE_LEN, sizeof(stream_cmd_t));
        st->ack = xSemaphoreCreateBinary();
        /* Los anillos de los lectores van a PSRAM: son datos que solo tocan
         * las tareas de CPU (no DMA) y liberan 64 KB de RAM interna, que
         * necesita NimBLE para el receptor BLE. El buffer de lectura de SD
         * (read_buf) sigue en RAM interna. */
        st->ring = heap_caps_malloc(STREAM_RING_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!st->ring) {
            st->ring = heap_caps_malloc(STREAM_RING_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        }
        if (!st->q || !st->ack || !st->ring) {
            ESP_LOGE(TAG, "sin memoria para el lector de SD %d", i);
            return ESP_ERR_NO_MEM;
        }
        atomic_store(&st->head, 0);
        atomic_store(&st->tail, 0);
        atomic_store(&st->eof, 1);
        atomic_store(&st->error, 0);
        atomic_store(&st->ack_seq, 0);
        atomic_store(&st->ack_ok, 0);
        st->seq = 0;
    }
    for (int i = 0; i < VOICE_COUNT; i++) {
        char name[12];
        snprintf(name, sizeof(name), "sdread%d", i);
        BaseType_t ok = xTaskCreatePinnedToCore(reader_task, name, 10240, &s_stream[i], 5,
                                                &s_stream[i].task, 0);
        if (ok != pdPASS) {
            ESP_LOGE(TAG, "no se pudo crear la tarea lectora de SD %d", i);
            return ESP_ERR_NO_MEM;
        }
    }

    memset(&s_status, 0, sizeof(s_status));
    s_status.state = PLAYER_STOPPED;
    s_status.shuffle = prefs ? prefs->shuffle : false;
    s_status.repeat = prefs ? prefs->repeat : 0;
    atomic_store(&s_shuffle, s_status.shuffle);
    atomic_store(&s_repeat, s_status.repeat);
    atomic_store(&s_fade, prefs ? prefs->fade : false);
    atomic_store(&s_bag_reset_req, false);
    shuffle_bag_reset(&s_bag, -1, 0);
    s_state = PLAYER_STOPPED;
    s_queue = NULL;
    s_queue_count = 0;
    s_queue_gen = 0;
    s_primary = 0;
    s_secondary = -1;
    s_status_voice = 0;
    s_prep_active = false;
    s_prep_committed = false;
    s_prep_no_next = false;
    s_xfade_active = false;
    s_xfade_fade_only = false;
    s_xfade_ms = 0;
    s_xfade_duration_ms = 0;
    s_out_rate = 44100;

    BaseType_t ok = xTaskCreatePinnedToCore(player_task, "player", 14336, NULL, 6, &s_task, 1);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "no se pudo crear la tarea del reproductor");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void player_play_index(int index)
{
    if (index < 0) return;
    player_cmd_t cmd = { .type = CMD_PLAY_INDEX, .arg = (uint32_t)index };
    if (s_cmd_q) xQueueSend(s_cmd_q, &cmd, pdMS_TO_TICKS(50));
}

void player_play_pause(void)
{
    player_cmd_t cmd = { .type = CMD_TOGGLE, .arg = 0 };
    if (s_cmd_q) xQueueSend(s_cmd_q, &cmd, pdMS_TO_TICKS(50));
}

void player_next(void)
{
    player_cmd_t cmd = { .type = CMD_NEXT, .arg = 0 };
    if (s_cmd_q) xQueueSend(s_cmd_q, &cmd, pdMS_TO_TICKS(50));
}

void player_prev(void)
{
    player_cmd_t cmd = { .type = CMD_PREV, .arg = 0 };
    if (s_cmd_q) xQueueSend(s_cmd_q, &cmd, pdMS_TO_TICKS(50));
}

void player_stop(void)
{
    player_cmd_t cmd = { .type = CMD_STOP, .arg = 0 };
    if (s_cmd_q) xQueueSend(s_cmd_q, &cmd, pdMS_TO_TICKS(50));
}

void player_seek_ms(uint32_t ms)
{
    player_cmd_t cmd = { .type = CMD_SEEK, .arg = ms };
    if (s_cmd_q) xQueueSend(s_cmd_q, &cmd, pdMS_TO_TICKS(50));
}

void player_start_stream(uint32_t rate)
{
    player_cmd_t cmd = { .type = CMD_STREAM_START, .arg = rate };
    /* No bloquear la tarea host de NimBLE: si la cola está llena se pierde
     * la orden y el móvil acaba en timeout de STARTED. */
    if (s_cmd_q) xQueueSend(s_cmd_q, &cmd, 0);
}

void player_stop_stream(void)
{
    /* La bandera la atiende player_task aunque la cola esté llena (p. ej. en
     * la desconexión BLE, cuando no queremos bloquear a NimBLE). */
    atomic_store(&s_stream_stop_req, true);
    player_cmd_t cmd = { .type = CMD_STREAM_STOP, .arg = 0 };
    if (s_cmd_q) xQueueSend(s_cmd_q, &cmd, 0);
}

void player_set_shuffle(bool shuffle)
{
    bool prev = atomic_exchange(&s_shuffle, shuffle);
    if (shuffle && !prev) {
        atomic_store(&s_bag_reset_req, true);
    }
    if (s_status_mutex) {
        status_lock();
        s_status.shuffle = shuffle;
        status_unlock();
    }
}

void player_set_repeat(player_repeat_t repeat)
{
    uint8_t v = (uint8_t)repeat;
    atomic_store(&s_repeat, v);
    if (s_status_mutex) {
        status_lock();
        s_status.repeat = v;
        status_unlock();
    }
}

void player_set_fade(bool fade)
{
    atomic_store(&s_fade, fade);
}

void player_set_volume(uint8_t volume)
{
    audio_set_volume(volume);
}

uint8_t player_get_volume(void)
{
    return audio_get_volume();
}

void player_get_status(player_status_t *out)
{
    if (!out) return;
    status_lock();
    *out = s_status;
    status_unlock();
}
