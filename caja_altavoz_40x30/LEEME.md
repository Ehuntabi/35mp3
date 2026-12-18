# Caja del altavoz 4030 (40 × 30 × 13 mm) para el 35mp3

Está en `~/joint/35mp3/caja_altavoz_40x30/`. Hecha con **SolidCraft 0.65.0**
(CLI): el modelo fuente es `caja_altavoz_40x30.json` y el diseño guardado es
`caja_altavoz_40x30.sc`. No usa FreeCAD.

**Altavoz:** el de las fotos, rectangular, con 4 taladros en las esquinas y
cara trasera cerrada (imán metálico). Medidas leídas con la regla de las fotos:
**40 mm de largo × 30 mm de ancho × 13 mm de fondo**. Los agujeros quedan a
**34 × 23 mm** entre ejes (≈3 mm del borde) y miden **Ø3 mm** (medido por el
dueño); el modelo lleva pilotos de Ø2,1 mm para tornillos **M2,5
autoperforantes** (el M2,5 pasa de sobra por un agujero de Ø3; si se prefiere
M3, cambiar `alt_piloto_d` a 2,5). La boca calculada
para el aro/basket es de **34 × 27 mm** con esquinas r13,4; el marco apoya
3,0 mm por los lados largos y 1,5 mm por los cortos, y los agujeros quedan
fuera de la boca.

La foto de la trasera lo identifica como **HDL 711586-001 Rev.D** (el `17 45`
es el lote/fecha). Es el altavoz interno de los HP EliteDesk/ProDesk SFF; sirve
para buscar repuesto o documentación, pero las fichas públicas de ese recambio
no dan Fs, Qts ni Vas. Lo que sí confirma la foto es que el imán va cerrado por
detrás (la caja sellada es lo correcto) y que los cables salen por uno de los
lados largos; se pueden llevar al agujero Ø4 de la tapa. Ese agujero es para
los dos cables: si quieres pasar el conector original, agrándalo o corta el
conector y empalma. Con el MAX98357A del 35mp3 vale tanto un altavoz de 4 Ω como
de 8 Ω.

> Esas cotas están sacadas de las fotos, no de un calibre. Antes de imprimir
> la caja entera, comprueba el altavoz con calibre: si los agujeros no caen en
> 34 × 23, cambia `alt_agujero_x` / `alt_agujero_y`; si el marco o la boca
> difieren, cambia `altavoz_x`, `altavoz_y`, `apertura_x`, `apertura_y` o
> `apertura_r`. Con el modelo paramétrico se rehace en un momento.

## Por qué está así (acústica)

El altavoz tiene la trasera cerrada y el cono grande para lo que mide. La caja
es **sellada** y relativamente grande: evita que la onda de atrás se encuentre
con la de delante y mantiene el aire de la caja controlado, que es lo que hace
que un altavoz de este tipo pase de sonar a "cascabel" a sonar con cuerpo.

| | medida |
|---|---|
| Caja (cuerpo) | **66 × 56 × 46 mm**; con la tapa: **66 × 56 × 49 mm** |
| Paredes | **3 mm**; frontal **5 mm**; tapa **3 mm** |
| Esquinas verticales | radio exterior **6 mm**; interior 3 mm |
| Volumen interior bruto | **122,7 cm³** (hueco de 60 × 50 × 41 mm con esquinas r3) |
| Volumen libre con postes y jefes | **≈116,4 cm³** antes de meter el altavoz |
| Volumen neto estimado | **≈106–109 cm³** descontando el altavoz (7–10 cm³) |
| Boca del altavoz | **34 × 27 mm**, esquinas r13,4 (deja pasar el aro/basket) |
| Material | **61,0 cm³ ≈ 78 g** (SolidCraft, densidad 1,29 g/cm³) |

Puntos acústicos:

- **Sellada, sin puerto.** Sin los parámetros T/S reales del altavoz, un puerto
  se sintonizaría a ciegas y podría dar un bajo de una nota o soplido. Los
  altavoces de esta familia (40×30 de cavidad) suelen tener la resonancia alta
  (típicamente entre ~450 y ~900 Hz según el modelo; los 4030 de catálogo no
  suelen bajar de 600 Hz), así que no esperes subgrave: lo que se gana es
  medios claros, presencia y que no se cancelen los graves que sí da. La caja
  sellada es la opción robusta.
- **Rígida:** 3 mm de pared, frontal de 5 mm, cuatro postes de esquina de Ø8
  que unen frontal y trasera (también sujetan la tapa) y cuatro jefes en el
  frontal. Menos vibración de paneles = menos coloración y menos "buzz".
- **Relleno:** pega **fieltro o espuma de 1–2 mm** en la tapa y en las paredes
  interiores (sin llenar la caja, sin que quede suelto y sin tapar la boca ni
  los agujeros). Un poco de relleno suelto detrás del imán también ayuda si no
  toca el cono. Esto reduce reflexiones internas y resonancias.
- **Radio de esquinas exterior** de 6 mm: menos difracción en el borde del
  frontal.
- **Junta y asiento:** el altavoz se apoya en sus **4 tetones** y queda
  **separado** del frontal; no se le hacen rebajes para enrasarlo. Por eso la
  junta de espuma/foam **no adhesiva** del aro del altavoz tiene que tener el
  **grosor del tetón** (o algo más, compresible) para que selle en esa
  separación. Otra junta en el borde de la tapa. El agujero del cable se tapa
  con silicona o cola caliente. **El altavoz no se pega a la caja:** se sujeta
  solo con sus cuatro tornillos, para poder quitarlo y volver a montarlo.
  La silicona puede usarse en el aro de la tapa o en el cable, no en el marco
  del altavoz.
- Si quieres cambiar el volumen: cada **+10 mm** de `caja_z` añade ≈**28 cm³
  útiles** (el área interior ronda 30 cm² y los postes ocupan su parte). Para
  afinar con los T/S reales, ese es el parámetro.

## Cómo se imprime

La cara de impresión ya está marcada en el modelo y los STL exportados ya están
tumbados:

- **`caja_cuerpo.stl`**: se imprime con el **frontal hacia abajo** (la cara del
  altavoz en la cama). La caja queda abierta por arriba; no hay puentes
  grandes y no necesita soportes. Los 4 postes de esquina nacen del frontal.
- **`caja_tapa.stl`**: se imprime con la **cara interior hacia abajo**; los
  avellanados quedan arriba y se imprimen sin soportes.

Ajustes recomendados:

- **PETG** (mejor que PLA en la furgo en verano), 0,4 mm de boquilla,
  **6 perímetros** (paredes macizas; mínimo 4), **25–35 % de relleno**, 4
  capas arriba y abajo, altura de capa 0,2 mm. Faldón (brim) de 5 mm si te
  cuesta la adherencia.
- Sin soportes. No metas nada dentro de la caja durante la impresión.

## Cómo se monta

1. Comprueba primero el altavoz: que el marco de 40 × 30 apoye en el frontal y
   que los 4 agujeros coincidan con los pilotos de Ø2,1. Si no coinciden, **no
   lo pegues**: mide los agujeros reales y ajusta `alt_agujero_x` /
   `alt_agujero_y` en el modelo antes de imprimir (o dime las medidas).
2. Pasa los cables del altavoz por el agujero de Ø4 de la tapa y suéldalos al
   altavoz (respeta polaridad; alarga los cables si hace falta).
3. Coloca una **junta de espuma no adhesiva del grosor del tetón** alrededor de
   la boca en el frontal (por fuera; que no invada la parte móvil del cono ni
   los taladros). El altavoz apoya en sus 4 tetones, separado del frontal, y la
   junta rellena ese hueco. Colócalo con el imán hacia dentro, centrado, y
   fíjalo con 4 tornillos **M2,5 × 8 autoperforantes** en los pilotos. No
   aprietes en exceso. El altavoz queda **desmontable**: se quita aflojando esos
   cuatro tornillos, sin romper la caja ni despegar nada.
4. Pega el fieltro/espuma interior en la tapa y paredes; deja libres la boca,
   los postes y los agujeros.
5. Pega una junta de 1 mm en el borde trasero de la caja (el aro de 3 mm) o
   extiende silicona fina; cierra con la tapa y 4 tornillos **M3 × 10 de
   cabeza avellanada** (avellanado Ø6,4 en la tapa; piloto Ø2,5 en los postes).
   El paso del cable se sella con silicona o cola caliente.
6. Deja curar la silicona. Si notas vibración, revisa que el fieltro no esté
   suelto y que la tapa y el altavoz estén bien asentados.

## Ficheros

| fichero | qué es |
|---|---|
| `caja_altavoz_40x30.json` | **el modelo**: comandos SolidCraft y parámetros (la fuente) |
| `caja_altavoz_40x30.sc` | diseño guardado con SolidCraft 0.65.0 |
| `caja_altavoz_40x30.step` | STEP ensamblado (caja + tapa) |
| `caja_cuerpo.stl` | cuerpo para imprimir, ya tumbado sobre el frontal |
| `caja_tapa.stl` | tapa para imprimir, ya tumbada sobre la cara interior |
| `exportar.json` | órdenes de exportación de los dos STL (con `lay_on_print_faces`) |
| `verificar_caja.py` | **34 comprobaciones**: sólidos cerrados, medidas, taladros, avellanados, STL y paramétrico |
| `caja_iso.png` | vista 3/4 montada |
| `caja_explosionada.png` | vista con la tapa separada |
| `caja_frente_altavoz.png` | frontal visto desde fuera (boca y 4 pilotos) |
| `caja_seccion_x.png` | corte por el centro (se ve el hueco, postes y jefes delanteros) |

## Regenerar y comprobar

El SolidCraft instalado es el AppImage `~/Applications/solidcraft-linux-x86_64.AppImage`
(v0.65.0). Extrayendo una vez el CLI:

```bash
SC=/home/jc/Applications/solidcraft-linux-x86_64.AppImage
cd /tmp && "$SC" --appimage-extract >/dev/null 2>&1
SCLI=/tmp/squashfs-root/usr/bin/solidcraft-cli
```

Y desde la carpeta del diseño:

```bash
cd ~/joint/35mp3/caja_altavoz_40x30
$SCLI run caja_altavoz_40x30.json --save caja_altavoz_40x30.sc --out caja_altavoz_40x30.step
$SCLI run exportar.json --in caja_altavoz_40x30.sc
$SCLI snapshot caja_altavoz_40x30.sc --out caja_iso.png --view iso --width 1200 --height 900
SOLIDCRAFT_CLI=$SCLI python3 verificar_caja.py
```

`verificar_caja.py` da **34/34 comprobaciones OK** (medido el 15-dic-2026):
caja y tapa cerradas; caja 66 × 56 × 46; tapa 66 × 56 × 3 apoyada en z=46;
volumen interior bruto 122,7 cm³; 4 pilotos de altavoz Ø2,1 × 8,5 en
(±16, ±10) entrando por el frontal; 4 pilotos de tapa Ø2,5 × 9 en
(±26,5, ±21,5) entrando por atrás; 4 agujeros Ø3,4 con avellanado de 90° Ø6,4;
paso de cable Ø4 en (0, 21); y los STL tumbados en su cara de impresión con
las medidas correctas. También prueba que cambiando `caja_x` y
`alt_agujero_x` el modelo se rehace y los taladros se mueven con los
parámetros.

## Referencias de la familia 4030 (no son de este ejemplar concreto)

- 52pi, *Speaker 4030-01* (WES-P4030-02, 40×28,3×11,7 mm), F0 450 ± 20 % Hz:
  <https://wiki.52pi.com/images/6/6c/Speaker4030-01_specifications.pdf>
- LCSC, *FUET FS4030NB0430-H13.0-R02*, 4 Ω, 3 W, 600 Hz–20 kHz, Fs 880 Hz,
  40×30×13 mm: <https://www.lcsc.com/product-detail/C41410558.html>
