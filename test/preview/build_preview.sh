#!/usr/bin/env bash
# Compila y ejecuta el simulador de UI (LVGL 8.4 de managed_components) y
# regenera docs/screenshots/*.png. Requiere haber hecho antes `idf.py build`
# y tener Pillow (python3 -c 'import PIL').
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"
LV="$ROOT/managed_components/lvgl__lvgl"
if [ ! -d "$LV/src" ]; then
    echo "Falta $LV: ejecuta primero 'idf.py build' en $ROOT" >&2
    exit 1
fi
python3 test/preview/setup_data.py
mkdir -p /tmp/35mp3_host/out
{
    find "$LV/src" -name '*.c'
    echo "$ROOT/main/ui/ui.c"
    echo "$ROOT/main/library.c"
    find "$ROOT/main/fonts" -name '*.c'
    find "$ROOT/main/icons" -name '*.c'
    echo "$ROOT/test/preview/player_stub.c"
    echo "$ROOT/test/preview/sd_stub.c"
    echo "$ROOT/test/preview/misc_stub.c"
    echo "$ROOT/test/preview/preview_main.c"
} > /tmp/35mp3_host/srcs.txt
gcc -O0 -w -DLV_CONF_INCLUDE_SIMPLE -DSD_MOUNT_POINT='"/tmp/35mp3_mock_sd"' \
    -I"$ROOT/test/preview/stubs" -I"$ROOT/test/preview" \
    -I"$LV" -I"$LV/src" -I"$ROOT/main" -I"$ROOT/main/ui" -I"$ROOT/main/fonts" \
    @/tmp/35mp3_host/srcs.txt -lm -o /tmp/35mp3_host/preview
/tmp/35mp3_host/preview
python3 test/preview/convert.py
