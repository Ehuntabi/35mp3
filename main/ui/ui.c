#include "ui.h"
#include "player.h"
#include "ble_stream.h"
#include "ble_proto.h"
#include "audio.h"
#include "sd_card.h"
#include "library.h"
#include "esp_random.h"
#include "fonts/ui_fonts.h"

LV_IMG_DECLARE(splash_logo_3_5);
#include "esp_bsp.h"
#include "display.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_err.h"
#include "lvgl.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <strings.h>
#include <stdint.h>
#include <stdatomic.h>
#include <dirent.h>
#include <sys/stat.h>

static const char *TAG = "UI";

/* ───────────────────────── paleta ───────────────────────── */
#define C_BG_TOP      0x060B14
#define C_BG_BOT      0x0E1A2C
#define C_TOPBAR      0x090F1B
#define C_CARD        0x111C2E
#define C_CARD_BOT    0x0D1626
#define C_CARD_BORDER 0x1E2D44
#define C_PANEL       0x121E30
#define C_PANEL_BORDER 0x22344F
#define C_ROW         0x121E30
#define C_ROW_PRESS   0x1B2C43
#define C_ROW_ACTIVE  0x12313A
#define C_TEXT        0xF3F7FD
#define C_TEXT_SOFT   0xB6C5DA
#define C_TEXT_DIM    0x74849B
#define C_ACCENT      0x35D0BA
#define C_ACCENT2     0x5AA9FF
#define C_VIOLET      0x8B7BFF
#define C_AMBER       0xF2B84B
#define C_ERROR       0xFF6B7A
#define C_PAUSE       0xFFC857

#define UI_W 480
#define UI_H 320
#define TOPBAR_H 38
#define TAB_NOW 0
#define TAB_LIB 1
#define TAB_QUEUE 2
#define LIB_MAX 96
#define QUEUE_VIEW 64

typedef struct {
    char path[PLAYER_PATH_MAX];
    char name[96];
    bool is_dir;
} lib_entry_t;

/* ───────────────────────── state ───────────────────────── */
static lv_obj_t *s_scr;
static lv_obj_t *s_topbar;
static lv_obj_t *s_tab_btn[3];
static lv_obj_t *s_tab_lbl[3];
static lv_obj_t *s_sd_icon;
static lv_obj_t *s_eq_btn;
static lv_obj_t *s_eq_lbl;
static lv_obj_t *s_page[3];
static int s_active_tab = TAB_NOW;

static mp3_prefs_t s_prefs;
static uint8_t s_last_volume = 70;

/* Now playing */
static lv_obj_t *s_cover_box;
static lv_obj_t *s_cover_img;
static lv_obj_t *s_cover_placeholder;
static uint16_t *s_cover_buf;
static lv_img_dsc_t s_cover_dsc;
static _Atomic uint32_t s_cover_gen;

static lv_obj_t *s_hdr_lbl;
static lv_obj_t *s_pos_lbl;
static lv_obj_t *s_title_lbl;
static lv_obj_t *s_artist_lbl;
static lv_obj_t *s_album_lbl;
static lv_obj_t *s_err_lbl;
static lv_obj_t *s_chip_year;
static lv_obj_t *s_chip_genre;
static lv_obj_t *s_time_cur;
static lv_obj_t *s_time_total;
static lv_obj_t *s_lbl_play;
static lv_obj_t *s_lbl_shuffle;
static lv_obj_t *s_lbl_repeat;
static lv_obj_t *s_lbl_repeat1;
static lv_obj_t *s_btn_shuffle;
static lv_obj_t *s_btn_repeat;
static lv_obj_t *s_btn_fade;
static lv_obj_t *s_lbl_fade;
static lv_obj_t *s_vol_icon;
static lv_obj_t *s_vol_pct;
static lv_obj_t *s_bitrate_lbl;

static uint32_t s_slider_hold_until;
static player_status_t s_ui_st;
static bool s_stream_view;
static bool s_cover_pending_show;

typedef struct {
    lv_obj_t *input;
    lv_obj_t *track;
    lv_obj_t *ind;
    lv_obj_t *knob;
    int x0;
    int y0;
    int w;
    int knob_size;
    int max;
} cslider_t;

static cslider_t s_prog_slider;
static cslider_t s_vol_slider;

/* Library */
static lib_entry_t *s_lib_entries;
static int s_lib_count;
static int s_lib_dirs;
static int s_lib_tracks;
static bool s_lib_truncated;
static char s_cur_dir[PLAYER_PATH_MAX];
static bool s_sd_mounted;
static lv_obj_t *s_lib_path_lbl;
static lv_obj_t *s_lib_meta_l;
static lv_obj_t *s_lib_meta_r;
static lv_obj_t *s_lib_list;
static lv_obj_t *s_lib_playall;
static lv_obj_t *s_lib_back;

/* Queue */
static lv_obj_t *s_queue_list;
static lv_obj_t *s_queue_meta_r;
static lv_obj_t *s_queue_empty;
static uint32_t s_queue_seen_gen;
static int s_queue_seen_index = -2;

/* Overlay sin tarjeta */
static lv_obj_t *s_overlay;
static lv_obj_t *s_overlay_detail;

/* Splash de arranque (furgoneta + ambiente musical) */
#define SPLASH_BARS 9
static lv_obj_t *s_splash;
static lv_obj_t *s_splash_bars[SPLASH_BARS];
static lv_timer_t *s_splash_anim_timer;
static lv_obj_t *s_splash_img;

/* Reposo: a los 60 s sin tocar la pantalla se baja la retroiluminación. El
 * primer toque solo enciende (el overlay tapa los controles) para que el toque
 * de despertar no pulse play/pausa por accidente. */
static lv_obj_t *s_dim_overlay;
static bool s_screen_dimmed;

/* ───────────────────────── helpers ───────────────────────── */
static lv_color_t col(uint32_t hex) { return lv_color_hex(hex); }

/* Estilos compartidos: las listas pueden tener 96 filas y cada fila lleva
 * 4 objetos. Si cada objeto guardara sus propiedades de estilo locales, solo
 * las filas ocuparían >150 KB de RAM interna. Con estilos compartidos cada
 * objeto es solo su estructura (56-104 B). */
typedef struct {
    const lv_font_t *font;
    uint32_t color;
    bool used;
    lv_style_t style;
} label_style_cache_t;

static label_style_cache_t s_label_styles[64];

static lv_style_t *label_style_for(const lv_font_t *font, uint32_t color)
{
    for (int i = 0; i < (int)(sizeof(s_label_styles) / sizeof(s_label_styles[0])); i++) {
        if (s_label_styles[i].used) {
            if (s_label_styles[i].font == font && s_label_styles[i].color == color) {
                return &s_label_styles[i].style;
            }
        } else {
            s_label_styles[i].used = true;
            s_label_styles[i].font = font;
            s_label_styles[i].color = color;
            lv_style_init(&s_label_styles[i].style);
            lv_style_set_text_font(&s_label_styles[i].style, font);
            lv_style_set_text_color(&s_label_styles[i].style, col(color));
            return &s_label_styles[i].style;
        }
    }
    return NULL;
}

static lv_style_t s_st_row;
static lv_style_t s_st_row_pressed;
static lv_style_t s_st_row_active;
static lv_style_t s_st_row_active_pressed;

static void row_style_init_one(lv_style_t *st, uint32_t bg, bool border,
                               uint32_t border_color)
{
    lv_style_init(st);
    lv_style_set_bg_color(st, col(bg));
    lv_style_set_bg_opa(st, LV_OPA_COVER);
    lv_style_set_radius(st, 10);
    lv_style_set_pad_all(st, 0);
    lv_style_set_border_width(st, border ? 1 : 0);
    if (border) lv_style_set_border_color(st, col(border_color));
    lv_style_set_shadow_width(st, 0);
    lv_style_set_outline_width(st, 0);
}

static void row_styles_init(void)
{
    row_style_init_one(&s_st_row, C_ROW, false, 0);
    row_style_init_one(&s_st_row_pressed, C_ROW_PRESS, false, 0);
    row_style_init_one(&s_st_row_active, C_ROW_ACTIVE, true, C_ACCENT);
    row_style_init_one(&s_st_row_active_pressed, C_ROW_PRESS, true, C_ACCENT);
}

static lv_obj_t *make_row(lv_obj_t *parent, int x, int y, int w, int h, bool active)
{
    lv_obj_t *row = lv_btn_create(parent);
    lv_obj_set_pos(row, x, y);
    lv_obj_set_size(row, w, h);
    lv_obj_add_style(row, active ? &s_st_row_active : &s_st_row, 0);
    lv_obj_add_style(row, active ? &s_st_row_active_pressed : &s_st_row_pressed,
                     LV_STATE_PRESSED);
    return row;
}

static void set_label_text(lv_obj_t *lbl, const char *text)
{
    if (!lbl || !text) return;
    const char *cur = lv_label_get_text(lbl);
    if (!cur || strcmp(cur, text) != 0) {
        lv_label_set_text(lbl, text);
    }
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *text, const lv_font_t *font,
                            uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text ? text : "");
    lv_style_t *st = label_style_for(font, color);
    if (st) {
        lv_obj_add_style(l, st, 0);
    } else {
        lv_obj_set_style_text_font(l, font, 0);
        lv_obj_set_style_text_color(l, col(color), 0);
    }
    lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}

static lv_obj_t *make_obj(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *make_btn(lv_obj_t *parent, int x, int y, int w, int h, int radius)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_set_style_radius(b, radius, 0);
    lv_obj_set_style_bg_color(b, col(C_ROW), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_outline_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, col(0xFFFFFF), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_10, LV_STATE_PRESSED);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    return b;
}

static lv_obj_t *icon_btn(lv_obj_t *parent, int x, int y, int w, int h,
                          const char *icon, const lv_font_t *font, uint32_t color,
                          lv_obj_t **lbl_out)
{
    lv_obj_t *b = make_btn(parent, x, y, w, h, LV_RADIUS_CIRCLE);
    lv_obj_t *l = make_label(b, icon, font, color);
    lv_obj_center(l);
    if (lbl_out) *lbl_out = l;
    return b;
}

static void set_action_btn_style(lv_obj_t *btn, bool active, uint32_t active_color)
{
    if (!btn) return;
    if (active) {
        lv_obj_set_style_bg_color(btn, col(active_color), 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_20, 0);
    } else {
        lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    }
}

static void set_icon_btn_active(lv_obj_t *btn, lv_obj_t *lbl, bool active,
                                uint32_t active_color, uint32_t inactive_color)
{
    set_action_btn_style(btn, active, active_color);
    if (lbl) lv_obj_set_style_text_color(lbl, col(active ? active_color : inactive_color), 0);
}

static void fmt_time(uint32_t ms, char *buf, size_t n)
{
    uint32_t s = ms / 1000;
    uint32_t h = s / 3600;
    uint32_t m = (s / 60) % 60;
    uint32_t sec = s % 60;
    if (h > 0) snprintf(buf, n, "%lu:%02lu:%02lu", (unsigned long)h,
                        (unsigned long)m, (unsigned long)sec);
    else snprintf(buf, n, "%lu:%02lu", (unsigned long)m, (unsigned long)sec);
}

static void fmt_space(uint64_t bytes, char *buf, size_t n)
{
    uint64_t mb = bytes / (1024ULL * 1024ULL);
    if (mb >= 1024) {
        uint64_t gb10 = (bytes * 10ULL) / (1024ULL * 1024ULL * 1024ULL);
        snprintf(buf, n, "%lu,%lu GB libres", (unsigned long)(gb10 / 10),
                 (unsigned long)(gb10 % 10));
    } else {
        snprintf(buf, n, "%lu MB libres", (unsigned long)mb);
    }
}

static const char *base_name(const char *path)
{
    const char *b = strrchr(path, '/');
    return b ? b + 1 : path;
}

static void name_no_ext(const char *path, char *out, size_t outsz)
{
    const char *b = base_name(path);
    size_t len = strlen(b);
    if (len > 4 && b[len - 4] == '.' &&
        (b[len - 3] | 0x20) == 'm' && (b[len - 2] | 0x20) == 'p' &&
        (b[len - 1] | 0x20) == '3') {
        len -= 4;
    }
    if (len >= outsz) len = outsz - 1;
    memcpy(out, b, len);
    out[len] = '\0';
}

static bool has_mp3_ext(const char *name)
{
    size_t len = strlen(name);
    return len > 4 && name[len - 4] == '.' &&
           (name[len - 3] | 0x20) == 'm' && (name[len - 2] | 0x20) == 'p' &&
           (name[len - 1] | 0x20) == '3';
}

/* ───────────────────────── sliders personalizados ───────────────────────── */

static void cslider_update_visual(cslider_t *s, int value)
{
    if (!s->ind || !s->knob) return;
    if (value < 0) value = 0;
    if (value > s->max) value = s->max;
    int usable = s->w - s->knob_size;
    if (usable < 1) usable = 1;
    int x = (value * usable) / s->max;
    lv_obj_set_pos(s->ind, s->x0, s->y0 + 9);
    lv_obj_set_width(s->ind, x + s->knob_size / 2);
    lv_obj_set_pos(s->knob, s->x0 + x, s->y0 + (24 - s->knob_size) / 2);
}

static void cslider_set(cslider_t *s, int value)
{
    if (!s->input) return;
    if (value < 0) value = 0;
    if (value > s->max) value = s->max;
    lv_slider_set_value(s->input, value, LV_ANIM_OFF);
    cslider_update_visual(s, value);
}

static cslider_t cslider_create(lv_obj_t *parent, int x, int y, int w, int max,
                                int knob_size, uint32_t ind_color)
{
    cslider_t s;
    memset(&s, 0, sizeof(s));
    s.x0 = x;
    s.y0 = y;
    s.w = w;
    s.knob_size = knob_size;
    s.max = max;

    lv_obj_t *track = make_obj(parent, x, y + 9, w, 6);
    lv_obj_set_style_bg_color(track, col(0x1B2A40), 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(track, 3, 0);
    s.track = track;

    s.ind = make_obj(parent, x, y + 9, 8, 6);
    lv_obj_set_style_bg_color(s.ind, col(ind_color), 0);
    lv_obj_set_style_bg_opa(s.ind, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s.ind, 3, 0);

    s.knob = make_obj(parent, x, y + (24 - knob_size) / 2, knob_size, knob_size);
    lv_obj_set_style_bg_color(s.knob, col(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(s.knob, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s.knob, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_shadow_width(s.knob, 6, 0);
    lv_obj_set_style_shadow_color(s.knob, col(0x000000), 0);
    lv_obj_set_style_shadow_opa(s.knob, LV_OPA_30, 0);
    lv_obj_set_style_shadow_ofs_y(s.knob, 1, 0);

    s.input = lv_slider_create(parent);
    lv_obj_set_pos(s.input, x, y);
    lv_obj_set_size(s.input, w, 24);
    lv_slider_set_range(s.input, 0, max);
    lv_obj_set_style_bg_opa(s.input, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s.input, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s.input, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_shadow_width(s.input, 0, LV_PART_MAIN);
    lv_obj_set_style_shadow_width(s.input, 0, LV_PART_KNOB);
    lv_obj_set_style_border_width(s.input, 0, 0);
    lv_obj_set_style_pad_all(s.input, 0, 0);
    lv_obj_set_style_radius(s.input, 0, 0);
    lv_obj_clear_flag(s.input, LV_OBJ_FLAG_SCROLLABLE);

    cslider_update_visual(&s, 0);
    return s;
}

/* ───────────────────────── now playing ───────────────────────── */

static void update_volume_ui(uint8_t v)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%u%%", (unsigned)v);
    set_label_text(s_vol_pct, buf);
    const char *icon;
    uint32_t color;
    if (v == 0) { icon = ICO_MUTE; color = C_TEXT_DIM; }
    else if (v < 50) { icon = ICO_VOL_DOWN; color = C_ACCENT; }
    else { icon = ICO_VOL_UP; color = C_ACCENT; }
    set_label_text(s_vol_icon, icon);
    lv_obj_set_style_text_color(s_vol_icon, col(color), 0);
    cslider_set(&s_vol_slider, v);
}

static void update_shuffle_ui(void)
{
    set_icon_btn_active(s_btn_shuffle, s_lbl_shuffle, s_prefs.shuffle,
                        C_ACCENT, C_TEXT_SOFT);
}

static void update_repeat_ui(void)
{
    bool active = s_prefs.repeat != 0;
    set_icon_btn_active(s_btn_repeat, s_lbl_repeat, active, C_ACCENT, C_TEXT_SOFT);
    if (s_prefs.repeat == 2) {
        lv_obj_clear_flag(s_lbl_repeat1, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_text_color(s_lbl_repeat1, col(C_ACCENT), 0);
    } else {
        lv_obj_add_flag(s_lbl_repeat1, LV_OBJ_FLAG_HIDDEN);
    }
}

static void update_fade_ui(void)
{
    bool active = s_prefs.fade;
    set_action_btn_style(s_btn_fade, active, C_VIOLET);
    if (s_lbl_fade) {
        lv_obj_set_style_text_color(s_lbl_fade, col(active ? C_VIOLET : C_TEXT_SOFT), 0);
    }
}

static void update_eq_ui(void)
{
    bool on = s_prefs.eq != 0;
    if (s_eq_btn) {
        lv_obj_set_style_bg_color(s_eq_btn, col(on ? 0x12313A : 0x1A2D42), 0);
        lv_obj_set_style_bg_opa(s_eq_btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(s_eq_btn, col(on ? C_ACCENT : 0x233C55), 0);
    }
    if (s_eq_lbl) {
        lv_obj_set_style_text_color(s_eq_lbl, col(on ? C_ACCENT : C_TEXT_SOFT), 0);
    }
}

static void prog_value_cb(lv_event_t *e)
{
    (void)e;
    int v = lv_slider_get_value(s_prog_slider.input);
    cslider_update_visual(&s_prog_slider, v);
    if (s_ui_st.duration_ms > 0) {
        uint32_t ms = (uint32_t)(((uint64_t)s_ui_st.duration_ms * (uint32_t)v) / 1000ULL);
        char buf[16];
        fmt_time(ms, buf, sizeof(buf));
        set_label_text(s_time_cur, buf);
    }
}

static void prog_release_cb(lv_event_t *e)
{
    (void)e;
    int v = lv_slider_get_value(s_prog_slider.input);
    cslider_update_visual(&s_prog_slider, v);
    if (s_ui_st.duration_ms > 0 &&
        (s_ui_st.state == PLAYER_PLAYING || s_ui_st.state == PLAYER_PAUSED)) {
        uint32_t ms = (uint32_t)(((uint64_t)s_ui_st.duration_ms * (uint32_t)v) / 1000ULL);
        s_slider_hold_until = lv_tick_get() + 500;
        player_seek_ms(ms);
        char buf[16];
        fmt_time(ms, buf, sizeof(buf));
        set_label_text(s_time_cur, buf);
    }
}

static void vol_value_cb(lv_event_t *e)
{
    (void)e;
    int v = lv_slider_get_value(s_vol_slider.input);
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    s_prefs.volume = (uint8_t)v;
    if (v > 0) s_last_volume = (uint8_t)v;
    player_set_volume((uint8_t)v);
    update_volume_ui((uint8_t)v);
    if (v == 0 || v == 100) ESP_LOGI(TAG, "volumen -> %d%%", v);
}

static void vol_release_cb(lv_event_t *e)
{
    (void)e;
    prefs_save(&s_prefs);
}

static void vol_icon_clicked(lv_event_t *e)
{
    (void)e;
    int cur = lv_slider_get_value(s_vol_slider.input);
    int next;
    if (cur > 0) {
        s_last_volume = (uint8_t)cur;
        next = 0;
    } else {
        next = s_last_volume > 0 ? s_last_volume : 70;
    }
    s_prefs.volume = (uint8_t)next;
    player_set_volume((uint8_t)next);
    update_volume_ui((uint8_t)next);
    prefs_save(&s_prefs);
}

static bool now_is_streaming(void)
{
    player_status_t st;
    player_get_status(&st);
    return st.state == PLAYER_STREAMING;
}

static void play_clicked(lv_event_t *e)
{
    (void)e;
    if (now_is_streaming()) {
        ble_stream_send_key(BLE_EVT_KEY_PLAY_PAUSE);
    } else {
        player_play_pause();
    }
}

static void prev_clicked(lv_event_t *e)
{
    (void)e;
    if (now_is_streaming()) {
        ble_stream_send_key(BLE_EVT_KEY_PREV);
    } else {
        player_prev();
    }
}

static void next_clicked(lv_event_t *e)
{
    (void)e;
    if (now_is_streaming()) {
        ble_stream_send_key(BLE_EVT_KEY_NEXT);
    } else {
        player_next();
    }
}

static void shuffle_clicked(lv_event_t *e)
{
    (void)e;
    s_prefs.shuffle = !s_prefs.shuffle;
    player_set_shuffle(s_prefs.shuffle);
    update_shuffle_ui();
    prefs_save(&s_prefs);
}

static void repeat_clicked(lv_event_t *e)
{
    (void)e;
    s_prefs.repeat = (uint8_t)((s_prefs.repeat + 1) % 3);
    player_set_repeat((player_repeat_t)s_prefs.repeat);
    update_repeat_ui();
    prefs_save(&s_prefs);
}

static void fade_clicked(lv_event_t *e)
{
    (void)e;
    s_prefs.fade = !s_prefs.fade;
    player_set_fade(s_prefs.fade);
    update_fade_ui();
    prefs_save(&s_prefs);
}

static void eq_clicked(lv_event_t *e)
{
    (void)e;
    s_prefs.eq = s_prefs.eq ? 0 : 1;
    audio_set_eq_mode(s_prefs.eq);
    update_eq_ui();
    prefs_save(&s_prefs);
    ESP_LOGI(TAG, "EQ -> %s", s_prefs.eq ? "Altavoz" : "Plano");
}

static void now_build(void)
{
    lv_obj_t *page = make_obj(s_scr, 0, TOPBAR_H, UI_W, UI_H - TOPBAR_H);
    s_page[TAB_NOW] = page;

    /* Portada */
    s_cover_box = make_obj(page, 14, 4, 144, 144);
    lv_obj_set_style_radius(s_cover_box, 18, 0);
    lv_obj_set_style_clip_corner(s_cover_box, true, 0);
    lv_obj_set_style_bg_color(s_cover_box, col(0x1C4C63), 0);
    lv_obj_set_style_bg_grad_color(s_cover_box, col(0x252C6B), 0);
    lv_obj_set_style_bg_grad_dir(s_cover_box, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(s_cover_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_cover_box, 1, 0);
    lv_obj_set_style_border_color(s_cover_box, col(0x2A3C58), 0);
    lv_obj_set_style_shadow_width(s_cover_box, 14, 0);
    lv_obj_set_style_shadow_color(s_cover_box, col(0x000000), 0);
    lv_obj_set_style_shadow_opa(s_cover_box, LV_OPA_40, 0);
    lv_obj_set_style_shadow_ofs_y(s_cover_box, 5, 0);

    s_cover_buf = heap_caps_malloc(144 * 144 * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_cover_buf) {
        s_cover_buf = heap_caps_malloc(144 * 144 * 2, MALLOC_CAP_DEFAULT);
    }
    if (s_cover_buf) {
        memset(s_cover_buf, 0, 144 * 144 * 2);
        memset(&s_cover_dsc, 0, sizeof(s_cover_dsc));
        s_cover_dsc.header.always_zero = 0;
        s_cover_dsc.header.w = 144;
        s_cover_dsc.header.h = 144;
        s_cover_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
        s_cover_dsc.data_size = 144 * 144 * 2;
        s_cover_dsc.data = (const uint8_t *)s_cover_buf;
        s_cover_img = lv_img_create(s_cover_box);
        lv_img_set_src(s_cover_img, &s_cover_dsc);
        lv_obj_clear_flag(s_cover_img, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(s_cover_img, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(s_cover_img, LV_OBJ_FLAG_HIDDEN);
    }

    s_cover_placeholder = make_label(s_cover_box, ICO_MUSIC, &ui_icons_48, 0xFFFFFF);
    lv_obj_set_style_text_opa(s_cover_placeholder, LV_OPA_70, 0);
    lv_obj_center(s_cover_placeholder);

    /* Panel de controles: volumen, repetición y crossfade. */
    lv_obj_t *ctl = make_obj(page, 14, 156, 144, 118);
    lv_obj_set_style_bg_color(ctl, col(C_PANEL), 0);
    lv_obj_set_style_bg_opa(ctl, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ctl, 16, 0);
    lv_obj_set_style_border_width(ctl, 1, 0);
    lv_obj_set_style_border_color(ctl, col(C_PANEL_BORDER), 0);

    lv_obj_t *vol_lbl = make_label(ctl, "VOLUMEN", &ui_font_bold_12, C_ACCENT);
    lv_obj_set_pos(vol_lbl, 12, 8);
    s_vol_pct = make_label(ctl, "70%", &ui_font_12, C_TEXT_SOFT);
    lv_obj_set_pos(s_vol_pct, 94, 8);
    lv_obj_set_width(s_vol_pct, 38);
    lv_obj_set_style_text_align(s_vol_pct, LV_TEXT_ALIGN_RIGHT, 0);

    lv_obj_t *mute_btn = make_btn(ctl, 10, 30, 28, 28, LV_RADIUS_CIRCLE);
    lv_obj_add_event_cb(mute_btn, vol_icon_clicked, LV_EVENT_CLICKED, NULL);
    s_vol_icon = make_label(mute_btn, ICO_VOL_UP, &ui_icons_20, C_ACCENT);
    lv_obj_center(s_vol_icon);
    s_vol_slider = cslider_create(ctl, 42, 36, 94, 100, 14, C_ACCENT2);
    lv_obj_add_event_cb(s_vol_slider.input, vol_value_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_vol_slider.input, vol_release_cb, LV_EVENT_RELEASED, NULL);

    s_btn_repeat = icon_btn(ctl, 8, 68, 60, 40, ICO_REPEAT2, &ui_icons_20,
                            C_TEXT_SOFT, &s_lbl_repeat);
    lv_obj_add_event_cb(s_btn_repeat, repeat_clicked, LV_EVENT_CLICKED, NULL);
    s_lbl_repeat1 = make_label(s_btn_repeat, "1", &ui_font_bold_12, C_ACCENT);
    lv_obj_align(s_lbl_repeat1, LV_ALIGN_BOTTOM_RIGHT, -6, -4);
    lv_obj_add_flag(s_lbl_repeat1, LV_OBJ_FLAG_HIDDEN);

    s_btn_fade = make_btn(ctl, 76, 68, 60, 40, 14);
    lv_obj_add_event_cb(s_btn_fade, fade_clicked, LV_EVENT_CLICKED, NULL);
    s_lbl_fade = make_label(s_btn_fade, "FADE", &ui_font_bold_12, C_TEXT_SOFT);
    lv_obj_center(s_lbl_fade);

    /* Tarjeta de información */
    lv_obj_t *card = make_obj(page, 170, 4, 296, 276);
    lv_obj_set_style_bg_color(card, col(C_CARD), 0);
    lv_obj_set_style_bg_grad_color(card, col(C_CARD_BOT), 0);
    lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, 18, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, col(C_CARD_BORDER), 0);
    lv_obj_set_style_shadow_width(card, 16, 0);
    lv_obj_set_style_shadow_color(card, col(0x000000), 0);
    lv_obj_set_style_shadow_opa(card, LV_OPA_30, 0);
    lv_obj_set_style_shadow_ofs_y(card, 5, 0);

    s_hdr_lbl = make_label(card, "LISTO", &ui_font_bold_12, C_ACCENT);
    lv_obj_set_pos(s_hdr_lbl, 14, 10);
    s_pos_lbl = make_label(card, "", &ui_font_12, C_TEXT_SOFT);
    lv_obj_set_pos(s_pos_lbl, 182, 10);
    lv_obj_set_width(s_pos_lbl, 100);
    lv_obj_set_style_text_align(s_pos_lbl, LV_TEXT_ALIGN_RIGHT, 0);

    s_title_lbl = make_label(card, "Nada en reproducción", &ui_font_bold_20, C_TEXT);
    lv_obj_set_pos(s_title_lbl, 14, 28);
    lv_obj_set_width(s_title_lbl, 268);
    lv_obj_set_height(s_title_lbl, 52);
    lv_label_set_long_mode(s_title_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(s_title_lbl, 0, 0);

    s_artist_lbl = make_label(card, "Elige una canción en Biblioteca", &ui_font_18, C_TEXT_SOFT);
    lv_obj_set_pos(s_artist_lbl, 14, 82);
    lv_obj_set_width(s_artist_lbl, 268);
    lv_label_set_long_mode(s_artist_lbl, LV_LABEL_LONG_DOT);

    s_album_lbl = make_label(card, "Toca una pista o una carpeta entera.", &ui_font_14, C_TEXT_DIM);
    lv_obj_set_pos(s_album_lbl, 14, 106);
    lv_obj_set_width(s_album_lbl, 268);
    lv_label_set_long_mode(s_album_lbl, LV_LABEL_LONG_DOT);

    s_chip_year = make_label(card, "", &ui_font_12, C_TEXT_SOFT);
    lv_obj_set_pos(s_chip_year, 14, 128);
    lv_obj_set_size(s_chip_year, 46, 20);
    lv_obj_set_style_bg_color(s_chip_year, col(0x17263B), 0);
    lv_obj_set_style_bg_opa(s_chip_year, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_chip_year, 9, 0);
    lv_obj_set_style_pad_left(s_chip_year, 8, 0);
    lv_obj_set_style_pad_top(s_chip_year, 2, 0);
    lv_obj_add_flag(s_chip_year, LV_OBJ_FLAG_HIDDEN);

    s_chip_genre = make_label(card, "", &ui_font_12, C_TEXT_SOFT);
    lv_obj_set_pos(s_chip_genre, 66, 128);
    lv_obj_set_size(s_chip_genre, 128, 20);
    lv_obj_set_style_bg_color(s_chip_genre, col(0x17263B), 0);
    lv_obj_set_style_bg_opa(s_chip_genre, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_chip_genre, 9, 0);
    lv_obj_set_style_pad_left(s_chip_genre, 8, 0);
    lv_obj_set_style_pad_top(s_chip_genre, 2, 0);
    lv_label_set_long_mode(s_chip_genre, LV_LABEL_LONG_DOT);
    lv_obj_add_flag(s_chip_genre, LV_OBJ_FLAG_HIDDEN);

    s_err_lbl = make_label(card, "", &ui_font_14, C_ERROR);
    lv_obj_set_pos(s_err_lbl, 14, 106);
    lv_obj_set_size(s_err_lbl, 268, 42);
    lv_label_set_long_mode(s_err_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_add_flag(s_err_lbl, LV_OBJ_FLAG_HIDDEN);

    s_prog_slider = cslider_create(card, 14, 148, 268, 1000, 16, C_ACCENT);
    lv_obj_add_event_cb(s_prog_slider.input, prog_value_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_prog_slider.input, prog_release_cb, LV_EVENT_RELEASED, NULL);

    s_time_cur = make_label(card, "0:00", &ui_font_12, C_TEXT_SOFT);
    lv_obj_set_pos(s_time_cur, 14, 170);
    s_time_total = make_label(card, "0:00", &ui_font_12, C_TEXT_DIM);
    lv_obj_set_pos(s_time_total, 202, 170);
    lv_obj_set_width(s_time_total, 80);
    lv_obj_set_style_text_align(s_time_total, LV_TEXT_ALIGN_RIGHT, 0);

    lv_obj_t *btn_play = icon_btn(card, 124, 186, 48, 48, ICO_PLAY, &ui_icons_28,
                                  0xFFFFFF, &s_lbl_play);
    lv_obj_set_style_bg_color(btn_play, col(C_ACCENT), 0);
    lv_obj_set_style_bg_grad_color(btn_play, col(C_ACCENT2), 0);
    lv_obj_set_style_bg_grad_dir(btn_play, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(btn_play, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(btn_play, 14, 0);
    lv_obj_set_style_shadow_color(btn_play, col(C_ACCENT), 0);
    lv_obj_set_style_shadow_opa(btn_play, LV_OPA_40, 0);
    lv_obj_set_style_shadow_ofs_y(btn_play, 4, 0);
    lv_obj_add_event_cb(btn_play, play_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_prev = icon_btn(card, 64, 188, 44, 44, ICO_PREV, &ui_icons_24,
                                  C_TEXT_SOFT, NULL);
    lv_obj_add_event_cb(btn_prev, prev_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_next = icon_btn(card, 190, 188, 44, 44, ICO_NEXT, &ui_icons_24,
                                  C_TEXT_SOFT, NULL);
    lv_obj_add_event_cb(btn_next, next_clicked, LV_EVENT_CLICKED, NULL);

    s_bitrate_lbl = make_label(card, "— kbps", &ui_font_12, C_TEXT_DIM);
    lv_obj_set_pos(s_bitrate_lbl, 14, 247);
    lv_obj_set_width(s_bitrate_lbl, 200);

    s_btn_shuffle = icon_btn(card, 23, 193, 34, 34, ICO_SHUFFLE, &ui_icons_20,
                             C_TEXT_SOFT, &s_lbl_shuffle);
    lv_obj_add_event_cb(s_btn_shuffle, shuffle_clicked, LV_EVENT_CLICKED, NULL);

}

/* ───────────────────────── biblioteca ───────────────────────── */

static int ci_cmp(const char *a, const char *b)
{
    while (*a && *b) {
        unsigned char ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return (int)ca - (int)cb;
        a++; b++;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static int lib_cmp(const void *pa, const void *pb)
{
    const lib_entry_t *a = (const lib_entry_t *)pa;
    const lib_entry_t *b = (const lib_entry_t *)pb;
    if (a->is_dir != b->is_dir) return a->is_dir ? -1 : 1;
    return ci_cmp(a->name, b->name);
}

static const char *rel_dir(const char *abs)
{
    size_t root = strlen(SD_MOUNT_POINT);
    if (strcmp(abs, SD_MOUNT_POINT) == 0) return "/";
    if (strncmp(abs, SD_MOUNT_POINT, root) == 0 && abs[root] == '/') return abs + root;
    return abs;
}

static void lib_clear_rows(void)
{
    if (s_lib_list) lv_obj_clean(s_lib_list);
}

static void lib_request_dir(const char *path);
static void request_tab(int tab);

static void lib_all_random_cb(lv_event_t *e)
{
    (void)e;
    ui_play_all_random(true, true);
}

static void lib_row_cb(lv_event_t *e)
{
    lv_obj_t *target = lv_event_get_target(e);
    int idx = (int)(intptr_t)lv_obj_get_user_data(target) - 1;
    if (idx < 0 || idx >= s_lib_count) return;
    lib_entry_t *ent = &s_lib_entries[idx];
    if (ent->is_dir) {
        lib_request_dir(ent->path);
    } else {
        const char *paths[LIB_MAX];
        int n = 0, start = 0;
        for (int i = 0; i < s_lib_count; i++) {
            if (!s_lib_entries[i].is_dir) {
                if (i == idx) start = n;
                paths[n++] = s_lib_entries[i].path;
            }
        }
        if (n > 0) {
            player_play_queue(paths, n, start);
            request_tab(TAB_NOW);
        }
    }
}

/* El escaneo y el cambio de pestaña se hacen fuera del callback del botón
 * que los provocó: rebuild dentro de su propio evento dejaría un objeto
 * borrado en la pila de LVGL. */
static char s_pending_dir[PLAYER_PATH_MAX];
static bool s_pending_scan;
static int s_pending_tab = -1;
static lv_timer_t *s_pending_timer;

static void lib_refresh(void);

static void pending_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (s_pending_tab >= 0) {
        int tab = s_pending_tab;
        s_pending_tab = -1;
        ui_show_tab(tab);
    }
    if (s_pending_scan) {
        s_pending_scan = false;
        if (s_active_tab == TAB_LIB) lib_refresh();
    }
}

static void pending_schedule(void)
{
    if (!s_pending_timer) {
        s_pending_timer = lv_timer_create(pending_timer_cb, 20, NULL);
    } else {
        lv_timer_reset(s_pending_timer);
    }
}

static void lib_request_dir(const char *path)
{
    if (!path || strlen(path) >= sizeof(s_pending_dir)) return;
    strcpy(s_pending_dir, path);
    strcpy(s_cur_dir, path);
    s_pending_scan = true;
    pending_schedule();
}

static void request_tab(int tab)
{
    s_pending_tab = tab;
    pending_schedule();
}

static void lib_back_cb(lv_event_t *e)
{
    (void)e;
    if (strcmp(s_cur_dir, SD_MOUNT_POINT) == 0) return;
    char parent[PLAYER_PATH_MAX];
    snprintf(parent, sizeof(parent), "%s", s_cur_dir);
    char *slash = strrchr(parent, '/');
    if (!slash) return;
    if (slash <= parent + strlen(SD_MOUNT_POINT) - 1) {
        strcpy(parent, SD_MOUNT_POINT);
    } else {
        *slash = '\0';
    }
    lib_request_dir(parent);
}

static void lib_playall_cb(lv_event_t *e)
{
    (void)e;
    const char *paths[LIB_MAX];
    int n = 0;
    for (int i = 0; i < s_lib_count; i++) {
        if (!s_lib_entries[i].is_dir) paths[n++] = s_lib_entries[i].path;
    }
    if (n > 0) {
        player_play_queue(paths, n, 0);
        ui_show_tab(TAB_NOW);
    }
}

static void lib_path_label(void)
{
    set_label_text(s_lib_path_lbl, rel_dir(s_cur_dir));
    bool at_root = strcmp(s_cur_dir, SD_MOUNT_POINT) == 0;
    lv_obj_set_style_text_color(s_lib_path_lbl, col(C_TEXT_SOFT), 0);
    lv_obj_t *icon = lv_obj_get_child(s_lib_back, 0);
    if (icon) {
        lv_obj_set_style_text_color(icon, col(at_root ? C_TEXT_DIM : C_TEXT_SOFT), 0);
    }
}

static void lib_refresh(void)
{
    if (!s_lib_list) return;
    lv_obj_clean(s_lib_list);
    s_lib_count = 0;
    s_lib_dirs = 0;
    s_lib_tracks = 0;
    s_lib_truncated = false;

    if (!s_sd_mounted) {
        set_label_text(s_lib_path_lbl, "/");
        set_label_text(s_lib_meta_l, "Sin tarjeta microSD");
        set_label_text(s_lib_meta_r, "");
        if (s_lib_playall) lv_obj_add_flag(s_lib_playall, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (!s_lib_entries) {
        set_label_text(s_lib_meta_l, "Sin memoria para la biblioteca");
        set_label_text(s_lib_meta_r, "");
        return;
    }

    DIR *d = opendir(s_cur_dir);
    if (!d) {
        if (strcmp(s_cur_dir, SD_MOUNT_POINT) != 0) {
            strcpy(s_cur_dir, SD_MOUNT_POINT);
            d = opendir(s_cur_dir);
        }
        if (!d) {
            lib_path_label();
            set_label_text(s_lib_meta_l, "No se pudo leer la carpeta");
            set_label_text(s_lib_meta_r, "");
            if (s_lib_playall) lv_obj_add_flag(s_lib_playall, LV_OBJ_FLAG_HIDDEN);
            lv_obj_t *err = make_label(s_lib_list, "No se pudo leer la carpeta",
                                       &ui_font_16, C_ERROR);
            lv_obj_align(err, LV_ALIGN_CENTER, 0, 0);
            return;
        }
    }

    int total_dirs = 0, total_tracks = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        const char *name = e->d_name;
        if (name[0] == '.') continue;
        if (ci_cmp(name, "System Volume Information") == 0) continue;
        if (ci_cmp(name, "$RECYCLE.BIN") == 0) continue;

        char full[PLAYER_PATH_MAX];
        int m = snprintf(full, sizeof(full), "%s/%s", s_cur_dir, name);
        if (m < 0 || m >= (int)sizeof(full)) continue;

        bool is_dir = false;
        if (e->d_type == DT_DIR) is_dir = true;
        else if (e->d_type == DT_REG) is_dir = false;
        else {
            struct stat st;
            if (stat(full, &st) == 0) is_dir = S_ISDIR(st.st_mode);
        }

        if (is_dir) {
            total_dirs++;
        } else if (has_mp3_ext(name)) {
            total_tracks++;
        } else {
            continue;
        }

        if (s_lib_count < LIB_MAX) {
            lib_entry_t *en = &s_lib_entries[s_lib_count++];
            memset(en, 0, sizeof(*en));
            snprintf(en->path, sizeof(en->path), "%s", full);
            if (is_dir) {
                snprintf(en->name, sizeof(en->name), "%s", name);
            } else {
                size_t len = strlen(name);
                if (len > 4) len -= 4;
                if (len >= sizeof(en->name)) len = sizeof(en->name) - 1;
                memcpy(en->name, name, len);
                en->name[len] = '\0';
            }
            en->is_dir = is_dir;
            if (is_dir) s_lib_dirs++; else s_lib_tracks++;
        } else {
            s_lib_truncated = true;
        }
    }
    closedir(d);

    qsort(s_lib_entries, (size_t)s_lib_count, sizeof(lib_entry_t), lib_cmp);

    lib_path_label();
    char meta[64];
    if (total_tracks == 0 && total_dirs == 0) {
        strcpy(meta, "Carpeta vacía");
    } else {
        snprintf(meta, sizeof(meta), "%d canciones · %d carpetas",
                 total_tracks, total_dirs);
    }
    set_label_text(s_lib_meta_l, meta);
    uint64_t total = 0, freeb = 0;
    char space[40] = "";
    if (sd_card_free_bytes(&total, &freeb)) {
        fmt_space(freeb, space, sizeof(space));
    }
    set_label_text(s_lib_meta_r, space);
    if (s_lib_playall) {
        if (s_lib_tracks > 0) lv_obj_clear_flag(s_lib_playall, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_lib_playall, LV_OBJ_FLAG_HIDDEN);
    }

    int row_y = 6;
    int all_count = library_all_count();
    if (all_count > 0) {
        /* Acción global: todo lo que hay en la SD, en aleatorio. */
        lv_obj_t *row = make_row(s_lib_list, 6, row_y, 444, 38, true);
        lv_obj_add_event_cb(row, lib_all_random_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *ico = make_label(row, ICO_SHUFFLE, &ui_icons_16, C_VIOLET);
        lv_obj_align(ico, LV_ALIGN_LEFT_MID, 10, 0);
        lv_obj_t *name = make_label(row, "Aleatorio · toda la SD",
                                    &ui_font_bold_16, C_TEXT);
        lv_obj_set_pos(name, 34, 9);
        lv_obj_set_width(name, 300);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        char cnt[32];
        snprintf(cnt, sizeof(cnt), "%d%s pistas", all_count,
                 library_all_truncated() ? "+" : "");
        lv_obj_t *cl = make_label(row, cnt, &ui_font_12, C_TEXT_SOFT);
        lv_obj_align(cl, LV_ALIGN_RIGHT_MID, -12, 0);
        row_y += 44;
    }

    if (s_lib_count == 0) {
        lv_obj_t *lbl = make_label(s_lib_list, "Carpeta vacía", &ui_font_16, C_TEXT_DIM);
        if (all_count > 0) {
            lv_obj_set_pos(lbl, 22, row_y + 14);
        } else {
            lv_obj_align(lbl, LV_ALIGN_CENTER, 0, 0);
        }
    } else {
        for (int i = 0; i < s_lib_count; i++) {
            lib_entry_t *en = &s_lib_entries[i];
            lv_obj_t *row = make_row(s_lib_list, 6, row_y + i * 44, 444, 38, false);
            lv_obj_set_user_data(row, (void *)(intptr_t)(i + 1));
            lv_obj_add_event_cb(row, lib_row_cb, LV_EVENT_CLICKED, NULL);

            lv_obj_t *ico = make_label(row, en->is_dir ? ICO_FOLDER : ICO_MUSIC,
                                       &ui_icons_16, en->is_dir ? C_AMBER : C_ACCENT);
            lv_obj_align(ico, LV_ALIGN_LEFT_MID, 10, 0);

            lv_obj_t *name = make_label(row, en->name, &ui_font_16, C_TEXT);
            lv_obj_set_pos(name, 34, 9);
            lv_obj_set_width(name, 360);
            lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);

            if (en->is_dir) {
                lv_obj_t *chev = make_label(row, ICO_CHEVRON_RIGHT, &ui_icons_16, C_TEXT_DIM);
                lv_obj_align(chev, LV_ALIGN_RIGHT_MID, -10, 0);
            } else {
                lv_obj_t *mp3 = make_label(row, "MP3", &ui_font_12, C_TEXT_DIM);
                lv_obj_align(mp3, LV_ALIGN_RIGHT_MID, -12, 0);
            }
        }
        if (s_lib_truncated) {
            lv_obj_t *lbl = make_label(s_lib_list,
                "Mostrando las primeras 96 entradas.\nAbre una subcarpeta o reparte la música.",
                &ui_font_12, C_TEXT_DIM);
            lv_obj_set_pos(lbl, 14, row_y + s_lib_count * 44 + 2);
            lv_obj_set_width(lbl, 420);
            lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
        }
    }
    lv_obj_scroll_to_y(s_lib_list, 0, LV_ANIM_OFF);
}

static void lib_build(void)
{
    lv_obj_t *page = make_obj(s_scr, 0, TOPBAR_H, UI_W, UI_H - TOPBAR_H);
    s_page[TAB_LIB] = page;

    s_lib_back = icon_btn(page, 12, 8, 34, 32, ICO_ARROW_UP, &ui_icons_16,
                          C_TEXT_SOFT, NULL);
    lv_obj_set_style_bg_color(s_lib_back, col(C_PANEL), 0);
    lv_obj_set_style_bg_opa(s_lib_back, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(s_lib_back, lib_back_cb, LV_EVENT_CLICKED, NULL);

    s_lib_path_lbl = make_label(page, "/", &ui_font_14, C_TEXT_SOFT);
    lv_obj_set_pos(s_lib_path_lbl, 54, 14);
    lv_obj_set_width(s_lib_path_lbl, 320);
    lv_label_set_long_mode(s_lib_path_lbl, LV_LABEL_LONG_DOT);

    s_lib_playall = make_btn(page, 386, 8, 82, 32, 16);
    lv_obj_set_style_bg_color(s_lib_playall, col(C_ACCENT), 0);
    lv_obj_set_style_bg_opa(s_lib_playall, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_lib_playall, col(C_ACCENT2), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(s_lib_playall, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_t *pl_icon = make_label(s_lib_playall, ICO_PLAY, &ui_icons_16, 0x06131C);
    lv_obj_set_pos(pl_icon, 10, 8);
    lv_obj_t *pl_lbl = make_label(s_lib_playall, "Todo", &ui_font_bold_14, 0x06131C);
    lv_obj_set_pos(pl_lbl, 28, 6);
    lv_obj_add_event_cb(s_lib_playall, lib_playall_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(s_lib_playall, LV_OBJ_FLAG_HIDDEN);

    s_lib_meta_l = make_label(page, "", &ui_font_12, C_TEXT_SOFT);
    lv_obj_set_pos(s_lib_meta_l, 14, 48);
    s_lib_meta_r = make_label(page, "", &ui_font_12, C_TEXT_DIM);
    lv_obj_set_pos(s_lib_meta_r, 270, 48);
    lv_obj_set_width(s_lib_meta_r, 196);
    lv_obj_set_style_text_align(s_lib_meta_r, LV_TEXT_ALIGN_RIGHT, 0);

    s_lib_list = make_obj(page, 10, 70, 460, 204);
    lv_obj_set_style_bg_color(s_lib_list, col(0x0D1625), 0);
    lv_obj_set_style_bg_opa(s_lib_list, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_lib_list, 16, 0);
    lv_obj_set_style_border_width(s_lib_list, 1, 0);
    lv_obj_set_style_border_color(s_lib_list, col(0x1B2A41), 0);
    lv_obj_add_flag(s_lib_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(s_lib_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_lib_list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(s_lib_list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(s_lib_list, col(C_ACCENT), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(s_lib_list, LV_OPA_50, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(s_lib_list, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(s_lib_list, 2, LV_PART_SCROLLBAR);
    lv_obj_clear_flag(s_lib_list, LV_OBJ_FLAG_SCROLL_ELASTIC);
}

/* ───────────────────────── cola ───────────────────────── */

static void queue_row_cb(lv_event_t *e)
{
    lv_obj_t *target = lv_event_get_target(e);
    int idx = (int)(intptr_t)lv_obj_get_user_data(target) - 1;
    if (idx < 0) return;
    player_play_index(idx);
    request_tab(TAB_NOW);
}

static void queue_clear_rows(void)
{
    if (s_queue_list) lv_obj_clean(s_queue_list);
}

static void queue_refresh(void)
{
    if (!s_queue_list) return;
    lv_obj_clean(s_queue_list);
    int n = player_queue_count();
    player_status_t st;
    player_get_status(&st);
    s_queue_seen_gen = st.queue_gen;
    s_queue_seen_index = st.queue_index;

    char meta[48];
    int cur = st.queue_index;
    if (cur < 0) cur = 0;
    if (cur >= n) cur = n - 1;
    int first = 0, shown = n;
    if (n > QUEUE_VIEW) {
        first = cur - QUEUE_VIEW / 2;
        if (first < 0) first = 0;
        if (first > n - QUEUE_VIEW) first = n - QUEUE_VIEW;
        shown = QUEUE_VIEW;
        snprintf(meta, sizeof(meta), "%d pistas · %d-%d", n, first + 1,
                 first + shown);
    } else {
        snprintf(meta, sizeof(meta), "%d %s", n, n == 1 ? "pista" : "pistas");
    }
    set_label_text(s_queue_meta_r, meta);

    if (n <= 0) {
        lv_obj_add_flag(s_queue_list, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_queue_empty, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_clear_flag(s_queue_list, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_queue_empty, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *cur_row = NULL;
    for (int j = 0; j < shown; j++) {
        int i = first + j;
        char path[PLAYER_PATH_MAX];
        if (!player_queue_item(i, path, sizeof(path))) break;
        bool active = (i == cur);
        lv_obj_t *row = make_row(s_queue_list, 6, 6 + j * 44, 444, 38, active);
        lv_obj_set_user_data(row, (void *)(intptr_t)(i + 1));
        lv_obj_add_event_cb(row, queue_row_cb, LV_EVENT_CLICKED, NULL);

        lv_obj_t *ico = make_label(row, active ? ICO_PLAY : ICO_MUSIC,
                                   &ui_icons_16, active ? C_ACCENT : C_TEXT_DIM);
        lv_obj_align(ico, LV_ALIGN_LEFT_MID, 10, 0);

        char name[96];
        const char *disp;
        if (active && st.has_track && st.title[0]) {
            disp = st.title;
        } else {
            name_no_ext(path, name, sizeof(name));
            disp = name;
        }
        lv_obj_t *nl = make_label(row, disp, &ui_font_16, active ? C_TEXT : C_TEXT_SOFT);
        lv_obj_set_pos(nl, 34, 9);
        lv_obj_set_width(nl, 340);
        lv_label_set_long_mode(nl, LV_LABEL_LONG_DOT);

        char num[16];
        snprintf(num, sizeof(num), "%02d", i + 1);
        lv_obj_t *idx_lbl = make_label(row, num, &ui_font_12, active ? C_ACCENT : C_TEXT_DIM);
        lv_obj_align(idx_lbl, LV_ALIGN_RIGHT_MID, -12, 0);
        if (active) cur_row = row;
    }
    if (cur_row) {
        int vi = cur - first;
        int y = 6 + vi * 44;
        int scroll = y - 78;
        if (scroll < 0) scroll = 0;
        lv_obj_scroll_to_y(s_queue_list, scroll, LV_ANIM_OFF);
    } else {
        lv_obj_scroll_to_y(s_queue_list, 0, LV_ANIM_OFF);
    }
}

static void queue_build(void)
{
    lv_obj_t *page = make_obj(s_scr, 0, TOPBAR_H, UI_W, UI_H - TOPBAR_H);
    s_page[TAB_QUEUE] = page;

    lv_obj_t *lbl = make_label(page, "COLA DE REPRODUCCIÓN", &ui_font_bold_12, C_ACCENT);
    lv_obj_set_pos(lbl, 14, 14);
    s_queue_meta_r = make_label(page, "", &ui_font_12, C_TEXT_SOFT);
    lv_obj_set_pos(s_queue_meta_r, 262, 14);
    lv_obj_set_width(s_queue_meta_r, 204);
    lv_obj_set_style_text_align(s_queue_meta_r, LV_TEXT_ALIGN_RIGHT, 0);

    s_queue_list = make_obj(page, 10, 42, 460, 232);
    lv_obj_set_style_bg_color(s_queue_list, col(0x0D1625), 0);
    lv_obj_set_style_bg_opa(s_queue_list, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_queue_list, 16, 0);
    lv_obj_set_style_border_width(s_queue_list, 1, 0);
    lv_obj_set_style_border_color(s_queue_list, col(0x1B2A41), 0);
    lv_obj_add_flag(s_queue_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(s_queue_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_queue_list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(s_queue_list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(s_queue_list, col(C_ACCENT), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(s_queue_list, LV_OPA_50, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(s_queue_list, 2, LV_PART_SCROLLBAR);

    s_queue_empty = make_obj(page, 0, 0, UI_W, UI_H - TOPBAR_H);
    lv_obj_t *ico = make_label(s_queue_empty, ICO_LIST_UL, &ui_icons_48, C_TEXT_DIM);
    lv_obj_set_pos(ico, 216, 78);
    lv_obj_t *t1 = make_label(s_queue_empty, "La cola está vacía", &ui_font_18, C_TEXT_SOFT);
    lv_obj_set_pos(t1, 150, 146);
    lv_obj_set_width(t1, 180);
    lv_obj_set_style_text_align(t1, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *t2 = make_label(s_queue_empty, "Elige una canción o una carpeta\nen Biblioteca para empezar.", &ui_font_12, C_TEXT_DIM);
    lv_obj_set_pos(t2, 110, 178);
    lv_obj_set_width(t2, 260);
    lv_obj_set_style_text_align(t2, LV_TEXT_ALIGN_CENTER, 0);
}

/* ───────────────────────── barra superior y pestañas ───────────────────────── */

static void update_tab_styles(void)
{
    for (int i = 0; i < 3; i++) {
        bool active = (i == s_active_tab);
        lv_obj_set_style_bg_opa(s_tab_btn[i], active ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(s_tab_btn[i], col(active ? 0x2F5266 : 0x000000), 0);
        lv_obj_set_style_border_opa(s_tab_btn[i], active ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(s_tab_lbl[i], col(active ? C_ACCENT : C_TEXT_SOFT), 0);
    }
}

static void tab_clicked_cb(lv_event_t *e)
{
    lv_obj_t *target = lv_event_get_target(e);
    int tab = (int)(intptr_t)lv_obj_get_user_data(target) - 1;
    if (tab >= 0 && tab < 3) ui_show_tab(tab);
}

static void topbar_build(void)
{
    s_topbar = make_obj(s_scr, 0, 0, UI_W, TOPBAR_H);
    lv_obj_set_style_bg_color(s_topbar, col(C_TOPBAR), 0);
    lv_obj_set_style_bg_opa(s_topbar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_topbar, 1, 0);
    lv_obj_set_style_border_color(s_topbar, col(0x16243A), 0);
    lv_obj_set_style_border_side(s_topbar, LV_BORDER_SIDE_BOTTOM, 0);

    lv_obj_t *logo = make_label(s_topbar, ICO_MUSIC, &ui_icons_16, C_ACCENT);
    lv_obj_set_pos(logo, 14, 11);
    lv_obj_t *title = make_label(s_topbar, "MÚSICA", &ui_font_bold_16, C_TEXT);
    lv_obj_set_pos(title, 36, 8);

    static const char *names[3] = {"Sonando", "Biblioteca", "Cola"};
    static const int xs[3] = {124, 216, 324};
    static const int ws[3] = {88, 104, 58};
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = make_btn(s_topbar, xs[i], 5, ws[i], 28, 14);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_bg_color(b, col(0x1A2D42), 0);
        lv_obj_set_style_bg_color(b, col(0x233C55), LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
        lv_obj_set_user_data(b, (void *)(intptr_t)(i + 1));
        lv_obj_add_event_cb(b, tab_clicked_cb, LV_EVENT_CLICKED, NULL);
        lv_obj_t *l = make_label(b, names[i], &ui_font_bold_14, C_TEXT_SOFT);
        lv_obj_center(l);
        s_tab_btn[i] = b;
        s_tab_lbl[i] = l;
    }

    s_eq_btn = make_btn(s_topbar, 386, 7, 44, 24, 12);
    lv_obj_set_style_border_width(s_eq_btn, 1, 0);
    lv_obj_set_style_bg_color(s_eq_btn, col(0x1A2D42), 0);
    lv_obj_set_style_bg_color(s_eq_btn, col(0x233C55), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(s_eq_btn, LV_OPA_COVER, LV_STATE_PRESSED);
    s_eq_lbl = make_label(s_eq_btn, "EQ", &ui_font_bold_12, C_TEXT_SOFT);
    lv_obj_center(s_eq_lbl);
    lv_obj_add_event_cb(s_eq_btn, eq_clicked, LV_EVENT_CLICKED, NULL);

    s_sd_icon = make_label(s_topbar, ICO_SDCARD, &ui_icons_16, C_TEXT_DIM);
    lv_obj_set_pos(s_sd_icon, 438, 11);
}

void ui_show_tab(int tab)
{
    if (tab < 0 || tab > 2) return;
    if (!lvgl_port_lock(1000)) return;
    s_active_tab = tab;
    for (int i = 0; i < 3; i++) {
        if (i == tab) lv_obj_clear_flag(s_page[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_page[i], LV_OBJ_FLAG_HIDDEN);
    }
    update_tab_styles();
    if (tab == TAB_LIB) {
        queue_clear_rows();
        if (s_sd_mounted) lib_refresh();
    } else if (tab == TAB_QUEUE) {
        lib_clear_rows();
        queue_refresh();
    } else {
        lib_clear_rows();
        queue_clear_rows();
    }
    lvgl_port_unlock();
}

void ui_play_all_random(bool save_prefs, bool autoplay)
{
    int n = library_all_count();
    if (n <= 0) return;
    if (!lvgl_port_lock(1000)) return;

    s_prefs.shuffle = true;
    s_prefs.repeat = (uint8_t)PLAYER_REPEAT_ALL;
    player_set_shuffle(true);
    player_set_repeat(PLAYER_REPEAT_ALL);
    update_shuffle_ui();
    update_repeat_ui();
    if (save_prefs) prefs_save(&s_prefs);

    int start = (int)(esp_random() % (uint32_t)n);
    player_queue_start(library_all_paths(), n, start, autoplay);
    request_tab(TAB_NOW);
    lvgl_port_unlock();
}

/* ───────────────────────── actualización periódica ───────────────────────── */

static void set_obj_hidden(lv_obj_t *o, bool hidden)
{
    if (!o) return;
    if (hidden) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void now_update(const player_status_t *st)
{
    /* Vista de streaming BLE: la tarjeta muestra el estado en directo y los
     * controles de pista se reenvian al movil como teclas multimedia. */
    static bool was_streaming;
    static bool cover_was_visible;
    if (st->state == PLAYER_STREAMING) {
        set_label_text(s_hdr_lbl, "EN DIRECTO");
        lv_obj_set_style_text_color(s_hdr_lbl, col(C_ACCENT), 0);
        set_label_text(s_pos_lbl, "BLE");
        set_label_text(s_title_lbl, "Audio del móvil");
        set_label_text(s_artist_lbl, "Transmisión BLE");
        set_label_text(s_album_lbl, "Controla la música en el móvil");
        set_obj_hidden(s_chip_year, true);
        set_obj_hidden(s_chip_genre, true);
        set_obj_hidden(s_err_lbl, true);
        set_obj_hidden(s_album_lbl, false);
        set_obj_hidden(s_prog_slider.input, true);
        set_obj_hidden(s_prog_slider.track, true);
        set_obj_hidden(s_prog_slider.ind, true);
        set_obj_hidden(s_prog_slider.knob, true);
        set_obj_hidden(s_time_cur, true);
        set_obj_hidden(s_time_total, true);

        char bt[40];
        uint32_t rate = st->stream_rate;
        if (rate >= 1000) snprintf(bt, sizeof(bt), "ADPCM · %lu kHz",
                                   (unsigned long)((rate + 500) / 1000));
        else strcpy(bt, "ADPCM · BLE");
        set_label_text(s_bitrate_lbl, bt);
        set_label_text(s_lbl_play, ICO_PAUSE);

        if (!was_streaming) {
            s_cover_pending_show = false;
            cover_was_visible = s_cover_img &&
                                !lv_obj_has_flag(s_cover_img, LV_OBJ_FLAG_HIDDEN);
            if (s_cover_img) lv_obj_add_flag(s_cover_img, LV_OBJ_FLAG_HIDDEN);
            if (s_cover_placeholder) {
                lv_obj_clear_flag(s_cover_placeholder, LV_OBJ_FLAG_HIDDEN);
            }
            s_stream_view = true;
        }
        was_streaming = true;
        return;
    }
    if (was_streaming) {
        /* Al salir del streaming se recupera la vista normal de la pista. */
        if (s_cover_img && (cover_was_visible || s_cover_pending_show)) {
            lv_obj_clear_flag(s_cover_img, LV_OBJ_FLAG_HIDDEN);
            if (s_cover_placeholder) {
                lv_obj_add_flag(s_cover_placeholder, LV_OBJ_FLAG_HIDDEN);
            }
        }
        s_cover_pending_show = false;
        set_obj_hidden(s_prog_slider.input, false);
        set_obj_hidden(s_prog_slider.track, false);
        set_obj_hidden(s_prog_slider.ind, false);
        set_obj_hidden(s_prog_slider.knob, false);
        set_obj_hidden(s_time_cur, false);
        set_obj_hidden(s_time_total, false);
        s_stream_view = false;
        was_streaming = false;
    }
    const char *hdr;
    uint32_t hdr_color;
    if (!st->has_track) { hdr = "LISTO"; hdr_color = C_ACCENT; }
    else switch (st->state) {
        case PLAYER_PLAYING: hdr = "REPRODUCIENDO"; hdr_color = C_ACCENT; break;
        case PLAYER_PAUSED: hdr = "EN PAUSA"; hdr_color = C_PAUSE; break;
        case PLAYER_STOPPED: hdr = "DETENIDO"; hdr_color = C_TEXT_SOFT; break;
        case PLAYER_ERROR: hdr = "ERROR"; hdr_color = C_ERROR; break;
        default: hdr = "LISTO"; hdr_color = C_ACCENT; break;
    }
    set_label_text(s_hdr_lbl, hdr);
    lv_obj_set_style_text_color(s_hdr_lbl, col(hdr_color), 0);

    char pos[40] = "";
    if (st->has_track && st->queue_count > 0) {
        snprintf(pos, sizeof(pos), "%d / %d", st->queue_index + 1, st->queue_count);
    }
    set_label_text(s_pos_lbl, pos);

    if (!st->has_track) {
        set_label_text(s_title_lbl, "Nada en reproducción");
        set_label_text(s_artist_lbl, "Elige una canción en Biblioteca");
        set_label_text(s_album_lbl, "Toca una pista o una carpeta entera.");
    } else {
        set_label_text(s_title_lbl, st->title[0] ? st->title : "(sin título)");
        set_label_text(s_artist_lbl, st->artist[0] ? st->artist : "Artista desconocido");
        char album[MP3_ALBUM_MAX + 32];
        if (st->album[0]) {
            if (st->track_num > 0) {
                if (st->track_total > 0)
                    snprintf(album, sizeof(album), "%s · Pista %d/%d", st->album,
                             st->track_num, st->track_total);
                else
                    snprintf(album, sizeof(album), "%s · Pista %d", st->album, st->track_num);
            } else {
                snprintf(album, sizeof(album), "%s", st->album);
            }
        } else if (st->track_num > 0) {
            if (st->track_total > 0)
                snprintf(album, sizeof(album), "Pista %d/%d", st->track_num, st->track_total);
            else
                snprintf(album, sizeof(album), "Pista %d", st->track_num);
        } else {
            strcpy(album, "Sin álbum");
        }
        set_label_text(s_album_lbl, album);
    }

    bool err = (st->state == PLAYER_ERROR);
    if (err) {
        lv_obj_clear_flag(s_err_lbl, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_album_lbl, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_chip_year, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_chip_genre, LV_OBJ_FLAG_HIDDEN);
        set_label_text(s_err_lbl, st->error[0] ? st->error : "Error de reproducción");
    } else {
        lv_obj_add_flag(s_err_lbl, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_album_lbl, LV_OBJ_FLAG_HIDDEN);
        bool has_year = st->has_track && st->year[0];
        bool has_genre = st->has_track && st->genre[0];
        if (has_year) {
            set_label_text(s_chip_year, st->year);
            lv_obj_clear_flag(s_chip_year, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_chip_year, LV_OBJ_FLAG_HIDDEN);
        }
        if (has_genre) {
            set_label_text(s_chip_genre, st->genre);
            lv_obj_clear_flag(s_chip_genre, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_pos(s_chip_genre, has_year ? 66 : 14, 128);
        } else {
            lv_obj_add_flag(s_chip_genre, LV_OBJ_FLAG_HIDDEN);
        }
    }

    set_label_text(s_lbl_play, st->state == PLAYER_PLAYING ? ICO_PAUSE : ICO_PLAY);

    char bt[32];
    if (st->has_track && st->bitrate_kbps > 0) {
        snprintf(bt, sizeof(bt), "%lu kbps", (unsigned long)st->bitrate_kbps);
    } else {
        strcpy(bt, "— kbps");
    }
    set_label_text(s_bitrate_lbl, bt);

    char total[16];
    fmt_time(st->duration_ms, total, sizeof(total));
    set_label_text(s_time_total, total);

    bool hold = ((int32_t)(lv_tick_get() - s_slider_hold_until) < 0) &&
                s_slider_hold_until != 0;
    bool dragging = lv_slider_is_dragged(s_prog_slider.input);
    if (!hold && !dragging) {
        uint32_t elapsed = st->elapsed_ms;
        if (elapsed > st->duration_ms) elapsed = st->duration_ms;
        int val = 0;
        if (st->duration_ms > 0) {
            val = (int)(((uint64_t)elapsed * 1000ULL) / st->duration_ms);
        }
        if (lv_slider_get_value(s_prog_slider.input) != val) {
            lv_slider_set_value(s_prog_slider.input, val, LV_ANIM_OFF);
        }
        cslider_update_visual(&s_prog_slider, val);
        char cur[16];
        fmt_time(elapsed, cur, sizeof(cur));
        set_label_text(s_time_cur, cur);
    }
}

static void screen_dim_show(void)
{
    if (s_screen_dimmed) return;
    s_screen_dimmed = true;
    bsp_display_brightness_set(UI_BACKLIGHT_DIM_PCT);
    if (s_dim_overlay) {
        lv_obj_clear_flag(s_dim_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_dim_overlay);
    }
    ESP_LOGI(TAG, "pantalla atenuada (%d s sin tocar)", UI_DIM_AFTER_MS / 1000);
}

static void screen_dim_wake(void)
{
    if (!s_screen_dimmed) return;
    s_screen_dimmed = false;
    bsp_display_brightness_set(UI_BACKLIGHT_NORMAL_PCT);
    if (s_dim_overlay) lv_obj_add_flag(s_dim_overlay, LV_OBJ_FLAG_HIDDEN);
    lv_disp_trig_activity(NULL);
    ESP_LOGI(TAG, "pantalla encendida");
}

static void dim_overlay_clicked_cb(lv_event_t *e)
{
    (void)e;
    /* Este toque solo despierta: no llega al botón que hubiera debajo. */
    screen_dim_wake();
}

static void ui_tick_cb(lv_timer_t *t)
{
    (void)t;
    player_status_t st;
    player_get_status(&st);
    s_ui_st = st;
    now_update(&st);

    /* No atenuar durante el splash; una vez fuera, 60 s sin actividad de LVGL. */
    if (!s_screen_dimmed && !s_splash &&
        lv_disp_get_inactive_time(NULL) >= UI_DIM_AFTER_MS) {
        screen_dim_show();
    }

    if (s_active_tab == TAB_QUEUE &&
        (st.queue_gen != s_queue_seen_gen || st.queue_index != s_queue_seen_index)) {
        queue_refresh();
    }
}

/* ───────────────────────── overlay sin tarjeta ───────────────────────── */

static void overlay_retry_cb(lv_event_t *e)
{
    (void)e;
    esp_err_t err = sd_card_mount();
    if (err == ESP_OK) {
        s_sd_mounted = true;
        lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_text_color(s_sd_icon, col(C_ACCENT), 0);
        strcpy(s_cur_dir, SD_MOUNT_POINT);
        int n = library_scan_all();
        if (n > 0) {
            /* Igual que al arrancar: directo al reproductor, cargado en pausa. */
            ui_play_all_random(true, false);
        } else {
            ui_show_tab(TAB_NOW);
        }
    } else {
        char buf[160];
        snprintf(buf, sizeof(buf),
                 "No se pudo montar (%s).\nComprueba que está insertada y en FAT32.",
                 esp_err_to_name(err));
        set_label_text(s_overlay_detail, buf);
    }
}

static void overlay_build(void)
{
    s_overlay = make_obj(s_scr, 0, 0, UI_W, UI_H);
    lv_obj_set_style_bg_color(s_overlay, col(C_BG_TOP), 0);
    lv_obj_set_style_bg_grad_color(s_overlay, col(C_BG_BOT), 0);
    lv_obj_set_style_bg_grad_dir(s_overlay, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(s_overlay, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_overlay, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *circle = make_obj(s_overlay, 202, 44, 76, 76);
    lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(circle, col(0x121E30), 0);
    lv_obj_set_style_bg_opa(circle, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(circle, 1, 0);
    lv_obj_set_style_border_color(circle, col(0x24354E), 0);
    lv_obj_t *ico = make_label(circle, ICO_SDCARD, &ui_icons_32, C_ACCENT);
    lv_obj_set_style_text_opa(ico, LV_OPA_80, 0);
    lv_obj_center(ico);

    lv_obj_t *title = make_label(s_overlay, "Tarjeta microSD no encontrada",
                                 &ui_font_bold_20, C_TEXT);
    lv_obj_set_pos(title, 10, 134);
    lv_obj_set_width(title, 460);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *sub = make_label(s_overlay,
        "Inserta una tarjeta FAT32 con tus MP3\ny pulsa Reintentar.",
        &ui_font_14, C_TEXT_SOFT);
    lv_obj_set_pos(sub, 20, 166);
    lv_obj_set_width(sub, 440);
    lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);

    s_overlay_detail = make_label(s_overlay,
        "Comprueba que está bien insertada y formateada en FAT32.",
        &ui_font_12, C_TEXT_DIM);
    lv_obj_set_pos(s_overlay_detail, 20, 208);
    lv_obj_set_width(s_overlay_detail, 440);
    lv_obj_set_height(s_overlay_detail, 34);
    lv_label_set_long_mode(s_overlay_detail, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_overlay_detail, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *btn = make_btn(s_overlay, 155, 252, 170, 42, 21);
    lv_obj_set_style_bg_color(btn, col(C_ACCENT), 0);
    lv_obj_set_style_bg_grad_color(btn, col(C_ACCENT2), 0);
    lv_obj_set_style_bg_grad_dir(btn, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(btn, col(C_ACCENT), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(btn, 12, 0);
    lv_obj_set_style_shadow_color(btn, col(C_ACCENT), 0);
    lv_obj_set_style_shadow_opa(btn, LV_OPA_30, 0);
    lv_obj_set_style_shadow_ofs_y(btn, 4, 0);
    lv_obj_add_event_cb(btn, overlay_retry_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *bi = make_label(btn, ICO_REFRESH, &ui_icons_16, 0x06131C);
    lv_obj_set_pos(bi, 30, 13);
    lv_obj_t *bl = make_label(btn, "Reintentar", &ui_font_bold_16, 0x06131C);
    lv_obj_set_pos(bl, 54, 10);
    lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
}

/* ───────────────────────── splash de arranque ───────────────────────── */

static void splash_anim_cb(lv_timer_t *t)
{
    (void)t;
    uint32_t now = lv_tick_get();
    for (int i = 0; i < SPLASH_BARS; i++) {
        uint32_t phase = (now / 90U + (uint32_t)i * 37U) % 360U;
        /* Seno aproximado por tabla para no depender de libm en el bucle. */
        uint32_t tri = phase < 180U ? phase : 360U - phase;
        int h = 4 + (int)((tri * 18U) / 180U);
        /* Un poco de variación entre barras. */
        h += (i % 3) * 2;
        if (h > 24) h = 24;
        lv_obj_set_pos(s_splash_bars[i], 20 + i * 9, 306 - h);
        lv_obj_set_height(s_splash_bars[i], h);
    }
}

static void splash_end_cb(lv_timer_t *t)
{
    (void)t;
    if (s_splash_anim_timer) {
        lv_timer_del(s_splash_anim_timer);
        s_splash_anim_timer = NULL;
    }
    if (s_splash) {
        lv_obj_del(s_splash);
        s_splash = NULL;
    }
    s_splash_img = NULL;
}

void ui_splash_start(uint32_t duration_ms)
{
    if (!lvgl_port_lock(1000)) return;
    if (s_splash) {
        lvgl_port_unlock();
        return;
    }
    s_splash = make_obj(lv_layer_top(), 0, 0, UI_W, UI_H);
    lv_obj_add_flag(s_splash, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_splash, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_splash, col(0x000410), 0);
    lv_obj_set_style_bg_opa(s_splash, LV_OPA_COVER, 0);

    s_splash_img = lv_img_create(s_splash);
    lv_img_set_src(s_splash_img, &splash_logo_3_5);
    lv_obj_set_pos(s_splash_img, 0, 0);
    lv_obj_clear_flag(s_splash_img, LV_OBJ_FLAG_CLICKABLE);

    /* Banda superior: título musical sobre la zona oscura de la foto. */
    lv_obj_t *ico = make_label(s_splash, ICO_MUSIC, &ui_icons_20, C_ACCENT);
    lv_obj_set_pos(ico, 20, 12);
    lv_obj_t *title = make_label(s_splash, "MÚSICA EN RUTA", &ui_font_bold_20, C_TEXT);
    lv_obj_set_pos(title, 46, 8);
    lv_obj_t *brand = make_label(s_splash, "35mp3", &ui_font_bold_14, C_TEXT_SOFT);
    lv_obj_set_pos(brand, 404, 12);
    lv_obj_set_width(brand, 56);
    lv_obj_set_style_text_align(brand, LV_TEXT_ALIGN_RIGHT, 0);

    /* Banda inferior: ecualizador animado y mensaje de carga. */
    static const uint32_t bar_colors[SPLASH_BARS] = {
        0x35D0BA, 0x2CCBCB, 0x2BC4D9, 0x35B1F5, 0x4AA5FF,
        0x5E9AFF, 0x728FFF, 0x857FFF, 0x8B7BFF,
    };
    for (int i = 0; i < SPLASH_BARS; i++) {
        lv_obj_t *bar = make_obj(s_splash, 20 + i * 9, 306 - 18, 5, 18);
        lv_obj_set_style_bg_color(bar, col(bar_colors[i]), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(bar, 2, 0);
        s_splash_bars[i] = bar;
    }
    lv_obj_t *loading = make_label(s_splash, "Cargando biblioteca…", &ui_font_14, C_TEXT_SOFT);
    lv_obj_set_pos(loading, 250, 291);
    lv_obj_set_width(loading, 210);
    lv_obj_set_style_text_align(loading, LV_TEXT_ALIGN_RIGHT, 0);

    s_splash_anim_timer = lv_timer_create(splash_anim_cb, 80, NULL);
    splash_anim_cb(s_splash_anim_timer);
    lv_timer_t *end = lv_timer_create(splash_end_cb, duration_ms, NULL);
    lv_timer_set_repeat_count(end, 1);
    lv_obj_move_foreground(s_splash);
    lvgl_port_unlock();
}

/* ───────────────────────── API ───────────────────────── */

void ui_init(const mp3_prefs_t *prefs)
{
    if (prefs) s_prefs = *prefs;
    else {
        s_prefs.volume = 70;
        s_prefs.shuffle = false;
        s_prefs.repeat = 0;
        s_prefs.eq = 1;
    }
    s_last_volume = s_prefs.volume > 0 ? s_prefs.volume : 70;
    s_cur_dir[0] = '\0';
    row_styles_init();

    s_lib_entries = heap_caps_malloc(sizeof(lib_entry_t) * LIB_MAX,
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_lib_entries) {
        ESP_LOGE(TAG, "sin memoria para las entradas de la biblioteca");
    }

    if (!lvgl_port_lock(2000)) {
        ESP_LOGE(TAG, "no se pudo bloquear LVGL en ui_init");
        return;
    }
    s_scr = lv_scr_act();
    lv_obj_set_style_bg_color(s_scr, col(C_BG_TOP), 0);
    lv_obj_set_style_bg_grad_color(s_scr, col(C_BG_BOT), 0);
    lv_obj_set_style_bg_grad_dir(s_scr, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

    topbar_build();
    now_build();
    lib_build();
    queue_build();
    overlay_build();

    /* Capa invisible que recoge el primer toque cuando la pantalla está
     * atenuada; se crea encima de todo y se muestra solo en reposo. */
    s_dim_overlay = make_obj(lv_layer_top(), 0, 0, UI_W, UI_H);
    lv_obj_set_style_bg_opa(s_dim_overlay, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(s_dim_overlay, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_dim_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_dim_overlay, dim_overlay_clicked_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(s_dim_overlay, LV_OBJ_FLAG_HIDDEN);

    lv_obj_add_flag(s_page[TAB_LIB], LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_page[TAB_QUEUE], LV_OBJ_FLAG_HIDDEN);
    s_active_tab = TAB_NOW;
    update_tab_styles();

    update_volume_ui(s_prefs.volume);
    update_shuffle_ui();
    update_repeat_ui();
    update_fade_ui();
    update_eq_ui();

    lv_timer_create(ui_tick_cb, 60, NULL);
    lvgl_port_unlock();

    player_set_volume(s_prefs.volume);
    player_set_shuffle(s_prefs.shuffle);
    player_set_repeat((player_repeat_t)s_prefs.repeat);
    player_set_fade(s_prefs.fade);
    audio_set_eq_mode(s_prefs.eq);
}

void ui_set_sd_state(bool mounted, const char *detail)
{
    if (!lvgl_port_lock(1000)) return;
    s_sd_mounted = mounted;
    if (mounted) {
        lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_text_color(s_sd_icon, col(C_ACCENT), 0);
        if (s_cur_dir[0] == '\0') strcpy(s_cur_dir, SD_MOUNT_POINT);
        if (s_active_tab == TAB_LIB) lib_refresh();
    } else {
        if (s_cur_dir[0] == '\0') strcpy(s_cur_dir, SD_MOUNT_POINT);
        lv_obj_clear_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_text_color(s_sd_icon, col(C_ERROR), 0);
        if (detail && detail[0]) set_label_text(s_overlay_detail, detail);
        lv_obj_move_foreground(s_overlay);
    }
    lvgl_port_unlock();
}

bool ui_sd_is_mounted(void)
{
    return s_sd_mounted;
}

void ui_cover_begin(uint32_t gen)
{
    atomic_store(&s_cover_gen, gen);
    if (!lvgl_port_lock(1000)) return;
    if (s_cover_img) {
        lv_obj_add_flag(s_cover_img, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_cover_placeholder) {
        lv_obj_clear_flag(s_cover_placeholder, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_cover_box) lv_obj_invalidate(s_cover_box);
    lvgl_port_unlock();
}

bool ui_cover_is_current(uint32_t gen)
{
    return atomic_load(&s_cover_gen) == gen;
}

void ui_set_cover(uint32_t gen, const uint16_t *pixels)
{
    if (!pixels) return;
    if (atomic_load(&s_cover_gen) != gen) return;
    if (!lvgl_port_lock(1000)) return;
    if (s_stream_view) {
        /* Llega una carátula mientras se ve el streaming: se guarda para
         * enseñarla al volver a la pista, sin tapar la vista "EN DIRECTO". */
        if (s_cover_buf) {
            memcpy(s_cover_buf, pixels, 144 * 144 * 2);
            s_cover_pending_show = true;
        }
        lvgl_port_unlock();
        return;
    }
    if (s_cover_buf && s_cover_img) {
        if (atomic_load(&s_cover_gen) == gen) {
            memcpy(s_cover_buf, pixels, 144 * 144 * 2);
            lv_obj_clear_flag(s_cover_img, LV_OBJ_FLAG_HIDDEN);
            if (s_cover_placeholder) {
                lv_obj_add_flag(s_cover_placeholder, LV_OBJ_FLAG_HIDDEN);
            }
            lv_obj_invalidate(s_cover_img);
        }
    }
    lvgl_port_unlock();
}
