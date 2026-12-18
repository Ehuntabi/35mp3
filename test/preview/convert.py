#!/usr/bin/env python3
"""Convierte los volcados RGB565 del simulador a PNG en docs/screenshots."""
import glob, os, struct, sys
from PIL import Image
SRC = sys.argv[1] if len(sys.argv) > 1 else '/tmp/35mp3_host/out'
DST = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', 'docs', 'screenshots'))
os.makedirs(DST, exist_ok=True)
for p in sorted(glob.glob(os.path.join(SRC, '*.raw'))):
    data = open(p, 'rb').read()
    if len(data) != 480 * 320 * 2:
        raise SystemExit('tamaño raro: ' + p)
    img = Image.new('RGB', (480, 320))
    px = img.load()
    for i in range(480 * 320):
        v = struct.unpack_from('<H', data, i * 2)[0]
        v = ((v >> 8) | (v << 8)) & 0xffff
        px[i % 480, i // 480] = (((v >> 11) & 31) * 255 // 31,
                                 ((v >> 5) & 63) * 255 // 63,
                                 (v & 31) * 255 // 31)
    name = os.path.splitext(os.path.basename(p))[0] + '.png'
    img.save(os.path.join(DST, name))
    print('escrito', os.path.join(DST, name))
