#include "player.h"
#include <string.h>
#include <stdio.h>
static player_status_t g_st;
static const char *g_q[] = {
    "/tmp/35mp3_mock_sd/Música/01 - Amanecer en la ruta.mp3",
    "/tmp/35mp3_mock_sd/Música/02 - Carretera del sur.mp3",
    "/tmp/35mp3_mock_sd/Música/03 - Canción de prueba.mp3",
    "/tmp/35mp3_mock_sd/Música/04 - Noche de estrellas.mp3",
    "/tmp/35mp3_mock_sd/Música/05 - Vuelta a casa.mp3",
    "/tmp/35mp3_mock_sd/Música/06 - Mar y montaña.mp3",
    "/tmp/35mp3_mock_sd/Música/07 - Desierto.mp3",
    "/tmp/35mp3_mock_sd/Música/08 - Puerto.mp3",
    "/tmp/35mp3_mock_sd/Música/09 - Lluvia.mp3",
    "/tmp/35mp3_mock_sd/Música/10 - Café.mp3",
    "/tmp/35mp3_mock_sd/Música/11 - Faro.mp3",
    "/tmp/35mp3_mock_sd/Música/12 - Última canción.mp3",
};
void preview_set_status(const player_status_t *st) { g_st = *st; }
void preview_queue_reset(void) {}
void player_get_status(player_status_t *out) { *out = g_st; }
void player_play_queue(const char *const *paths, int count, int start_index) { (void)paths;(void)count;(void)start_index; }
void player_queue_start(const char *const *paths, int count, int start_index, bool autoplay) { (void)paths;(void)count;(void)start_index;(void)autoplay; }
void player_play_index(int index) { (void)index; }
void player_play_pause(void) {}
void player_next(void) {}
void player_prev(void) {}
void player_stop(void) {}
void player_seek_ms(uint32_t ms) { (void)ms; }
void player_set_shuffle(bool sh) { g_st.shuffle = sh; }
void player_set_repeat(player_repeat_t r) { g_st.repeat = (uint8_t)r; }
void player_set_volume(uint8_t v) { (void)v; }
void player_set_fade(bool fade) { (void)fade; }
uint8_t player_get_volume(void) { return 70; }
int player_queue_count(void) { return 12; }
uint32_t player_queue_generation(void) { return 7; }
bool player_queue_item(int index, char *out, size_t outsz) {
    if (index < 0 || index >= 12) return false;
    snprintf(out, outsz, "%s", g_q[index]);
    return true;
}
