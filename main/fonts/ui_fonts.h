/* Tipografías de la interfaz del reproductor.
 *
 * Texto: Inter 4.0 (Regular y Bold). El subconjunto principal cubre latino
 * (ASCII, Latin-1, Latin Extended-A, comillas y rayas, euro); cada tamaño
 * enlaza con un subconjunto extra (latín extendido-B, griego, cirílico,
 * vietnamita, puntuación general y signos de letra) que a su vez cae en SimSun.
 * Iconos: FontAwesome 5 Free (Solid + Brands), solo los glifos que usa la UI.
 * Generadas con lv_font_conv 4bpp sin compresión (ver README.md).
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const lv_font_t ui_font_12;
extern const lv_font_t ui_font_14;
extern const lv_font_t ui_font_16;
extern const lv_font_t ui_font_18;

extern const lv_font_t ui_font_bold_12;
extern const lv_font_t ui_font_bold_14;
extern const lv_font_t ui_font_bold_16;
extern const lv_font_t ui_font_bold_20;

extern const lv_font_t ui_font_extra_14;
extern const lv_font_t ui_font_extra_16;
extern const lv_font_t ui_font_extra_18;
extern const lv_font_t ui_font_extra_bold_20;

extern const lv_font_t ui_icons_16;
extern const lv_font_t ui_icons_20;
extern const lv_font_t ui_icons_24;
extern const lv_font_t ui_icons_28;
extern const lv_font_t ui_icons_32;
extern const lv_font_t ui_icons_48;




/* Glifos FontAwesome 5 (UTF-8). */
#define ICO_MUSIC            "\xEF\x80\x81"   /* U+F001 */
#define ICO_CHECK            "\xEF\x80\x8C"   /* U+F00C */
#define ICO_CLOSE            "\xEF\x80\x8D"   /* U+F00D */
#define ICO_POWER            "\xEF\x80\x91"   /* U+F011 */
#define ICO_GEAR             "\xEF\x80\x93"   /* U+F013 */
#define ICO_HOME             "\xEF\x80\x95"   /* U+F015 */
#define ICO_CLOCK            "\xEF\x80\x97"   /* U+F017 */
#define ICO_REPEAT           "\xEF\x80\x9E"   /* U+F01E */
#define ICO_REFRESH          "\xEF\x80\xA1"   /* U+F021 */
#define ICO_HEADPHONES       "\xEF\x80\xA5"   /* U+F025 */
#define ICO_VOL_OFF          "\xEF\x80\xA6"   /* U+F026 */
#define ICO_VOL_DOWN         "\xEF\x80\xA7"   /* U+F027 */
#define ICO_VOL_UP           "\xEF\x80\xA8"   /* U+F028 */
#define ICO_LIST             "\xEF\x80\xBA"   /* U+F03A */
#define ICO_IMAGE            "\xEF\x80\xBE"   /* U+F03E */
#define ICO_PREV             "\xEF\x81\x88"   /* U+F048 */
#define ICO_PLAY             "\xEF\x81\x8B"   /* U+F04B */
#define ICO_PAUSE            "\xEF\x81\x8C"   /* U+F04C */
#define ICO_STOP             "\xEF\x81\x8D"   /* U+F04D */
#define ICO_NEXT             "\xEF\x81\x91"   /* U+F051 */
#define ICO_CHEVRON_LEFT     "\xEF\x81\x93"   /* U+F053 */
#define ICO_CHEVRON_RIGHT    "\xEF\x81\x94"   /* U+F054 */
#define ICO_TIMES_CIRCLE     "\xEF\x81\x97"   /* U+F057 */
#define ICO_CHECK_CIRCLE     "\xEF\x81\x98"   /* U+F058 */
#define ICO_INFO             "\xEF\x81\x9A"   /* U+F05A */
#define ICO_ARROW_LEFT       "\xEF\x81\xA0"   /* U+F060 */
#define ICO_ARROW_UP         "\xEF\x81\xA2"   /* U+F062 */
#define ICO_WARNING          "\xEF\x81\xB1"   /* U+F071 */
#define ICO_SHUFFLE          "\xEF\x81\xB4"   /* U+F074 */
#define ICO_CHEVRON_UP       "\xEF\x81\xB7"   /* U+F077 */
#define ICO_CHEVRON_DOWN     "\xEF\x81\xB8"   /* U+F078 */
#define ICO_FOLDER           "\xEF\x81\xBB"   /* U+F07B */
#define ICO_FOLDER_OPEN      "\xEF\x81\xBC"   /* U+F07C */
#define ICO_SAVE             "\xEF\x83\x87"   /* U+F0C7 */
#define ICO_BARS             "\xEF\x83\x89"   /* U+F0C9 */
#define ICO_LIST_UL          "\xEF\x83\x8A"   /* U+F0CA */
#define ICO_SUN              "\xEF\x86\x85"   /* U+F185 */
#define ICO_MOON             "\xEF\x86\x86"   /* U+F186 */
#define ICO_SLIDERS          "\xEF\x87\x9E"   /* U+F1DE */
#define ICO_REPEAT2          "\xEF\x8B\xB1"   /* U+F2F1 */
#define ICO_DISC             "\xEF\x94\x9F"   /* U+F51F */
#define ICO_HEADPHONES_ALT   "\xEF\x96\x8F"   /* U+F58F */
#define ICO_MUTE             "\xEF\x9A\xA9"   /* U+F6A9 */
#define ICO_SDCARD           "\xEF\x9F\x82"   /* U+F7C2 */

#ifdef __cplusplus
}
#endif
