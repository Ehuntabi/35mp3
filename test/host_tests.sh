#!/usr/bin/env bash
# Pruebas de host: ID3/seek, ADPCM, EQ del altavoz, cola, loudnorm y Helix
# (con el algoritmo de llenado/seek del reproductor). Requiere haber hecho `idf.py build` antes
# (para managed_components) y gcc.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
if [ ! -f test/samples/cover_v3.mp3 ]; then
    echo "Faltan muestras; generando con test/make_samples.py..."
    python3 test/make_samples.py
fi

echo "== test_id3 =="
gcc -O2 -Wall -Wextra -I main test/test_id3.c main/id3.c -o /tmp/35mp3_test_id3
(cd test/samples && /tmp/35mp3_test_id3)

echo "== test_adpcm =="
gcc -O2 -Wall -Wextra -I main test/test_adpcm.c main/adpcm.c -lm -o /tmp/35mp3_test_adpcm
/tmp/35mp3_test_adpcm

echo "== test_eq =="
gcc -O2 -Wall -Wextra -I main test/test_eq.c main/eq.c -lm -o /tmp/35mp3_test_eq
/tmp/35mp3_test_eq

echo "== test_shuffle =="
gcc -O2 -Wall -Wextra -I main test/test_shuffle.c main/shuffle_bag.c -o /tmp/35mp3_test_shuffle
/tmp/35mp3_test_shuffle

echo "== test_loudnorm =="
gcc -O2 -Wall -Wextra -I main test/test_loudnorm.c main/loudnorm.c -lm -o /tmp/35mp3_test_loudnorm
/tmp/35mp3_test_loudnorm

echo "== test_decode (Helix) =="
HELIX_SRC="managed_components/chmorgan__esp-libhelix-mp3/libhelix-mp3"
if [ ! -d "$HELIX_SRC" ]; then
    echo "Falta $HELIX_SRC: ejecuta 'idf.py build' primero" >&2
    exit 1
fi
rm -rf /tmp/helix_host
cp -r "$HELIX_SRC" /tmp/helix_host
python3 - <<'PY'
p = '/tmp/helix_host/real/assembly.h'
s = open(p).read()
old = '''
#else

#error Unsupported platform in assembly.h

#endif
'''
new = '''
#elif defined(__x86_64__) || defined(__aarch64__)

#include <stdint.h>

typedef long long Word64;

static __inline Word64 MADD64(Word64 sum, int x, int y)
{
    return sum + (Word64)((long long)x * (long long)y);
}

static __inline int MULSHIFT32(int x, int y)
{
    return (int)(((int64_t)x * (int64_t)y) >> 32);
}

static __inline int FASTABS(int x)
{
    return x < 0 ? -x : x;
}

static __inline int CLZ(int x)
{
    return __builtin_clz((unsigned int)x);
}

static __inline Word64 SHL64(Word64 x, int n) { return x << n; }
static __inline Word64 SAR64(Word64 x, int n) { return x >> n; }

#else

#error Unsupported platform in assembly.h

#endif
'''
if old not in s:
    raise SystemExit('assembly.h: no se encontró el bloque esperado')
open(p, 'w').write(s.replace(old, new))
PY
gcc -O2 -w -I main -I /tmp/helix_host/pub -I /tmp/helix_host/real \
    test/test_decode.c main/id3.c \
    /tmp/helix_host/mp3dec.c /tmp/helix_host/mp3tabs.c /tmp/helix_host/real/*.c \
    -lm -o /tmp/35mp3_test_decode
/tmp/35mp3_test_decode
