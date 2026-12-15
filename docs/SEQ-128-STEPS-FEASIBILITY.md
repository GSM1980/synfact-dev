# 128 pasos y el doble de p-locks: viabilidad

Estudio, no implementación. Leído de las fuentes del repositorio y de la imagen
MAIN de la OS 1.42 (desensamblado estático, sin ejecutar nada en la unidad).
Lo que no está comprobado se dice en cada punto.

## Resumen

**Viable, con un riesgo alto en la UI, no en la CPU.** El secuenciador nativo
se puede llevar a 128 pasos sin tocar su formato: los pasos 65–128 de cada
patrón viven en un **patrón sombra** con el mismo formato nativo, y un puñado
de sitios del secuenciador (los mismos cinco que ya parchea Playhead, más el
avance) eligen el patrón real o el sombra según el paso. Los p-locks se doblan
solos con ese diseño (cada mitad tiene su propio bloque de 80 carriles), y
también se pueden doblar dentro de los pasos 1–64 con un bloque de
desbordamiento.

**MAIN no sube de forma medible.** El render de audio no cambia. En el
secuenciador se añaden unas decenas de instrucciones por pista y paso, solo
mientras alguna pista del patrón que suena pasa de 64 pasos (si no, los bytes
son los de stock, como en Playhead). Estimación: del orden de 10⁴
instrucciones por segundo a 120 BPM, menos de una centésima de punto del
medidor. Hay que confirmarlo en la unidad con System info.

**El trabajo y el riesgo están en la UI y en el guardado**: longitud > 64 en
el menú de escala, navegar 8 páginas, grabación en vivo, cambio de patrón,
condiciones de trig por vueltas, modo canción, copias de patrón, y un fichero
extra que Transfer no exporta.

## Lo que hay hoy (OS 1.42)

| hecho | dónde |
|---|---|
| 128 patrones vivos en `40a39b34 + k × 2138Ch` (136.076 B cada uno) | MACHINE-REFERENCE §9 |
| Por pista: bloque de 499h B (pasos, longitud en `+969`, byte en `+1112`) | `4008d18a`, `4008d198` |
| Matriz de locks viva en `patrón + 3BC5h`, 2447h B por pista: 64 pasos × 144 B (72 medias palabras, `FFFF` = sin lock) + 71 bytes de "parámetro con carril" | `lfo3-st/locks/pattern.c`, `tests/st_emulator.py` |
| La matriz viva es densa: no tiene límite de carriles. El límite está al **comprimir**: bloque de 80 carriles × 130 B (10.400 B), creación nativa limitada a 79 | `lfo3-st/locks/locks.c` |
| Patrón codificado: 5C00h B (23.552 B), en el contenedor del proyecto en `+200h + k × 5C00h`; el nativo usa menos de `31EFh`, LFO3 guarda sus carriles dispersos ahí | MACHINE-REFERENCE §9, `pattern.c` |
| Contador de paso por pista: **un byte** (`43bd83fc + t`); avance `+1`, comparar con la longitud, volver a 0 (`4008d16c..4008d198`) | desensamblado |
| La preparación del trig recibe el **puntero del patrón** y el paso; la recogida de locks es `base + paso × 144` (`4008b8a8`) | Playhead `seq-direction.s`, desensamblado |
| Sitios que consumen el paso: `4008cf00`, `4008cf14` (trig), `4008c204` (arranque a mitad), `4008d1b8` (copia para la UI y la grabación en vivo), `4008b746` (LEDs) | Playhead README |

Consecuencias directas:

- 128 cabe en el contador (byte), pero **la longitud nativa no debe pasar de
  64** en lo que se guarda: un proyecto abierto en una OS stock o sin el mod
  leería fuera de los arrays de 64 pasos.
- Como la preparación del trig y los locks se leen relativos a un puntero de
  patrón, un patrón sombra con el mismo formato sirve sin copiar el código
  nativo: basta con pasarle otro puntero y `paso − 64`.

## Diseño propuesto

### Secuenciador

1. Por patrón, un registro propio: longitud virtual por pista (1..128),
   longitud de patrón virtual y máscara de bucle de 8 páginas. La longitud
   nativa guardada queda en `min(L, 64)`.
2. Un contador virtual por pista (0..127) al lado del nativo. Sitio nuevo en
   el avance (`4008d178..4008d196`): para una pista con L > 64 la comparación
   usa la L virtual; el byte nativo puede llegar a 127 porque nadie lo usa sin
   pasar por los sitios de abajo.
3. Los cinco sitios de Playhead, ampliados: si el paso ≥ 64, el trig y los
   locks se leen del **patrón sombra** con `paso − 64`; la copia de la UI y
   los LEDs reciben el paso virtual. Playhead y este servicio se componen
   (primero la dirección, luego la mitad), así que conviene que sea **un
   servicio de pasos del core** del que Playhead pase a ser cliente
   (docs/CORE-CONTRIBUTING.md).
4. Los sitios solo están puestos mientras el patrón que suena o el siguiente
   tienen alguna pista > 64 o una máscara de bucle de páginas > 4. Con todo
   ≤ 64 el código es el de stock.
5. Bucle de páginas a 8: en el avance, al terminar una página se salta a la
   siguiente página marcada en la máscara de 8 bits. Para pistas ≤ 64 se deja
   el bucle nativo (falta localizar dónde guarda su máscara de 4 bits y cómo
   la aplica; no está en el avance desensamblado).

### Patrón sombra en RAM

Memoria MAIN libre según `high-ram.h` (estático, nunca llenada en la unidad):
`45dce400..46000000` (2,19 MiB) y `47420000..4784f2c0` (4,18 MiB).

| qué | tamaño | dónde |
|---|---|---|
| Sombra viva del patrón que suena y del siguiente (+1 de trabajo) | 3 × 136.076 B ≈ 400 KiB | ventana de 2,19 MiB |
| Mitad B codificada de los patrones que la usan | 23.552 B por patrón, 2,9 MiB los 128 | ventana de 4,18 MiB |
| Bloque de desbordamiento de locks (pasos 1–64, opcional) | 10.400 B por patrón, 1,3 MiB los 128 | misma ventana |

Los dos peores casos juntos (4,35 MB) caben justo en la ventana de 4,18 MiB
(4.387.520 B). Con asignación solo para los patrones que lo usan sobra mucho.
No se pueden tener los 128 patrones sombra vivos (17,4 MB): el siguiente se
**decodifica con el decodificador nativo** (`400a80c0`) al ponerlo en cola,
en la tarea de UI, como hace FUNC + NO.

### Edición (UI)

La UI nativa edita las páginas 1–4 del patrón vivo. Para editar 5–8 se
**intercambian** las dos mitades en memoria (pasos y filas de locks de cada
pista, pista a pista con interrupciones enmascaradas) y una bandera por
pista le dice al secuenciador qué buffer tiene qué mitad. Así toda la edición
nativa (trigs, locks, condiciones, copiar/pegar página, grabación por rejilla)
funciona sin tocarla. El intercambio cuesta unos 270 KB de copia, en la tarea
de UI, solo al pasar de la página 4 a la 5 o al revés.

Lo que obliga ese intercambio:

- **Los codificadores** (guardado, espejos, quick save, copia de patrón)
  deben escribir siempre la mitad A en el slot nativo y la B en el fichero,
  sea cual sea el buffer que la tenga. state-st ya engancha esos codecs para
  los carriles de LFO3/ARP (`lfo3_pattern_encode/compress/decode/copy`): es el
  sitio natural.
- **El bloque de pasos de 499h B no está mapeado**: se sabe dónde está la
  longitud, no dónde empiezan y acaban los arrays de pasos. Hay que leerlo del
  firmware antes de implementar (no se adivina).

### Interfaz propuesta

- **Longitud**: FUNC + PAGE (escala) acepta 65..128 en LENGTH, por pista y de
  patrón. Hay que interceptar el codificador de esa vista.
- **PAGE**: recorre 1..8 cuando la longitud lo permite.
- **LEDs de página (4)**: las páginas 5–8 usan los mismos cuatro LEDs (página
  − 4) y **el LED de la tecla PAGE (id 24) encendido** indica el banco 5–8;
  apagado, 1–4, como stock. Si la página que suena está en el otro banco, el
  LED de PAGE parpadea. Así no se pisa el parpadeo que ya usa el stock para la
  página que suena.
- **Manteniendo PAGE**, los trigs 1–8 muestran las 8 páginas en color
  (disponibles tenues, editada brillante, la que suena parpadeando, las del
  bucle en otro color), como en la Digitakt II. Pulsar un trig 1–8 salta a esa
  página.
- **Bucle de páginas**: la misma combinación que Elektron (PAGE + NO y luego
  TRIG), ampliada a TRIG 1–8.

### Doble de p-locks

- **Automático con 128 pasos**: la mitad B es un patrón nativo completo, con
  su propio bloque de 80 carriles. Un patrón de 128 pasos tiene 79 + 79
  carriles; un parámetro bloqueado en las dos mitades gasta uno en cada una.
- **También en 1–64** (opcional, más riesgo): subir el límite de creación de
  79 a 158 (hay que encontrar el sitio nativo que lo impone) y, al comprimir,
  mandar los carriles 81+ a un bloque de desbordamiento en el fichero extra;
  al decodificar se mezclan. Es el mismo esquema que state-st ya usa para sus
  carriles 58h..67h, así que debería ir en ese servicio.
- LFO3, ARP y POLY leen sus carriles dispersos por paso 0..63: el servicio
  debe registrar la matriz sombra (hoy hay 8 huecos `temporary`) para que
  funcionen en 65–128.

### Fichero extra por proyecto

El contenedor nativo (3E6604h B) está lleno de patrones y kits: no cabe una
segunda mitad. Propuesta:

- Un fichero por proyecto en **HZFS** (`hzfs.c`, ventanas de 512 KiB, ~1 GiB
  libre): cabecera, identificador del proyecto, y por patrón usado: mitad B
  codificada, bloque de desbordamiento, registro de longitudes y máscara, CRC.
  Peor caso 9 ventanas; lo normal, una.
- Enlace: un registro pequeño en el contenedor del proyecto (como el del pool
  de muestras) con un id aleatorio y el CRC del fichero. Al cargar, si falta o
  no cuadra, el proyecto abre con 64 pasos (degradación limpia, igual que en
  una OS stock).
- Escritura atómica como el resto de HZFS (escribir, releer, publicar el
  catálogo). Guardar como otro proyecto copia el fichero.
- **Sin guardar el proyecto**: el stock escribe espejos de cada patrón editado
  en el área temporal. Haría falta un fichero de trabajo en HZFS, escrito con
  retardo (p. ej. 2 s después de la última edición) para no gastar la eMMC.
- **Transfer no lo exporta**: una copia `.stprj` llevaría solo 1–64. La web
  tendría que ofrecer la copia del fichero extra.

## Coste en MAIN

| parte | cuándo | coste |
|---|---|---|
| Render de audio | siempre | ninguno, no se toca |
| Sitios del secuenciador | solo con alguna pista > 64 o bucle > 4 páginas | ~15–40 instrucciones por pista y paso, ~10 por tick en la copia de UI: ~10⁴ instr/s a 120 BPM, < 0,01 % |
| Lectura de pasos 65–128 | igual | misma cantidad de datos, otra dirección: sin cambio de caché medible |
| Intercambio de mitades | al pasar de página 4↔5 | ~270 KB de copia en la tarea de UI, pista a pista |
| Decodificar el siguiente patrón | al ponerlo en cola | una decodificación nativa (milisegundos) en la tarea de UI |
| Guardar/cargar proyecto | al guardar/cargar | codificar y escribir solo los patrones que usan 65–128 |

No hay trabajo periódico nuevo fuera del secuenciador. La afirmación de "no
sube MAIN" es una estimación por instrucciones; se confirma en la unidad con
System info (MAIN y pico) en un proyecto con 12 pistas a 128 pasos.

## Riesgos y huecos

1. **Grabación en vivo** escribe en el paso que suena (`4008da6e` lee
   `444e2370`): si suena la mitad que no está cargada en la UI, escribiría en la
   mitad equivocada. Hay que redirigirla o forzar que la vista siga a la mitad
   que suena mientras se graba.
2. **Cambio de patrón y longitud de patrón** (`+21374h`, contador maestro
   `43bd83c0`): el cambio al final del patrón debe esperar al final virtual.
   Sitio sin localizar.
3. **Condiciones por vuelta** (A:B, 1ST): si el contador de vueltas avanza en
   el envoltorio nativo, contaría dos vueltas por cada 128. El segundo
   contador del avance (`a5`, comparado con el byte `+1112`) puede ser este;
   sin confirmar.
4. **Modo canción** ("LOOPING ROW", "END: LOOP" en la imagen): las filas
   cuentan pasos de patrón.
5. **Bucle de páginas nativo**: no se ha encontrado dónde guarda su máscara.
6. **Mapa del bloque de pista de 499h B**: necesario para el intercambio.
7. **Límite de creación de carriles** (79): sitio sin localizar (solo para
   doblar locks en 1–64).
8. **Copias de patrón, borrar, recargar (FUNC + NO), deshacer, SysEx de
   patrón**: cada uno debe llevar o limpiar la mitad B. state-st ya ve copia,
   borrado y decodificación; el SysEx no la llevará.
9. **Memoria alta**: las ventanas libres nunca se han llenado en la unidad.
10. **Compatibilidad**: sin el mod o en una OS stock el proyecto abre con
    1–64; las pistas > 64 se ven con 64.

## Orden de trabajo sugerido

1. Investigación en firmware (sin código): mapa del bloque de pista, bucle de
   páginas nativo, cambio de patrón, contador de vueltas, límite de carriles,
   LEDs de página (ids 40..44 sin nombre en la tabla de LEDs).
2. Prototipo de reproducción: longitud virtual fija a 128 en una pista, mitad
   B rellena con un patrón de prueba, sin edición ni guardado. Medir MAIN.
3. Intercambio de mitades y navegación por 8 páginas, LEDs y PAGE mantenido.
4. Fichero HZFS, registro en el proyecto, fichero de trabajo.
5. Bucle de 8 páginas, condiciones, cambio de patrón, canción, grabación en
   vivo.
6. Doble de carriles en 1–64 (opcional).

Cada paso con su prueba en Unicorn contra el código stock, como Playhead
(`tests/test_st_playhead_emu.py`).
