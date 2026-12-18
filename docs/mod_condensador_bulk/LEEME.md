# Condensador de bulk en la entrada del amplificador (35mp3)

## Por qué

Con la placa alimentada por un USB débil, al 100 % de volumen y durante un
crossfade se ha reproducido un reinicio con `reset: poweron` (no es un panic ni
un watchdog). Después del reinicio la microSD falla al montar
(`ESP_ERR_TIMEOUT`) y vuelve a montar al reintentar/reseat. El amplificador
U4 se alimenta de `VOUT-BAT` y el pico de corriente hace caer esa rail.

El firmware ya usa un **crossfade lineal** (`ga + gb = 1`) para no superar el
pico de una sola pista, pero eso es una mitigación: la causa es la alimentación.

**Es una mejora preventiva/opcional**: si la placa ya funciona estable con una
fuente de 5 V desde 12 V (sin reinicios ni fallos de SD al 100 % con FADE), no
hace falta añadirla. Tendría sentido si aparece `reset: poweron`/`brownout` al
pedir volumen alto o durante un crossfade, o si la fuente es un USB débil.

## Componente

- **470–1000 µF, 10 V o 16 V, electrolítico de baja ESR** (por ejemplo
  Panasonic FR 470 µF 16 V o 1000 µF 10 V; también sirven Nichicon UHE o
  Rubycon ZLH). Elige el tamaño que quepa.
- Un **cerámico de 100 nF, 50 V, X7R** en paralelo (opcional pero recomendable).
- Cable corto y grueso si el condensador no queda pegado a la placa.

La rail mide ~4,7 V, así que 10 V ya tiene margen; 16 V es más conservador.

## Dónde

En paralelo entre **VOUT-BAT** y **GND**, en los pads de **C25/C26**, junto al
amplificador **U4**. El positivo va a `VOUT-BAT` y el negativo (franja del
electrolítico) a `GND`.

- `esquema.png`: recorte del esquema del fabricante con C25/C26 y U4.
  C25/C26 ya están entre VOUT-BAT y GND; el condensador nuevo va en paralelo.
- `placa.png`: foto de la placa girada para leer el texto, con U4 marcado.
  La serigrafía de la placa está invertida respecto a la foto original.
- **No** lo conectes a P5 sin comprobar antes que P5 es la misma rail: P5 es el
  conector de batería (`BATT+/BATT-`), aguas arriba del interruptor S1. El punto
  correcto es C25/C26 / VOUT-BAT.

## Montaje

1. Quita alimentación y batería. Espera a que descargue.
2. Localiza C25/C26 junto a U4. Comprueba con polímetro que un lado va a GND.
3. Suelda el cerámico de 100 nF lo más cerca posible de U4, entre VOUT-BAT y
   GND.
4. Suelda el electrolítico en paralelo, respetando polaridad. Si va con cables,
   que sean cortos (< 3 cm) y vayan juntos.
5. Revisa que no haya cortes entre VOUT-BAT y GND antes de encender.
6. Enciende y mide VOUT-BAT: debe seguir alrededor de 4,7 V en reposo y no caer
   de forma apreciable con música fuerte.

## Prueba

Deja el monitor serie conectado, pon música, activa **FADE**, sube el volumen
al 100 % y deja pasar un crossfade. El log debe seguir sin `reset:`; si vuelve a
reiniciarse, mira el motivo (`poweron`, `brownout`, `panic`...) y revisa la
fuente de 5 V / batería. Un condensador de bulk ayuda a los picos, pero no
sustituye a una fuente que aguante la corriente media del amplificador.

## Nota

Esta modificación es una recomendación de taller: la 35mp3 es un módulo
Guition JC3248W535 y no hay un proyecto de PCB propio de ella en `~/joint`.
No se ha soldado ni probado físicamente desde este entorno.
