#!/usr/bin/env python3
"""Analiza las grabaciones del ruido rosa (m4a/wav) y saca la curva media.

Uso: python3 test/medicion/analizar.py test/medicion/medicion_*.m4a

Requiere ffmpeg y numpy. Normaliza cada toma a la media de 500-1250 Hz y
promedia las bandas de 1/3 de octava. Sirve para repetir la medida con otro
movil/micro o con el mismo altavoz en otra posicion."""
import subprocess
import sys
import tempfile
import wave
import numpy as np

BANDS = [250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150,
         4000, 5000, 6300, 8000, 10000, 12500, 16000]


def load(path, rate=48000):
    with tempfile.NamedTemporaryFile(suffix=".wav") as tmp:
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", path,
                        "-ac", "1", "-ar", str(rate), "-c:a", "pcm_s16le",
                        tmp.name], check=True)
        w = wave.open(tmp.name, "rb")
        n = w.getnframes()
        d = w.readframes(n)
        w.close()
    x = np.frombuffer(d, dtype="<i2").astype(np.float32) / 32768.0
    return x, rate


def curve(path):
    x, rate = load(path)
    # Tramo estable: de 2 s al final menos 1 s (deja pasar el AGC del 35mp3).
    end = max(int(3 * rate), len(x) - int(1 * rate))
    x = x[int(2 * rate):end]
    x = x - x.mean()
    nper, hop = 8192, 4096
    win = np.hanning(nper)
    P = np.zeros(nper // 2 + 1)
    k = 0
    for i in range(0, len(x) - nper, hop):
        P += np.abs(np.fft.rfft(x[i:i + nper] * win)) ** 2
        k += 1
    P /= max(k, 1)
    f = np.fft.rfftfreq(nper, 1 / rate)
    vals = []
    for fc in BANDS:
        m = (f >= fc / 2 ** (1 / 6)) & (f < fc * 2 ** (1 / 6))
        vals.append(P[m].sum())
    ref = np.mean([vals[BANDS.index(c)] for c in (500, 630, 800, 1000, 1250)])
    return np.array([10 * np.log10(v / ref + 1e-20) for v in vals])


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    curves = []
    for p in sys.argv[1:]:
        c = curve(p)
        curves.append(c)
        print(p, " ".join(f"{b}:{v:+.1f}" for b, v in zip(BANDS, c)))
    avg = np.mean(curves, axis=0)
    print("\nMedia:", " ".join(f"{b}:{v:+.1f}" for b, v in zip(BANDS, avg)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
