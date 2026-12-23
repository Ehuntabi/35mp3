#include "eq.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct {
    float b0, b1, b2, a1, a2; /* normalizados por a0 */
} biquad_coef_t;

static biquad_coef_t hp_coef(float f0, float q, float fs)
{
    float w0 = 2.0f * (float)M_PI * f0 / fs;
    float c = cosf(w0);
    float alpha = sinf(w0) / (2.0f * q);
    float a0 = 1.0f + alpha;
    biquad_coef_t k = {
        .b0 = ((1.0f + c) * 0.5f) / a0,
        .b1 = -(1.0f + c) / a0,
        .b2 = ((1.0f + c) * 0.5f) / a0,
        .a1 = (-2.0f * c) / a0,
        .a2 = (1.0f - alpha) / a0,
    };
    return k;
}

static biquad_coef_t peak_coef(float f0, float q, float gain_db, float fs)
{
    float A = powf(10.0f, gain_db / 40.0f);
    float w0 = 2.0f * (float)M_PI * f0 / fs;
    float c = cosf(w0);
    float alpha = sinf(w0) / (2.0f * q);
    float a0 = 1.0f + alpha / A;
    biquad_coef_t k = {
        .b0 = (1.0f + alpha * A) / a0,
        .b1 = (-2.0f * c) / a0,
        .b2 = (1.0f - alpha * A) / a0,
        .a1 = (-2.0f * c) / a0,
        .a2 = (1.0f - alpha / A) / a0,
    };
    return k;
}

static void set_coef(eq_biquad_t *b, biquad_coef_t k)
{
    b->b0 = k.b0;
    b->b1 = k.b1;
    b->b2 = k.b2;
    b->a1 = k.a1;
    b->a2 = k.a2;
}

static float clamp_f0(float f0, float fs)
{
    float max = fs * 0.45f;
    return f0 > max ? max : f0;
}

void eq_configure(eq_state_t *s, int mode, uint32_t sample_rate)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    if (sample_rate < 8000) sample_rate = 8000;
    float fs = (float)sample_rate;
    if (mode != EQ_MODE_ALTAVOZ) {
        s->enabled = false;
        s->trim = 1.0f;
        return;
    }
    set_coef(&s->hp, hp_coef(clamp_f0(170.0f, fs), 0.7071f, fs));
    set_coef(&s->p1, peak_coef(clamp_f0(1400.0f, fs), 1.0f, 3.0f, fs));
    set_coef(&s->p2, peak_coef(clamp_f0(4600.0f, fs), 1.2f, -8.0f, fs));
    s->trim = powf(10.0f, -1.5f / 20.0f);
    s->enabled = true;
}

void eq_reset(eq_state_t *s)
{
    if (!s) return;
    s->hp.z1 = s->hp.z2 = 0.0f;
    s->p1.z1 = s->p1.z2 = 0.0f;
    s->p2.z1 = s->p2.z2 = 0.0f;
}

static float bq(eq_biquad_t *b, float x)
{
    float y = b->b0 * x + b->z1;
    b->z1 = b->b1 * x - b->a1 * y + b->z2;
    b->z2 = b->b2 * x - b->a2 * y;
    return y;
}

float eq_process(eq_state_t *s, float x)
{
    if (!s || !s->enabled) return x;
    float y = bq(&s->hp, x);
    y = bq(&s->p1, y);
    y = bq(&s->p2, y);
    y *= s->trim;
    if (y > 32767.0f) y = 32767.0f;
    if (y < -32768.0f) y = -32768.0f;
    return y;
}
