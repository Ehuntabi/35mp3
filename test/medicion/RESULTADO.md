# Resultado de la medición y EQ del altavoz (23-dic-2026)

## Cómo se midió

- Fuente: `ruido_rosa_30s.mp3` (ruido rosa, 30 s, mono 44,1 kHz, 320 kbps,
  RMS -20 dBFS) reproducido en el 35mp3 con el volumen de usuario al 70 %.
- Grabaciones con el móvil del dueño (grabadora del sistema, M4A/AAC 48 kHz):
  `medicion_1.m4a`, `medicion_2.m4a`, `medicion_3.m4a`, en posiciones
  distintas (la primera a 20-30 cm; las otras más cerca y desviadas).
- Análisis: `python3 test/medicion/analizar.py test/medicion/medicion_*.m4a`
  (Welch, 8192 puntos, tramo estable 2 s..final-1 s, bandas de 1/3 de octava,
  normalizado a la media 500-1250 Hz).
- No hay micrófono de medida: el micro del móvil se suma a la respuesta. Por
  debajo de ~500 Hz la medida no es fiable (roll-off del micro y de la sala);
  por encima de ~8 kHz también puede haber caída del micro/AAC.

## Curva medida (dB relativo a 500-1250 Hz)

| Hz | toma 1 | toma 2 | toma 3 | media |
|---:|---:|---:|---:|---:|
| 250 | -12,2 | -13,7 | -8,2 | -11,4 |
| 315 | -19,0 | -20,2 | -15,2 | -18,1 |
| 400 | -16,4 | -17,0 | -15,7 | -16,4 |
| 500 | -2,1 | -4,7 | -2,6 | -3,1 |
| 630 | +1,7 | +0,3 | +0,5 | +0,8 |
| 800 | +2,9 | +2,3 | +2,4 | +2,5 |
| 1000 | -0,8 | +1,7 | +0,4 | +0,4 |
| 1250 | -8,4 | -4,2 | -3,2 | -5,2 |
| 1600 | -9,5 | -2,8 | -2,6 | -5,0 |
| 2000 | -0,4 | -0,6 | +0,4 | -0,2 |
| 2500 | +1,1 | -1,5 | +0,3 | -0,0 |
| 3150 | +2,3 | +3,9 | +5,3 | +3,8 |
| 4000 | +8,7 | +11,3 | +14,1 | +11,4 |
| 5000 | +8,6 | +13,1 | +12,9 | +11,5 |
| 6300 | +3,2 | +4,0 | +5,0 | +4,0 |
| 8000 | -6,8 | -7,7 | -8,1 | -7,5 |
| 10000 | -1,4 | -1,1 | -0,3 | -0,9 |
| 12500 | -8,8 | -6,4 | -6,5 | -7,2 |
| 16000 | -18,2 | -12,3 | -12,2 | -14,2 |

Lo que se repite en las tres tomas y por tanto se atribuye al altavoz/caja:

- Caída fuerte por debajo de ~500 Hz (esperable en caja sellada de ~106-109
  cm³ y cono de 40×30 mm; no se realza).
- **Pico ancho y claro en 4-5 kHz (+11 dB)**: es el defecto principal.
- Valle en 1,25-1,6 kHz (-5 dB), algo variable entre posiciones.
- Caída en 8 kHz y 16 kHz: probablemente mezcla de altavoz y del micro/AAC;
  no se compensa con realces para no subir ruido.

## EQ resultante: preset «Altavoz»

Filtros biquad RBJ en `main/eq.c` (se calculan para la frecuencia de muestreo
actual; valen 44,1 kHz, 48 kHz y las tasas raras de MP3):

1. Paso alto 170 Hz, Q 0,707 (protege el cono; 100 Hz queda a -9,7 dB).
2. Peaking +2 dB en 1,4 kHz, Q 1,0 (compensa parte del valle de 1,25-1,6 kHz).
3. Peaking -3 dB en 4,6 kHz, Q 1,2 (suaviza el pico de 4-5 kHz sin apagar los
   agudos; parte de ese pico medido puede ser del micro del móvil).
4. Sin atenuación global.

Respuesta de esos filtros según `test/test_eq.c` (44,1 kHz):
100 Hz -9,7 dB; 1,4 kHz +1,8 dB; 4,6 kHz -2,8 dB; 8 kHz -0,8 dB.

Historia: la v1.2.0 llevaba -8 dB en 4,6 kHz y -1,5 dB de margen; al oírla,
el dueño dijo «faltan agudos». La v1.2.1 suaviza el corte a -3 dB y quita el
margen, dejando casi intacto todo por encima de 6 kHz. No se realza nada por
encima de 1,4 kHz ni graves: si en el futuro se quiere más brillo, es más
seguro bajar la zona de 4-5 kHz que subir el extremo alto (ruido/sibilancia
y limitaciones del altavoz).

- Preset `Plano` (bypass) para comparar; se cambia con el botón **EQ** de la
  barra superior de la pantalla (tecla iluminada = Altavoz) y se guarda en NVS.
- Se aplica en `audio_output_mono`, así que vale para la SD y para el
  streaming BLE, y también para los MP3 de 44,1/48 kHz y demás tasas.

## Límites y cómo repetir

- Es una corrección aproximada: un solo altavoz/caja, micro de móvil sin
  calibrar, y el AGC del reproductor (loudnorm) actúa antes del EQ. El pico de
  4-5 kHz podría incluir parte de la respuesta del micro del móvil; por eso el
  corte es moderado (-8 dB) y hay un preset Plano para comparar de oído.
- Con un micrófono de medida o un USB se repite: copiar el ruido rosa, grabar
  y ejecutar `analizar.py`; si la curva nueva coincide, se ajustan los valores
  de `eq.c` (y `test/test_eq.c`) en un momento.
