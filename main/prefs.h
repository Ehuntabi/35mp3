#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint8_t volume;    /* 0..100 */
    bool shuffle;
    uint8_t repeat;    /* 0 off, 1 all, 2 one */
    bool fade;         /* crossfade de 2 s entre pistas */
    uint8_t eq;        /* 0 = Plano, 1 = Altavoz (ver eq.h) */
} mp3_prefs_t;

void prefs_load(mp3_prefs_t *p);
void prefs_save(const mp3_prefs_t *p);
