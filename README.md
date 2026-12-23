# 35mp3 — reproductor MP3 para la pantalla de 3,5" (JC3248W535)

Firmware autónomo para la pantalla táctil de 3,5" (ESP32-S3-WROOM-1 N16R8):
reproduce MP3 desde su propia microSD, con portada, biblioteca por carpetas,
cola, búsqueda, volumen, aleatorio y repetición. **No usa Wi-Fi, ni la P4, ni
telemetría.** Opcionalmente puede hacer de **altavoz inalámbrico**: recibe por
BLE el audio que le manda una app Android propia (en `android/`).

![Ahora suena](docs/screenshots/now_playing.png)
![Biblioteca](docs/screenshots/library.png)
![En directo por BLE](docs/screenshots/streaming.png)

> **Estado:** la v1.0.0 (reproductor MP3 desde SD) está probada en la placa
> (ESP32-S3 con 8 MB PSRAM, pantalla, splash, I2S, SD y reproducción). La
> **v1.1.1** añade el receptor BLE de audio y la app Android emisora: probado
> en la placa con un móvil real (80 s seguidos de streaming con 0 underruns y
> 0 descartes en el 35mp3, anillo estable en ~20 KB y `heap_int≈49 KB`). La
> **v1.2.1** añade el **ecualizador del altavoz** (preset `Altavoz` medido con
> el móvil + `Plano`, botón EQ en la barra superior; ver `test/medicion/`).
> La v1.2.0 cortaba 4,6 kHz demasiado (-8 dB) y quedaba apagada de agudos; la
> v1.2.1 lo deja en -3 dB y quita el margen global.
> Las capturas son del simulador de UI (mismo código LVGL que la placa, con
> datos de ejemplo), no fotos de hardware real.

## Qué hace

- **Reproduce MP3 Layer III** (MPEG-1/2/2.5, mono o estéreo) desde
  `/sdcard` en FAT32. Decodificador `chmorgan/esp-libhelix-mp3`.
- **Aleatorio de toda la SD**: al arrancar recorre la tarjeta (subcarpetas
  incluidas, hasta **8192 pistas**), carga todas en una cola con aleatorio y
  repetir-todo activos y **se queda en pausa** hasta que se pulsa play. La
  pista inicial también es aleatoria.
- **Sin repetir dentro de una pasada**: el aleatorio usa una bolsa de barajado
  (índices usados). No se repite ninguna pista hasta haber sonado todas las de
  la cola; al agotarla se rebaraja y la primera de la nueva pasada nunca es la
  última de la anterior. Al **reiniciar** la bolsa se vacía y se hace una
  pasada nueva desde cero (no se guarda entre apagones). La única forma de oír
  dos veces una pista dentro de la misma pasada es pulsar "anterior" a
  propósito o activar "repetir una". En la Biblioteca hay una
  fila **"Aleatorio · toda la SD"** para volver a cargar todo lo de la tarjeta
  en cualquier momento.
- **Nombres largos FAT32** (LFN en UTF-8) y fallback a la fuente **SimSun CJK**
  incluida en LVGL para los títulos/nombres chinos y japoneses más comunes.
- **Salida I2S** al amplificador de la placa (MAX98357A). Como el amplificador
  y el altavoz son mono, mezcla L+R a mono y manda la misma señal en las dos
  ranuras; así suena sea cual sea el modo L / R / (L+R)/2 cableado. El DMA de
  I2S tiene 16×512 frames (~186 ms a 44,1 kHz) para absorber picos de la
  interfaz y la preparación del crossfade. Cada una de las dos voces tiene su
  propia tarea lectora y su anillo de 32 KB; el reproductor copia de ahí a su
  buffer de 32 KB en RAM interna y decodifica, así las lecturas lentas de la SD
  (~46 ms por 32 KB en la tarjeta de prueba) no detienen el audio. Desde la
  v1.1 los anillos van a PSRAM (son solo CPU, no DMA) para dejar 64 KB de RAM
  interna al receptor BLE; el buffer de 32 KB de lectura del lector 0 sigue
  interno.
- **Normalización de volumen entre canciones**: antes del volumen de usuario se
  aplica una ganancia automática lenta (AGC por RMS) con objetivo ~−13,4 dBFS
  RMS, ataque 0,35 s, caída 1,2 s, ganancia máxima +15,6 dB y un limitador de
  pico que impide recortar (deja ~0,3 dB de margen). Así una canción grabada muy
  alta baja y una muy baja sube, sin cambios bruscos de volumen ni pumping
  rápido. No depende de etiquetas ReplayGain (la mayoría de MP3 de la tarjeta
  no las traen) y no necesita un preanálisis: converge en el primer segundo de
  cada pista.
- **Etiquetas ID3**: v1, v1.1 (pista), v2.2, v2.3 y v2.4. Título, artista,
  álbum, año, género (nombres ID3v1, incluidos `(17)`), número de pista y
  portada. Codificaciones Latin-1, UTF-16 con BOM (LE/BE), UTF-16BE y UTF-8.
  Si no hay etiqueta, usa el nombre del fichero.
- **Portada JPEG** (APIC/PIC, preferentemente tipo 3 "front cover"): se
  decodifica con `espressif/esp_jpeg` en una tarea aparte para no cortar el
  audio, se recorta en cuadrado, se escala a 144×144 y se guarda en PSRAM.
  Si no hay portada (o es PNG/progresiva), se ve una carátula degradada con
  icono.
- **Biblioteca**: navegación por carpetas de la SD (solo `*.mp3` y
  subcarpetas; orden carpetas primero y luego alfabético sin distinguir
  mayúsculas), contador de canciones/carpetas, espacio libre y botón **Todo**
  para reproducir la carpeta entera. El botón de subir lleva a la carpeta
  padre. La primera fila es **"Aleatorio · toda la SD"** con el total de
  pistas encontradas en toda la tarjeta.
- **Cola**: se crea al pulsar una pista, "Todo" o "Aleatorio · toda la SD";
  muestra una ventana de 64 pistas centrada en la actual (con el total y el
  rango en la cabecera), resalta la actual y permite saltar a otra. El título
  de la pista actual sale de la etiqueta; el resto, del nombre de fichero.
- **Controles**: play/pausa, anterior, siguiente, aleatorio, repetición
  (apagada / todas / una, con indicador "1"), barra de progreso con búsqueda,
  volumen 0–100 % y silencio. El volumen, el botón de repetición y el botón
  **FADE** están en la tarjeta izquierda, debajo de la portada; el bitrate
  queda en la tarjeta de información. El volumen de usuario se aplica en
  software con rampa suave (curva cuadrática) porque el amplificador no tiene
  control de ganancia por GPIO; la normalización anterior lo mantiene
  independiente de la pista.
- **Crossfade de 2 s (opcional)**: con **FADE** activado, la pista que acaba
  baja mientras entra la siguiente. Cada voz tiene su decodificador, su lector
  de SD, su normalizador y un FIFO en PSRAM; la siguiente pista se prepara y
  predecodifica con unos 5 s de margen y, si las frecuencias de muestreo no
  coinciden, se remuestrea la entrante. El fundido es **lineal** (`ga + gb = 1`)
  para que la mezcla nunca supere el pico de una sola pista y no recorte. Al
  terminar la vieja, la nueva sigue sin corte. Desactivado por defecto; el
  estado se guarda en NVS. Si una pista es demasiado corta para preparar el
  crossfade, se hace el cambio normal al final.
- **Atenuación por reposo**: a los **60 s sin tocar la pantalla** la
  retroiluminación baja del 90 % al 15 % de **brillo percibido**. El porcentaje
  se aplica con gamma 2,2 sobre el PWM (el 15 % equivale a ~1,6 % de duty), para
  que los saltos de brillo se noten como se espera; el primer toque **solo
  enciende** (no pulsa el botón que haya debajo); el siguiente toque ya actúa
  con normalidad.
- **Ajustes en NVS**: volumen, aleatorio, repetición y FADE se recuerdan tras
  reiniciar.
- **Streaming de audio desde el móvil por BLE (v1.1.1)**: una app Android
  propia (código en `android/`, se instala aparte) captura el audio de otras
  apps con `MediaProjection` (Android 10 o superior), lo mezcla a mono, lo
  codifica en **IMA ADPCM 44,1 kHz (~176 kbps)** y lo manda por BLE GATT. El
  35mp3 entra en modo **EN DIRECTO**: pausa la SD (no la cierra) y saca el
  audio del móvil por el mismo altavoz; al parar o si se corta el enlace
  vuelve a la pista en pausa, sin reanudarla sola. Antes de empezar a sonar
  hace una **precarga de 24 KB (~1,1 s)** en el anillo para que el DMA no vaya
  al ritmo justo de los paquetes BLE; sin ella el jitter del móvil vaciaba el
  DMA y el audio se entrecortaba. Cada 2 s escribe por el log
  `salida frames/s, rx B/s, anillo, drop, underruns`. Los botones de
  play/pausa, siguiente y anterior de la pantalla mandan teclas multimedia al
  móvil; el volumen es el del 35mp3. El audio del móvil se silencia en el
  propio móvil mientras dura la transmisión (opción desactivable en la app).
- **Ecualizador del altavoz (v1.2.1)**: el botón **EQ** de la barra superior
  alterna entre **Altavoz** (tecla iluminada) y **Plano**; se guarda en NVS y
  se aplica en la salida mono, así que vale igual para la SD y para el
  streaming BLE. El perfil `Altavoz` sale de medir el altavoz 4030 en su caja
  con ruido rosa desde el móvil (`test/medicion/RESULTADO.md`): paso alto de
  170 Hz (protege el cono), +2 dB en 1,4 kHz (valle medido) y -3 dB en
  4,6 kHz (suaviza el pico de 4-5 kHz sin quitar agudos; el micro del móvil
  también infla esa zona). Son filtros biquad RBJ (`main/eq.c/.h`) calculados
  para la frecuencia de muestreo actual. El preset Plano es el sonido de
  antes; Altavoz ya no lleva atenuación global.
- **Sin tarjeta**: pantalla de aviso con botón **Reintentar** (la tarjeta no
  tiene pin de detección; se comprueba montando).
- **UI táctil 480×320** con tres pestañas: **Sonando**, **Biblioteca** y
  **Cola**.
- **Splash de arranque** con la furgoneta de `35cabina`: se mantiene la foto
  original y se ambienta con icono musical, título "MÚSICA EN RUTA", marca
  "35mp3", ecualizador de 9 barras animado y "Cargando biblioteca…". Dura
  2,2 s y tapa el montaje de la SD y el primer escaneo.

### Capturas del simulador

Son capturas generadas con `test/preview/build_preview.sh`, que compila el
mismo `main/ui/ui.c` y las mismas fuentes LVGL para el PC y dibuja en un
búfer de 480×320. Los datos (canción, carátula, SD falsa) son inventados.

| Arranque | Sonando | En directo (BLE) | Biblioteca | Cola | Sin tarjeta |
|---|---|---|---|---|---|
| ![Arranque](docs/screenshots/splash.png) | ![Sonando](docs/screenshots/now_playing.png) | ![En directo](docs/screenshots/streaming.png) | ![Biblioteca](docs/screenshots/library.png) | ![Cola](docs/screenshots/queue.png) | ![Sin tarjeta](docs/screenshots/no_sd.png) |

La captura `docs/screenshots/now_playing_cyrillic.png` se genera con el mismo
simulador y comprueba que los títulos cirílicos («100 Лучших Нот») ya no salen
como recuadros.

## Cableado (según esquema JC3248W535 V1.0)

Imágenes del esquema en `docs/JC3248W535_V1.0_esquematico_p1.png` y
`..._p2.png`.

| Periférico | Señal | GPIO |
|---|---|---|
| microSD (TF1, SPI3) | CS | IO10 |
| | MOSI / CMD | IO11 |
| | SCLK / CLK | IO12 |
| | MISO / DAT0 | IO13 |
| Amplificador U4 | DIN | IO41 |
| | LRCLK | IO2 |
| | BCLK | IO42 |
| Altavoz | P6, JST 1.25 2P | — |
| Pantalla/táctil | ver `main/esp_bsp.h` | QSPI + I2C |

Notas de hardware:

- La tarjeta va en **SPI3** para no compartir bus con la pantalla (SPI2). No
  hay pin de detección de tarjeta.
- El amplificador es mono. `SD_MODE` está tirando a VOUT-BAT con R23 de 1 MΩ
  (habilitado); el firmware no puede apagarlo por software, así que en pausa
  puede oírse un pequeño siseo propio del amplificador.
- El volumen máximo depende de la alimentación y del altavoz concreto; el
  firmware solo atenúa. El amplificador se alimenta de `VOUT-BAT` y a volumen
  máximo puede pedir más corriente de la que da un USB débil: si la placa se
  reinicia al máximo (sobre todo en crossfade), usa una fuente de 5 V con
  margen o la batería Li-ion de P5, y añade un condensador de bulk cerca del
  amplificador si se puede. El firmware registra el motivo del reinicio
  (`reset: poweron`, `brownout`, `panic`...) y los extremos de volumen
  (`volumen -> 0%/100%`) por el monitor serie.
- Modificación **opcional** del condensador de bulk (470–1000 µF + 100 nF en
  C25/C26, junto a U4): ver `docs/mod_condensador_bulk/LEEME.md`. Si la placa ya
  va estable con 5 V desde 12 V, no es necesaria.

## Cómo se usa

1. Formatea una microSD en **FAT32** (MBR; no exFAT). Para tarjetas de más de
   32 GB, el formateador de Windows no ofrece FAT32: hay que usar una
   herramienta que lo cree en MBR (por ejemplo Rufus); si la tarjeta viene en
   exFAT no se podrá montar.
2. Copia carpetas (y subcarpetas) con ficheros `.mp3`. El índice global
   admite hasta **8192 pistas**; la lista de una carpeta muestra hasta **96
   entradas** (carpetas + MP3) y avisa si hay más. Los nombres muy largos se
   recortan en pantalla. Con una tarjeta muy llena el escaneo inicial tarda
   más (se hace tras el splash); el límite práctico de PSRAM para la cola
   completa de 8192 rutas es el indicado en la sección de memoria.
3. Inserta la tarjeta y enciende. Se ve el splash de la furgoneta y después,
   si hay música, se abre **Sonando** con toda la SD cargada en aleatorio y
   **en pausa**; pulsa **play** para empezar. Si no hay MP3, queda el
   reproductor vacío y la Biblioteca disponible. Si no hay tarjeta, pantalla
   de aviso con **Reintentar**.
4. En **Biblioteca** puedes navegar por carpetas, tocar una canción, **Todo**
   (carpeta actual) o **Aleatorio · toda la SD** (todo de nuevo, en aleatorio).
5. En **Sonando**: toca portada/controles; arrastra la barra para buscar.
   El botón de altavoz alterna silencio; la barra de volumen ajusta 0–100 %.
   Pausa no borra la pista; siguiente/anterior estando en pausa cambia de
   pista pero sigue en pausa.

Limitaciones conocidas del formato:

- Solo MP3 Layer III; no FLAC/OGG/AAC/WAV.
- El fallback CJK de SimSun cubre los ~1000 caracteres chinos/japoneses más
  comunes y kana; títulos con caracteres raros, coreanos o de alfabetos no
  cubiertos (árabe, hebreo, hindi...) pueden salir incompletos. El texto de la
  UI va en Inter; los títulos latinos, griegos, cirílicos y vietnamitas usan
  Inter con un subconjunto extra y, si falta el glifo, caen en SimSun.
- Portadas JPEG **baseline**; las PNG o JPEG progresivas se ignoran.
  APIC con *unsynchronisation* o cifrado se ignoran. Tamaño máximo de imagen
  JPEG 2 MB y de decodificación 2,5 Mpx.
- Etiquetas ID3v2 con *unsynchronisation* global o compresión: se saltan y se
  usan ID3v1/nombre de fichero.
- VBR sin cabecera Xing/Info/TOC: la duración y la búsqueda son aproximadas
  (se usa el bitrate del primer frame). Con Xing/TOC la búsqueda es
  aproximada a unos pocos frames; en las pruebas de host el peor caso VBR fue
  ~175 ms (por el *bit reservoir* al arrancar el decodificador en mitad del
  flujo).
- El relleno LAME (delay/padding) se descuenta de la duración mostrada; el
  audio decodificado puede durar ~70 ms más.
- Las fuentes cubren latino (ASCII + Latin-1 + Latin Extended-A/B), griego,
  cirílico, vietnamita, puntuación general y signos de letra; el fallback CJK
  añade chino/japonés común. Otros alfabetos se verán incompletos. Las
  etiquetas ID3 con encoding 0 se decodifican como CP1252 (lo habitual en
  etiquetas etiquetadas como ISO-8859-1); un byte inválido se muestra como `?`,
  no como recuadro.
- No hay botones físicos, ni reloj/RTC, ni apagado automático de pantalla.
- No se guarda la última pista/posición al apagar (sí volumen/modo).
- La normalización es un AGC en tiempo real, no ReplayGain medido por pista:
  iguala niveles medios en ~1 s, pero un tema con una introducción muy baja en
  volumen o una dinámica extrema puede no quedar exactamente al mismo nivel
  percibido; el limitador de pico manda cuando una pista muy dinámica no admite
  más ganancia. En temas con mucho silencio el AGC puede subir el ruido de
  fondo. Si el altavoz suena más bajo que antes, sube el volumen de usuario.
- El streaming BLE no aplica el AGC de la SD: el nivel lo marca el móvil. El
  altavoz y el amplificador son los mismos; el máximo sigue dependiendo de la
  alimentación como se explica arriba.
- La app Android emisora es Java sin dependencias externas (solo Android SDK
  29+); minSdk 29, targetSdk 35. Se firma con la clave de depuración local para
  poder instalarla por USB (sideload); no está en Google Play.

### Streaming desde el móvil (BLE)

1. Instala en el móvil el APK de la app emisora **35mp3** (`35mp3-envio-vX.Y.Z.apk`
   de la Release del proyecto, o compílalo desde `android/`).
2. Enciende el 35mp3 y deja el móvil cerca (el alcance BLE ronda los 5-10 m sin
   obstáculos; el receptor se anuncia como **35mp3**).
3. Abre la app del móvil y pulsa **Iniciar transmisión**. La primera vez pide
   permiso de micrófono, Bluetooth y captura de pantalla; en Android 14 o
   superior elige compartir **toda la pantalla** (o la app que quieras oír) y
   pulsa **Empezar ahora**. Después conecta solo con el 35mp3.
4. Abre la música en Spotify, YouTube u otra app: el 35mp3 pasa a **EN DIRECTO**
   y suena por su altavoz. La app del móvil tiene un interruptor **Silenciar el
   altavoz del móvil**: si al activarlo deja de oírse (depende del modelo), desactívalo.
5. Para terminar, pulsa **Detener** en el móvil, la acción **Detener** de la
   notificación, o elige una pista en la pantalla del 35mp3. Si se pierde el
   enlace o pasan 3 s sin audio, el 35mp3 sale del modo directo y vuelve a la
   pista en pausa.

Límites honestos del streaming:

- **No es Bluetooth A2DP**: el ESP32-S3 no tiene Bluetooth clásico. Hace falta
  esta app propia en el móvil; no vale cualquier app ni el altavoz Bluetooth
  normal del sistema.
- Sonido **mono** (el altavoz ya es mono), ADPCM de 4 bits, 44,1 kHz (la app
  usa 44,1 kHz; el receptor admite también 48 kHz). Latencia aproximada
  **1,4-1,6 s**: ~0,3-0,5 s de captura/BLE/I2S y ~1,1 s de la precarga del
  anillo. Para música no importa; si se ve vídeo en el móvil a la vez, el
  desfase se nota.
- Solo hay **una conexión** y el GATT va **sin emparejar ni cifrar**: cualquier
  móvil cercano con una app compatible podría mandar audio. No lo uses como
  altavoz público; apaga el 35mp3 o aléjalo si te preocupa.
- La captura depende de la política de cada app: las que bloquean la captura
  de su audio (típicamente vídeo con DRM: Netflix, Disney+ y similares; a veces
  también música con DRM) sonarán **en silencio** en el 35mp3: la app no puede
  detectarlo por adelantado, simplemente el silencio se transmitirá igual.
- El audio del móvil se silencia mientras dura la transmisión (opción de la
  app). Si en tu modelo silenciar el móvil también silencia la captura, desactiva
  esa opción; el móvil sonará a la vez que el 35mp3.
- El 35mp3 no controla qué pista suena en el móvil: solo reenvía play/pausa,
  siguiente y anterior como teclas multimedia. El volumen lo pone el 35mp3.
- La app emisora no tiene modo sin pantalla: el móvil debe conceder la captura
  en cada inicio (es requisito de Android 10+).

Protocolo BLE (para mantenimiento o pruebas con un móvil genérico):

- Servicio `35b30000-6d70-4335-8000-35356d703335`; control
  `35b30001-...` (escritura + notificación) y audio `35b30002-...` (escritura
  sin respuesta). Nombre anunciado `35mp3`.
- Móvil -> 35mp3 (control): `[01 01 44 AC 00 00]` START a 44,1 kHz (los cuatro
  bytes de frecuencia van en little-endian), `[01 01 80 BB 00 00]` START a
  48 kHz, `[02]` STOP. El código de códec es siempre `01` (IMA ADPCM).
- 35mp3 -> móvil (notificación): `[80 rate_LE32]` STARTED (ya puede llegar
  audio), `[81]` STOPPED, `[10]` play/pausa, `[11]` siguiente, `[12]` anterior.
- Audio (escritura sin respuesta, máximo 512 bytes por paquete): flujo continuo
  IMA ADPCM con una cabecera inicial de 4 bytes (predictor inicial int16 LE,
  índice de paso, 0); después cada byte lleva dos nibbles, **primero el bajo**.
  El primer paquete incluye la cabecera; el estado es continuo entre paquetes.
  El móvil no empieza a mandar audio hasta recibir STARTED. Detalle en
  `main/ble_proto.h` y `main/adpcm.h`.

## Compilar y grabar

Requisitos: ESP-IDF 5.5.6 (la placa es ESP32-S3) y conexión a Internet la
primera vez para descargar componentes gestionados.

Repositorio y Releases: <https://github.com/Ehuntabi/35mp3>. Para grabar una
versión publicada, baja `35mp3-vX.Y.Z.bin` de la Release y escríbela desde 0x0
(es la imagen completa: bootloader + tabla + app; no hay OTA):

```bash
python -m esptool --chip esp32s3 -p /dev/ttyACMx -b 460800 \
    --before default_reset --after hard_reset write_flash 0x0 35mp3-vX.Y.Z.bin
```

```bash
cd ~/joint/35mp3
source ~/.espressif/esp-idf-5.5.6/export.sh
idf.py build
idf.py -p /dev/ttyACMx flash monitor
```

- El proyecto tiene una sola partición de app de 8 MB (`partitions.csv`), sin
  OTA. Al grabar se sustituye la tabla de particiones y el firmware que
  hubiera (por ejemplo, el antiguo `35cabina`). La NVS está en el mismo
  offset 0x9000 que aquel; no obstante, este firmware usa su propio namespace
  (`mp3`).
- **No grabar en la P4**: es otra placa (ESP32-S3 distinta máquina, pantalla
  5") y este binario no le vale. Comprueba el puerto antes de flashear.
- `sdkconfig` está versionado con el objetivo ESP32-S3 ya fijado; no hace
  falta `idf.py set-target` salvo que se borre.
- FATFS lleva **LFN en pila + API UTF-8** (`CONFIG_FATFS_LFN_STACK`,
  `CONFIG_FATFS_API_ENCODING_UTF_8`), imprescindible para nombres largos.
- El binario actual mide ~0x1b0fc0 bytes (≈ 1,69 MiB) y deja ~79 % libre de
  la partición de 8 MB (la foto del splash añade ~307 KB, la fuente CJK de
  LVGL y los subconjuntos extra de Inter van incluidos).
- `idf.py size` muestra ~96 KB de DIRAM estática y ~246 KB de heap interno
  libre al enlazar (la v1.1 con NimBLE sube a ~154 KB de DIRAM estática y deja
  ~188 KB para heap; conviene vigilar `heap_int` en el log al probarlo).
- La memoria de objetos de LVGL se asigna en **PSRAM**
  (`CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=0`) y se reservan 64 KB internos para
  pilas/DMA (`CONFIG_SPIRAM_MALLOC_RESERVE_INTERNAL=65536`). Motivo: la lista
  de la biblioteca con el máximo de 96 filas necesita ~180 KB de pool LVGL en
  el simulador (medido con `lv_mem_monitor`; las filas usan estilos
  compartidos); en RAM interna habría quedado muy justo. El framebuffer LVGL
  (307 KB), las portadas, la cola y el decodificador MP3 están en PSRAM; el
  índice global de hasta 8192 pistas (~2,3 MiB) y la cola de 8192 rutas
  (~2 MiB) también. En RAM interna quedan el búfer de lectura MP3 del lector 0 (32 KB; solo cae a
  PSRAM si no hay), los buffers de DMA de pantalla/I2S/SD, las pilas de tareas y,
  desde la v1.1, la memoria de NimBLE. Los anillos de los dos lectores (32 KB
  cada uno) pasan a PSRAM para dejar sitio al BLE.

### App Android emisora (`android/`)

Requiere Android SDK (API 36) y JDK 17 o 21. No necesita Flutter ni Gradle
global: el wrapper usa Gradle 9.1.0 y AGP 9.0.1.

```bash
cd ~/joint/35mp3/android
export JAVA_HOME=$HOME/jdks/jdk-21.0.11+10   # o tu JDK 17+
export ANDROID_HOME=$HOME/Android             # o tu SDK
./gradlew --no-daemon assembleRelease
# APK: app/build/outputs/apk/release/app-release.apk
```

- El APK release se firma con la clave de depuración (`signingConfig` debug) para
  instalarlo por USB; si se reinstala encima de otra versión, la firma debe ser
  la misma. El nombre de instalación es **35mp3** y el paquete
  `com.joint.mp3sender`.
- Permisos: `RECORD_AUDIO`, `BLUETOOTH_SCAN`/`CONNECT` (o ubicación en Android
  10-11), `FOREGROUND_SERVICE_MEDIA_PROJECTION` y notificaciones. El servicio en
  primer plano se declara con `foregroundServiceType="mediaProjection"`, como
  exige Android 14+.
- La app no tiene funcionalidad en segundo plano fuera de la transmisión: al
  pulsar Detener o cerrar la notificación termina el servicio y restaura el
  volumen del móvil.
- No hay tests JVM/Android automáticos en el repo para la app; el códec ADPCM
  se ha comprobado byte a byte contra `main/adpcm.c` (el codificador Java y el
  codificador de referencia C dan el mismo flujo para una señal de prueba) y el
  firmware tiene `test/test_adpcm.c`.

Componentes gestionados (`main/idf_component.yml`):
`lvgl/lvgl ^8.4.0`, `espressif/esp_lcd_touch ^1.1.2`,
`espressif/esp_lcd_axs15231b ^1.0.1`,
`chmorgan/esp-libhelix-mp3 ^1.0.3`, `espressif/esp_jpeg ^1.3.2`.

### Si algo falla en la placa

No está probado en hardware todavía. Primeras cosas a mirar en el monitor:

- `SD: no se pudo montar la tarjeta...`: prueba FAT32/MBR, otra tarjeta, y
  baja `host.max_freq_khz` de 20000 a 10000 en `main/sd_card.c`.
- `AUDIO` / `PLAYER` en el log: comprueba altavoz en P6 y pines I2S.
- Si la pantalla se ve girada o el táctil no coincide, el BSP está copiado de
  `35cabina`; revisa `LV_DISP_ROT_90` y `bsp_touch_process_points_cb`.
- Si no hay sonido pero sí log de reproducción, mide con osciloscopio BCLK/
  LRCLK/DIN (IO42/IO2/IO41) y revisa el modo de `SD_MODE`.

## Pruebas

### Pruebas de host (sin placa)

```bash
cd ~/joint/35mp3
bash test/host_tests.sh
```

- `test/test_eq.c`: respuesta y estabilidad del ecualizador (paso alto, realce
  de 1,4 kHz, corte de 4,6 kHz, Plano = 0 dB, estable a 44,1/48/32 kHz).
- `test/test_adpcm.c`: decodificador IMA ADPCM (señal de 44,1 kHz con SNR
  ~40 dB, troceado en 1,2,3...512 bytes da las mismas muestras, cabecera partida,
  índice fuera de rango) y parser de control BLE (START 44,1/48 kHz, STOP y
  entradas inválidas).
- `test/test_shuffle.c`: prueba la bolsa de barajado (sin repetir hasta agotar,
  la pista actual no sale, rebarajar evita la última, RNG constante no cuelga).
- `test/test_loudnorm.c`: prueba el AGC y el limitador de pico con tonos de
  tres niveles distintos (convergen al mismo RMS, sin recortes, también tras
  silencio y con bloques cortos).
- `test/test_id3.c`: **401 comprobaciones, 0 fallos**. Cubre ID3v1/v1.1,
  ID3v2.2 (`TT2`/`PIC`), v2.3 y v2.4 (tamaños syncsafe, `TDRC`), UTF-16
  LE/BE, UTF-8 (con BOM y con bytes inválidos), Latin-1/CP1252, cirílico,
  varios APIC con preferencia por el tipo 3, portada byte a byte, APEv2 al
  final, duración Xing, recorte de ID3v1, géneros y búsqueda/reloj inverso.
  Las muestras están en `test/samples/` y se pueden regenerar con
  `test/make_samples.py` (requiere ffmpeg, mutagen y Pillow).
- `test/test_decode.c`: decodifica con el **mismo algoritmo de llenado y seek
  que `main/player.c`** usando Helix en el PC (con un pequeño *shim* x86_64
  que añade `test/host_tests.sh` en una copia temporal, sin tocar
  `managed_components`). Los 5 MP3 de prueba dan 462 frames / 532 224
  muestras; los seeks a 3, 6 y 9 s quedan entre −13.9 ms y −174.7 ms del
  tiempo pedido. Este test encontró y permitió corregir un fallo real: al
  buscar cerca del final, `MAINDATA_UNDERFLOW` con todo el fichero ya leído
  se confundía con fin de pista.

### Simulador de UI

```bash
# tras `idf.py build` (necesita managed_components/lvgl__lvgl y Pillow)
bash test/preview/build_preview.sh
```

Compila LVGL 8.4 para el PC con stubs de `player`/`sd_card`/ESP-IDF, ejecuta
`main/ui/ui.c` y regenera `docs/screenshots/*.png`. Sirve para retocar la UI
sin placa; no sustituye la prueba con hardware.

## Mapa de ficheros

| Fichero | Papel |
|---|---|
| `main/main.c` | arranque: NVS, pantalla BSP, audio, reproductor, UI, SD |
| `main/esp_bsp.c/.h`, `lv_port.c/.h`, `display.h` | BSP pantalla/táctil/LVGL copiado de `35cabina` (retirado) |
| `main/audio.c/.h` | I2S, salida mono, volumen con rampa y pico de nivel |
| `main/adpcm.c/.h` | Decodificador IMA ADPCM del streaming BLE (probado en host) |
| `main/eq.c/.h` | Ecualizador del altavoz: biquads RBJ (Plano / Altavoz) |
| `test/medicion/` | Ruido rosa, grabaciones de medida, `analizar.py` y `RESULTADO.md` |
| `main/ble_proto.h` | UUIDs, comandos y parser del protocolo BLE |
| `main/ble_stream.c/.h` | Receptor BLE NimBLE: GATT, anuncio, anillo de 64 KB y notificaciones |
| `android/` | App Android emisora (MediaProjection + captura + ADPCM + GATT central) |
| `main/loudnorm.c/.h` | AGC lento por RMS + limitador de pico (con prueba de host) |
| `main/sd_card.c/.h` | montaje FAT por SPI3 |
| `main/id3.c/.h` | parser ID3/MP3, duración Xing, offsets de seek |
| `main/player.c/.h` | dos voces con lector SD, FIFO y normalizador propios, cola, comandos, pausa/seek/repetición y crossfade |
| `main/cover_art.c/.h` | tarea de portada: lee APIC, JPEG, recorte y escalado |
| `main/prefs.c/.h` | volumen/aleatorio/repetición/fade en NVS |
| `main/ui/ui.c/.h` | interfaz LVGL completa |
| `main/fonts/` | Inter 4.0 (texto) y FontAwesome 5 (iconos) generadas con `lv_font_conv` |
| `main/icons/splash_logo_3_5.c` | foto 480×320 de la furgoneta, heredada de `35cabina` |
| `main/library.c/.h` | índice recursivo de todos los MP3 de la SD (hasta 8192) |
| `main/idf_component.yml`, `CMakeLists.txt`, `sdkconfig.defaults`, `partitions.csv` | build |
| `caja_altavoz_40x30/` | caja acústica impresa para el altavoz 4030 del 35mp3 (SolidCraft + STL + STEP + LEEME) |
| `test/` | pruebas de host, muestras y simulador de UI |
| `docs/` | esquemas heredados, capturas y licencias |

## Fuentes y licencias

- **Inter 4.0** (texto): SIL Open Font License; ver
  `docs/licenses/Inter-LICENSE.txt`.
- **FontAwesome 5 Free** (iconos): ver
  `docs/licenses/FontAwesome5-LICENSE.txt`.
- **LVGL 8.4**, **esp-libhelix-mp3**, **esp_jpeg**, **esp_lcd_touch** y
  **esp_lcd_axs15231b**: cada uno con su licencia en `managed_components/`
  (no versionado) o su repositorio.
- El BSP de pantalla/táctil y parte de la configuración de placa vienen de
  `~/joint/35cabina`, que se deja intacto.
