# Medición del altavoz del 35mp3 (para el ecualizador)

Objetivo: sacar la respuesta del altavoz 4030 dentro de su caja impresa y, con
ella, diseñar un ecualizador del firmware. No hay ficha del altavoz (HDL
711586-001) y no tenemos micrófono de medida, así que se mide con el móvil y
se interpreta con prudencia (por debajo de ~200-300 Hz el micro del móvil
miente; esa zona se ecualiza de forma conservadora).

## Qué hacer

1. Copia `ruido_rosa_30s.mp3` a la microSD del 35mp3 (en la raíz o en una
   carpeta `medicion`; se busca por el título "Ruido rosa (medicion) 30s").
2. Pon el 35mp3 con el volumen de usuario a **70 %** (no al máximo) y en un
   sitio tranquilo. Deja la caja del altavoz como está montada.
3. Coloca el móvil **a 20-30 cm del altavoz, de frente**, sin tapar el micro,
   y no lo muevas mientras grabas.
4. Abre la grabadora del móvil. Si deja elegir, **desactiva reducción de
   ruido / AGC / supresión de ruido**. Graba en WAV si se puede (M4A/MP3 vale
   igual).
5. Empieza a grabar, reproduce `ruido_rosa_30s.mp3` en el 35mp3 y deja sonar
   **al menos 20 s** seguidos. Para la grabación.
6. Pasa el archivo de audio al PC (por ejemplo a `~/Descargas`) y dime el
   nombre/ruta. También sirve un enlace.

## Qué haré con la grabación

- Decodificar el audio y calcular el espectro medio (Welch) del tramo estable.
- Comparar con el ruido rosa ideal (misma energía por octava); normalizar en
  la zona media y sacar la curva relativa en bandas de 1/3 de octava.
- Diseñar un EQ conservador para el altavoz: corte por abajo para no hacer
  excursionar el cono, y cortes/realces suaves donde se mida (p. ej. un pico
  de presencia o un valle). Nada de realces de graves fuertes: la caja es
  sellada de ~106-109 cm³ y el amplificador va justo de corriente al máximo.
- Implementarlo en el firmware con biquads (mismos filtros para SD y BLE) y
  un preset `Altavoz` además de `Plano`.

## Resultado

Las tres grabaciones (23-dic-2026) y el análisis están en esta carpeta:
`medicion_1..3.m4a`, `analizar.py` y `RESULTADO.md`. De ahí salió el perfil
`Altavoz` de `main/eq.c` (paso alto 170 Hz, +2 dB en 1,4 kHz, -3 dB en
4,6 kHz; sin margen global tras oír que la v1.2.0 quedaba apagada de agudos),
que se activa con el botón EQ de la barra superior.

## Límites de esta medida

- El micro del móvil no es de medida: su respuesta se suma a la del altavoz.
  Sirve para ver tendencias y picos/valles de la zona media (300 Hz-10 kHz).
- Por debajo de ~200-300 Hz no se puede distinguir el altavoz del micro: ahí
  se aplica un paso alto conservador, no un realce sacado de la medida.
- Si algún día hay un micrófono de medida o un USB, repetir la medida y
  reajustar es rápido: el análisis se hace con el mismo archivo.
