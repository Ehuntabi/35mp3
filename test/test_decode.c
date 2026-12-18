/* Prueba de host: decodifica con libhelix usando el MISMO algoritmo de
 * llenado/seek que main/player.c y comprueba duración y seeks.
 * Compilar desde la raíz (tras `idf.py build`, que deja managed_components):
 *   gcc -O2 -w -I main -I managed_components/chmorgan__esp-libhelix-mp3/libhelix-mp3/pub \
 *       -I managed_components/chmorgan__esp-libhelix-mp3/libhelix-mp3/real \
 *       test/test_decode.c main/id3.c \
 *       managed_components/chmorgan__esp-libhelix-mp3/libhelix-mp3/{mp3dec.c,mp3tabs.c} \
 *       managed_components/chmorgan__esp-libhelix-mp3/libhelix-mp3/real/*.c \
 *       -lm -o /tmp/test_decode
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "id3.h"
#include "mp3dec.h"

#define READ_BUF_SIZE 32768

typedef struct {
    FILE *f;
    mp3_meta_t meta;
    HMP3Decoder dec;
    uint8_t *buf;
    uint8_t *ptr;
    int bytes_left;
    uint32_t file_pos;
    bool eof;
    uint64_t samples;
    uint64_t frames;
    int errors;
    uint32_t rate;
} stream_t;

static void refill(stream_t *s)
{
    if (s->eof || !s->f) return;
    if (s->bytes_left > 0) memmove(s->buf, s->ptr, (size_t)s->bytes_left);
    s->ptr = s->buf;
    size_t space = READ_BUF_SIZE - (size_t)s->bytes_left;
    size_t want = space;
    if (s->meta.audio_end > s->file_pos) {
        uint32_t left = s->meta.audio_end - s->file_pos;
        if (want > left) want = left;
    } else { s->eof = true; return; }
    size_t n = fread(s->buf + s->bytes_left, 1, want, s->f);
    if (n == 0) { s->eof = true; return; }
    s->bytes_left += (int)n;
    s->file_pos += (uint32_t)n;
    if (s->file_pos >= s->meta.audio_end) s->eof = true;
}

static int open_stream(stream_t *s, const char *path)
{
    memset(s, 0, sizeof(*s));
    s->buf = malloc(READ_BUF_SIZE);
    s->f = fopen(path, "rb");
    if (!s->f || !s->buf) return -1;
    if (mp3_meta_parse(s->f, &s->meta) != 0) return -1;
    s->dec = MP3InitDecoder();
    if (!s->dec) return -1;
    s->ptr = s->buf;
    s->bytes_left = 0;
    s->file_pos = s->meta.first_frame_offset;
    s->rate = s->meta.sample_rate;
    fseek(s->f, (long)s->file_pos, SEEK_SET);
    return 0;
}

/* Devuelve 0 al acabar, -1 error. stats/samples y frames. */
static int decode_all(stream_t *s)
{
    int16_t pcm[MAX_NCHAN * MAX_NGRAN * MAX_NSAMP];
    for (;;) {
        if (s->bytes_left < 2 * MAINBUF_SIZE && !s->eof) refill(s);
        if (s->bytes_left <= 0) {
            if (s->eof) return 0;
            continue;
        }
        int off = MP3FindSyncWord(s->ptr, s->bytes_left);
        if (off < 0) {
            if (s->eof) return 0;
            if (s->bytes_left > 1) { s->ptr += s->bytes_left - 1; s->bytes_left = 1; }
            continue;
        }
        s->ptr += off; s->bytes_left -= off;
        int err = MP3Decode(s->dec, &s->ptr, &s->bytes_left, pcm, 0);
        if (err != 0) {
            if (err == ERR_MP3_INDATA_UNDERFLOW) { if (s->eof) return 0; continue; }
            if (err == ERR_MP3_MAINDATA_UNDERFLOW) continue;
            if (s->bytes_left > 0) { s->ptr++; s->bytes_left--; }
            if (++s->errors > 300) return -1;
            continue;
        }
        s->errors = 0;
        MP3FrameInfo info;
        MP3GetLastFrameInfo(s->dec, &info);
        if (info.outputSamps <= 0 || info.nChans < 1 || info.nChans > 2) continue;
        s->frames++;
        s->samples += (uint64_t)(info.outputSamps / info.nChans);
    }
}

static void close_stream(stream_t *s)
{
    if (s->dec) MP3FreeDecoder(s->dec);
    if (s->f) fclose(s->f);
    free(s->buf);
}

/* Reabre en un offset de seek (como do_seek) y decodifica el resto. */
static uint64_t decode_from_offset(const char *path, uint32_t offset, uint64_t *frames)
{
    stream_t s;
    if (open_stream(&s, path) != 0) return 0;
    s.file_pos = offset;
    fseek(s.f, (long)offset, SEEK_SET);
    s.bytes_left = 0; s.ptr = s.buf; s.eof = false;
    int r = decode_all(&s);
    uint64_t samples = s.samples;
    *frames = s.frames;
    close_stream(&s);
    return r == 0 ? samples : 0;
}

int main(void)
{
    struct { const char *path; uint32_t expected_ms; } files[] = {
        {"test/samples/cover_v3.mp3", 12000},
        {"test/samples/v22.mp3", 12000},
        {"test/samples/vbr_v24.mp3", 12000},
        {"test/samples/id3v1_only.mp3", 12000},
        {"test/samples/no_tags.mp3", 12000},
    };
    int fail = 0;
    for (unsigned i = 0; i < sizeof(files)/sizeof(files[0]); i++) {
        stream_t s;
        if (open_stream(&s, files[i].path) != 0) { printf("open fail %s\n", files[i].path); fail++; continue; }
        mp3_meta_t meta = s.meta;
        int r = decode_all(&s);
        double ms = (double)s.samples * 1000.0 / (double)meta.sample_rate;
        printf("%s: r=%d frames=%llu samples=%llu dur=%.1f ms (meta %u ms)\n",
               files[i].path, r, (unsigned long long)s.frames,
               (unsigned long long)s.samples, ms, meta.duration_ms);
        if (r != 0) fail++;
        if (s.frames < 450 || s.frames > 470) { printf("  frames raros\n"); fail++; }
        if (ms < 11900 || ms > 12150) { printf("  duracion rara\n"); fail++; }
        /* seeks a 3, 6 y 9 s: los samples restantes deben aproximarse a
         * (duración - t) con el error de un frame o dos. */
        uint32_t targets[3] = {3000, 6000, 9000};
        for (int k = 0; k < 3; k++) {
            uint32_t off = mp3_meta_seek_offset(&meta, targets[k]);
            uint64_t fcount = 0;
            uint64_t samples = decode_from_offset(files[i].path, off, &fcount);
            double remain_ms = (double)samples * 1000.0 / (double)meta.sample_rate;
            double expect = (double)meta.duration_ms - targets[k];
            double err = remain_ms - expect;
            printf("  seek %u -> off %u, rest %.1f ms, esperado %.1f ms, err %.1f ms (%llu frames)\n",
                   targets[k], off, remain_ms, expect, err, (unsigned long long)fcount);
            if (err < -230 || err > 200) { printf("  seek impreciso\n"); fail++; }
        }
        close_stream(&s);
    }
    printf("test_decode: %s\n", fail ? "FALLOS" : "OK");
    return fail ? 1 : 0;
}
