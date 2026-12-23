/* Pruebas de host del decodificador IMA ADPCM y del parser de control BLE. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "adpcm.h"
#include "ble_proto.h"

static int fallos;

static const int8_t idx_tab[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8,
};
static const int16_t step_tab[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41,
    45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190,
    209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724,
    796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,
    2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132,
    7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
    20350, 22385, 24623, 27086, 29794, 32767,
};

typedef struct {
    int32_t pred;
    int32_t idx;
} enc_t;

static uint8_t enc_nibble(enc_t *e, int16_t sample)
{
    int32_t step = step_tab[e->idx];
    int32_t diff = (int32_t)sample - e->pred;
    uint8_t code = 0;
    if (diff < 0) {
        code = 8;
        diff = -diff;
    }
    if (diff >= step) {
        code |= 4;
        diff -= step;
    }
    if (diff >= (step >> 1)) {
        code |= 2;
        diff -= step >> 1;
    }
    if (diff >= (step >> 2)) {
        code |= 1;
    }
    int32_t d = step >> 3;
    if (code & 1) d += step >> 2;
    if (code & 2) d += step >> 1;
    if (code & 4) d += step;
    if (code & 8) e->pred -= d;
    else e->pred += d;
    if (e->pred > 32767) e->pred = 32767;
    if (e->pred < -32768) e->pred = -32768;
    e->idx += idx_tab[code & 7];
    if (e->idx < 0) e->idx = 0;
    if (e->idx > 88) e->idx = 88;
    return code & 0x0F;
}

/* Codifica un flujo PCM mono: cabecera de 4 bytes y despues nibbles (bajo
 * primero). Devuelve los bytes escritos (puede ser *out_len - 1 si el numero
 * de muestras no es par: se rellena con un nibble 0). */
static size_t encode_stream(const int16_t *pcm, int n, uint8_t *out, size_t cap)
{
    if (n <= 0 || cap < 4) return 0;
    enc_t e = { .pred = pcm[0], .idx = 0 };
    out[0] = (uint8_t)((uint16_t)pcm[0] & 0xFF);
    out[1] = (uint8_t)(((uint16_t)pcm[0] >> 8) & 0xFF);
    out[2] = 0;
    out[3] = 0;
    size_t pos = 4;
    int i = 1;
    while (i < n && pos < cap) {
        uint8_t lo = enc_nibble(&e, pcm[i++]);
        uint8_t hi = 0;
        if (i < n) hi = enc_nibble(&e, pcm[i++]);
        out[pos++] = (uint8_t)(lo | (hi << 4));
    }
    return pos;
}

static void check(int cond, const char *msg)
{
    if (!cond) {
        printf("FALLO: %s\n", msg);
        fallos++;
    }
}

static void test_roundtrip(void)
{
    const int rate = 44100;
    const int n = 44101; /* 1 s (impar: sin relleno de nibble) */
    int16_t *pcm = malloc((size_t)n * sizeof(int16_t));
    int16_t *dec = malloc((size_t)(2 * n + 8) * sizeof(int16_t));
    uint8_t *enc = malloc((size_t)(4 + n));
    for (int i = 0; i < n; i++) {
        double t = (double)i / rate;
        pcm[i] = (int16_t)(18000.0 * sin(2.0 * M_PI * 440.0 * t) +
                           4000.0 * sin(2.0 * M_PI * 1370.0 * t));
    }
    size_t nenc = encode_stream(pcm, n, enc, (size_t)(4 + n));
    adpcm_dec_t d;
    adpcm_dec_init(&d);
    int frames = adpcm_dec_feed(&d, enc, nenc, dec, 2 * n + 8);
    check(frames == n, "roundtrip: numero de muestras");
    double sig = 0, err = 0;
    int maxerr = 0;
    for (int i = 0; i < n && i < frames; i++) {
        double s = pcm[i];
        double e = (double)pcm[i] - dec[i];
        sig += s * s;
        err += e * e;
        if (abs((int)e) > maxerr) maxerr = abs((int)e);
    }
    double snr = sig > 0 ? 10.0 * log10(sig / (err + 1e-9)) : 0;
    printf("  ADPCM 44.1 kHz: %d bytes, %d muestras, SNR %.1f dB, error max %d\n",
           (int)nenc, frames, snr, maxerr);
    check(snr > 15.0, "roundtrip: SNR > 15 dB");
    check(maxerr < 12000, "roundtrip: error maximo razonable");

    /* Mismos bytes troceados de mil formas: el resultado debe ser identico. */
    static const int chunks[] = {1, 2, 3, 4, 5, 7, 16, 64, 333, 512};
    for (size_t c = 0; c < sizeof(chunks) / sizeof(chunks[0]); c++) {
        int16_t *out = calloc((size_t)(2 * n + 8), sizeof(int16_t));
        adpcm_dec_t dd;
        adpcm_dec_init(&dd);
        size_t off = 0;
        int total = 0;
        int step = chunks[c];
        while (off < nenc) {
            int take = (int)((nenc - off) < (size_t)step ? (nenc - off) : (size_t)step);
            /* El buffer de salida es grande; pasamos el trozo y comprobamos
             * que el decodificador consume todos los bytes. */
            total += adpcm_dec_feed(&dd, enc + off, (size_t)take, out + total,
                                    (2 * n + 8) - total);
            off += (size_t)take;
        }
        check(total == frames, "troceado: mismo numero de muestras");
        check(total == frames && memcmp(out, dec, (size_t)frames * sizeof(int16_t)) == 0,
              "troceado: mismas muestras");
        free(out);
    }

    free(pcm);
    free(dec);
    free(enc);
}

static void test_silence_and_header(void)
{
    adpcm_dec_t d;
    adpcm_dec_init(&d);
    int16_t out[16];
    /* Silencio: cabecera 0,0,0,0 y nibbles 0 -> todo cero. */
    uint8_t sil[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    int n = adpcm_dec_feed(&d, sil, sizeof(sil), out, 16);
    check(n == 1 + 2 * 2, "silencio: 5 muestras");
    for (int i = 0; i < n; i++) check(out[i] == 0, "silencio: muestra 0");

    /* Indice de paso fuera de rango: se recorta a 88 sin desbordar. */
    uint8_t bad[] = {0xFF, 0x7F, 0xFE, 0x00, 0xFF, 0xFF};
    adpcm_dec_init(&d);
    n = adpcm_dec_feed(&d, bad, sizeof(bad), out, 16);
    check(n == 5, "indice alto: 5 muestras");
    check(out[0] == 32767, "indice alto: predictor 0x7FFF");
    check(d.step_index <= 88 && d.step_index >= 0, "indice alto: recortado");

    /* Troceo de la cabecera en llamadas de 1 byte. */
    uint8_t stream[10];
    int16_t src[13];
    for (int i = 0; i < 13; i++) src[i] = (int16_t)(i * 1000 - 6000);
    size_t len = encode_stream(src, 13, stream, sizeof(stream));
    adpcm_dec_init(&d);
    int total = 0, fed = 0;
    for (size_t i = 0; i < len; i++) {
        total += adpcm_dec_feed(&d, stream + i, 1, out + total, 16);
        fed++;
    }
    check(fed == (int)len, "cabecera troceada: bytes");
    check(total == 13, "cabecera troceada: 13 muestras");
}

static void test_proto(void)
{
    ble_ctrl_msg_t m;
    uint8_t start44[] = {BLE_CTRL_OP_START, BLE_CODEC_IMA_ADPCM,
                         0x44, 0xAC, 0x00, 0x00};
    check(ble_proto_parse_ctrl(start44, sizeof(start44), &m) == BLE_CTRL_PARSE_OK,
          "proto: START 44100");
    check(m.op == BLE_CTRL_START && m.rate == 44100, "proto: START 44100 valor");
    uint8_t start48[] = {BLE_CTRL_OP_START, BLE_CODEC_IMA_ADPCM,
                         0x80, 0xBB, 0x00, 0x00};
    check(ble_proto_parse_ctrl(start48, sizeof(start48), &m) == BLE_CTRL_PARSE_OK,
          "proto: START 48000");
    check(m.op == BLE_CTRL_START && m.rate == 48000, "proto: START 48000 valor");
    uint8_t stop[] = {BLE_CTRL_OP_STOP};
    check(ble_proto_parse_ctrl(stop, 1, &m) == BLE_CTRL_PARSE_OK &&
          m.op == BLE_CTRL_STOP, "proto: STOP");
    uint8_t bad_rate[] = {BLE_CTRL_OP_START, BLE_CODEC_IMA_ADPCM,
                          0x00, 0x00, 0x00, 0x00};
    check(ble_proto_parse_ctrl(bad_rate, sizeof(bad_rate), &m) == BLE_CTRL_PARSE_INVALID,
          "proto: rate 0 invalida");
    uint8_t bad_codec[] = {BLE_CTRL_OP_START, 2, 0x44, 0xAC, 0x00, 0x00};
    check(ble_proto_parse_ctrl(bad_codec, sizeof(bad_codec), &m) == BLE_CTRL_PARSE_INVALID,
          "proto: codec invalido");
    uint8_t short_start[] = {BLE_CTRL_OP_START, BLE_CODEC_IMA_ADPCM, 0x44, 0xAC};
    check(ble_proto_parse_ctrl(short_start, sizeof(short_start), &m) == BLE_CTRL_PARSE_INVALID,
          "proto: START corto");
    uint8_t extra_stop[] = {BLE_CTRL_OP_STOP, 0};
    check(ble_proto_parse_ctrl(extra_stop, 2, &m) == BLE_CTRL_PARSE_INVALID,
          "proto: STOP con bytes de mas");
    check(ble_proto_parse_ctrl(NULL, 0, &m) == BLE_CTRL_PARSE_INVALID, "proto: vacio");
}

int main(void)
{
    printf("== test_adpcm / ble_proto ==\n");
    test_roundtrip();
    test_silence_and_header();
    test_proto();
    if (fallos) {
        printf("test_adpcm: %d FALLOS\n", fallos);
        return 1;
    }
    printf("test_adpcm: OK\n");
    return 0;
}
