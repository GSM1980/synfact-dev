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
extra que Elektron Transfer no exporta (la web de Synfact sí, paso 6).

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
| La preparación del trig (`4008b8fa`, `4008bcec`) lee todo a partir del puntero de patrón que recibe, también la cabecera (`+21374h`, `+21379h`): un patrón sombra con la forma completa de un patrón vale | código, `4008b8fa..4008b95c` |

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
pista) y una tabla por pista y mitad le dice al secuenciador qué imagen
tiene qué mitad. Así toda la edición nativa (trigs, locks, condiciones,
copiar/pegar página, grabación por rejilla) funciona sin tocarla. El
intercambio cuesta unos 30 KB de copia por pista (10,3 KB por mitad, tres
copias), en la tarea de UI, solo al pasar de la página 4 a la 5 o al revés.

El intercambio no enmascara interrupciones: pasa por una tercera imagen T.
La mitad a se copia a T y el secuenciador se manda allí; el patrón vivo
recibe la mitad b y el secuenciador se manda a él; la sombra recibe la mitad
a y el secuenciador vuelve a ella. Cada cambio de destino es una sola
escritura de 32 bits, así que el secuenciador encuentra siempre una mitad
entera (lo hace así el prototipo del paso 3).

Lo que obliga ese intercambio:

- **Los codificadores** (guardado, espejos, quick save, copia de patrón)
  deben escribir siempre la mitad A en el slot nativo y la B en el fichero,
  sea cual sea el buffer que la tenga. state-st engancha esas entradas para
  los carriles de LFO3/ARP, pero su `pattern.c` sale de un generador
  (`gen_locks.py`, con procedencia por hash) y no se edita a mano. El
  prototipo del paso 3 pone sus guardas en los **puntos de llamada** (el
  espejo de pista, la actualización de un carril, `compress`, los cinco
  `encode` y los dos `decode`), que nadie más engancha; state-st no cambia.
- **Lo que se intercambia** (mapa abajo): por pista, los arrays por paso del
  bloque de pista (1 KiB) y las 64 filas de locks (9.216 B). Los ajustes de
  pista y la cabecera del patrón no se mueven.

**Mapa del bloque de pista (499h B, OS 1.42).** Leído de los accesores de
`40027000..40029300`, que recortan el paso a 0..63 y suman la base que da el
vtable `+28h` del modelo de pista:

| bytes | qué |
|---|---|
| `000..07F` | banderas del paso, u16 × 64 (bit 0 trig; `0x800`, `0x80` y otros, `400272c4`) |
| `080..3BF` | 14 arrays de un byte × 64 (`+080`, `+0C0`, … `+380`; `+200` acotado a 0..99) |
| `3C0..3D7` | ajustes de pista (`+3C2` banderas, `+3C9` longitud, `+3CB`, `+3CC`) |
| `3D8..417` | un array más de un byte × 64 (`40029192`) |
| `418..457` | ajustes de pista |
| `458..498` | **Page Loop** (medido): `+458` número de pasos del bucle (0 = sin bucle), `+459..+498` el orden de los pasos, un byte por paso (hasta 64) |

Por paso son 16 bytes: `[000,3C0)` y `[3D8,418)`. Qué es cada array (nota,
velocidad, longitud, microtiming, condición…) no hace falta para el
intercambio; sí para mostrar o editar pasos desde un módulo.

**Ganchos que ya existen.** state-st (fuentes en `mods/lfo3-st/locks/`) ya
engancha casi todo lo que la mitad B tiene que seguir: decodificar, comprimir,
codificar y actualizar el patrón (`400a80c0`, `400a8192`, `400a8264`,
`400a82f4`), borrarlo (`400b37b4`), copiar patrón (`4001e2a8`), copiar y pegar
página (`4002a816`, `4002bb26`), copiar, pegar y borrar pista (`4002a966`,
`4002bfb6`, `4002c1aa`), el getter/setter de locks (`4001722a`,
`40017602`) y los recuentos de locks por pista y por paso (`400171a0`,
`400170ee`); son las entradas de la tabla de sitios de `mods/lfo3-st/main.c`.
El trabajo es añadir la mitad B a esos mismos puntos, no buscar puntos
nuevos.

### Interfaz propuesta

- **Longitud**: FUNC + PAGE (escala) acepta 65..128 en LENGTH, por pista y de
  patrón. Hay que interceptar el codificador de esa vista.
- **PAGE**: recorre 1..8 cuando la longitud lo permite.
- **LEDs de página (4)**: las páginas 5–8 usan los mismos cuatro LEDs (página
  − 4) y **el LED de la tecla PAGE (id 24) encendido** indica el banco 5–8;
  apagado, 1–4, como stock. Si la página que suena está en el otro banco, el
  LED de PAGE parpadea. Así no se pisa el parpadeo que ya usa el stock para la
  página que suena.

  **Medido (2026-12-16, sonda, medida 2):** los LEDs de página son los ids
  **41–44**. Los pone un único bucle en cada refresco de la vista
  (`40036f92..40036fd4`, cuatro vueltas, `moveq #4` en `40036fd0`): el id sale
  de una tabla (`40008366(página)` lee `405d45e8`), y la llamada pasa por
  `4000828a(gestor, led, encendido, paleta)`, que convierte encendido en modo
  2 (sí) o 1 (no) y salta al setter `40008220`. Paleta 39 (`27h`) para las
  páginas que existen; una página usa la 38 (`26h`), más intensa, cuando
  `400c2120` lo permite y el valor de `4001ff74` módulo 4 es 0 o 1. En la
  unidad: los cuatro encendidos, y con REC uno sube de intensidad. El bucle
  los vuelve a escribir en cada refresco, por eso la prueba de LED de la
  sonda no los cambia; no hace falta, porque el gancho cambia el índice de
  página del bucle, no los ids. La tecla PAGE (id 24) solo
  la toca el bucle genérico que apaga los LEDs que nadie ha reclamado
  (`40008302`, ids 1..44): está libre. Para 8 páginas, el gancho va en ese
  bucle: con la vista en 5–8 se pasa página − 4 y el número de páginas
  menos 4, y se reclama el id 24.
- **Manteniendo PAGE**, los trigs 1–8 muestran las 8 páginas en color
  (disponibles tenues, editada brillante, la que suena parpadeando, las del
  bucle en otro color). La OS 1.30 ya añadió "mantener PAGE + TRIG" para
  elegir la página en GRID RECORDING (notas de la 1.30, Elektronauts): se
  amplía esa vista de 4 a 8 trigs en vez de inventar otra.
- **Bucle de páginas**: el Page Loop nativo (también de la OS 1.30), ampliado
  a TRIG 1–8.

**Page Loop nativo: localizado (medida 1 en la unidad, 2026-12-16).** No es
una máscara de páginas, sino una **tabla de pasos por pista**, al final del
bloque de pista:

- `+458h`: cuántos pasos tiene el bucle; 0 = sin bucle.
- `+459h..+498h`: el orden en que suenan, un byte por paso (hasta 64).

Con el bucle en las páginas 1 y 2, las 13 pistas del patrón pasaron de
`00 00 00 00 …` a `20 00 01 02 …` (32 pasos: 0, 1, 2 … 31); nada más del
patrón cambió. El código ya lo usa así: el avance (`4008d16c..`) vuelve a 0
con `+458h` si no es 0, y la preparación del trig (`4008b954`,
`4008bdbc`) toma el paso real como `tabla[contador % +458h]`. Por eso
"reload" borra la selección: vive en el patrón.

En la UI cambió además un byte por pista en `444db73b + 50h × t` (bit 7 → bit
6): estado de la vista, no hace falta.

**Para 8 páginas** la tabla nativa no basta: 64 entradas de un byte, pasos
0..63. El servicio de pasos lleva su propia tabla de hasta 128 entradas por
pista (en el patrón sombra y en el fichero del proyecto) para las pistas de
más de 64 pasos, y deja la nativa para las demás. Con la OS stock, un bucle
que use las páginas 5–8 se pierde y el patrón suena en 1–64.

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

### Fichero extra por proyecto: el hueco bajo de la eMMC

El contenedor nativo (3E6604h B) está lleno de patrones y kits: no cabe una
segunda mitad. Va en el **hueco bajo de la +Drive**, no en la zona de
muestras (HZFS, desde `30000000`).

**El hueco.** `02400000..0f400000` (208 MiB), entre los 64 slots de muestra
y la imagen de estado "MRAM" de `0f400000`. `/mods` ocupa
`02400000..03400200` (dos slots de 8 MiB y su metadato). Queda
**`03400200..0f400000`: 201.326.080 B (192 MiB menos un sector, ~201 MB)**.

| bytes | dueño |
|---|---|
| `00400000..02400000` | 64 slots de muestra stock |
| `02400000..03400200` | `/mods` (slots A/B, preferencias, metadato) |
| **`03400200..0f400000`** | **libre: aquí** |
| `0f400000`, `0f800000` | imagen de estado A y B del stock |
| `0fc00000..30000000` | proyecto temporal y 128 proyectos de 4 MiB |
| `30000000..` | HZFS (muestras largas) |

Por qué está libre en la OS 1.42 (estático): el estudio de la 1.41
(`emmc-storage-1-41.md`, archivado) no encontró ningún acceso al hueco. En la
1.42 las primitivas de bloque se movieron (lectura `4010f612`, escritura
`4010f7f8`, borrado `4010f52a`), pero tienen el mismo número de llamadas que
en la 1.41 (7, 4 y 3) y las constantes del mapa aparecen las mismas veces
(`0fc00000`, `00380000`, `0007a000`, `0017ffff`…). "Format +Drive" tampoco
lo borra. No se ha leído la eMMC del aparato.

**Cuidado con datos viejos.** Los firmwares experimentales de octubre
("estudio") escribían ahí slots extendidos `/samples/65..448` y un fichero de
máquinas en `0e400000`. La unidad puede tener restos. El formato no puede
exigir que la zona esté en blanco (como hace HZFS): necesita una
inicialización explícita, la primera vez, con confirmación en pantalla o
desde la web, y nunca tocar nada sin su cabecera y CRC. El borrado de
fábrica (core 2.10) debe incluirla como una parte más.

**Medido en la unidad (2026-12-16, medida 5, solo lectura):** los 192 MiB
del hueco están en blanco salvo **una ventana de 512 KiB en `0e400000`**,
que empieza por `SAMP` (cabecera de sample): un resto de los firmwares de
estudio de octubre, como se esperaba. Nada del stock ni del core actual
escribe en el hueco.

**Ubicación:** la zona de trabajo (anillo de ~10 MiB) va al principio del
hueco; los ficheros de proyecto, detrás. Los restos se tratan como
espacio sin formato: la inicialización escribe la cabecera del almacén y
todo lo que no tenga cabecera y CRC válidos se ignora y se puede
sobrescribir.

**Cuánto ocupa** (por patrón que use más de 64 pasos):

| parte | máximo |
|---|---|
| mitad B codificada con el códec nativo (lo usado, hasta `31EFh`) | 12.783 B |
| carriles dispersos de LFO3/ARP de la mitad B | lo que usen, hasta 10.769 B |
| desbordamiento de carriles de 1–64 (opcional, 79 × 130 B) | 10.270 B |
| cabecera: longitudes, máscara de 8 páginas, CRC | 64 B |

Un patrón normal de 128 pasos: ~13 KB. El peor caso real (todos los
carriles en las dos mitades): ~23 KB. El peor caso teórico: ~34 KB. Un
proyecto con los 128 patrones a 128 pasos: ~1,6 MB normal, ~3 MB con todos
los carriles, 4,3 MB el máximo teórico.

**¿Cabe?** Sí, de sobra para el uso real, y hay dos maneras de repartirlo:

1. **Slot fijo por proyecto**: 192 MiB / 128 = 1,5 MiB por proyecto. Caben
   los 128 patrones a 128 pasos con la mitad B guardada compacta (solo los
   carriles usados, 130 B cada uno): ~75 carriles por patrón de media. Sin
   asignador. Pero guardar de forma atómica (que un corte no deje el proyecto
   a medias) obliga a dos copias por proyecto, y entonces son 0,75 MiB.
2. **Espacio compartido** con un catálogo A/B y extensiones (el diseño de
   HZFS, con bloques de 64 KiB en lugar de 512 KiB): cada proyecto ocupa lo
   que usa. 192 MiB dan para ~60 proyectos en el peor caso real, y para todos
   con un uso normal. Guardado atómico gratis: se escribe lo nuevo, se
   relee y se publica el catálogo; lo viejo sigue válido hasta entonces.

**Recomendación: la 2**, reutilizando el código de `hzfs.c` con otra base y
otro tamaño de bloque (en el core, para que sirva a cualquier otro módulo
que quiera guardar datos por proyecto). Si un guardado no cabe, el aviso es
el de un patrón: "sin espacio", y el proyecto nativo se guarda igual.

**Enlace con el proyecto**: un registro pequeño en el contenedor (como el
del pool de muestras, en el primer sector) con un id aleatorio y el CRC del
fichero. Al cargar, si falta o no cuadra, el proyecto abre con 64 pasos, como
en una OS stock. "Guardar como" copia el fichero con un id nuevo.

**Transfer**: con el core 2.18 y la web de Synfact, el `.stprj` lleva también
el fichero extra (paso 6). Elektron Transfer lleva solo 1–64.

### Copia de trabajo: opción C, con el espejo nativo (decidido)

**Cómo lo hace el stock (OS 1.42, estático).** Cada objeto guardable es un
`ValueWithMirror`: el valor vivo y una copia codificada, el espejo. El de
patrón es `Pattern::updateMirror` (`400166ea`, entrada del vtable en
`401c483c`). Cuando el patrón cambia, encola un trabajo con nombre
(`400bdc48`) que lo codifica con el códec nativo (formato
`patternStorage_v11`, el `11` que comprueba el decodificador) en su hueco de
la **imagen de estado en RAM**: `40653404`, 3E6714h B, un contenedor de
proyecto con su cabecera `COKI`, justo antes de los patrones vivos
(`40a39b34`). Los p-locks tienen su propio espejo
(`patternParamLocksStorage_v0`).

**Medido en la unidad (2026-12-16, medida 3).** Al editar, `Pattern::updateMirror`
no se llama ni una vez. Lo que se encola es un trabajo por pista,
`Track::updateMirror` (nombre en `4024d68a`, lo encola `4002a7f4`), cuyo
cuerpo (`40027052`) llama a `400a7e1a(destino, pista viva, 0, máscara de
pasos)`: copia **solo los pasos marcados** de la pista viva al registro
espejo de esa pista (los catorce arrays por paso, reordenados, y los ajustes
`+3C0..+3D7`). Cifras:

| edición, ~5 s | trabajos `Track::updateMirror` | intervalo mínimo |
|---|---|---|
| mantener un trig y girar un mando (p-lock) | 5 | 13.872 ticks (0,12 ms) |
| girar un mando sin trig (sonido) | 0 | — |
| poner y quitar trigs | 80 | 13.480 ticks (0,11 ms) |

Es decir: un trabajo (o dos seguidos) por edición de trig; el valor de un
p-lock no pasa por aquí (lo lleva el bloque de locks, que state-st ya
engancha en `400a82f4`), y el sonido va al espejo del kit. Un ritmo de
pocas decenas por segundo como mucho, en ráfagas.

**Consecuencia para el diseño.** Mientras las páginas 5–8 están cargadas en
el patrón vivo, este trabajo copiaría la mitad B al espejo stock como si
fueran los pasos 1–64. Hay que engancharlo: con la pista intercambiada,
`400a7e1a` escribe en el registro espejo de la mitad B (nuestro), y eso
mismo marca el patrón como sucio para la copia de trabajo. Con la vista en
1–4 no se cambia nada.

**Medida 3b (sonda 0.3):** poniendo y quitando trigs en dos pistas, 80
copias (`TRKMIR`, intervalo mínimo 4.072 ticks, 34 µs) y 82 trabajos (80
`Track::updateMirror` desde `4002a7fa`, 2 de otro sitio, `40022524`). Cada
copia lleva **origen = la pista viva** (`40a39fcd` = patrón 0 + 499h, la
pista 2) y **destino = la imagen de estado en RAM** (`40653aef`, +6EBh
dentro de `40653404`). Es decir, el espejo de una pista no es una
codificación aparte: son sus bytes, reordenados, escritos directamente en
la imagen que el manejador de apagado vuelca a la eMMC.

Por tanto el gancho es simple: si la pista tiene la mitad B cargada, el
destino pasa a ser la misma posición en nuestra imagen B en RAM alta
(`destino − 40653404 + base B`), y el patrón se marca como sucio. La imagen
stock conserva los pasos 1–64 (que en ese momento están guardados en
nuestra copia A), y no hace falta reescribirlos.

Esa imagen no va a la eMMC en cada edición:

- al arrancar, `400bd74e` (llamada desde `4008271e`, tras iniciar la eMMC)
  la lee y la reescribe en la copia A (`0f400000`) y la verifica con la B
  (`400bd608`);
- **al apagar la escribe entera.** El mismo arranque registra dos
  manejadores de interrupción (`400bd86e`/`400bd87e`, vía `40002022` y
  `40002016`, en `405d3770` y `405d376c`); los vectores `40001d5e` y
  `40001d34` limpian su bandera (bits 30 y 29 de `fc050014`) y los llaman.
  El de `400bcf7a` es el guardado al apagar: si la imagen está lista
  (`43be3154`, que pone `400bd8a0`) y el índice de copia (`402cbc3c`) es 0 o
  1, escribe los 3E6714h B de `40653404` en trozos de 32 KiB
  (`400bce58`: copia a un búfer de rebote sin caché, `4d82f080`, y CMD25 con
  eSDHC y DMA directos, sin las primitivas) en la copia elegida
  (`401c149c[índice]`: A en `0f400000`, B en `0f800000`). Después lee los
  primeros 32 KiB de la otra copia (`402cbc40`), pone a cero su primer byte y
  los reescribe: así la otra queda inválida y gana la recién escrita.
  Luego para la tarjeta, espera y, si la alimentación no ha vuelto
  (`4000202e`), se queda en un bucle hasta que se apaga.
- Son unos **4 MiB en cada apagado**. Cuánto más da tiempo a escribir
  detrás no se puede saber sin la unidad: lo mide la sonda (abajo).

Prueba en la unidad: Playhead (build 9 y 10) necesitó volver a codificar el
espejo del kit para que un modo sobreviviera a un apagado sin guardar, y con
eso bastó.

**Diseño.**

1. **Disparador**: la copia de espejo por pista (`400a7e1a`, cuerpo de
   `Track::updateMirror`) y la actualización del bloque de locks
   (`400a82f4`, ya de state-st). Con la pista en la mitad B, la copia va a
   nuestro registro espejo de B en RAM alta, y el patrón queda marcado como
   sucio. Coste: el mismo trabajo que el stock, otra dirección; solo en
   patrones con más de 64 pasos, en la tarea de UI.
2. **Volcado a la eMMC**: dos niveles.
   - **C-a** (desagüe, solo si lo sucio pasa de 1 MiB): desde la tarea de UI, escribir el registro del patrón
     sucio en la zona de trabajo del hueco, como mucho una vez por patrón
     cada pocos segundos (se agrupan las ráfagas: girar un mando sobre un
     lock produce muchos trabajos de espejo). No depende del apagado. Un
     corte justo después de editar pierde esos segundos, cosa que al stock no
     le pasa.
   - **C-b** (principal, medido abajo): añadir los patrones sucios al
     guardado del apagado, detrás del stock, hasta 1 MiB. Iguala al stock.
     Si algo se corta, el CRC descarta el registro a medias.
3. **Zona de trabajo**: un anillo de registros en el hueco (~10 MiB), cada
   uno con el patrón, el id del proyecto de trabajo, un número de secuencia y
   un CRC. Gana el último válido de cada patrón. El anillo reparte el
   desgaste y hace atómica cada escritura. Al ritmo de C-a son como mucho
   unos 10 KB/s mientras se edita sin parar.
4. **Arranque**: fichero del proyecto y, encima, los registros de trabajo con
   el id de ese proyecto. **Guardar el proyecto**: los registros pasan al
   fichero y el anillo empieza una generación nueva. **Recargar** (FUNC + NO,
   recargar proyecto): se vuelve a leer del fichero y se descartan los
   registros.

Para C-b ya se sabe el disparador, qué escribe el stock y dónde iría lo
nuestro: un gancho en `400bd3fa`, cuando el stock ya ha escrito su imagen y
ha invalidado la otra copia, que escribe los registros sucios con el mismo
`400bce58`. Si el corte llega a mitad, el stock ya está completo y nuestro
registro cortado lo descarta su CRC.

**Margen medido (2026-12-16, medida 6, tres apagados):** los tres llegaron
a los **128 trozos (4 MiB) completos**, el tope de la prueba, en 71,1–71,2
millones de ticks del primero al último: **~0,59 s, unos 7 MB/s**, siempre
después de que el stock termine. El margen real es mayor; 4 MiB es lo que
se probó.

**Decisión: C-b es el volcado principal.** En el apagado se escriben los
registros de los patrones sucios detrás del stock. Un patrón de 128 pasos
ocupa ~13 KB (peor caso ~34 KB): los 128 patrones de un proyecto con todo
editado caben en 1,7–4,3 MiB, pero lo normal son unos pocos (decenas de
KB, milisegundos). Para no depender nunca del extremo del margen, el
apagado escribe **como mucho 1 MiB** (un cuarto de lo medido, ~0,15 s);
C-a queda solo como desagüe: si lo sucio pasa de 1 MiB, la tarea de UI
vuelca los registros más viejos a la zona de trabajo hasta bajar del tope.
En el uso normal C-a no escribe nada, y la copia de trabajo se comporta como
la del stock: un apagado sin guardar no pierde lo editado en 5–8.

Al implementar: el manejador del apagado solo escribe si el stock tiene su
estado marcado como cambiado (`43be3154`, lo pone `400bd8a0`). Una edición
en la mitad B también pasa por `Track::updateMirror`, pero el código debe
llamar al mismo marcador cuando un patrón B quede sucio, para que el
manejador entre y llegue al gancho aunque la imagen stock no cambie.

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

### Prototipo de reproducción (seq128-proto-st)

`tools/probes/seq128-proto-st` (README allí) hace sonar 128 pasos en las
pistas de 64 pasos que se elijan (una o las doce) del patrón que suena, en
modo de escala por pista con longitud maestra INF o múltiplo de 128. La
mitad B es una copia del patrón entero en `ST_HIGH_RAM_SEQ128` (`45dd0000`,
nueva ventana en `syntakt/high-ram.h`): `COPY` (los pasos 1–64 con sus
locks) o `EMPTY` (sin trigs).

Seis sitios, solo sobre bytes stock y con el código de alrededor comprobado
por CRC: las dos comparaciones del avance (`4008d178`, la longitud pasa a
128 para las pistas elegidas, así que el contador A:B avanza una vez cada
128 pasos sin más cambios), las dos preparaciones de trig (`4008cf78`,
`4008cf8c`: paso − 64 y el puntero del patrón sombra), el trig a mitad de
patrón (`4008c27c`), la copia de la UI (`4008d230`) y el paso que muestran
los LEDs (`4008b7be`), estas dos con paso − 64 para que nada lea o escriba
fuera de los arrays de 64. Los cinco últimos son los de Playhead: no se
pueden usar a la vez (cada uno se niega si el otro está puesto).

La prueba en Unicorn sobre la MAIN stock comprueba que lo no elegido da lo
mismo que el stock en cada sitio, la mitad B, las negativas y el apagado.

**Medido en la unidad (2026-12-16):** `TRACKS 1` con `EMPTY` suena 64
pasos y 64 de silencio; `STEP` llega a 128 y vuelve a 1; `B STEPS` cuenta
solo en la segunda mitad (el stock prepara todos los pasos, con trig o
sin él). Con `COPY` suena igual en las dos mitades. **MAIN no cambia de
forma visible** en System info. Los LEDs de página siguen como en stock
(páginas 1–4 también mientras suena la mitad B): lo resuelve el paso 3.

### Prototipo de edición (paso 3, seq128-proto-st 0.6)

El mismo módulo pasa a editar. Con `128` en ON (patrón en escala por pista,
maestra INF o múltiplo de 128; desde la 0.7 no hay ajuste, ver el paso 4a):

- **Longitud:** en el menú de escala la longitud de la pista activa sigue
  por encima de 64, hasta 128 (con FUNC, de 16 en 16 como el stock); PAGE
  en el menú va de 16 en 16 hasta 128 y vuelve a 16, y LENGTH muestra
  `n/128` (desde la 0.20 con la fuente intermedia de 5 × 9 del firmware;
  en la 0.4 todo en pequeña, porque entero no cabe en la grande, centrada
  en x 18). El stock recibe 64; la longitud real vive en el módulo. 64 o menos
  la devuelve a pista stock. (0.4, tras probar la 0.3 en la unidad: con
  tres cifras la letra grande se salía por la izquierda.)
- **Páginas:** PAGE recorre las páginas que tiene la pista activa (hasta
  8); PAGE + TRIG 1–8 salta a una. PAGE + TRIG 9–12 sigue siendo el Page
  Loop stock de las páginas 1–4 (paso 5).
- **LEDs:** los de página muestran la página dentro del grupo de cuatro.
  Reproduciendo sin REC siguen la página que suena, sea de la mitad que
  sea (cursor blanco en los trigs), y el LED de la tecla PAGE (id 24) se
  enciende en blanco (paleta 20) mientras suenan los pasos 65–128. En
  grabación por rejilla (REC) el LED de PAGE está encendido en rojo
  (paleta 38) en 5–8 y parpadea cuando suena la otra mitad, y el cursor
  solo se ve en la mitad que ves. El modo REC se lee en las banderas
  `+353`/`+360` del objeto en `vista+120` que consulta `400c2f02` (se
  toma al pulsar PAGE o al pintar la vista; antes, del byte `443dabfc`,
  la última lectura que guarda `400c2f12`). El bucle `40036f92` corre al
  reproducir con y sin REC; el de `4003f324`, solo en la vista de
  rejilla. Historia en la unidad: la 0.4 ocultaba el cursor también sin
  REC; la 0.5 lo arregló pero enganchó `4003f264`, que no es el bucle sin
  REC (allí `d3` es el paso, no la pista), y en REC el bucle `40036f92`
  dejó de seguir a la vista; la 0.6 vuelve al comportamiento de la 0.4
  en REC.
- **Imagen stock a salvo:** el espejo de una pista intercambiada recibe la
  mitad A de la sombra; la actualización de un carril de una pista
  intercambiada no se hace (sus locks quedan en RAM); `compress` y
  `encode` (guardar) corren con todo devuelto a la mitad A y luego se
  vuelve a intercambiar; `decode` (recargar) devuelve primero la mitad B a
  la sombra.

24 sitios, todos sobre bytes stock y con el código de alrededor comprobado
por CRC. Ningún otro mod usa los nuevos.

**Sin guardar:** la mitad B se pierde al apagar `128` o la unidad (paso 4).
Tampoco cubre: locks propios de LFO3/ARP en 5–8 (comparten los pasos de
1–4), grabación en vivo, copiar/borrar el patrón entero, el límite de 79
carriles (cuenta la mitad que ves) ni el número de LEDs de página en 5–8
(siempre cuatro).

La prueba en Unicorn sobre la MAIN stock pasa: lo que no pasa de 64 da lo
mismo que el stock en cada sitio, la longitud, el avance y los trigs de cada
mitad, PAGE y PAGE+TRIG por sus sitios, los intercambios (exactos en los dos
sentidos), los dos bucles de LEDs, las guardas de la imagen stock y el
apagado al salir del patrón. No probado aún en la unidad: los accesores de
la UI (vista, pista, página, patrón editado) y el LED de PAGE son los del
firmware, pero en la prueba los contesta Python.

### Automático y mitades B por patrón (paso 4a, seq128-proto-st 0.7)

Decidido el 2026-12-16: **sin ajuste**. Sin el módulo, 64 pasos; con el
módulo en el banco, sigue en 64 pero el menú de escala deja pasar de 64.

- **Sitios:** los de la UI y las guardas de la imagen stock entran en el
  primer tick de la UI (solo sobre bytes stock, todos o ninguno) y se
  quedan. Los seis del secuenciador (los mismos que usa Playhead) entran
  solo mientras el patrón que suena tiene alguna pista de más de 64, y
  salen cuando no tiene ninguna. Si Playhead los tiene (una pista fuera de
  FORWARD), la longitud se queda en 64.
- **Cuándo deja pasar de 64:** patrón en escala por pista con la maestra en
  INF o múltiplo de 128. En modo patrón (una longitud para todo el patrón)
  se quedaba en 64; desde la 0.18 pasa también (ver 7e). Si el patrón sale de
  esas condiciones, las pistas tocan 64 y vuelven a su longitud cuando
  vuelven a cumplirse (la longitud pedida se guarda aparte).
- **Mitades B por patrón:** una tabla (en el sitio de la tercera sombra,
  detrás de T) da a cada uno de los 128 patrones la longitud pedida por
  pista y el slot de su mitad B: 425 slots de 2848h B en una ventana nueva
  de RAM alta, `ST_HIGH_RAM_SEQ128_SLOTS` (`47420000`, detrás de Perf FX:
  unos 35 patrones con todas las pistas a 128). La sombra S es del patrón
  que suena: al cambiar de patrón vuelve a sus slots y entran los del
  nuevo; un contador de más de 64 sigue desde el mismo paso de la primera
  mitad. La tabla se borra al arrancar.
- **Primera vez:** la mitad B de una pista empieza como copia de 1–64, con
  sus locks (lo que la unidad ya probó como `FILL COPY`). Bajar a 64 o
  menos no la borra: al volver a pasar de 64 está como estaba.

Sigue sin guardarse en la eMMC: se pierde al apagar. El resto del paso 4 se
parte en dos entregas, cada una con su prueba en la unidad:

- **4b, copia de trabajo:** al apagar, detrás del stock, se escriben la
  tabla y los slots de los patrones cambiados (C-b, tope 1 MiB) en la zona
  de trabajo del hueco; al arrancar se leen. Iguala al stock: un apagado
  sin guardar no pierde 5–8.
- **4c, fichero de proyecto:** guardar y cargar el proyecto con su fichero
  en el hueco, el registro de enlace en el contenedor y recargar.

### Playhead y la copia de trabajo (0.8 y 0.9)

**0.8, servicio de pasos (probado en la unidad 2026-12-16).** Los cinco
puntos donde el secuenciador usa el paso de una pista pasan a un servicio
interno del banco, `seqstep-st` (`mods/seqstep-st`), del que Playhead 1.4.0
y el prototipo son clientes: longitud (hasta 128), orden de Playhead sobre
toda la longitud, y la mitad. El avance (`4008d178`) sigue siendo del
prototipo. Decisión: se queda como servicio interno hasta que los 128 pasos
sean un mod; entonces se valora llevarlo al core.

**0.9, copia de trabajo (4b, sin probar en la unidad).** Zona en el hueco
desde `03500000`: dos registros de tabla y dos copias de cada uno de los 425
slots, todos de 32 KiB (lo que escribe `400bce58`), hasta `04fa0000`
(27 MiB). Al apagar, gancho en `400bd3fa`: los slots cuyo CRC difiere de su
copia van a la otra copia (31 como mucho, 1 MiB con la tabla), y después la
tabla al registro que no tiene la última. Al arrancar, la tabla válida más
nueva y los slots con su CRC. No se escribe nada en la zona hasta que tiene
una tabla nuestra o una pasada de lectura la ha encontrado en blanco. No
hacen falta marcas de sucio: el CRC decide, y el stock entra en el gancho
en cada apagado (`43be3154` se pone una vez, en el arranque). C-a (desagüe
en marcha) no se ha hecho: lo que pase del tope se escribe en el apagado
siguiente. Sin fichero de proyecto (4c), la copia es de la unidad, no del
proyecto.

**0.10, fichero de proyecto (4c, sin probar en la unidad).** El core 2.17
(API 28) avisa a los mods después de guardar el proyecto en una ranura (40,
`{ranura, resultado}`) y después de cargarlo (41, `{ranura, 1}`); "proyecto
nuevo" sigue siendo el 27. Cada una de las 128 ranuras tiene dos copias de
640 KiB desde `05000000` (hasta `0f000000`): cabecera al final de la
escritura, la tabla, un CRC de los pasos 1–64 codificados de cada patrón y
las pistas empaquetadas (PackBits; una pista normal ocupa 1–3 KB). Al
cargar, un patrón cuyos pasos 1–64 no son los que se guardaron (ranura
guardada sin el mod, borrada o pegada encima) abre con 64 pasos. Una copia
solo se escribe si tiene nuestra cabecera o está en blanco; la ranura 119
coincide con el resto de octubre en `0e400000` y no se escribe hasta
borrarlo. Copiar y pegar proyectos en el gestor no lleva el fichero.

**0.11, sin topes por debajo del stock (sin probar en la unidad).** La 0.10
limitaba a 425 pistas en RAM y 640 KiB por proyecto; el stock deja que las
1.536 pistas de un proyecto (128 patrones × 12) tengan 128 pasos, y eso es
lo que respeta ahora:

- **RAM:** un registro de 8400h B por patrón, los 128 (4,1 MiB en
  `ST_HIGH_RAM_SEQ128_SLOTS`): las longitudes, qué pistas tienen pasos
  65–128 y, por cada una, sus bytes de bloque, sus 71 marcas de carril y
  solo las columnas de locks que tienen algún lock (64 pasos × 2 B). Es
  exacto (una columna sin locks se lee FFFFh) y caben las 13 pistas (la de
  FX también) con 158 carriles. Registros de 8800h: los 124 primeros en
  `ST_HIGH_RAM_SEQ128_SLOTS`, los 4 últimos en la zona de búferes del
  almacén (`ST_HIGH_RAM_SEQ128_FILE` + 40000h).
- **eMMC:** un almacén compartido con catálogo A/B. `03500000` tabla de
  trabajo (A/B), `03510000` copia de trabajo (dos copias de 64 KiB por
  patrón, 16 MiB), `04510000` catálogo (A/B), `04520000..0f000000` ficheros
  de proyecto en bloques de 32 KiB (171 MiB). Cada proyecto ocupa lo que
  usa. Los bloques de un fichero van encadenados en el catálogo (para cada
  bloque, el siguiente de su fichero, como FAT): un fichero usa cualquier
  bloque libre, así que el espacio libre no se trocea y no hace falta
  desfragmentar (en la eMMC leer bloques dispersos cuesta lo mismo). Un
  guardado escribe en bloques libres y el fichero anterior sigue hasta que
  el catálogo nombra el nuevo. La primera vez se lee todo el
  almacén (un minuto); un bloque que no esté en blanco (el resto de octubre
  en `0e400000`) no se usa nunca.
- **Copia de trabajo:** la tabla nombra el fichero cargado o guardado y,
  por patrón, dónde está su registro (fichero o copia A/B) con su CRC. Al
  apagar se escriben los registros cambiados (1 MiB como mucho); con más
  de 12 pendientes, se van escribiendo mientras funciona.

Correción a lo que dije de espacio: los carriles 80–158 de los pasos 1–64
irán en la cola de 5C00h del propio patrón en el proyecto stock (donde ya
van los de LFO3/ARP), no en nuestro fichero.

La prueba en Unicorn pasa: los sitios de la UI entran en el primer tick y
ninguno si uno no es stock; los del secuenciador solo con una pista de más
de 64 (y no si están ocupados); las negativas por modo y maestra; la copia
inicial; la mitad B que se conserva al bajar a 64; el cambio de modo; y dos
patrones con su propia mitad B, ida y vuelta.

## Riesgos y huecos

1. **Grabación en vivo** escribe en el paso que suena (`4008da6e` lee
   `444e2370`): si suena la mitad que no está cargada en la UI, escribiría en la
   mitad equivocada. Hay que redirigirla o forzar que la vista siga a la mitad
   que suena mientras se graba.
2. **Cambio de patrón y longitud de patrón**: el contador maestro
   (`43bd83c0`) avanza en `4008d53c..4008d584` y vuelve a empezar con la
   longitud del patrón (`+21374h`), o con `43bd8528` si es mayor que 1 (una
   longitud que fija el modo canción en `4008c45e`/`4008d6ca`). El punto de
   cambio de patrón es `43bd8450` (`4008d4ac..4008d4d8`). Para 128 pasos el
   gancho va en esas dos comparaciones. Localizado, sin probar.
3. **Condiciones por vuelta** (A:B, 1ST): **localizado.** El contador es un
   u32 por pista en `444db318 + 4 × t`. Lo incrementa `4011861a(t)`, que el
   avance llama cada vez que una pista vuelve al paso 0 (`4008d1c2`, con la
   dirección cargada como inmediato en `4008d0a6`); también copia y limpia
   dos bytes por pista (`444db2fb`, `444db308`). El evaluador de condiciones
   (`40118398`) lee ese contador. Con 128 pasos la pista nativa vuelve a 0
   dos veces por vuelta virtual: el arreglo es cambiar ese inmediato por un
   envoltorio que solo llama a `4011861a` en el final virtual.
4. **Modo canción**: usa `43bd8524/8528` (arriba); las filas cuentan pasos
   de patrón.
5. **Page Loop nativo**: localizado en la unidad (ver "Interfaz"): tabla de
   pasos por pista en `+458h..+498h` del bloque de pista.
6. **Mapa del bloque de pista**: hecho (arriba).
7. **Límite de creación de carriles** (79): **localizado en el códec**, no en
   la matriz. La matriz viva es densa (71 parámetros × 64 pasos por pista) y
   su setter (`40017602`) no limita nada. El límite está al pasarla al bloque
   comprimido de 80 carriles: la compresión (`400a8192`) solo guarda carriles
   con índice ≤ 78 (`400a81f4`) y la actualización (`400a82f4`) no crea uno
   nuevo por encima de 78 (`400a83b0`). Los dos son ya sitios de state-st,
   que aplica la misma cuenta a sus carriles (`lfo3_pattern_set_body`).
   Doblar los locks dentro de 1–64 es, por tanto, un bloque de
   desbordamiento detrás de esos dos sitios. (Los recuentos `400171a0` y
   `400170ee` son de la UI y LFO3 ya los sustituye.)
8. **Copias de patrón, borrar, recargar (FUNC + NO), deshacer, SysEx de
   patrón**: cada uno debe llevar o limpiar la mitad B. state-st ya ve copia,
   borrado y decodificación; el SysEx no la llevará.
9. **Memoria alta**: las ventanas libres nunca se han llenado en la unidad.
11. **Hueco de la eMMC**: libre por lectura estática de 1.41 y 1.42; puede
    tener restos de los firmwares de octubre; una OS futura de Elektron podría
    usarlo.
10. **Compatibilidad**: sin el mod o en una OS stock el proyecto abre con
    1–64; las pistas > 64 se ven con 64.

## Medidas en el equipo (sonda)

Lo que el código no deja ver se mide con una sonda de prueba,
[`tools/probes/seq-probe-st`](../tools/probes/seq-probe-st/README.md): un
módulo que no va nunca en un banco de publicación. Se instala con un banco
de prueba completo (todos los mods y la sonda) sobre el core 2.16.0 que ya
está en la unidad. Añade una fila **SEQ PROBE** en SETTINGS, junto a System
info, que abre una lista a pantalla completa: ENC A o arriba/abajo para
moverse, YES para actuar sobre la fila, ENC B para cambiar valores de la
prueba de LEDs y NO para salir.

Solo lee, salvo la medida 6, que es opcional y escribe en el hueco de la
eMMC. Conviene usar un proyecto de prueba y hacer una foto de la pantalla
donde se indica.

**1. Page Loop nativo** (dónde guarda las páginas)

1. Patrón de 64 pasos (4 páginas), parado, sin Page Loop.
2. SEQ PROBE → `SNAP A` → YES. Esperar sin tocar nada a que diga `A READY`
   (unos segundos: copia y vuelve a copiar para saber qué cambia solo).
3. NO. Activar Page Loop en las páginas 1 y 2.
4. SEQ PROBE → `SNAP B` → YES. Esperar `DIFF READY`. Bajar con ENC A y hacer
   fotos de todas las filas hasta `TRACE`: las de dirección son bytes que
   cambiaron (dirección, longitud, antes, después); las `BLK` son bloques de
   1 KiB del resto de la RAM.
5. Repetir dos veces más desde el paso 2, cambiando a páginas 2 y 3, y luego
   quitando el loop. Lo que cambie las tres veces de forma coherente es la
   máscara.
6. Si no aparece en las filas de bytes y sí en un `BLK`, YES sobre ese `BLK`
   (hasta 3) y repetir: en la siguiente vuelta ese bloque sale byte a byte.

**2. LEDs de página**

1. SEQ PROBE → `TRACE` → YES (`ON`; pone los contadores a cero). NO.
2. Con el patrón de 64 pasos, pulsar PAGE para recorrer las 4 páginas dos
   veces. Luego darle a PLAY unos compases y parar.
3. SEQ PROBE: fotos de las filas `LED` (id, modo, paleta, quién lo llamó,
   veces).
4. (Sobra: el stock reescribe los LEDs de página en cada refresco y la
   prueba de LED no se ve.)

   Resultado: ids 41–44 (ver "Interfaz").

**3. Ritmo del espejo del patrón**

1. `TRACE` → YES dos veces (OFF y ON: contadores a cero). NO.
2. Mantener un trig y girar un mando sin parar unos 5 segundos.
3. SEQ PROBE: foto de `MIRROR`, `JOBS` y las filas `S1` y `S4`.
   (Hecho con la sonda 0.2: ver "Copia de trabajo".)
4. Repetir con un mando sin trig (cambio de sonido normal) y con una
   edición de trigs (poner y quitar unos cuantos).

**3b. Destino del espejo** (sonda 0.3)

1. `TRACE` a cero (OFF y ON). Salir.
2. Poner y quitar tres o cuatro trigs en la pista 1, luego en la pista 2.
3. SEQ PROBE: fotos de `TRKMIR`, `JOBS` y de las filas `R1` (quién, destino,
   origen).

   Hecho: ver "Copia de trabajo".

**4. Límite de 79 carriles**: ya no hace falta medirlo; está localizado en
el códec (riesgo 7). La sonda 0.2 salta los dos sitios de traza que LFO3 ya
sustituye (`TRACE ON SKIP 2 3`).

**5. Hueco de la eMMC** (solo lectura)

Hecho: en blanco salvo una ventana de 512 KiB en `0e400000` (`SAMP`, resto
de octubre). Ver "Fichero extra por proyecto".

1. `GAP SCAN` → YES. Lee los 192 MiB del hueco en trozos de 32 KiB; sigue
   aunque se salga de la lista.
2. Cuando diga `192/192M`, fotos de `GAP SCAN` y de las filas `USED`
   (ventanas de 512 KiB que no están en blanco y su primera palabra).

**6. Margen al apagar** (opcional, **escribe en la eMMC**)

Escribe 128 trozos numerados de 32 KiB (4 MiB) en `0f000000..0f3fffff`, el
final del hueco, justo antes de la copia A del estado, en el momento del
apagado y **después** de que el stock haya terminado su propia escritura. Lo
hace con la misma rutina del stock. Al encender se cuentan los trozos que
llegaron: es lo que se puede añadir al guardado al apagar (la opción C-b).
Si la alimentación se acaba a mitad de un trozo nuestro, lo del stock ya está
escrito; el riesgo es el mismo que el stock corre en cada apagado, pero con
la prueba es más probable que el corte llegue a mitad de una escritura. No
se arma si esa zona tiene datos que no sean de la sonda.

1. Hecha la medida 5, `HOLDUP` → YES (`ARMED`).
2. Apagar con el interruptor, como siempre.
3. Encender, SEQ PROBE → `HOLDUP READ` → YES. Foto: trozos que llegaron,
   `OK` si el último está entero o `PART` si se cortó, y ticks del primero al
   último.
4. Repetir 2 o 3 veces (hay que volver a armar cada vez).

Hecho: tres veces `128 OK`, ~0,59 s. Ver "Copia de trabajo".

**7. Temporizador.** Foto de la fila `DTMR`: con ella paso los ticks de las
medidas 3 y 6 a milisegundos. **Medido:** `DTMR 0003`, `DTRR FFFFFFFF`: el
reloj del bus sin preescalado, en marcha libre. El stock usa 1.319.999.999
ticks como espera de 11 s (`400a599a`), es decir 120 MHz: 1 ms = 120.000
ticks. Entre dos ticks de la UI pasaron 4.400.871 (unos 37 ms).

Todas las medidas están hechas (2026-12-16). El diseño queda cerrado.

## Orden de trabajo sugerido

1. ~~Lo que falta del firmware, con la sonda~~: hecho (Page Loop, LEDs,
   espejo, hueco, apagado, temporizador; límite de 79 en el código).
2. Prototipo de reproducción: longitud virtual fija a 128 en una pista, mitad
   B rellena con un patrón de prueba, sin edición ni guardado. Medir MAIN.
   **Hecho** como `tools/probes/seq128-proto-st` (sección "Prototipo de
   reproducción"); probado en la unidad el 2026-12-16: suena, y MAIN no
   cambia de forma visible en System info.
3. Intercambio de mitades y navegación por 8 páginas, LEDs y PAGE mantenido.
   **Hecho** como `seq128-proto-st` 0.6 (sección "Prototipo de edición");
   prueba en Unicorn pasada y probado en la unidad el 2026-12-16: edición
   de 5–8, menú de escala hasta 128, PAGE y PAGE+TRIG, LEDs con y sin REC
   (desde la 0.4 hasta la 0.6, con los ajustes que pidió). PAGE mantenido
   mostrando las 8 páginas en los trigs queda para después.
4. Volumen en el hueco bajo, registro en el proyecto, copia de trabajo.
   **4a** (0.7), **4b** (0.9) probados en la unidad; **4c** con el core
   2.17 (avisos de guardar y cargar proyecto) y, desde la 0.11, sin topes
   por debajo del stock: un registro por patrón en RAM y un almacén con
   catálogo A/B y ficheros en bloques encadenados (sin desfragmentar), con
   las 13 pistas (la de FX también). La 0.11 está probada en la unidad el
   2026-12-16 y funciona.
   Pendiente: el texto `LENGTH n/128` del menú de escala usa la letra
   pequeña y queda pobre al lado de las otras columnas; revisarlo en otro
   paso (buscar una letra intermedia del stock o dibujar 128 en la grande).
5. 158 carriles por cada 64 pasos (decidido el 2026-12-16). **Hecho** como
   `seq128-proto-st` 0.12 con state-st 1.1; prueba en Unicorn pasada y
   probado en la unidad el 2026-12-16: funciona. El bloque stock de 80 carriles de 130 B (+31EFh
   del patrón codificado) se llena casi entero (79 nativos más los de
   LFO3/ARP), así que los carriles 80–158 de los pasos 1–64 no caben en el
   proyecto stock: van en el registro del patrón, con los pasos 65–128.
   - state-st 1.1: `lfo3_lane_limit` (80 por defecto, el prototipo lo sube a
     158) en lugar de los 79/80 fijos, y `lfo3_native_keep`, los nativos que
     guarda el bloque (79, u 80 menos los de LFO3/ARP).
   - El compresor stock (400a81f4) guarda `lfo3_native_keep` carriles; el
     registro, los que la RAM tiene y el bloque no, identificados como el
     stock por (id de parámetro, pista). Varias ranuras comparten id
     (0x40234344: 54 ids para 71 ranuras); la decodificación vuelve a la
     ranura de la pista con 400a6d32, así que un patrón usa una de ellas.
   - La actualización de un carril con el bloque lleno (el "Lock mem full!"
     del stock) se acepta mientras los carriles de esa mitad sean 158 o
     menos; en 65–128, uno nuevo pasado de 158 se rechaza con el mismo
     mensaje.
   - Registros de B000h (13 pistas, 158 carriles en cada mitad): 97 en
     `ST_HIGH_RAM_SEQ128_SLOTS`, 26 en `ST_HIGH_RAM_SEQ128_MORE`
     (45EE0000h–46000000h, libre hasta ahora), 5 en la zona de búferes.
6. Transfer en la web: exportar un proyecto a un solo fichero con todo
   (el proyecto stock y su fichero de pasos 65–128) e importarlo. **Hecho**
   (core 2.18.0, host API 29, `seq128-proto-st` 0.13 y la web en una rama
   local del sitio; pruebas en Unicorn y de la web pasadas, pendiente de la
   unidad):
   - El core da a los módulos rutas propias del Data RPC (`syntakt/data.h`):
     el módulo dice qué es la ruta (RAM de solo lectura, o eMMC en la zona de
     los mods) y el core construye el descriptor nativo y sus comprobaciones,
     como para `/samples` alto. El código va compilado para tamaño: deja el
     margen de descompresión de MAIN en 4.136 bytes (mínimo 4.096).
   - Rutas del prototipo: `/seq128/N` (resumen del fichero de la ranura),
     `/seq128/N/i` (sus partes, los bloques del almacén tal cual) y, para
     importar, `/seq128-in/N` (empieza) y `/seq128-in/N/i` (cada parte; la
     cabecera la última, que comprueba todo y lo apunta en el catálogo).
   - El `.stprj` sigue siendo el de Transfer (manifest y payload); el fichero
     va como una entrada más del ZIP, que Elektron Transfer no lee, así que
     el proyecto sigue abriéndose con 1–64 en cualquier sitio.
   - La web de Transfer (repositorio del sitio, `vendor/transfer`) no usa el
     kit: el protocolo del kit no cambia. Al descargar un proyecto (suelto o
     en una colección) añade la entrada `synfact-seq128.bin`; al subirlo,
     después del proyecto escribe las partes y por último la cabecera con la
     ranura de destino y su CRC. Una unidad sin core 2.18 o sin el módulo no
     da entrada, y al subir recibe el proyecto con un aviso.
   - Falta comprobar en la unidad que el proyecto stock vuelve byte a byte
     por Transfer: si no, la huella de los pasos 1–64 no cuadra al cargar y
     el proyecto abre con 64 pasos.
7. Bucle de 8 páginas, condiciones, cambio de patrón, canción, grabación en
   vivo.
   - **7a, bucle de 8 páginas: hecho** (prototipo 0.14, prueba en Unicorn
     pasada, pendiente de la unidad). Mientras el patrón editado tiene una
     pista de más de 64 pasos, PAGE + TRIG 13–16 añaden las páginas 5–8 al
     bucle y, con PAGE mantenido, los trigs 1–8 muestran las 8 páginas de la
     pista y los 9–16 el bucle. La máscara (un byte en el objeto del patrón,
     `+664h`, que el stock ya guarda entera) va al registro del patrón, así
     que sobrevive al apagado y viaja con el fichero del proyecto; el stock
     la pone a cero al arrancar y solo conserva sus tablas. Una pista de más
     de 64 pasos toca su propia tabla de hasta 128 entradas (paso en su
     orden, luego la tabla, luego la mitad), sin la tabla nativa; las de 64
     siguen con la nativa (páginas 1–4 de la misma máscara). Las condiciones
     A:B cuentan una vuelta al cerrar el bucle, como el stock.
   - **7b, grabación en vivo: hecho** (prototipo 0.15, prueba en Unicorn
     pasada, pendiente de la unidad). El stock graba en vivo por dos caminos:
     los trigs y notas como un mensaje con el paso (`4008dae6`, que lee las
     copias de la interfaz `444e3370`/`444e337d`) que procesa la tarea de
     interfaz (`4001ecb6`), y los mandos leyendo el paso de una caché de la
     interfaz (`400c216c`, que viene del paso de los LEDs). "Grabando en
     vivo" es `400c3016`: tocando y el byte `+169h` del objeto de grabación.
     Mientras se graba en vivo, cada pista de más de 64 pasos tiene cargada
     la mitad que suena, así que todo camino del stock escribe en ella; el
     mensaje de un trig lleva el paso real (0–127) y el grabador carga esa
     mitad antes de escribir, de modo que un trig cuantizado entre los pasos
     64 y 65 cae bien. Al dejar de grabar vuelve la mitad de las páginas que
     se ven. Cada cruce de mitad copia unos 30 KB por pista larga en la
     tarea de interfaz.
   - **7c, copiar, pegar y borrar el patrón entero: hecho** (prototipo
     0.16, prueba en Unicorn pasada, pendiente de la unidad). Las llamadas
     del stock a copiar (`4001e2a8`), pegar (`4001fa0e`), borrar
     (`4001f7c0`: secuencia, kit o los dos) y deshacer (`4001ad70`) pasan
     por el módulo: copiar guarda el registro del patrón (pasos 65–128,
     longitudes y bucle de 8 páginas) en un portapapeles propio en el
     tercer patrón sombra; pegar se lo da a cada destino; borrar la
     secuencia vacía sus registros; deshacer devuelve los registros que
     tenían, si caben en unos 91 KB. El patrón que suena se deja antes de
     pegar o borrar sobre él y se vuelve a cargar en el siguiente tick;
     copiarlo no lo interrumpe.
   - **7d, carriles de LFO3 y ARP en 65–128: hecho** (prototipo 0.17 y
     state-st 1.1, prueba en Unicorn pasada, pendiente de la unidad).
     state-st guarda esos carriles en un almacén que busca por la dirección
     del patrón; el prototipo registra la copia S como un patrón más, así que
     al tocar los pasos 65–128 (cuyo trig viene de S) LFO3 y ARP leen sus
     propios carriles sin otro gancho. Al intercambiar mitades se mueven
     los 16 carriles de la pista (`lfo3_owned_lanes_get`/`put`, nuevos en
     state-st); el registro los guarda (byte `spare` de la cabecera, 130
     bytes cada uno) y al entrar en el patrón vuelven a S. Cada mitad
     cuenta sus carriles nativos y de LFO3/ARP para los 158
     (`lfo3_lane_census`). Un almacén de state-st admite 79 carriles de
     LFO3/ARP: si mover una pista los pasara, se reintenta en el siguiente
     intercambio.
   - **7e, modo patrón por encima de 64: hecho** (prototipo 0.18, prueba en
     Unicorn pasada, pendiente de la unidad). En modo patrón el menú de
     escala pasa de 64 cuando la longitud stock es 64, y la longitud va a las
     13 pistas, como hace el stock. El stock se queda con 64; el módulo hace
     que cada pista vuelva al principio en esa longitud (el mismo punto del
     avance), y que el contador maestro (`4008d564`) y el cambio de patrón al
     final (`4008d2c6`, el ciclo cuando ninguna fila de canción fija una
     longitud) esperen a ella. Al pasar a modo por pista cada pista se queda
     con la longitud del patrón; al volver a modo patrón con longitudes
     distintas, suena el 64 del stock y se guardan las de cada pista. Quedan
     con el 64 del stock el arranque del contador al empezar un patrón
     (`4008ab08`), su resincronización (`4008b352`) y la reanudación desde
     una posición (`4008cb90`); solo afectan a un salto directo a mitad de
     patrón y a un MIDI continue.
   - **Guardar con una pista en las páginas 5–8: corregido** (prototipo
     0.21). Cada guardado (de una ranura o del proyecto de trabajo) codifica
     los 128 patrones desde la RAM con `400ae3b0`, que llama al codificador
     de patrones por una llamada relativa propia, sin pasar por las llamadas
     que vigilaba el prototipo. Con una pista intercambiada guardaba sus
     pasos 65–128 como 1–64, y al cargar el fichero no coincidía y el patrón
     abría a 64 (prueba en la unidad, 2026-12-17). Ahora las cinco llamadas
     a `400ae3b0` corren con todas las pistas en sus pasos 1–64.
   - **Guardar desde las páginas 5–8, segunda causa: corregido** (prototipo
     0.23). El guardado corre en la tarea del gestor, no en la de la
     interfaz. Mientras codificaba con las pistas en sus pasos 1–64, la
     interfaz (la vista seguía en las páginas 5–8 detrás del menú) volvía a
     cambiar la pista a sus pasos 65–128 a mitad de la codificación: los
     pasos 1–64 se guardaban con los p-locks de LFO3/ARP de los pasos
     65–128 (en el 2 y el 10 en vez del 66 y el 74), el fichero ya no
     coincidía y la pista abría a 64 (prueba en la unidad, 2026-12-17).
     Ahora, mientras una tarea está dentro de una llamada vigilada, la
     interfaz no cambia ninguna mitad, y cada cambio de mitad se hace con el
     mutex de escritura de state-st, el mismo que ya toman sus propias
     llamadas al stock.
   - **Guardar, tercera causa: corregido** (prototipo 0.24). El guardado en
     una ranura codifica el proyecto en un contenedor del gestor
     (`400c1a40`), no en el de trabajo, que solo se vuelve a codificar
     después (`4001a82e`). La huella de los pasos 1–64 del fichero se
     calculaba con el de trabajo, más antiguo (por ejemplo, sin la longitud
     nueva de la pista): al cargar no coincidía y la pista abría a 64,
     también con guardado normal. La exportación del slot 2 lo confirmó: el
     fichero existía, pero sus huellas no coincidían con los patrones
     guardados (2026-12-17). Ahora la huella sale del contenedor que se ha
     guardado.
   - **Cargar, cuarta causa: corregido** (prototipo 0.25). La segunda
     exportación (0.24) confirmó que el guardado ya era correcto: las
     huellas coincidían con los patrones del slot. La carga las comparaba con
     el contenedor de trabajo, que es el del espejo del stock y aún tenía el
     proyecto anterior. La carga (`4001d6fe`) lee el slot y guarda el
     proyecto decodificado en la ranura de trabajo 128 (`4001a6e6`, sin
     evento); ahora la comprobación usa el contenedor de ese guardado.
   - **Cargar, quinta causa: corregido** (prototipo 0.27). Con la 0.25,
     cargar el proyecto del que se guardó (A) y luego el guardado (B) abría
     B a 64. El registro de la 0.26 en la unidad lo mostró: la 0.25 tomaba
     la huella de una nueva codificación del proyecto ya decodificado, y esa
     codificación no siempre da los mismos bytes que se leyeron (cambiaba
     según el proyecto cargado antes). Ahora la huella se toma de los bytes
     leídos del slot, justo antes de decodificarlos (`400c1e28`). La 0.26
     añadió el registro de eventos (`/seq128-log`, `read_log.py`).
   - **Transfer, importación: corregido en la web** (sitio, rama
     `feat/seq128-transfer`). El proyecto stock pasa por Transfer idéntico
     byte a byte (las huellas leídas en la unidad son las del fichero
     exportado). La importación del fichero extra fallaba siempre: la web
     recalculaba el CRC de la cabecera con el de los objetos Data (semilla
     0), y el módulo comprueba el CRC-32 estándar. El registro de la 0.28 lo
     mostró (cabecera inválida, CRC desviado en `c25a1da3`).
   - **Pauta completa en la unidad (2026-12-18), prototipo 0.28 + core
     2.19.0 + web `feat/seq128-transfer`:** A–I correctas: bucle de 8
     páginas, grabación en vivo, copiar/pegar/borrar patrón, LFO3/ARP en
     5–8, guardar y cargar proyecto, gestor de proyectos, modo patrón,
     cambio de patrón y canción, Transfer (exportar e importar) y MAIN sin
     consumo extra en System info.
   - **POLY 1.11.3:** la grabación de acordes usa el paso que escribe el
     grabador del stock (bucle de 8 páginas y paso real de las pistas
     largas).
   - **0.29, proyectos movidos sin aviso:** mover, copiar e intercambiar
     desde el Transfer de la web no pasa por los workers del gestor de
     proyectos, así que el core no avisa. Al cargar, una ranura sin fichero
     propio que coincida adopta el fichero más reciente cuyas huellas sean
     las del proyecto cargado (copia si es de otra ranura, el propio si es
     huérfano); su fichero propio de otro proyecto pasa a huérfano. Catálogo
     versión 3 (huérfanos y firmas), que se actualiza solo desde la 2.
   - **seq128-st 1.0.0 en la unidad** (banco 1.0.0-b2, core 2.19.0): la
     conversión del catálogo, mover/copiar/intercambiar desde la web, los
     acordes de POLY grabados con el bucle de 8 páginas y reproducidos en las
     dos mitades (e00bf1a: POLY lee la imagen de la mitad que suena, por una
     referencia débil, sin efecto sin el mod) y el repaso general: todo OK.
   - **Borrar, limpiar o pegar un proyecto** en el gestor de proyectos:
     hecho (core 2.19.0, host API 30, prototipo 0.22). El core avisa tras
     cada operación del gestor (42 {worker, resultado, captura}) y
     `syntakt/project.h` lee las ranuras; pegar copia el fichero de la
     ranura copiada, limpiar y borrar lo quitan. El core solo reenvía: el
     margen de descompresión de MAIN queda en 4.097 bytes (el mínimo es
     4.096). Las operaciones de proyecto de la web (borrar, mover, copiar,
     intercambiar) pasan por el protocolo de datos del stock y aún no
     tocan el fichero.
   - **Texto `LENGTH` del menú de escala: hecho** (prototipo 0.20). El
     stock pinta `%d/%d` con la fuente grande (6 × 10) centrado en x = 18, y
     mide cada carácter con su celda fija más un píxel (`400f9518`): con tres
     cifras, `100/112` ocupa 48 píxeles y la primera cifra se sale por la
     izquierda. El firmware tiene una fuente intermedia de 5 × 9
     (`443db1b8`, iniciada en el arranque con las demás): `n/128` entero
     ocupa 35 píxeles con dos cifras y 41 con tres, centrado o desde el
     borde izquierdo, sobre la línea de abajo de la grande. (La 0.19 ponía
     la longitud en grande y `/128` en pequeña.)
   - Pendiente: comprobar cambio de patrón y canción en la unidad.

Cada paso con su prueba en Unicorn contra el código stock, como Playhead
(`tests/test_st_playhead_emu.py`).
