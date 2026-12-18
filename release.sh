#!/usr/bin/env bash
#
# release.sh — publica una version de 35mp3.
#
# Uso:  ./release.sh X.Y.Z ["mensaje del tag"]
#       ./release.sh                 # ultimo tag +0.0.1 (primera vez: 1.0.0)
#
# Que hace:
#   1. Exige el arbol limpio, rama, 'gh' y un tag nuevo.
#   2. Crea el tag vX.Y.Z.
#   3. Build LIMPIO con ESP-IDF 5.5.6 (el .bin saca la version del tag).
#   4. Pasa las pruebas de host (ID3, cola aleatoria, loudnorm y Helix).
#   5. Verifica que la version embebida en el .bin es el tag.
#   6. Genera la imagen completa (bootloader + tabla + app) y la publica en la
#      Release de GitHub; deja el .bin en ~/joint-releases.
#
# La placa 35mp3 no tiene OTA: se graba el .bin completo desde 0x0.
set -euo pipefail
cd "$(dirname "$0")"

REPO="Ehuntabi/35mp3"
IDF_EXPORT="${IDF_EXPORT:-$HOME/.espressif/esp-idf-5.5.6/export.sh}"
APP_BIN="build/35mp3.bin"
RELDIR="$HOME/joint-releases"

VER_IN="${1:-}"
if [ -z "$VER_IN" ]; then
    ULTIMO="$(git describe --tags --abbrev=0 --match 'v*.*.*' 2>/dev/null || true)"
    if [ -z "$ULTIMO" ]; then
        VER_IN="1.0.0"
    else
        VER_IN="$(printf '%s' "$ULTIMO" | awk -F. '{ printf "%s.%s.%d", $1, $2, $3 + 1 }')"
    fi
    echo "[i] sin argumento: toca $VER_IN"
fi
VER="${VER_IN#v}"
if ! printf '%s' "$VER" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$'; then
    echo "ERROR: '$VER_IN' no tiene el formato X.Y.Z (ej. 1.0.0)." >&2
    exit 1
fi
TAG="v$VER"
MSG="${2:-35mp3 $TAG}"

command -v gh >/dev/null 2>&1 || { echo "ERROR: falta 'gh' (GitHub CLI)"; exit 1; }
[ -f "$IDF_EXPORT" ] || { echo "ERROR: no encuentro $IDF_EXPORT"; exit 1; }
[ -z "$(git branch --show-current)" ] && { echo "ERROR: HEAD desprendido"; exit 1; }
if [ -n "$(git status --porcelain)" ]; then
    echo "ERROR: hay cambios sin commitear. Haz commit antes de publicar:"
    git status --short
    exit 1
fi
if git rev-parse "$TAG" >/dev/null 2>&1; then
    echo "ERROR: el tag $TAG ya existe."; exit 1
fi

# Respaldo de los ficheros que idf.py puede reescribir (no los deja sucios).
SDK_RESPALDO="$(mktemp)"
LOCK_RESPALDO="$(mktemp)"
cp sdkconfig "$SDK_RESPALDO" 2>/dev/null || true
cp dependencies.lock "$LOCK_RESPALDO" 2>/dev/null || true
restaurar() {
    cp "$SDK_RESPALDO" sdkconfig 2>/dev/null || true
    cp "$LOCK_RESPALDO" dependencies.lock 2>/dev/null || true
    rm -f "$SDK_RESPALDO" "$LOCK_RESPALDO"
}
trap restaurar EXIT INT TERM

git tag -a "$TAG" -m "$MSG"
echo "[ok] tag $TAG creado sobre $(git rev-parse --short HEAD)"

# shellcheck disable=SC1090
source "$IDF_EXPORT" >/dev/null 2>&1
rm -rf build
idf.py build > /tmp/35mp3_release_build.log 2>&1 || {
    echo "ERROR: fallo el build; ultimas lineas:" >&2
    tail -30 /tmp/35mp3_release_build.log >&2
    git tag -d "$TAG" >/dev/null
    exit 1
}
echo "[ok] build limpio"

if ! bash test/host_tests.sh > /tmp/35mp3_release_tests.log 2>&1; then
    echo "ERROR: pruebas de host fallidas; ultimas lineas:" >&2
    tail -40 /tmp/35mp3_release_tests.log >&2
    git tag -d "$TAG" >/dev/null
    exit 1
fi
echo "[ok] pruebas de host"

[ -f "$APP_BIN" ] || { echo "ERROR: no existe $APP_BIN"; git tag -d "$TAG" >/dev/null; exit 1; }
EMB="$(python3 - "$APP_BIN" <<'PYEOF'
import sys
with open(sys.argv[1], 'rb') as f:
    d = f.read(0x120)
print(d[0x20 + 16:0x20 + 48].split(b'\x00')[0].decode('ascii', 'replace'))
PYEOF
)"
echo "[info] version embebida: '$EMB' (tag '$TAG')"
if [ "$EMB" != "$TAG" ]; then
    echo "ERROR: el .bin dice '$EMB' y el tag es '$TAG'; no publico nada." >&2
    git tag -d "$TAG" >/dev/null
    exit 1
fi

# Imagen completa para grabar desde 0x0 (bootloader + tabla + app).
# merge_bin no acepta --flash_size detect (flash_args lo trae del build);
# se sustituye por 16MB, que es el modulo real (ESP32-S3-WROOM-1 N16R8).
sed 's/--flash_size detect/--flash_size 16MB/' build/flash_args > /tmp/35mp3_flash_args_merge
if ! ( cd build && python3 -m esptool --chip esp32s3 merge_bin -o "35mp3-$TAG.bin" @/tmp/35mp3_flash_args_merge ); then
    echo "ERROR: fallo merge_bin; borro el tag $TAG (no publicado)" >&2
    git tag -d "$TAG" >/dev/null
    exit 1
fi
OUT_BUILD="build/35mp3-$TAG.bin"
echo "[ok] imagen completa: $OUT_BUILD"

RAMA="$(git branch --show-current)"
echo "[..] subiendo codigo y tag"
git push origin "$RAMA" "$TAG"

NOTAS="/tmp/notas-35mp3-$TAG.md"
ANTERIOR="$(git describe --tags --abbrev=0 --match 'v*.*.*' "$TAG^" 2>/dev/null || true)"
{
    if [ -n "$ANTERIOR" ]; then
        echo "Cambios desde $ANTERIOR:"; echo
        git log --no-merges --format='- %s' "$ANTERIOR..$TAG"
    else
        echo "Primera version publicada de 35mp3."; echo
        echo "Reproductor MP3 autonomo para la pantalla Guition JC3248W535 3.5\" (ESP32-S3)."
    fi
    echo
    echo "Imagen completa para grabar por USB desde 0x0. La placa no tiene OTA:"
    echo "  esptool.py --chip esp32s3 -p /dev/ttyACMx -b 460800 write_flash 0x0 35mp3-$TAG.bin"
} > "$NOTAS"
if gh release view "$TAG" -R "$REPO" >/dev/null 2>&1; then
    echo "[..] la Release ya existia; subo/verifico el asset"
    gh release upload "$TAG" -R "$REPO" "$OUT_BUILD" --clobber
else
    gh release create "$TAG" -R "$REPO" --title "35mp3 $TAG" --notes-file "$NOTAS" "$OUT_BUILD"
fi
if ! gh release view "$TAG" -R "$REPO" --json assets --jq '.assets[].name' 2>/dev/null | grep -qxF "35mp3-$TAG.bin"; then
    echo "ERROR: la Release $TAG no tiene 35mp3-$TAG.bin" >&2
    exit 1
fi

# Solo despues de que la Release este completa se copia a ~/joint-releases y
# se retira la version anterior de 35mp3.
mkdir -p "$RELDIR"
cp "$OUT_BUILD" "$RELDIR/35mp3-$TAG.bin"
find "$RELDIR" -maxdepth 1 -type f -name '35mp3-v*.bin' ! -name "35mp3-$TAG.bin" -delete
echo "[ok] $RELDIR/35mp3-$TAG.bin ($(sha256sum "$RELDIR/35mp3-$TAG.bin" | awk '{print $1}'))"
echo "[ok] Release https://github.com/$REPO/releases/tag/$TAG"
