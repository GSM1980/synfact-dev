# HZFS v3: unidades pequeñas en la memoria alta (estudio)

Estado: estudio, nada implementado. Parte de un informe de usuario (813 muestras,
442 MiB usados para unos 90 MiB de audio) y de la pregunta de si conviene
pasar HZFS a algo "tipo FAT", como el almacén de proyectos de seq128-st.

## 1. El problema

HZFS v1/v2 reserva **ventanas enteras de 512 KiB** por muestra
(`blocks == ceil(bytes / 512 KiB)`, `mods/core-st/hzfs.c`, `valid()`).

| Unidad | Biblioteca del informe (499 mono + 284 estéreo one-shots + 30 loops) | Muestras como máximo (1.095 MiB) |
|---|---|---|
| 512 KiB (hoy) | 442 MiB (medido) | 2.190, sea cual sea su tamaño |
| 32 KiB | ~103 MiB (estimado) | ~7.700: el límite pasa a ser el catálogo |
| 4 KiB | ~92 MiB (estimado; el audio son ~90 MiB) | ~7.700: el límite pasa a ser el catálogo |

(Estimación: tamaños medios del informe, fuentes supuestas a 44,1 kHz/16 bits,
media unidad perdida por fichero y 1 KiB para el registro WAV1.)

## 2. Lo que hizo seq128-st y lo que se puede copiar

El almacén de proyectos de seq128-st (`mods/seq128-st/README.md`, "The store
on the eMMC") usa bloques de 32 KiB y **encadena** en el catálogo los bloques
de cada fichero (`next[]`, como FAT). Un fichero toma cualquier bloque libre,
así que el espacio libre no se trocea y nunca hay que desfragmentar. Encaja
porque allí los ficheros se **reescriben** en cada guardado y son pocos
(128 ranuras, 5.468 bloques, `next[]` de 11 KiB).

Lo que vale para HZFS: unidades pequeñas, que un fichero pueda ocupar huecos
no contiguos, y la misma regla de escritura (escribir solo en unidades libres
en las dos copias A/B, releer y después publicar el catálogo).

Lo que no conviene copiar tal cual es la cadena `next[]` por unidad:

- **Tamaño.** 1.095 MiB en unidades de 4 KiB son 280.320 unidades: `next[]`
  de 1,1 MiB por copia, más que la ventana de catálogo (512 KiB, y no puede
  crecer sin mover muestras: los datos empiezan en `602h`). Con 32 KiB son
  35.040 unidades (70 KiB por copia, u16): cabe, pero quita espacio a las
  entradas.
- **Lectura.** Las muestras se escriben una vez y se leen enteras y en orden
  (envío de arranque, preview, exportación). Con una cadena, cada lector
  tiene que recorrerla; con tramos contiguos lee de un tirón.
- **Coste por pulsación.** El catálogo se abre entero en cada preview
  (ver §6): una tabla `next[]` lo haría más grande y más lento de validar.

## 3. Recomendación: extensiones, no cadena

**v3 = unidades de 4 KiB, y cada fichero de 1 a N tramos contiguos
(extensiones).** Tiene lo bueno de FAT sin la tabla:

- La entrada conserva `first`/`blocks` como **primer tramo**, ahora en
  unidades de 4 KiB. Casi todos los ficheros tienen un solo tramo.
- Los ficheros que no caben en un hueco guardan sus tramos extra en una
  tabla añadida al final del catálogo (como las pertenencias a carpetas de
  v2): `{id, first, count}` por tramo extra, con un tope por fichero (p. ej. 16).
- Asignación: primer hueco que quepa entero; si no hay, los huecos mayores
  hasta completar. No hace falta compactar para poder subir (hoy sí:
  "No N contiguous free blocks").
- El registro WAV1 deja de ir "al final de la ventana": se reserva siempre
  1 KiB tras el cuerpo (`ceil((bytes + 1024) / 4096)` unidades).

Por qué 4 KiB: es el tamaño natural de página de la eMMC (escrituras
alineadas) y la pérdida por fichero es despreciable. Con 32 KiB la
diferencia de espacio es pequeña (~10 %), así que 32 KiB es una alternativa
válida si se quiere menos unidades; no cambia el resto del diseño.

## 4. Migración de una biblioteca existente

**Se puede hacer sin mover audio.** Una ventana de 512 KiB son exactamente
128 unidades de 4 KiB, así que cada entrada v1/v2 se describe en v3 como un
solo tramo: `first' = (first - 602h) × 128`, en la misma posición. La
migración solo reescribe el catálogo, igual que la de carpetas v1 → v2
(`sample_catalog.enable_folders`):

1. Comprobar con `fsck` y guardar copia local de las dos copias del catálogo
   (y aconsejar una copia completa de muestras).
2. Construir v3 con cada fichero en su sitio y `blocks' = ceil((bytes + 1024) / 4096)`.
   **El resto de cada ventana queda libre al instante:** para la biblioteca
   del informe, ~350 MiB.
3. Publicar en la copia más antigua, releer; después en la otra.
   Un corte deja la copia anterior entera, como en cada commit de hoy.

Detalles:

- El registro WAV1 de los ficheros migrados está al final de la ventana
  vieja, en espacio que v3 da por libre. Es una caché con CRC: si se pisa o
  falta, el envío de arranque recalcula los picos del PCM y lo reescribe en
  el sitio nuevo cuando esos sectores están en blanco. Para que eso ocurra,
  la migración puede poner a cero los 1 KiB reservados tras cada cuerpo
  (una escritura de 4 KiB por fichero) o dejarlo para el primer arranque.
- Los ID de fichero, los CRC de cuerpo y las carpetas no cambian, así que
  los proyectos (registro POOL v1 por código, v2 por CRC) siguen igual.
- **Sin vuelta atrás automática.** Un core antiguo ve la versión 3 como
  catálogo corrupto: arranca sin memoria alta y **no formatea** (`ensure`
  nunca formatea datos desconocidos), así que no se pierde nada. Volver a
  v2 después de haber empaquetado ficheros nuevos exige copia y
  restauración, como hoy con v2 → v1.
- Migración explícita, desde Transfer o el SDK, tras confirmar que el core
  instalado lee v3; nunca la dispara el arranque ni una subida.

## 5. Qué hay que cambiar

Todo lector que calcula `first << 10` o supone un solo tramo:

| Pieza | Cambio | Peso |
|---|---|---|
| `mods/core-st/hzfs.c` | v3 en `valid` (tramos, solapes de todos los tramos), `put`/`get`/asignación por tramos, entrada a LBA | grande |
| `mods/core-st/high-storage.c` | ruta Data cruda con direcciones de 4 KiB (familia de rutas nueva; la actual solo nombra ventanas, `/samples/8785..16376`) | pequeño |
| `mods/core-st/sample-pool.c` | envío de arranque (`boot_read` contiguo), `core_pool_wave_storage` (exporta un LBA) | medio |
| `mods/core-st/sample-manager.c` | preview por tramos | pequeño |
| `mods/core-st/sample-wave.c` | sitio del registro WAV1 | pequeño |
| `mods/recorder-st/save.c`, `main.c` | asignación y escritura propias en ventanas | medio |
| `syntakt/storage.h`, `host.h` | `struct st_sample_entry` con tramos; versión de API del host | pequeño, rompe ABI |
| `elekloader/sdk/syntakt/` (`long_samples`, `sample_catalog`, compactación, fsck) | v3, migración | grande |
| `js/` | hoy solo `wavetable.ts` toca HZFS; sin cambio salvo que la página pase a usar el motor | — |
| web (`vendor/transfer/hzfs.mjs`, Transfer) | lista, subida, bajada, copia/restauración, importación de carpetas, botón de migración | grande |
| `factory-erase.c` | ninguno (borra las dos ventanas de catálogo) | — |
| Pruebas | `test_core_st_storage.c`, `test_st_pool*`, grabadora, carpetas nativas, pruebas de la web | grande |

Riesgos y cosas por medir:

- **Margen del core.** El código de HZFS vive en la reserva de 64 KiB del
  core y MAIN anda justo de margen de descompresión (4.375 B en 2.17.0).
  Hay que medir cuánto ocupa v3 antes de comprometerse.
- **El catálogo crece con la biblioteca.** Con unidades pequeñas caben hasta
  ~7.700 muestras; abrir y validar un catálogo así cuesta ~3,5 veces lo que
  hoy con 2.190. La caché de la preview (§6) es requisito previo.
- **ID de por vida.** Los ID van de 1 a 32.767 y no se reutilizan nunca. Con
  ficheros pequeños es fácil subir y borrar miles; hay que decidir si v3
  permite reutilizarlos.
- **Velocidad de subida.** Una subida de un solo tramo cuesta lo mismo que
  hoy; un fichero partido hace una escritura Data por tramo.

## 6. Antes, e independiente: caché del catálogo para la preview (hecho en el core 2.17.2)

`manager_preview` (`mods/core-st/sample-manager.c`) abre el catálogo
completo en cada FUNC+YES: lee las dos copias, calcula el CRC de cada una dos
veces y hace tres heapsorts. Medido en el PC con el mismo `hzfs.c`: con 813
entradas son 112 KiB leídos, 221 KiB de CRC y 85.000 comparaciones por
pulsación, y crece como n log n. Guardar el catálogo validado mientras el
Sample Manager está abierto, e invalidarlo releyendo solo las dos cabeceras
(secuencia y CRC), lo deja en ~1 KiB por pulsación. Sirve con v2 y es
necesario para v3.

Core 2.17.2 lo hace así (`catalog_index` en `mods/core-st/sample-manager.c`):
se compara la cabecera de 48 bytes de cada copia, la caché vive con los
búferes de la preview y se libera al cerrar el gestor, y no se guarda nada si
alguna copia no es válida (una copia a medio escribir nunca se usa). Además,
`hzfs.c` ya no calcula dos veces el CRC de cada copia al abrir. Coste en el
core: +300 B de código, 101 B menos de margen de descompresión de MAIN
(4.450 → 4.349). Sin probar en la unidad.

## 7. Orden propuesto

1. Caché de la preview (core, sin cambio de formato).
2. Medir el espacio que v3 necesita en el core; decidir 4 KiB o 32 KiB y la
   reutilización de ID.
3. Formato v3 en `docs/` (este estudio pasa a especificación) y SDK Python
   con pruebas, incluida la migración sobre volcados reales. Hecho: la
   especificación está en `mods/core-st/HZFS.md` («Catalogue version 3») y el
   SDK lee, valida, escribe por tramos, reutiliza ID y migra
   (`units-enable`), probado en `tests/test_st_hzfs_v3.py` sobre un aparato
   en memoria. Falta probar la migración sobre un volcado real del catálogo.
4. Core: lectores por tramos, ruta de 4 KiB, grabadora. Hecho en el core
   2.18.0 (API del host 30), Recorder 1.6.0 y Sample Manager 1.3.4; pruebas
   nativas en `hzfs-storage`, `project-pool` y `recorder`. `hz_open` rechaza
   v3 para que un mod anterior no escriba en direcciones de ventana.
5. Web: Transfer y botón de migración.
6. Prueba en la unidad: migrar una copia de la biblioteca del informe,
   arranque, preview, grabadora, compactación, copia y restauración.

## 8. Decisiones tomadas (2026-12-21)

- **Unidad: 4 KiB.**
- **Reserva de bloques: la web** (y el SDK), como hoy; el core solo valida,
  lee y ofrece la ruta Data de 4 KiB. La grabadora sigue reservando en el core.
- **ID de fichero: se reutilizan.** El contador sigue creciendo hasta 32.766
  (7FFFh es MISSING y nunca se asigna); agotado, una subida toma el ID libre
  más bajo, libre en las dos copias. Los proyectos con registro POOL v2
  (core 2.14) nombran las muestras por el CRC del cuerpo y no dependen del ID;
  solo un proyecto con registro v1 podría apuntar a otra muestra, el mismo caso
  que hoy tras un borrado de fábrica.
- **Tope de tramos por fichero: 64** (el primero en la entrada y hasta 63 extra
  en la tabla de tramos). Una subida que necesitaría más se rechaza y pide
  compactar; la web usa primero los huecos más grandes.

## 9. Coste en MAIN, medido (2026-12-21)

Prototipo del lado del core (sin pruebas, no publicado; parche en
`out/hzfs-v3-core-prototype.patch` del worktree, fuera de git): validación v3
en `hzfs.c` (cabecera, tramos agrupados, solapes sobre todos los tramos),
`core_hzfs_sector`/`core_hzfs_map`, `get` por tramos; en el pool, un mapa
(sector, sectores) por muestra cargada en lugar de su primer bloque, usado por
el envío de arranque, la carga en vivo, la forma de onda (y su registro WAV1
en los últimos 1024 bytes de las unidades de la muestra), las wavetables y la
preview del Sample Manager; la ruta Data `/hz4k/<unidad>`; una tarjeta vacía
se crea ya en v3. La grabadora y la lista del Sample Manager viven en el banco
SMZ y no cuentan para MAIN.

| Build (core 2.17.2, mismas opciones) | Código MAIN | Margen de descompresión |
|---|---|---|
| origin/main | 3.521.712 B | 4.349 B |
| + v3 | +1.776 B | 3.687 B (por debajo del suelo de 4.096) |
| + v3, sin `core_hzfs_put`/`core_hzfs_remove` en el aparato | −432 B | 4.483 B |
| core 2.18.0 final (con comprobaciones y API 30) | — | **4.401 B** |

`core_hzfs_put` (1.398 B) y `core_hzfs_remove` (432 B) no los llama nada en
el aparato: solo las pruebas en el PC los usan para montar bibliotecas. Con
v3 quien reserva es la web, así que pasan a compilarse solo en las pruebas
(`CORE_HZFS_WRITER`), con escritura v3 para ellas. Así v3 cabe con 134 B más
de margen que hoy. Quedan por sumar el pulido y las comprobaciones que falten
(estimado unos cientos de bytes como mucho); el margen seguirá justo.
