#!/usr/bin/env python3
"""Crea los datos de ejemplo del simulador de UI: portada RGB565 y SD falsa."""
import os, struct, shutil
from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
COVER = os.path.join(ROOT, 'test', 'samples', 'cover.jpg')
OUT = '/tmp/35mp3_host'
SD = '/tmp/35mp3_mock_sd'
os.makedirs(os.path.join(OUT, 'out'), exist_ok=True)

img = Image.open(COVER).convert('RGB').resize((144, 144), Image.LANCZOS)
with open(os.path.join(OUT, 'cover.raw'), 'wb') as f:
    for y in range(144):
        for x in range(144):
            r, g, b = img.getpixel((x, y))
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            f.write(struct.pack('<H', ((v >> 8) | (v << 8)) & 0xffff))

shutil.rmtree(SD, ignore_errors=True)
os.makedirs(SD)
for d in ['Música', 'Clásicos', 'Viaje 2026', 'Rock']:
    os.makedirs(os.path.join(SD, d))
songs = [
    ('.', '01 - Amanecer en la ruta.mp3'),
    ('.', '02 - Carretera del sur.mp3'),
    ('.', '03 - Canción de prueba.mp3'),
    ('Música', '01 - Amanecer en la ruta.mp3'),
    ('Música', '02 - Carretera del sur.mp3'),
    ('Música', '03 - Canción de prueba.mp3'),
    ('Clásicos', 'Bolero.mp3'),
    ('Clásicos', 'Cantata.mp3'),
    ('Viaje 2026', 'Ruta 66.mp3'),
]
for d, n in songs:
    open(os.path.join(SD, d, n), 'wb').write(b'')
for n in ['Portada.jpg', 'LEEME.txt', 'notas.pdf']:
    open(os.path.join(SD, 'Música', n), 'wb').write(b'')
print('datos de preview en', OUT, 'y', SD)
