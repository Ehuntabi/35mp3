#!/usr/bin/env python3
"""Regenera los MP3/JPG de prueba de test/samples.

Depende de: ffmpeg con libmp3lame, mutagen y Pillow.
Uso: python3 test/make_samples.py
"""
import os, shutil, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'samples')
os.makedirs(OUT, exist_ok=True)
os.chdir(OUT)

try:
    from PIL import Image, ImageDraw
    from mutagen.id3 import ID3, APIC, TIT2, TPE1, TALB, TYER, TCON, TRCK, TDRC
except Exception as e:
    sys.exit('faltan mutagen/Pillow: %s' % e)

def run(cmd):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode != 0:
        sys.exit('falló %s\n%s' % (' '.join(cmd), r.stdout.decode('utf-8', 'ignore')))

def ffmpeg(args):
    run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y'] + args)

# Portada 320x240 con detalle (para probar el reescalado).
img = Image.new('RGB', (320, 240))
px = img.load()
for y in range(240):
    for x in range(320):
        px[x, y] = ((x * 255) // 319, (y * 255) // 239, ((x + y) * 255) // 558)
d = ImageDraw.Draw(img)
d.rectangle([40, 30, 140, 110], fill=(255, 210, 60))
d.ellipse([180, 90, 290, 200], fill=(30, 200, 220))
img.save('cover.jpg', quality=88)
Image.new('RGB', (32, 32), (255, 0, 0)).save('alt.jpg', quality=70)

tone = ['-f', 'lavfi', '-i', 'sine=frequency=440:duration=12']
ffmpeg(tone + ['-codec:a', 'libmp3lame', '-b:a', '128k',
               '-metadata', 'title=Canción de Prueba', '-metadata', 'artist=Artista Ñ',
               '-metadata', 'album=Álbum', '-metadata', 'date=2024',
               '-metadata', 'genre=Rock', '-metadata', 'track=3/12',
               '-id3v2_version', '3', 'cbr128_v23.mp3'])
ffmpeg(tone + ['-codec:a', 'libmp3lame', '-q:a', '4',
               '-metadata', 'title=VBR Song', '-metadata', 'artist=Tester',
               '-metadata', 'track=5', '-id3v2_version', '4', 'vbr_v24.mp3'])

# Audio sin etiquetas (quitando ID3v2 y, si la hubiera, ID3v1).
data = open('cbr128_v23.mp3', 'rb').read()
assert data[:3] == b'ID3'
size = ((data[6] & 0x7f) << 21) | ((data[7] & 0x7f) << 14) | ((data[8] & 0x7f) << 7) | (data[9] & 0x7f)
audio = data[10 + size:]
if audio[-128:-125] == b'TAG':
    audio = audio[:-128]
open('no_tags.mp3', 'wb').write(audio)

# Solo ID3v1 (con pista 7, género 17).
title = b'Canci\xf3n Uno'.ljust(30, b'\0')
artist = b'Artista \xd1'.ljust(30, b'\0')
album = b'\xc1lbum V1'.ljust(30, b'\0')
year = b'1999'
comment = b'Comentario'.ljust(28, b'\0') + bytes([0, 7])
open('id3v1_only.mp3', 'wb').write(audio + b'TAG' + title + artist + album + year + comment + bytes([17]))

# ID3v2.2 con PIC.
def syncsafe(n):
    return bytes([(n >> 21) & 0x7f, (n >> 14) & 0x7f, (n >> 7) & 0x7f, n & 0x7f])
def frame22(fid, payload):
    return fid.encode() + len(payload).to_bytes(3, 'big') + payload

jpeg = open('cover.jpg', 'rb').read()
frames = b''
frames += frame22('TT2', b'\x00' + 'Título V22 Ñ'.encode('latin1'))
frames += frame22('TP1', b'\x00' + 'Artista v2.2'.encode('latin1'))
frames += frame22('TAL', b'\x00' + 'Álbum v2.2'.encode('latin1'))
frames += frame22('TYE', b'\x00' + b'2001')
frames += frame22('TCO', b'\x00' + b'(20)')
frames += frame22('TRK', b'\x00' + b'4/9')
frames += frame22('PIC', b'\x00' + b'JPG' + bytes([3]) + b'Portada\x00' + jpeg)
open('v22.mp3', 'wb').write(b'ID3' + bytes([2, 0, 0]) + syncsafe(len(frames)) + frames + audio)

# v2.3 y v2.4 con UTF-16, dos APIC (el tipo 3 debe ganar) y TDRC en v2.4.
altj = open('alt.jpg', 'rb').read()
for ver in (3, 4):
    path = f'cover_v{ver}.mp3'
    shutil.copyfile('no_tags.mp3', path)
    t = ID3()
    t.add(TIT2(encoding=1, text=['Canción Ünicode ' + str(ver)]))
    t.add(TPE1(encoding=1, text=['Artista Único']))
    t.add(TALB(encoding=0, text=['Álbum Latino']))
    if ver == 3:
        t.add(TYER(encoding=0, text=['2024']))
    else:
        t.add(TDRC(encoding=3, text=['2024-05-06']))
    t.add(TCON(encoding=0, text=['(17)']))
    t.add(TRCK(encoding=0, text=['5/12']))
    t.add(APIC(encoding=0, mime='image/jpeg', type=0, desc='otra', data=altj))
    t.add(APIC(encoding=1, mime='image/jpeg', type=3, desc='Portada', data=jpeg))
    t.save(path, v2_version=ver)

# UTF-16BE (encoding=2) sin BOM.
shutil.copyfile('no_tags.mp3', 'utf16be_v24.mp3')
t = ID3()
t.add(TIT2(encoding=2, text=['Título UTF16BE']))
t.add(TPE1(encoding=2, text=['Artista BE']))
t.save('utf16be_v24.mp3', v2_version=4)

# APEv2 al final (cabecera + item + footer); el parser debe recortarlo.
items = b'\x05\x00\x00\x00\x00\x00\x00\x00Title\x05\x00\x00\x00\x00\x00\x00\x00Hello'
tag_size = len(items) + 32
header = b'APETAGEX' + struct.pack('<4I', 2000, tag_size, 1, 0x80000000 | 0x20000000) + b'\0' * 8
footer = b'APETAGEX' + struct.pack('<4I', 2000, tag_size, 1, 0x80000000) + b'\0' * 8
open('apev2.mp3', 'wb').write(audio + header + items + footer)

print('muestras regeneradas en', OUT)
