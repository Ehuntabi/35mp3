#include "adpcm.h"

#include <string.h>

/* Tablas IMA ADPCM estandar (DVI/IMA, 4 bits). */
static const int8_t s_index_table[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8,
};

static const int16_t s_step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41,
    45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190,
    209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724,
    796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,
    2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132,
    7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
    20350, 22385, 24623, 27086, 29794, 32767,
};

void adpcm_dec_init(adpcm_dec_t *d)
{
    if (!d) return;
    memset(d, 0, sizeof(*d));
}

static int16_t decode_nibble(adpcm_dec_t *d, uint8_t nibble)
{
    int32_t step = s_step_table[d->step_index];
    int32_t diff = step >> 3;
    if (nibble & 1) diff += step >> 2;
    if (nibble & 2) diff += step >> 1;
    if (nibble & 4) diff += step;
    if (nibble & 8) d->pred -= diff;
    else d->pred += diff;
    if (d->pred > 32767) d->pred = 32767;
    if (d->pred < -32768) d->pred = -32768;
    d->step_index += s_index_table[nibble & 7];
    if (d->step_index < 0) d->step_index = 0;
    if (d->step_index > 88) d->step_index = 88;
    return (int16_t)d->pred;
}

int adpcm_dec_feed(adpcm_dec_t *d, const uint8_t *in, size_t n,
                   int16_t *out, int out_cap)
{
    if (!d || !in || !out || out_cap <= 0) return 0;
    int frames = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = in[i];
        if (!d->hdr_ok) {
            d->hdr[d->hdr_n++] = b;
            if (d->hdr_n == ADPCM_HEADER_LEN) {
                int32_t pred = (int32_t)(int16_t)((uint16_t)d->hdr[0] |
                                                  ((uint16_t)d->hdr[1] << 8));
                int32_t idx = d->hdr[2];
                if (idx > 88) idx = 88;
                d->pred = pred;
                d->step_index = idx;
                d->hdr_ok = true;
                if (frames < out_cap) out[frames++] = (int16_t)pred;
                else return frames;
            }
            continue;
        }
        if (frames + 2 > out_cap) break;
        out[frames++] = decode_nibble(d, b & 0x0F);
        out[frames++] = decode_nibble(d, (b >> 4) & 0x0F);
    }
    return frames;
}
