#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "id3.h"
#include "prefs.h"

#define PLAYER_PATH_MAX  256
#define PLAYER_QUEUE_MAX 8192

typedef enum {
    PLAYER_STOPPED = 0,
    PLAYER_PLAYING,
    PLAYER_PAUSED,
    PLAYER_ERROR,
    PLAYER_STREAMING,   /* audio del movil por BLE (no SD) */
} player_state_t;

typedef enum {
    PLAYER_REPEAT_OFF = 0,
    PLAYER_REPEAT_ALL = 1,
    PLAYER_REPEAT_ONE = 2,
} player_repeat_t;

typedef struct {
    player_state_t state;
    bool shuffle;
    uint8_t repeat;
    bool has_track;
    uint32_t cover_gen;

    char path[PLAYER_PATH_MAX];
    char title[MP3_TITLE_MAX];
    char artist[MP3_ARTIST_MAX];
    char album[MP3_ALBUM_MAX];
    char year[MP3_YEAR_MAX];
    char genre[MP3_GENRE_MAX];
    int track_num;
    int track_total;

    uint32_t duration_ms;
    uint32_t elapsed_ms;
    uint32_t bitrate_kbps;
    uint32_t sample_rate;
    uint8_t channels;
    uint8_t level;

    int queue_index;
    int queue_count;
    uint32_t queue_gen;
    uint32_t stream_rate;   /* 0 si no hay streaming BLE */

    char error[96];
} player_status_t;

esp_err_t player_init(const mp3_prefs_t *prefs);

/* Sustituye la cola por paths[] y empieza a sonar start_index. */
void player_play_queue(const char *const *paths, int count, int start_index);
/* Como player_play_queue, pero con autoplay=false deja la pista cargada en
 * pausa (estado PAUSED) esperando al botón de play. */
void player_queue_start(const char *const *paths, int count, int start_index,
                        bool autoplay);

void player_play_index(int index);
void player_play_pause(void);
void player_next(void);
void player_prev(void);
void player_stop(void);
void player_seek_ms(uint32_t ms);

void player_set_shuffle(bool shuffle);
void player_set_repeat(player_repeat_t repeat);

/* Activa/desactiva el crossfade de 2 s entre pistas. */
void player_set_fade(bool fade);

void player_set_volume(uint8_t volume);
uint8_t player_get_volume(void);

/* Streaming BLE: la tarea del reproductor deja de sonar la SD (queda en
 * pausa) y consume el ADPCM que llega a ble_stream. Al terminar vuelve a
 * PAUSA/STOPPED, sin reanudar sola la SD. */
void player_start_stream(uint32_t rate);
void player_stop_stream(void);

void player_get_status(player_status_t *out);
int player_queue_count(void);
uint32_t player_queue_generation(void);
bool player_queue_item(int index, char *out, size_t outsz);
