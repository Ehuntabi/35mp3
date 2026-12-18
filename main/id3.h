/* Lector de etiquetas ID3 (v1, v2.2/v2.3/v2.4) y geometría de MP3.
 *
 * Sin dependencias de ESP-IDF a propósito: se puede compilar y probar en el
 * PC (ver test/test_id3.c). Solo usa stdio/stdint.
 *
 * Devuelve la posición y el tamaño del APIC (portada) para que la tarea de
 * portadas lo lea del fichero sin cargar la etiqueta entera en el reproductor.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

#define MP3_TITLE_MAX   160
#define MP3_ARTIST_MAX  128
#define MP3_ALBUM_MAX   128
#define MP3_GENRE_MAX   48
#define MP3_YEAR_MAX     8

typedef struct {
    bool valid;

    uint32_t file_size;
    uint32_t audio_start;
    uint32_t audio_end;

    uint32_t first_frame_offset;
    uint32_t first_frame_size;
    uint32_t bitrate_kbps;       /* media si hay Xing con bytes */
    uint32_t sample_rate;
    uint16_t samples_per_frame;
    uint8_t  channels;
    uint8_t  mpeg_version;       /* 1, 2 o 25 */
    uint8_t  layer;              /* 3 = Layer III */

    uint32_t duration_ms;
    bool vbr;
    bool has_xing;
    bool has_toc;
    uint32_t xing_frames;
    uint32_t xing_bytes;
    uint8_t  toc[100];
    uint32_t encoder_delay;
    uint32_t encoder_padding;

    bool has_cover;
    uint32_t cover_offset;       /* absoluto en el fichero */
    uint32_t cover_size;

    char title[MP3_TITLE_MAX];
    char artist[MP3_ARTIST_MAX];
    char album[MP3_ALBUM_MAX];
    char year[MP3_YEAR_MAX];
    char genre[MP3_GENRE_MAX];
    int  track_num;
    int  track_total;
} mp3_meta_t;

/* 0 = MP3 válido; -1 = no se encontró ningún frame MP3; -2 = fichero inválido. */
int mp3_meta_parse(FILE *f, mp3_meta_t *m);

/* Byte de audio más cercano al tiempo pedido (0..duration_ms). */
uint32_t mp3_meta_seek_offset(const mp3_meta_t *m, uint32_t target_ms);

/* Tiempo estimado correspondiente a un byte de audio (para recolocar el reloj
 * después de un seek que cae entre frames). */
uint32_t mp3_meta_seek_time_ms(const mp3_meta_t *m, uint32_t byte_offset);

/* Nombre del género ID3v1 (0..147) o NULL. */
const char *mp3_genre_name(int id);
