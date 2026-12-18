#include "id3.h"

#include <string.h>
#include <stdlib.h>
#include <ctype.h>

/* ───────────────────────── tabla de géneros ID3v1 ───────────────────────── */

static const char *const k_genres[] = {
    "Blues", "Classic Rock", "Country", "Dance", "Disco", "Funk", "Grunge",
    "Hip-Hop", "Jazz", "Metal", "New Age", "Oldies", "Other", "Pop", "R&B",
    "Rap", "Reggae", "Rock", "Techno", "Industrial", "Alternative", "Ska",
    "Death Metal", "Pranks", "Soundtrack", "Euro-Techno", "Ambient", "Trip-Hop",
    "Vocal", "Jazz+Funk", "Fusion", "Trance", "Classical", "Instrumental",
    "Acid", "House", "Game", "Sound Clip", "Gospel", "Noise", "AlternRock",
    "Bass", "Soul", "Punk", "Space", "Meditative", "Instrumental Pop",
    "Instrumental Rock", "Ethnic", "Gothic", "Darkwave", "Techno-Industrial",
    "Electronic", "Pop-Folk", "Eurodance", "Dream", "Southern Rock", "Comedy",
    "Cult", "Gangsta", "Top 40", "Christian Rap", "Pop/Funk", "Jungle",
    "Native American", "Cabaret", "New Wave", "Psychedelic", "Rave",
    "Showtunes", "Trailer", "Lo-Fi", "Tribal", "Acid Punk", "Acid Jazz",
    "Polka", "Retro", "Musical", "Rock & Roll", "Hard Rock", "Folk",
    "Folk-Rock", "National Folk", "Swing", "Fast Fusion", "Bebop", "Latin",
    "Revival", "Celtic", "Bluegrass", "Avantgarde", "Gothic Rock",
    "Progressive Rock", "Psychedelic Rock", "Symphonic Rock", "Slow Rock",
    "Big Band", "Chorus", "Easy Listening", "Acoustic", "Humour", "Speech",
    "Chanson", "Opera", "Chamber Music", "Sonata", "Symphony", "Booty Bass",
    "Primus", "Porn Groove", "Satire", "Slow Jam", "Club", "Tango", "Samba",
    "Folklore", "Ballad", "Power Ballad", "Rhythmic Soul", "Freestyle", "Duet",
    "Punk Rock", "Drum Solo", "A capella", "Euro-House", "Dance Hall", "Goa",
    "Drum & Bass", "Club-House", "Hardcore", "Terror", "Indie", "BritPop",
    "Negerpunk", "Polsk Punk", "Beat", "Christian Gangsta Rap", "Heavy Metal",
    "Black Metal", "Crossover", "Contemporary Christian", "Christian Rock",
    "Merengue", "Salsa", "Thrash Metal", "Anime", "JPop", "Synthpop",
};

const char *mp3_genre_name(int id)
{
    if (id < 0 || id >= (int)(sizeof(k_genres) / sizeof(k_genres[0]))) {
        return NULL;
    }
    return k_genres[id];
}

/* ───────────────────────── utilidades de bytes ───────────────────────── */

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static uint32_t be24(const uint8_t *p)
{
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t syncsafe32(const uint8_t *p)
{
    return ((uint32_t)(p[0] & 0x7F) << 21) |
           ((uint32_t)(p[1] & 0x7F) << 14) |
           ((uint32_t)(p[2] & 0x7F) << 7) |
           (uint32_t)(p[3] & 0x7F);
}

/* ───────────────────────── conversión a UTF-8 ───────────────────────── */

static void utf8_put(char *dst, size_t dstsz, size_t *out, uint32_t cp)
{
    if (*out + 1 >= dstsz) {
        return;
    }
    if (cp < 0x80) {
        dst[(*out)++] = (char)cp;
    } else if (cp < 0x800) {
        if (*out + 2 >= dstsz) return;
        dst[(*out)++] = (char)(0xC0 | (cp >> 6));
        dst[(*out)++] = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        if (*out + 3 >= dstsz) return;
        dst[(*out)++] = (char)(0xE0 | (cp >> 12));
        dst[(*out)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        dst[(*out)++] = (char)(0x80 | (cp & 0x3F));
    } else {
        if (*out + 4 >= dstsz) return;
        dst[(*out)++] = (char)(0xF0 | (cp >> 18));
        dst[(*out)++] = (char)(0x80 | ((cp >> 12) & 0x3F));
        dst[(*out)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        dst[(*out)++] = (char)(0x80 | (cp & 0x3F));
    }
}

static void copy_str(char *dst, const char *src, size_t dstsz)
{
    if (!dst || dstsz == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= dstsz) n = dstsz - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void trim_ends(char *s)
{
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    size_t start = 0;
    while (s[start] && isspace((unsigned char)s[start])) {
        start++;
    }
    if (start > 0) {
        memmove(s, s + start, len - start + 1);
    }
}

/* cp1252_80: bytes 0x80-0x9F de Windows-1252. ID3v2.3 llama "ISO-8859-1" a
 * la codificación 0, pero en la practica muchas etiquetas usan CP1252
 * (comillas tipograficas, guiones, euro, puntos suspensivos...). Los huecos
 * sin caracter (0x81, 0x8D, 0x8F, 0x90, 0x9D) se sustituyen por '?'. */
static const uint16_t cp1252_80[32] = {
    0x20AC, '?',    0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, '?',    0x017D, '?',
    '?',    0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, '?',    0x017E, 0x0178,
};

static void decode_latin1(const uint8_t *src, size_t len, char *dst, size_t dstsz, bool fixed_field)
{
    size_t out = 0;
    if (dstsz == 0) return;
    if (fixed_field) {
        while (len > 0 && (src[len - 1] == 0 || src[len - 1] == ' ')) len--;
    }
    for (size_t i = 0; i < len; i++) {
        if (src[i] == 0) break;
        uint32_t cp = src[i];
        if (cp >= 0x80 && cp <= 0x9F) cp = cp1252_80[cp - 0x80];
        if (cp < 0x20 && cp != '\t') {
            if (cp == '\r' || cp == '\n') cp = ' ';
            else continue;
        }
        utf8_put(dst, dstsz, &out, cp);
    }
    dst[out < dstsz ? out : dstsz - 1] = '\0';
    if (!fixed_field) trim_ends(dst);
}

static bool valid_utf8_sequence(const uint8_t *p, size_t avail, size_t *seq_len, uint32_t *cp)
{
    uint8_t c = p[0];
    if (c < 0x80) {
        *seq_len = 1;
        *cp = c;
        return true;
    }
    size_t n;
    uint32_t v;
    if ((c & 0xE0) == 0xC0) { n = 2; v = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { n = 3; v = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { n = 4; v = c & 0x07; }
    else return false;
    if (n > avail) return false;
    for (size_t i = 1; i < n; i++) {
        if ((p[i] & 0xC0) != 0x80) return false;
        v = (v << 6) | (p[i] & 0x3F);
    }
    /* Rechazar sobrelargos y surrogates. */
    if ((n == 2 && v < 0x80) || (n == 3 && v < 0x800) || (n == 4 && v < 0x10000) ||
        (v >= 0xD800 && v <= 0xDFFF) || v > 0x10FFFF) {
        return false;
    }
    *seq_len = n;
    *cp = v;
    return true;
}

static void decode_utf8(const uint8_t *src, size_t len, char *dst, size_t dstsz)
{
    size_t out = 0, i = 0;
    if (dstsz == 0) return;
    if (len >= 3 && src[0] == 0xEF && src[1] == 0xBB && src[2] == 0xBF) i = 3;
    while (i < len) {
        if (src[i] == 0) break;
        size_t n;
        uint32_t cp;
        if (!valid_utf8_sequence(src + i, len - i, &n, &cp)) {
            utf8_put(dst, dstsz, &out, '?');
            i++;
            continue;
        }
        if (cp == '\r' || cp == '\n') cp = ' ';
        else if (cp < 0x20 && cp != '\t') { i += n; continue; }
        utf8_put(dst, dstsz, &out, cp);
        i += n;
    }
    dst[out < dstsz ? out : dstsz - 1] = '\0';
    trim_ends(dst);
}

static void decode_utf16(const uint8_t *src, size_t len, bool big_endian, bool has_bom, char *dst, size_t dstsz)
{
    size_t out = 0, i = 0;
    if (dstsz == 0) return;
    if (has_bom && len >= 2) {
        if (src[0] == 0xFE && src[1] == 0xFF) { big_endian = true; i = 2; }
        else if (src[0] == 0xFF && src[1] == 0xFE) { big_endian = false; i = 2; }
        else {
            /* Sin BOM: deducir por el primer carácter ASCII. */
            if (len >= 2) big_endian = (src[0] != 0);
        }
    }
    while (i + 1 < len) {
        uint16_t w = big_endian ? ((uint16_t)src[i] << 8 | src[i + 1])
                                : ((uint16_t)src[i + 1] << 8 | src[i]);
        i += 2;
        if (w == 0) break;
        uint32_t cp = w;
        if (w >= 0xD800 && w <= 0xDBFF) {
            if (i + 1 < len) {
                uint16_t w2 = big_endian ? ((uint16_t)src[i] << 8 | src[i + 1])
                                         : ((uint16_t)src[i + 1] << 8 | src[i]);
                if (w2 >= 0xDC00 && w2 <= 0xDFFF) {
                    cp = 0x10000 + (((uint32_t)(w - 0xD800) << 10) | (w2 - 0xDC00));
                    i += 2;
                } else {
                    cp = '?';
                }
            } else {
                cp = '?';
            }
        } else if (w >= 0xDC00 && w <= 0xDFFF) {
            cp = '?';
        }
        if (cp == '\r' || cp == '\n') cp = ' ';
        else if (cp < 0x20 && cp != '\t') continue;
        utf8_put(dst, dstsz, &out, cp);
    }
    dst[out < dstsz ? out : dstsz - 1] = '\0';
    trim_ends(dst);
}

static void decode_text(const uint8_t *data, size_t len, uint8_t encoding, char *dst, size_t dstsz)
{
    dst[0] = '\0';
    if (len == 0) return;
    switch (encoding) {
    case 0:
        decode_latin1(data, len, dst, dstsz, false);
        break;
    case 1:
        decode_utf16(data, len, false, true, dst, dstsz);
        break;
    case 2:
        decode_utf16(data, len, true, false, dst, dstsz);
        break;
    case 3:
        decode_utf8(data, len, dst, dstsz);
        break;
    default:
        break;
    }
}

/* ───────────────────────── etiquetas ID3v1 ───────────────────────── */

static void parse_id3v1(const uint8_t *buf, mp3_meta_t *m)
{
    char tmp[64];

    if (m->title[0] == '\0') {
        decode_latin1(buf + 3, 30, tmp, sizeof(tmp), true);
        if (tmp[0]) {
            copy_str(m->title, tmp, sizeof(m->title) - 1);
            m->title[sizeof(m->title) - 1] = '\0';
        }
    }
    if (m->artist[0] == '\0') {
        decode_latin1(buf + 33, 30, tmp, sizeof(tmp), true);
        if (tmp[0]) {
            copy_str(m->artist, tmp, sizeof(m->artist) - 1);
            m->artist[sizeof(m->artist) - 1] = '\0';
        }
    }
    if (m->album[0] == '\0') {
        decode_latin1(buf + 63, 30, tmp, sizeof(tmp), true);
        if (tmp[0]) {
            copy_str(m->album, tmp, sizeof(m->album) - 1);
            m->album[sizeof(m->album) - 1] = '\0';
        }
    }
    if (m->year[0] == '\0') {
        decode_latin1(buf + 93, 4, tmp, sizeof(tmp), true);
        if (tmp[0]) {
            copy_str(m->year, tmp, sizeof(m->year) - 1);
            m->year[sizeof(m->year) - 1] = '\0';
        }
    }
    if (m->track_num == 0 && buf[125] == 0 && buf[126] != 0) {
        m->track_num = buf[126];
    }
    if (m->genre[0] == '\0') {
        const char *g = mp3_genre_name(buf[127]);
        if (g) {
            copy_str(m->genre, g, sizeof(m->genre) - 1);
            m->genre[sizeof(m->genre) - 1] = '\0';
        }
    }
}

/* ───────────────────────── etiqueta ID3v2 ───────────────────────── */

static bool id_eq(const char *id, const char *want)
{
    return strcmp(id, want) == 0;
}

static void parse_track(const char *s, int *num, int *total)
{
    while (*s && !isdigit((unsigned char)*s)) s++;
    if (!*s) return;
    int n = 0;
    while (isdigit((unsigned char)*s)) { n = n * 10 + (*s - '0'); s++; }
    *num = n;
    while (*s && *s != '/') s++;
    if (*s == '/') {
        s++;
        int t = 0;
        while (isdigit((unsigned char)*s)) { t = t * 10 + (*s - '0'); s++; }
        if (t > 0) *total = t;
    }
}

static void resolve_genre(const char *raw, char *out, size_t outsz)
{
    out[0] = '\0';
    if (!raw[0]) return;
    const char *p = raw;
    while (*p == ' ') p++;
    int id = -1;
    if (*p == '(') {
        p++;
        if (isdigit((unsigned char)*p)) {
            id = 0;
            while (isdigit((unsigned char)*p)) { id = id * 10 + (*p - '0'); p++; }
        }
        if (*p == ')' && id >= 0) {
            p++;
            if (*p) {
                /* "(17)Rock" o "(17)": si queda texto, ese texto manda. */
                copy_str(out, p, outsz - 1);
                out[outsz - 1] = '\0';
                trim_ends(out);
                return;
            }
        } else {
            id = -1;
        }
    } else if (isdigit((unsigned char)*p)) {
        int v = 0;
        const char *q = p;
        while (isdigit((unsigned char)*q)) { v = v * 10 + (*q - '0'); q++; }
        if (*q == '\0') {
            id = v;
        }
    }
    if (id >= 0) {
        const char *g = mp3_genre_name(id);
        if (g) {
            copy_str(out, g, outsz - 1);
            out[outsz - 1] = '\0';
            return;
        }
    }
    copy_str(out, raw, outsz - 1);
    out[outsz - 1] = '\0';
    trim_ends(out);
}

static void normalize_year(const char *raw, char *out, size_t outsz)
{
    out[0] = '\0';
    if (!raw[0]) return;
    const char *p = raw;
    while (*p && !isdigit((unsigned char)*p)) p++;
    if (isdigit((unsigned char)p[0]) && isdigit((unsigned char)p[1]) &&
        isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3])) {
        snprintf(out, outsz, "%.4s", p);
    } else {
        copy_str(out, raw, outsz - 1);
        out[outsz - 1] = '\0';
    }
}

static bool frame_id_valid(const uint8_t *id, int idlen)
{
    for (int i = 0; i < idlen; i++) {
        uint8_t c = id[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
    }
    return true;
}

static bool mime_is_jpeg(const uint8_t *mime, size_t len)
{
    if (len == 0) return true; /* se comprueba el SOI en la tarea de portadas */
    if (len > 64) len = 64;
    bool has_png = false, has_jpg = false;
    for (size_t i = 0; i < len; i++) {
        uint8_t c = mime[i];
        if (c >= 'A' && c <= 'Z') c = (uint8_t)(c - 'A' + 'a');
        if (c == 'p' && i + 2 < len) {
            uint8_t a = mime[i + 1] | 0x20, b = mime[i + 2] | 0x20;
            if (a == 'n' && b == 'g') has_png = true;
        }
        if (c == 'j' && i + 2 < len) {
            uint8_t a = mime[i + 1] | 0x20, b = mime[i + 2] | 0x20;
            if ((a == 'p' && b == 'g') || (a == 'p' && i + 3 < len && (mime[i + 3] | 0x20) == 'e')) {
                has_jpg = true;
            }
        }
    }
    return has_jpg || !has_png;
}

/* Extrae del frame APIC/PIC la posición de la imagen. Devuelve picture type
 * (0..20) o -1, y rellena off/size. */
static int parse_apic_header(const uint8_t *b, size_t n, int ver, uint32_t fsize,
                             uint32_t frame_data_offset, uint32_t *img_off, uint32_t *img_size,
                             bool *is_jpeg)
{
    if (n < 5) return -1;
    uint8_t enc = b[0];
    size_t p = 1;
    bool jpeg = false;
    if (ver == 2) {
        if (n < 5) return -1;
        jpeg = (b[1] == 'J' || b[1] == 'j');
        p = 4;
    } else {
        size_t mstart = p;
        while (p < n && b[p] != 0) p++;
        if (p >= n) return -1;
        jpeg = mime_is_jpeg(b + mstart, p - mstart);
        p++; /* NUL del MIME */
    }
    if (p >= n) return -1;
    int pic_type = b[p++];
    if (enc == 0 || enc == 3) {
        while (p < n && b[p] != 0) p++;
        if (p >= n) return -1;
        p++;
    } else if (enc == 1 || enc == 2) {
        bool found = false;
        while (p + 1 < n) {
            if (b[p] == 0 && b[p + 1] == 0) { p += 2; found = true; break; }
            p += 2;
        }
        if (!found) return -1;
    } else {
        return -1;
    }
    if (p >= fsize || p >= n) return -1;
    *img_off = frame_data_offset + (uint32_t)p;
    *img_size = fsize - (uint32_t)p;
    *is_jpeg = jpeg;
    return pic_type;
}

static void parse_id3v2(FILE *f, mp3_meta_t *m, int ver, uint32_t tag_size)
{
    uint8_t *buf = malloc(4096);
    if (!buf) return;
    uint32_t body_pos = 0;

    /* Extended header (raro). */
    uint8_t flags = 0;
    if (fseek(f, 5, SEEK_SET) == 0 && fread(&flags, 1, 1, f) != 1) flags = 0;

    uint32_t tag_body_file = 10;
    if ((flags & 0x40) && ver >= 3) {
        uint8_t e[4];
        if (fseek(f, 10, SEEK_SET) == 0 && fread(e, 1, 4, f) == 4) {
            uint32_t esz = (ver == 4) ? syncsafe32(e) : be32(e);
            if (ver == 4) {
                if (esz >= 4) body_pos = esz;
            } else {
                body_pos = esz + 4;
            }
            if (body_pos > tag_size) body_pos = 0;
        }
    }

    bool have_front = false;

    const size_t hlen = (ver == 2) ? 6 : 10;
    while (body_pos + hlen <= tag_size) {
        uint8_t hdr[10];
        fseek(f, (long)(tag_body_file + body_pos), SEEK_SET);
        if (fread(hdr, 1, hlen, f) != hlen) break;

        if (hdr[0] == 0) break; /* padding */

        char id[5] = {0};
        int idlen = (ver == 2) ? 3 : 4;
        memcpy(id, hdr, (size_t)idlen);
        if (!frame_id_valid(hdr, idlen)) break;

        uint32_t fsize;
        uint8_t flag1 = 0, flag2 = 0;
        if (ver == 2) {
            fsize = be24(hdr + 3);
        } else {
            fsize = (ver == 4) ? syncsafe32(hdr + 4) : be32(hdr + 4);
            if (ver >= 3) {
                flag1 = hdr[8];
                flag2 = hdr[9];
            }
        }
        if (fsize == 0 || body_pos + hlen + fsize > tag_size) break;

        uint32_t data_file_off = tag_body_file + body_pos + (uint32_t)hlen;

        bool unsupported = false;
        uint32_t data_extra = 0;
        (void)flag1; /* flag1 = estado del frame; no afecta al contenido */
        if (ver == 3) {
            /* Los flags de formato están en el SEGUNDO byte (hdr[9]). */
            if (flag2 & 0x80) unsupported = true; /* compresión */
            if (flag2 & 0x40) unsupported = true; /* cifrado */
            if (flag2 & 0x20) unsupported = true; /* agrupado */
        } else if (ver == 4) {
            if (flag2 & 0x08) unsupported = true; /* compresión */
            if (flag2 & 0x04) unsupported = true; /* cifrado */
            if (flag2 & 0x02) unsupported = true; /* unsynchronisation por frame */
            if (flag2 & 0x40) unsupported = true; /* agrupado */
            if (flag2 & 0x01) data_extra = 4;      /* data length indicator */
        } else if (ver == 2) {
            /* v2.2 no tiene flags por frame. */
        }
        if (fsize < data_extra) unsupported = true;

        if (!unsupported) {
            bool is_text = false;
            bool is_apic = false;
            if (ver == 2) {
                is_text = (id[0] == 'T');
                is_apic = id_eq(id, "PIC");
            } else {
                is_text = (id[0] == 'T');
                is_apic = id_eq(id, "APIC");
            }

            if (is_text) {
                uint32_t to_read = fsize - data_extra;
                if (to_read > 4096) to_read = 4096;
                fseek(f, (long)(data_file_off + data_extra), SEEK_SET);
                size_t got = fread(buf, 1, to_read, f);
                if (got >= 2) {
                    uint8_t enc = buf[0];
                    char val[192];
                    decode_text(buf + 1, got - 1, enc, val, sizeof(val));
                    if (val[0]) {
                        if (id_eq(id, "TIT2") || id_eq(id, "TT2")) {
                            if (!m->title[0]) copy_str(m->title, val, sizeof(m->title) - 1);
                        } else if (id_eq(id, "TPE1") || id_eq(id, "TP1")) {
                            if (!m->artist[0]) copy_str(m->artist, val, sizeof(m->artist) - 1);
                        } else if (id_eq(id, "TALB") || id_eq(id, "TAL")) {
                            if (!m->album[0]) copy_str(m->album, val, sizeof(m->album) - 1);
                        } else if (id_eq(id, "TYER") || id_eq(id, "TYE") ||
                                   id_eq(id, "TDRC") || id_eq(id, "TORY") || id_eq(id, "TOR")) {
                            if (!m->year[0]) normalize_year(val, m->year, sizeof(m->year));
                        } else if (id_eq(id, "TCON") || id_eq(id, "TCO")) {
                            if (!m->genre[0]) resolve_genre(val, m->genre, sizeof(m->genre));
                        } else if (id_eq(id, "TRCK") || id_eq(id, "TRK")) {
                            if (m->track_num == 0) parse_track(val, &m->track_num, &m->track_total);
                        }
                    }
                }
            } else if (is_apic) {
                uint32_t to_read = fsize - data_extra;
                if (to_read > 4096) to_read = 4096;
                fseek(f, (long)(data_file_off + data_extra), SEEK_SET);
                size_t got = fread(buf, 1, to_read, f);
                uint32_t ioff = 0, isize = 0;
                bool jpeg = false;
                int type = parse_apic_header(buf, got, ver, fsize - data_extra,
                                             data_file_off + data_extra, &ioff, &isize, &jpeg);
                if (type >= 0 && jpeg && isize > 0) {
                    bool take = false;
                    if (type == 3 && !have_front) take = true;
                    else if (!m->has_cover) take = true;
                    if (take) {
                        m->cover_offset = ioff;
                        m->cover_size = isize;
                        m->has_cover = true;
                        if (type == 3) have_front = true;
                    }
                }
            }
        }

        body_pos += (uint32_t)hlen + fsize;
    }

    /* Asegurar terminadores aunque strncpy haya truncado. */
    m->title[sizeof(m->title) - 1] = '\0';
    m->artist[sizeof(m->artist) - 1] = '\0';
    m->album[sizeof(m->album) - 1] = '\0';
    m->year[sizeof(m->year) - 1] = '\0';
    m->genre[sizeof(m->genre) - 1] = '\0';
    free(buf);
}

/* ───────────────────────── cabecera de frame MP3 ───────────────────────── */

typedef struct {
    int version;              /* 1, 2, 25 */
    int bitrate_kbps;
    int sample_rate;
    int channels;
    int frame_size;
    int samples_per_frame;
} mp3_frame_t;

static bool parse_frame_header(const uint8_t *h, mp3_frame_t *out)
{
    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0) return false;
    int vbits = (h[1] >> 3) & 0x3;
    if (vbits == 1) return false;
    int version = (vbits == 3) ? 1 : (vbits == 2) ? 2 : 25;
    int layer_bits = (h[1] >> 1) & 0x3;
    if (layer_bits != 1) return false; /* solo Layer III */
    int br_idx = (h[2] >> 4) & 0xF;
    int sr_idx = (h[2] >> 2) & 0x3;
    if (br_idx == 0 || br_idx == 15 || sr_idx == 3) return false;
    int padding = (h[2] >> 1) & 1;
    int mode = (h[3] >> 6) & 0x3;
    static const int br_v1[16] = {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0};
    static const int br_v2[16] = {0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0};
    static const int sr_v1[3] = {44100, 48000, 32000};
    int bitrate = (version == 1) ? br_v1[br_idx] : br_v2[br_idx];
    int sr = sr_v1[sr_idx];
    if (version == 2) sr /= 2;
    else if (version == 25) sr /= 4;
    if (bitrate <= 0 || sr <= 0) return false;
    int samples = (version == 1) ? 1152 : 576;
    int frame_size;
    if (version == 1) frame_size = (144 * bitrate * 1000) / sr + padding;
    else frame_size = (72 * bitrate * 1000) / sr + padding;
    if (frame_size < 24) return false;
    out->version = version;
    out->bitrate_kbps = bitrate;
    out->sample_rate = sr;
    out->channels = (mode == 3) ? 1 : 2;
    out->frame_size = frame_size;
    out->samples_per_frame = samples;
    return true;
}

static bool probe_next_frame(FILE *f, uint32_t off, uint32_t audio_end, mp3_frame_t *next)
{
    if (off + 4 > audio_end) return true; /* sin siguiente: nos vale */
    uint8_t h[4];
    if (fseek(f, (long)off, SEEK_SET) != 0) return false;
    if (fread(h, 1, 4, f) != 4) return false;
    return parse_frame_header(h, next);
}

static void parse_xing(FILE *f, mp3_meta_t *m, const mp3_frame_t *fr)
{
    if (fr->frame_size > 4096) return;
    uint8_t *buf = malloc((size_t)fr->frame_size);
    if (!buf) return;
    if (fseek(f, (long)m->first_frame_offset, SEEK_SET) != 0 ||
        fread(buf, 1, (size_t)fr->frame_size, f) != (size_t)fr->frame_size) {
        free(buf);
        return;
    }
    int side = (fr->version == 1) ? (fr->channels == 1 ? 17 : 32)
                                 : (fr->channels == 1 ? 9 : 17);
    uint32_t x = 4 + (uint32_t)side;
    if (x + 8 > (uint32_t)fr->frame_size) { free(buf); return; }
    if (memcmp(buf + x, "Xing", 4) != 0 && memcmp(buf + x, "Info", 4) != 0) {
        free(buf);
        return;
    }
    m->vbr = (memcmp(buf + x, "Xing", 4) == 0);
    uint32_t flags = be32(buf + x + 4);
    uint32_t p = x + 8;
    bool ok = true;
    if (flags & 0x01) {
        if (p + 4 > (uint32_t)fr->frame_size) { ok = false; }
        else { m->xing_frames = be32(buf + p); p += 4; }
    }
    if (ok && (flags & 0x02)) {
        if (p + 4 > (uint32_t)fr->frame_size) { ok = false; }
        else { m->xing_bytes = be32(buf + p); p += 4; }
    }
    if (ok && (flags & 0x04)) {
        if (p + 100 > (uint32_t)fr->frame_size) { ok = false; }
        else {
            memcpy(m->toc, buf + p, 100);
            m->has_toc = true;
            p += 100;
        }
    }
    if (ok && (flags & 0x08)) {
        if (p + 4 > (uint32_t)fr->frame_size) { ok = false; }
        else { p += 4; }
    }
    if (ok && p + 24 <= (uint32_t)fr->frame_size) {
        /* Etiqueta LAME: encoder[9] + ... + delay/padding en bytes 21..23. */
        if (memcmp(buf + p, "LAME", 4) == 0 || memcmp(buf + p, "Lavf", 4) == 0 ||
            memcmp(buf + p, "Lavc", 4) == 0) {
            uint32_t dp = be24(buf + p + 21);
            m->encoder_delay = dp >> 12;
            m->encoder_padding = dp & 0xFFF;
        }
    }
    m->has_xing = ok && (m->xing_frames > 0 || m->xing_bytes > 0);
    free(buf);
}

/* ───────────────────────── API principal ───────────────────────── */

int mp3_meta_parse(FILE *f, mp3_meta_t *m)
{
    if (!f || !m) return -2;
    memset(m, 0, sizeof(*m));

    if (fseek(f, 0, SEEK_END) != 0) return -2;
    long fsz = ftell(f);
    if (fsz < 4) return -2;
    m->file_size = (uint32_t)fsz;
    m->audio_start = 0;
    m->audio_end = (uint32_t)fsz;

    /* ID3v2. */
    uint8_t hdr[10];
    if (fseek(f, 0, SEEK_SET) == 0 && fread(hdr, 1, 10, f) == 10 &&
        memcmp(hdr, "ID3", 3) == 0 && hdr[3] >= 2 && hdr[3] <= 4) {
        int ver = hdr[3];
        uint8_t flags = hdr[5];
        uint32_t size = syncsafe32(hdr + 6);
        uint32_t start = 10 + size + ((ver == 4 && (flags & 0x10)) ? 10 : 0);
        if (start >= 10 && start < m->file_size) {
            m->audio_start = start;
            bool unsync = (flags & 0x80) != 0;
            bool compressed = (ver == 2 && (flags & 0x40));
            if (!unsync && !compressed) {
                parse_id3v2(f, m, ver, size);
            }
        }
    }

    /* ID3v1 al final. */
    if (m->file_size >= 128) {
        uint8_t v1[128];
        if (fseek(f, (long)(m->file_size - 128), SEEK_SET) == 0 &&
            fread(v1, 1, 128, f) == 128 && memcmp(v1, "TAG", 3) == 0) {
            parse_id3v1(v1, m);
            if (m->audio_end > 128) m->audio_end -= 128;
        }
    }
    /* Etiqueta APEv2 al final (típica de foobar2000): su footer es
     * "APETAGEX" + versión + tamaño (incluye footer) + ... + flags.
     * El bit 31 de flags indica que también hay cabecera de 32 bytes. */
    if (m->audio_end >= 64) {
        uint8_t ft[32];
        if (fseek(f, (long)(m->audio_end - 32), SEEK_SET) == 0 &&
            fread(ft, 1, 32, f) == 32 && memcmp(ft, "APETAGEX", 8) == 0) {
            uint32_t tag_size = le32(ft + 12);
            uint32_t flags = le32(ft + 20);
            uint64_t total = (uint64_t)tag_size + ((flags & 0x80000000u) ? 32ULL : 0ULL);
            if (tag_size >= 32 && total <= m->audio_end - m->audio_start) {
                m->audio_end -= (uint32_t)total;
            }
        }
    }

    if (m->audio_end <= m->audio_start) m->audio_end = m->file_size;

    /* Buscar el primer frame válido (con el siguiente frame como aval). */
    uint32_t probe_start = m->audio_start;
    uint8_t *probe = malloc(32768);
    if (!probe) return -2;
    bool found = false;
    mp3_frame_t fr = {0};
    uint32_t first_off = 0;

    for (uint32_t base = probe_start; base + 4 <= m->audio_end && !found; base += 32768 - 4) {
        uint32_t want = m->audio_end - base;
        if (want > 32768) want = 32768;
        if (fseek(f, (long)base, SEEK_SET) != 0) break;
        size_t got = fread(probe, 1, want, f);
        if (got < 4) break;
        for (uint32_t i = 0; i + 4 <= got; i++) {
            if (probe[i] != 0xFF || (probe[i + 1] & 0xE0) != 0xE0) continue;
            mp3_frame_t cand;
            if (!parse_frame_header(probe + i, &cand)) continue;
            uint32_t off = base + i;
            if (off + (uint32_t)cand.frame_size > m->audio_end) continue;
            mp3_frame_t next;
            if (!probe_next_frame(f, off + (uint32_t)cand.frame_size, m->audio_end, &next)) continue;
            fr = cand;
            first_off = off;
            found = true;
            break;
        }
        if (base + want >= m->audio_end) break;
    }
    free(probe);
    if (!found) return -1;

    m->first_frame_offset = first_off;
    m->first_frame_size = (uint32_t)fr.frame_size;
    m->bitrate_kbps = (uint32_t)fr.bitrate_kbps;
    m->sample_rate = (uint32_t)fr.sample_rate;
    m->samples_per_frame = (uint16_t)fr.samples_per_frame;
    m->channels = (uint8_t)fr.channels;
    m->mpeg_version = (uint8_t)fr.version;
    m->layer = 3;

    parse_xing(f, m, &fr);

    uint64_t dur_ms = 0;
    uint64_t spf = m->samples_per_frame;
    if (m->has_xing && m->xing_frames > 0) {
        if ((uint64_t)m->xing_frames * spf > m->encoder_delay + m->encoder_padding) {
            dur_ms = ((uint64_t)m->xing_frames * spf - m->encoder_delay - m->encoder_padding) * 1000ULL / m->sample_rate;
        } else {
            dur_ms = (uint64_t)m->xing_frames * spf * 1000ULL / m->sample_rate;
        }
        if (m->xing_bytes > 0 && dur_ms > 0) {
            uint64_t avg = (uint64_t)m->xing_bytes * 8ULL / dur_ms;
            if (avg > 0) m->bitrate_kbps = (uint32_t)avg;
        }
    } else {
        uint64_t audio_bytes = m->audio_end - m->first_frame_offset;
        if (m->bitrate_kbps > 0) {
            dur_ms = audio_bytes * 8ULL / m->bitrate_kbps;
        }
    }
    if (dur_ms > 0xFFFFFFFFULL) dur_ms = 0xFFFFFFFEULL;
    m->duration_ms = (uint32_t)dur_ms;
    m->valid = true;
    return 0;
}

uint32_t mp3_meta_seek_offset(const mp3_meta_t *m, uint32_t target_ms)
{
    if (!m || !m->valid) return 0;
    if (target_ms >= m->duration_ms) target_ms = m->duration_ms ? m->duration_ms - 1 : 0;
    uint32_t audio_bytes = (m->audio_end > m->first_frame_offset)
                               ? (m->audio_end - m->first_frame_offset) : 0;
    uint32_t off = m->first_frame_offset;

    if (m->has_xing && m->has_toc && m->duration_ms > 0) {
        uint32_t pct = (uint32_t)(((uint64_t)target_ms * 100ULL) / m->duration_ms);
        if (pct > 99) pct = 99;
        uint32_t frac = (uint32_t)((((uint64_t)target_ms * 100ULL * 100ULL) / m->duration_ms) % 100ULL);
        uint32_t a = m->toc[pct];
        uint32_t b = m->toc[pct + 1 < 100 ? pct + 1 : 99];
        uint32_t v = (a * (100 - frac) + b * frac) / 100;
        off += (uint32_t)(((uint64_t)v * audio_bytes) / 256ULL);
    } else if (m->sample_rate > 0 && m->samples_per_frame > 0) {
        uint64_t frame_idx = ((uint64_t)target_ms * m->sample_rate) /
                             (1000ULL * m->samples_per_frame);
        uint64_t o = (uint64_t)m->first_frame_offset + frame_idx * m->first_frame_size;
        off = (o > 0xFFFFFFFFULL) ? 0xFFFFFFFFU : (uint32_t)o;
    }
    if (audio_bytes == 0) return m->first_frame_offset;
    if (off >= m->audio_end) {
        uint32_t last = m->audio_end - (m->first_frame_size ? m->first_frame_size : 1);
        if (last < m->first_frame_offset) last = m->first_frame_offset;
        off = last;
    }
    return off;
}

uint32_t mp3_meta_seek_time_ms(const mp3_meta_t *m, uint32_t byte_offset)
{
    if (!m || !m->valid || !m->duration_ms) return 0;
    if (byte_offset <= m->first_frame_offset) return 0;
    if (byte_offset >= m->audio_end) return m->duration_ms;
    if (m->has_xing && m->has_toc) {
        /* El TOC son 100 posiciones (0..255) de byte por cada 1 % de tiempo.
         * Invertimos buscando el tramo que contiene nuestro byte. */
        uint32_t audio_bytes = m->audio_end - m->first_frame_offset;
        uint32_t target = (uint32_t)((uint64_t)(byte_offset - m->first_frame_offset) * 256ULL /
                                     (audio_bytes ? audio_bytes : 1ULL));
        if (target > 255) target = 255;
        int idx = 99;
        for (int i = 0; i < 100; i++) {
            if (m->toc[i] >= target) { idx = i; break; }
        }
        if (idx == 0) return 0;
        uint32_t v0 = m->toc[idx - 1], v1 = m->toc[idx];
        if (target <= v0) {
            return (uint32_t)(((uint64_t)m->duration_ms * (uint32_t)(idx - 1)) / 100ULL);
        }
        if (v1 <= v0) {
            return (uint32_t)(((uint64_t)m->duration_ms * (uint32_t)idx) / 100ULL);
        }
        uint64_t frac = ((uint64_t)(target - v0) * 100ULL) / (uint64_t)(v1 - v0);
        uint64_t pos = (uint64_t)(idx - 1) * 100ULL + frac;
        return (uint32_t)(((uint64_t)m->duration_ms * pos) / 10000ULL);
    }
    if (m->bitrate_kbps == 0) return 0;
    uint64_t ms = (uint64_t)(byte_offset - m->first_frame_offset) * 8ULL / m->bitrate_kbps;
    return (ms > m->duration_ms) ? m->duration_ms : (uint32_t)ms;
}
