#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include "lvgl.h"
#include "ui/ui.h"
#include "player.h"
#include "library.h"

void preview_set_status(const player_status_t *st);

#define W 480
#define H 320
static lv_color_t s_buf[W * H];
static uint16_t s_fb[W * H];
static lv_disp_draw_buf_t s_draw_buf;
static lv_disp_drv_t s_disp_drv;

static void flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p)
{
    for (int y = area->y1; y <= area->y2; y++) {
        for (int x = area->x1; x <= area->x2; x++) {
            s_fb[y * W + x] = color_p->full;
            color_p++;
        }
    }
    lv_disp_flush_ready(drv);
}

static void dump(const char *name)
{
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(NULL);
    char path[256];
    snprintf(path, sizeof(path), "/tmp/35mp3_host/out/%s.raw", name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror("fopen raw"); return; }
    fwrite(s_fb, 1, sizeof(s_fb), f);
    fclose(f);
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    printf("dump %s (LVGL pool: max_used=%u, used=%u, total=%u)\n", path,
           (unsigned)mon.max_used, (unsigned)mon.total_size - (unsigned)mon.free_size,
           (unsigned)mon.total_size);
}

static void pump(int n)
{
    for (int i = 0; i < n; i++) {
        lv_tick_inc(60);
        lv_timer_handler();
    }
}

int main(void)
{
    lv_init();
    lv_disp_draw_buf_init(&s_draw_buf, s_buf, NULL, W * H);
    lv_disp_drv_init(&s_disp_drv);
    s_disp_drv.hor_res = W;
    s_disp_drv.ver_res = H;
    s_disp_drv.flush_cb = flush_cb;
    s_disp_drv.draw_buf = &s_draw_buf;
    lv_disp_drv_register(&s_disp_drv);

    mp3_prefs_t prefs = { .volume = 70, .shuffle = true, .repeat = 2, .fade = true, .eq = 1 };
    library_scan_all();
    ui_init(&prefs);
    ui_splash_start(2200);
    pump(6);
    dump("splash");
    pump(40); /* deja que termine el splash */
    ui_set_sd_state(true, NULL);

    player_status_t st;
    memset(&st, 0, sizeof(st));
    st.state = PLAYER_PLAYING;
    st.shuffle = true;
    st.repeat = 2;
    st.has_track = true;
    st.cover_gen = 1;
    snprintf(st.path, sizeof(st.path), "/sdcard/Música/03 - Canción de prueba.mp3");
    snprintf(st.title, sizeof(st.title), "Canción de prueba");
    snprintf(st.artist, sizeof(st.artist), "Los del Camino");
    snprintf(st.album, sizeof(st.album), "Rutas Infinitas");
    snprintf(st.year, sizeof(st.year), "2024");
    snprintf(st.genre, sizeof(st.genre), "Rock");
    st.track_num = 3; st.track_total = 12;
    st.duration_ms = 224000;
    st.elapsed_ms = 83000;
    st.bitrate_kbps = 320;
    st.sample_rate = 44100;
    st.channels = 2;
    st.level = 64;
    st.queue_index = 2; st.queue_count = 12;
    st.queue_gen = 7;
    preview_set_status(&st);
    ui_cover_begin(1);
    uint16_t *cover = malloc(144 * 144 * 2);
    FILE *cf = fopen("/tmp/35mp3_host/cover.raw", "rb");
    if (cf) { fread(cover, 1, 144 * 144 * 2, cf); fclose(cf); }
    ui_set_cover(1, cover);
    free(cover);
    pump(10);
    dump("now_playing");

    /* Prueba de glifos cirílicos: mismo layout, etiquetas reales de la SD. */
    snprintf(st.title, sizeof(st.title), "100 Лучших Нот");
    snprintf(st.artist, sizeof(st.artist), "ПарадиSe");
    snprintf(st.album, sizeof(st.album), "100 Лучших Нот  от от ParadiSe - Vol.03");
    preview_set_status(&st);
    pump(5);
    dump("now_playing_cyrillic");

    /* Restaura los datos latinos para el resto de capturas. */
    snprintf(st.title, sizeof(st.title), "Canción de prueba");
    snprintf(st.artist, sizeof(st.artist), "Los del Camino");
    snprintf(st.album, sizeof(st.album), "Rutas Infinitas");
    preview_set_status(&st);
    pump(3);

    /* Modo streaming BLE (app del movil -> 35mp3). */
    st.state = PLAYER_STREAMING;
    st.stream_rate = 44100;
    preview_set_status(&st);
    pump(5);
    dump("streaming");
    st.state = PLAYER_PLAYING;
    st.stream_rate = 0;
    preview_set_status(&st);
    pump(3);

    ui_show_tab(1);
    pump(3);
    dump("library");

    ui_show_tab(2);
    pump(3);
    dump("queue");

    ui_set_sd_state(false,
        "No se pudo montar la tarjeta (ESP_ERR_TIMEOUT).\nComprueba que está bien insertada y en FAT32.");
    pump(2);
    dump("no_sd");

    return 0;
}
