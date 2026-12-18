#include "library.h"

#include <dirent.h>
#include <sys/stat.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "sd_card.h"
#include "player.h"

static const char *TAG = "LIB";

#define LIB_STACK_MAX 1024

static char (*s_paths)[PLAYER_PATH_MAX];
static const char **s_ptrs;
static char (*s_stack)[PLAYER_PATH_MAX];
static int s_count;
static int s_total;
static bool s_truncated;
static bool s_alloc_tried;
static bool s_alloc_ok;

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

static bool ci_eq(const char *a, const char *b)
{
    return ci_cmp(a, b) == 0;
}

static bool has_mp3_ext(const char *name)
{
    size_t len = strlen(name);
    return len > 4 && name[len - 4] == '.' &&
           (name[len - 3] | 0x20) == 'm' && (name[len - 2] | 0x20) == 'p' &&
           (name[len - 1] | 0x20) == '3';
}

static bool alloc_arrays(void)
{
    if (s_alloc_tried) return s_alloc_ok;
    s_alloc_tried = true;
    s_paths = heap_caps_malloc((size_t)LIBRARY_MAX_TRACKS * PLAYER_PATH_MAX,
                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_ptrs = heap_caps_malloc((size_t)LIBRARY_MAX_TRACKS * sizeof(char *),
                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_stack = heap_caps_malloc((size_t)LIB_STACK_MAX * PLAYER_PATH_MAX,
                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_paths || !s_ptrs || !s_stack) {
        ESP_LOGE(TAG, "sin PSRAM para el índice global de pistas");
        if (s_paths) heap_caps_free(s_paths);
        if (s_ptrs) heap_caps_free(s_ptrs);
        if (s_stack) heap_caps_free(s_stack);
        s_paths = NULL;
        s_ptrs = NULL;
        s_stack = NULL;
        return false;
    }
    s_alloc_ok = true;
    return true;
}

static int path_cmp(const void *pa, const void *pb)
{
    return ci_cmp((const char *)pa, (const char *)pb);
}

int library_scan_all(void)
{
    if (!alloc_arrays()) return 0;

    s_count = 0;
    s_total = 0;
    s_truncated = false;

    int top = 0;
    snprintf(s_stack[top], PLAYER_PATH_MAX, "%s", SD_MOUNT_POINT);
    top++;

    while (top > 0) {
        char dir[PLAYER_PATH_MAX];
        snprintf(dir, sizeof(dir), "%s", s_stack[--top]);

        DIR *d = opendir(dir);
        if (!d) continue;

        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            const char *name = e->d_name;
            if (name[0] == '.') continue;
            if (ci_eq(name, "System Volume Information")) continue;
            if (ci_eq(name, "$RECYCLE.BIN")) continue;

            char full[PLAYER_PATH_MAX];
            int m = snprintf(full, sizeof(full), "%s/%s", dir, name);
            if (m < 0 || m >= (int)sizeof(full)) continue;

            bool is_dir = false;
            if (e->d_type == DT_DIR) is_dir = true;
            else if (e->d_type == DT_REG) is_dir = false;
            else {
                struct stat st;
                if (stat(full, &st) == 0) is_dir = S_ISDIR(st.st_mode);
            }

            if (is_dir) {
                if (top < LIB_STACK_MAX) {
                    snprintf(s_stack[top], PLAYER_PATH_MAX, "%s", full);
                    top++;
                } else {
                    ESP_LOGW(TAG, "demasiadas carpetas; se ignora %s", full);
                }
            } else if (has_mp3_ext(name)) {
                s_total++;
                if (s_count < LIBRARY_MAX_TRACKS) {
                    snprintf(s_paths[s_count], PLAYER_PATH_MAX, "%s", full);
                    s_count++;
                } else {
                    s_truncated = true;
                }
            }
        }
        closedir(d);
    }

    if (s_count > 1) {
        qsort(s_paths, (size_t)s_count, PLAYER_PATH_MAX, path_cmp);
    }
    for (int i = 0; i < s_count; i++) {
        s_ptrs[i] = s_paths[i];
    }
    ESP_LOGI(TAG, "%d pistas MP3 en la SD (%d encontradas%s)",
             s_count, s_total, s_truncated ? ", lista truncada" : "");
    return s_count;
}

int library_all_count(void)
{
    return s_alloc_ok ? s_count : 0;
}

bool library_all_truncated(void)
{
    return s_truncated;
}

const char *const *library_all_paths(void)
{
    return (s_alloc_ok && s_count > 0) ? s_ptrs : NULL;
}
