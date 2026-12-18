/* Prueba de host del lector ID3/MP3 (sin ESP-IDF).
 * Compilar y ejecutar desde la raíz del proyecto:
 *   gcc -O2 -Wall -Wextra -I main test/test_id3.c main/id3.c -o /tmp/test_id3
 *   (cd test/samples && /tmp/test_id3)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "id3.h"

static int g_fail;
static int g_checks;

#define CHECK(cond, ...) do { \
    g_checks++; \
    if (!(cond)) { \
        g_fail++; \
        printf("FALLO %s:%d: ", __FILE__, __LINE__); \
        printf(__VA_ARGS__); \
        printf("\n"); \
    } \
} while (0)

static mp3_meta_t load_ok(const char *path)
{
    FILE *f = fopen(path, "rb");
    mp3_meta_t m;
    memset(&m, 0, sizeof(m));
    if (!f) {
        printf("no existe %s\n", path);
        g_fail++;
        return m;
    }
    int r = mp3_meta_parse(f, &m);
    fclose(f);
    CHECK(r == 0, "%s: parse devolvió %d", path, r);
    CHECK(m.valid, "%s: valid=false", path);
    return m;
}

static int read_file(const char *path, uint8_t **out, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return -1; }
    uint8_t *buf = malloc((size_t)n + 1);
    if (!buf) { fclose(f); return -1; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return -1; }
    fclose(f);
    *out = buf;
    *size = (size_t)n;
    return 0;
}

/* Construye un MP3 temporal con una etiqueta ID3v2.3 mínima (solo TIT2) y
 * devuelve los metadatos leídos. Sirve para probar codificaciones raras sin
 * añadir más ficheros de muestra al repositorio. */
static mp3_meta_t parse_v23_title(const char *path, const uint8_t *payload, size_t payload_len)
{
    mp3_meta_t m;
    memset(&m, 0, sizeof(m));
    uint8_t *audio = NULL;
    size_t audio_len = 0;
    if (read_file("no_tags.mp3", &audio, &audio_len) != 0) {
        printf("no se pudo leer no_tags.mp3\n");
        g_fail++;
        return m;
    }
    size_t tag_len = 10 + payload_len;
    uint8_t tag[10] = {
        'I', 'D', '3', 3, 0, 0,
        (uint8_t)((tag_len >> 21) & 0x7F), (uint8_t)((tag_len >> 14) & 0x7F),
        (uint8_t)((tag_len >> 7) & 0x7F), (uint8_t)(tag_len & 0x7F),
    };
    uint8_t frame[10] = {
        'T', 'I', 'T', '2',
        (uint8_t)((payload_len >> 24) & 0xFF), (uint8_t)((payload_len >> 16) & 0xFF),
        (uint8_t)((payload_len >> 8) & 0xFF), (uint8_t)(payload_len & 0xFF),
        0, 0,
    };
    FILE *f = fopen(path, "wb");
    if (!f) {
        printf("no se pudo crear %s\n", path);
        g_fail++;
        free(audio);
        return m;
    }
    fwrite(tag, 1, sizeof(tag), f);
    fwrite(frame, 1, sizeof(frame), f);
    fwrite(payload, 1, payload_len, f);
    fwrite(audio, 1, audio_len, f);
    fclose(f);
    free(audio);

    f = fopen(path, "rb");
    if (f) {
        int r = mp3_meta_parse(f, &m);
        fclose(f);
        CHECK(r == 0, "%s: parse devolvió %d", path, r);
        CHECK(m.valid, "%s: valid=false", path);
    } else {
        CHECK(0, "no se pudo abrir %s", path);
    }
    return m;
}

static void check_cover(const char *label, const mp3_meta_t *m, FILE *f,
                        const char *cover_path)
{
    CHECK(m->has_cover, "%s: sin portada", label);
    CHECK(m->cover_offset > 0 && m->cover_offset < m->audio_start,
          "%s: offset portada %u fuera de la etiqueta (audio_start=%u)",
          label, m->cover_offset, m->audio_start);
    CHECK(m->cover_size > 100, "%s: portada demasiado pequeña (%u)",
          label, m->cover_size);
    uint8_t *jpeg = NULL;
    size_t jsize = 0;
    if (read_file(cover_path, &jpeg, &jsize) != 0) {
        CHECK(0, "no se pudo leer %s", cover_path);
        return;
    }
    CHECK(m->cover_size == jsize, "%s: tamaño portada %u != %zu",
          label, m->cover_size, jsize);
    if (m->cover_size == jsize) {
        uint8_t *buf = malloc(jsize);
        fseek(f, (long)m->cover_offset, SEEK_SET);
        size_t got = fread(buf, 1, jsize, f);
        CHECK(got == jsize, "%s: fread portada %zu != %zu", label, got, jsize);
        CHECK(memcmp(buf, jpeg, jsize) == 0, "%s: bytes de portada distintos", label);
        free(buf);
    }
    free(jpeg);
}

static void check_common(const char *label, const mp3_meta_t *m)
{
    CHECK(m->file_size > 1000, "%s: file_size", label);
    CHECK(m->first_frame_offset >= m->audio_start, "%s: first_frame antes del audio", label);
    CHECK(m->first_frame_offset < m->audio_end, "%s: first_frame fuera", label);
    CHECK(m->sample_rate == 44100, "%s: samplerate %u", label, m->sample_rate);
    CHECK(m->samples_per_frame == 1152, "%s: spf %u", label, m->samples_per_frame);
    CHECK(m->mpeg_version == 1, "%s: version %u", label, m->mpeg_version);
    CHECK(m->duration_ms >= 11900 && m->duration_ms <= 12100,
          "%s: duración %u ms", label, m->duration_ms);
    CHECK(m->has_xing, "%s: sin Xing", label);
    CHECK(m->xing_frames == 461, "%s: xing_frames %u", label, m->xing_frames);

    /* El seek debe quedar dentro del audio, ser monótono y el reloj inverso
     * debe volver a acercarse al tiempo pedido. */
    uint32_t prev = 0;
    for (int pct = 0; pct <= 90; pct += 10) {
        uint32_t target = (uint32_t)(((uint64_t)m->duration_ms * (uint32_t)pct) / 100ULL);
        uint32_t off = mp3_meta_seek_offset(m, target);
        CHECK(off >= m->first_frame_offset && off < m->audio_end,
              "%s: seek %u -> offset %u fuera", label, target, off);
        CHECK(off >= prev, "%s: seek no monótono %u < %u", label, off, prev);
        prev = off;
        uint32_t back = mp3_meta_seek_time_ms(m, off);
        uint32_t diff = back > target ? back - target : target - back;
        CHECK(diff <= 150, "%s: seek %u -> reloj %u (diff %u)", label, target, back, diff);
    }
}

int main(void)
{
    FILE *f;

    /* Codificación 0 declarada ISO-8859-1 pero con bytes CP1252 reales. */
    {
        const char *path = "/tmp/id3_cp1252.mp3";
        const uint8_t payload[] = {
            0, 'C', 'a', 'f', 0xE9, ' ', 0x80, ' ', 0x93, 'H', 'i', 't', 's',
            0x94, ' ', 0x85
        };
        mp3_meta_t m = parse_v23_title(path, payload, sizeof(payload));
        CHECK(strcmp(m.title, "Caf\xC3\xA9 \xE2\x82\xAC \xE2\x80\x9CHits\xE2\x80\x9D \xE2\x80\xA6") == 0,
              "cp1252 title='%s'", m.title);
        remove(path);
    }

    /* UTF-8 cirílico real (el álbum que salía como recuadros en la SD). */
    {
        const char *path = "/tmp/id3_utf8_cyr.mp3";
        const char *title = "100 \xD0\x9B\xD1\x83\xD1\x87\xD1\x88\xD0\xB8\xD1\x85 "
                            "\xD0\x9D\xD0\xBE\xD1\x82";
        uint8_t payload[1 + 64];
        payload[0] = 3;
        size_t n = strlen(title);
        memcpy(payload + 1, title, n);
        mp3_meta_t m = parse_v23_title(path, payload, 1 + n);
        CHECK(strcmp(m.title, title) == 0, "utf8 cirílico title='%s'", m.title);
        remove(path);
    }

    /* Bytes inválidos no deben acabar en U+FFFD (el LVGL lo pinta como caja). */
    {
        const char *path = "/tmp/id3_utf8_bad.mp3";
        const uint8_t payload[] = { 3, 'O', 'k', ' ', 0xFF, ' ', 'e', 'n', 'd' };
        mp3_meta_t m = parse_v23_title(path, payload, sizeof(payload));
        CHECK(strcmp(m.title, "Ok ? end") == 0, "utf8 inválido title='%s'", m.title);
        remove(path);
    }
    {
        const char *path = "/tmp/id3_utf16_bad.mp3";
        const uint8_t payload[] = {
            1, 0xFF, 0xFE, 'A', 0, 0x00, 0xD8, 'B', 0
        };
        mp3_meta_t m = parse_v23_title(path, payload, sizeof(payload));
        CHECK(strcmp(m.title, "A?B") == 0, "utf16 inválido title='%s'", m.title);
        remove(path);
    }
    {
        const char *path = "/tmp/id3_utf8_bom.mp3";
        const uint8_t payload[] = { 3, 0xEF, 0xBB, 0xBF, 'B', 'o', 'm' };
        mp3_meta_t m = parse_v23_title(path, payload, sizeof(payload));
        CHECK(strcmp(m.title, "Bom") == 0, "utf8 BOM title='%s'", m.title);
        remove(path);
    }

    /* ID3v2.3 con UTF-16, varios APIC (debe elegir el tipo 3) y Xing. */
    {
        mp3_meta_t m = load_ok("cover_v3.mp3");
        f = fopen("cover_v3.mp3", "rb");
        CHECK(strcmp(m.title, "Canción Ünicode 3") == 0, "v3 title='%s'", m.title);
        CHECK(strcmp(m.artist, "Artista Único") == 0, "v3 artist='%s'", m.artist);
        CHECK(strcmp(m.album, "Álbum Latino") == 0, "v3 album='%s'", m.album);
        CHECK(strcmp(m.year, "2024") == 0, "v3 year='%s'", m.year);
        CHECK(strcmp(m.genre, "Rock") == 0, "v3 genre='%s'", m.genre);
        CHECK(m.track_num == 5 && m.track_total == 12, "v3 track %d/%d", m.track_num, m.track_total);
        check_common("cover_v3", &m);
        check_cover("cover_v3", &m, f, "cover.jpg");
        fclose(f);
        /* La etiqueta v2.3 se lee entera: audio_start es el primer frame. */
        CHECK(m.audio_start == m.first_frame_offset, "v3 audio_start != first_frame");
    }

    /* ID3v2.4: tamaños syncsafe, TDRC y UTF-16 con BOM. */
    {
        mp3_meta_t m = load_ok("cover_v4.mp3");
        f = fopen("cover_v4.mp3", "rb");
        CHECK(strcmp(m.title, "Canción Ünicode 4") == 0, "v4 title='%s'", m.title);
        CHECK(strcmp(m.year, "2024") == 0, "v4 year='%s'", m.year);
        CHECK(strcmp(m.genre, "Rock") == 0, "v4 genre='%s'", m.genre);
        CHECK(m.track_num == 5 && m.track_total == 12, "v4 track %d/%d", m.track_num, m.track_total);
        check_common("cover_v4", &m);
        check_cover("cover_v4", &m, f, "cover.jpg");
        fclose(f);
        CHECK(m.audio_start == m.first_frame_offset, "v4 audio_start != first_frame");
    }

    /* UTF-16BE sin BOM (encoding=2). */
    {
        mp3_meta_t m = load_ok("utf16be_v24.mp3");
        CHECK(strcmp(m.title, "Título UTF16BE") == 0, "utf16be title='%s'", m.title);
        CHECK(strcmp(m.artist, "Artista BE") == 0, "utf16be artist='%s'", m.artist);
        check_common("utf16be", &m);
    }

    /* ID3v2.2: frames de 3 letras y PIC. */
    {
        mp3_meta_t m = load_ok("v22.mp3");
        f = fopen("v22.mp3", "rb");
        CHECK(strcmp(m.title, "Título V22 Ñ") == 0, "v22 title='%s'", m.title);
        CHECK(strcmp(m.artist, "Artista v2.2") == 0, "v22 artist='%s'", m.artist);
        CHECK(strcmp(m.album, "Álbum v2.2") == 0, "v22 album='%s'", m.album);
        CHECK(strcmp(m.year, "2001") == 0, "v22 year='%s'", m.year);
        CHECK(strcmp(m.genre, "Alternative") == 0, "v22 genre='%s'", m.genre);
        CHECK(m.track_num == 4 && m.track_total == 9, "v22 track %d/%d", m.track_num, m.track_total);
        check_common("v22", &m);
        check_cover("v22", &m, f, "cover.jpg");
        fclose(f);
    }

    /* ID3v1 solo. */
    {
        mp3_meta_t m = load_ok("id3v1_only.mp3");
        CHECK(strcmp(m.title, "Canción Uno") == 0, "v1 title='%s'", m.title);
        CHECK(strcmp(m.artist, "Artista Ñ") == 0, "v1 artist='%s'", m.artist);
        CHECK(strcmp(m.album, "Álbum V1") == 0, "v1 album='%s'", m.album);
        CHECK(strcmp(m.year, "1999") == 0, "v1 year='%s'", m.year);
        CHECK(strcmp(m.genre, "Rock") == 0, "v1 genre='%s'", m.genre);
        CHECK(m.track_num == 7, "v1 track %d", m.track_num);
        CHECK(m.audio_start == 0, "v1 audio_start %u", m.audio_start);
        CHECK(m.audio_end == m.file_size - 128, "v1 audio_end %u file %u", m.audio_end, m.file_size);
        check_common("id3v1", &m);
    }

    /* Sin etiquetas. */
    {
        mp3_meta_t m = load_ok("no_tags.mp3");
        CHECK(m.title[0] == '\0' && m.artist[0] == '\0', "no_tags debería ir sin texto");
        CHECK(!m.has_cover, "no_tags con portada");
        check_common("no_tags", &m);
    }

    /* APEv2 al final: no debe entrar en el audio ni falsear la duración. */
    {
        mp3_meta_t m = load_ok("apev2.mp3");
        CHECK(m.file_size == 193186, "ape file_size %u", m.file_size);
        CHECK(m.audio_end == 193096, "ape audio_end %u", m.audio_end);
        check_common("apev2", &m);
    }

    /* VBR real (Info/Xing "Xing"). */
    {
        mp3_meta_t m = load_ok("vbr_v24.mp3");
        CHECK(strcmp(m.title, "VBR Song") == 0, "vbr title='%s'", m.title);
        CHECK(m.vbr, "vbr flag");
        CHECK(m.xing_bytes == 48804, "vbr xing_bytes %u", m.xing_bytes);
        CHECK(m.has_toc, "vbr toc");
        check_common("vbr", &m);
        CHECK(m.bitrate_kbps > 20 && m.bitrate_kbps < 128, "vbr avg bitrate %u", m.bitrate_kbps);
    }

    /* Géneros. */
    CHECK(strcmp(mp3_genre_name(17), "Rock") == 0, "genre 17");
    CHECK(mp3_genre_name(148) == NULL, "genre 148");

    /* Un fichero sin frames MP3: no debe colgarse. */
    {
        const char *bad = "/tmp/id3_bad.mp3";
        FILE *b = fopen(bad, "wb");
        if (b) {
            fwrite("ID3\x03\x00\x00\x00\x00\x00\x00basura", 1, 20, b);
            fclose(b);
            b = fopen(bad, "rb");
            mp3_meta_t m;
            int r = mp3_meta_parse(b, &m);
            fclose(b);
            remove(bad);
            CHECK(r == -1, "fichero basura devolvió %d", r);
        }
    }

    printf("%d comprobaciones, %d fallos\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
