[elekloader docs](README.md) › Transferencia de samples a AUDIO en el arranque

# Transferencia de samples a AUDIO y carga del banco en el arranque (core 2.16)

Cómo llegan los samples (stock 1..64, el pool HZFS 65..128, las páginas del
banco y el servicio del pool) de la eMMC a la RAM de la CPU de AUDIO al
arrancar, dónde se va el tiempo y qué cambia el core 2.16.0. Todo lo de abajo
se ha leído del desensamblado de OS 1.42 (MAIN y AUDIO) y del código del core;
los tiempos son estimaciones a partir de la configuración del hardware, **no
medidas en el aparato**.

## El protocolo (sin cambios)

Una tarea nativa de MAIN (`40082f90`) envía páginas de 2 KiB por el buzón del
FPGA, en estricta alternancia con AUDIO:

| Paso | Quién | Qué hace |
|---|---|---|
| 1 | MAIN, tarea | espera el semáforo `41bbf428` (`4000171e`) |
| 2 | MAIN, tarea | `core_pool_map` (gancho en `40082fce`): genera la página `41bbf424` (stock, banco o pool) |
| 3 | MAIN, tarea | copia 2048 bytes a `10000800` (FlexBus) y escribe el índice en `1000000c` |
| 4 | MAIN, tarea | incrementa el contador, avisa a la barra cada 128 páginas, da el *kick* (`40082f6a`, GPIO) y vuelve a 1 |
| 5 | AUDIO | espera el kick, copia 2048 bytes de su ventana a `4004f750 + índice × 800` (`40000fa8`–`40000fc2`) |
| 6 | AUDIO | levanta la interrupción de MAIN (`40000b20`) y espera el kick siguiente |
| 7 | MAIN, IRQ | `40083034`, estado 3: da el semáforo de 1 |

No hay solapamiento: cada página es la suma de la preparación en MAIN, las dos
copias por el buzón y las dos interrupciones.

## Dónde se va el tiempo (antes de 2.16)

- **eMMC: una orden por página.** El core 2.0.1 dejó de construir el blob de
  MAIN y lee cada página de la eMMC cuando el emisor la pide: `fw_mmc_read`
  (`4010f612`) de 2.5–3 KiB por página. Cada llamada toma dos mutex, selecciona
  el bus (`40114288`), programa un CMD18 por DMA y espera **tres semáforos**
  (orden, transferencia y DMA: tres interrupciones y sus cambios de tarea), más
  la latencia de lectura de la propia eMMC. Como las páginas no están alineadas
  con los sectores (la cabecera SAMP de 64 bytes, los 4 bytes de cada sample
  stock), cada página lee entre 512 y 1024 bytes de más: un 25–50 %.
  64 samples stock de 5 s son **15 001 páginas y unas 15 000 órdenes**; un pool
  lleno añade hasta 32 576 páginas más, cada una con su orden.
- **El buzón.** CS0 de FlexBus (`fc008008 = 00100780`): puerto de 16 bits, un
  estado de espera, sin ráfagas. 2 KiB son 1024 accesos en cada lado: decenas
  de µs por página en MAIN y otras tantas en AUDIO. Es fijo: lo marcan el
  receptor de AUDIO y el FPGA.
- **CPU de MAIN.** Para las páginas HZFS, CRC32 por byte (unos 8 ciclos por
  byte, ~65 µs por página a 250 MHz), el sobre de la forma de onda la primera
  vez y dos copias en RAM.
- La eMMC trabaja en alta velocidad y 4 bits (CMD6 `03b90100` y `03b70100` en
  `400bd0ea`/`400bd144`), unos 25 MB/s de datos: los datos en sí son unos 80 µs
  por página; lo caro era el coste fijo de cada orden.

## Qué cambia el core 2.16.0

1. **Lectura anticipada de 64 KiB** (`boot_read` en `sample-pool.c`). Una
   ventana de hasta 128 sectores, alineada a 16 bytes para que el DMA escriba
   directamente en ella, que nunca pasa de los sectores del propio sample.
   Las páginas stock y HZFS se sirven de la ventana; solo cuando una página
   sale de ella se lee la siguiente. 64 samples de 5 s: **576 órdenes en vez de
   unas 15 000** (64 cabeceras y 8 ventanas por sample), y sin bytes repetidos.
   Si una lectura de ventana falla, esa página se lee como antes y el resto del
   arranque vuelve al camino página a página; sin memoria para la ventana
   (64 KiB del heap, solo durante el arranque) todo es como antes. La ventana
   se libera con el resto del scratch en `40083026`.
2. **Preparar la página siguiente tras el kick** (`core_pool_kick` en
   `4008302e`, `core_pool_prefetch`). Justo después de dar el kick de la
   página *n*, mientras AUDIO la copia y levanta su interrupción, la tarea ya
   genera la página *n + 1* (lectura, CRC, forma de onda, copia). Cuando llega
   el semáforo, `core_pool_map` encuentra la página en la caché de reintento que
   ya existía y solo queda copiarla al buzón. Solo páginas stock y HZFS: las
   del banco ya están en RAM y las del servicio se construyen una vez, al final.
3. Ningún byte que recibe AUDIO cambia, ni el orden de las páginas, ni los
   índices, ni el protocolo, ni el código de AUDIO.

Estimación (no medida): por página se pasa de «orden eMMC + datos + CPU +
buzón × 2 + IRQ» a «buzón + máx(CPU, copia de AUDIO + IRQ)», con la lectura de
cada ventana repartida entre 32 páginas. Esperamos un arranque de samples
**del orden de 2× a 3× más rápido**; la cifra real depende de la latencia de
la eMMC de cada unidad.

### El margen de descompresión

El MAIN empaquetado se descomprime sobre sí mismo y el builder exige 4096
bytes de margen. El core residente va al final de la imagen, donde el margen
es ≈ base de staging + tamaño comprimido − tamaño de la imagen: cada byte de
código nuevo lo gasta (2.15.0 tenía 4161). Quitar bytes incompresibles lo
empeora (probado: usar la tabla CRC del firmware, `40247ef0`, lo bajaba a
3938); quitar ceros lo mejora. `pool_audio.py` ya no guarda en el core los ceros
con los que acaba el código del servicio del pool (su `.bss`, 604 bytes): la
copia de arranque empieza a cero. Margen de 2.16.0: **4622 bytes**.

## Comprobaciones

- `tests/test_st_pool.c`: los 64 slots llenos y una mezcla de longitudes, en
  tres modos (lectura anticipada con preparación tras el kick, ventanas que
  fallan, sin ventana): los mismos bytes en las 15 001 páginas, 512 lecturas en
  el primer modo; una página HZFS preparada no se vuelve a leer.
- `tests/test_st_stock_stream_emu.py`: ejecuta en Unicorn el bucle emisor
  nativo con el gancho nuevo, el receptor y el analizador nativo de AUDIO;
  todos los bytes, una preparación por kick, la ventana liberada una vez.
- `tests/test_st_common_hooks.py`: el sitio `4008302e` y el cuerpo del gancho.

Medida en el aparato (mismo proyecto): la barra de samples pasa de **15 s con
2.15.0 a 11 s con 2.16.0**.

## Antes del logo animado: la carga del banco SMZ4

Entre el logo de Elektron y el logo animado, el core trabaja en el sitio de
arranque `4008271e` (`core_storage_boot`): monta HZFS (`core_hzfs_startup`:
dos copias del catálogo, unos pocos KiB) y carga el banco
(`core_machine_load`). El banco completo de prueba ocupa 2.620.912 bytes
(833.340 de MAIN, 1.742.656 de AUDIO, 11.161 reubicaciones).

Hasta 2.15 la carga hacía, en este orden:

1. **Validación completa desde la eMMC** (`core_smz_validate` con `disk_read`,
   una caché de una sola ventana de 4 KiB). El analizador salta sin parar entre
   la tabla de reubicaciones (búsquedas binarias de `relocated()` e
   `immutable()`) y los textos de la imagen, leídos byte a byte: cada salto
   vacía la caché. Ejecutado en Unicorn sobre el banco real:
   **29.458 lecturas de 4 KiB (~120 MB) y 103 millones de instrucciones**.
   Con el coste por orden que dejó ver la barra de samples (unos 0,28 ms) y
   ~25 MB/s, son del orden de **10 s**.
2. Lectura del fichero entero a RAM en trozos de 64 KiB (41 órdenes, ~0,1 s).
3. **Segunda validación completa**, ahora en RAM: 95 millones de
   instrucciones (dos Adler-32 que reducían en cada byte, sobre 4,4 MB, y
   copias de 512 bytes a través del puntero a función del lector).

La primera validación no protegía nada que no proteja la segunda: lo que se
ejecuta es la copia en RAM, y es esa la que se valida antes de tocar ningún
puntero. Core 2.16.0:

- Antes de reservar memoria solo mira la cabecera de 80 bytes (magia, versión,
  contrato, ABI, tamaño igual al registrado, función de pool); lo que falle ahí
  no reserva nada, como antes.
- Lee el fichero en trozos de 64 KiB y lo valida **una vez, en RAM**, con
  todas las comprobaciones de siempre. Si falla, libera el fichero y la reserva
  de 512 KiB y prueba el banco de respaldo, como antes.
- `core_smz_validate` suma en el sitio un fichero en RAM (sin copias), y
  `core_smz_adler` reduce cada 5552 bytes como zlib (idéntico bit a bit; se
  comprueba contra la versión anterior en `tests/test_core_st_smz.c`, también
  en el límite de desbordamiento). La validación baja de 95 a 28 millones de
  instrucciones.

Resultado: de ~29.500 órdenes eMMC a **42** (cabecera + 41 trozos) y de ~200 a
~28 millones de instrucciones. El resto de lo que se ve entre los dos logos es
del sistema nativo (el bootloader descomprime MAIN, arranque de AUDIO y del
FPGA) y no cambia.

## Anatomía de una página y qué se puede tocar con seguridad

Leído del desensamblado de los dos lados:

| Paso | Dónde | Coste |
|---|---|---|
| copia de 2 KiB a `10000800` | MAIN, tarea (`memcpy` `4011613c`, bloques de 16 bytes; pasa por `core_meta_copy`, que avisa a los módulos de cada copia) | bus FlexBus de 16 bits con un ciclo de espera (`CSCR 00100780`, sin ráfagas): 1024 accesos |
| índice, contador, barra, *kick* (GPIO `ec094018`/`ec094024`) | MAIN, tarea | pocos µs |
| preparación de la página siguiente (2.16) | MAIN, tarea, mientras AUDIO copia | cada 32 páginas una lectura eMMC de 64 KiB (~2,6 ms a ~25 MB/s); el resto, copias y formas de onda |
| espera del *kick*; copia de 2 KiB desde su ventana (`400010e4`, bloques de 16 bytes) | AUDIO, bucle de arranque (`40000f8e`–`40000fd4`) | otros 1024 accesos de 16 bits |
| interrupción a MAIN (`40000b20` → `4000090e`, GPIO) y espera | AUDIO | pocos µs |
| estado 3 de `40083034`: da el semáforo (`40001804`) | MAIN, interrupción | la latencia del planificador hasta la tarea emisora |

Las dos copias ya mueven bloques de 16 bytes con origen y destino alineados, y
no pueden solaparse porque comparten la única ventana de 2 KiB del FPGA.
Opciones, de más a menos segura:

1. **Copiar al buzón sin pasar por `core_meta_copy`** (el aviso a los módulos
   no tiene sentido para el buzón): unos cientos de instrucciones por página.
   Seguro, ganancia pequeña.
2. **Una tarea lectora** que llene las ventanas de 64 KiB mientras la emisora
   atiende a AUDIO: hoy AUDIO espera ~2,6 ms cada 32 páginas (~80 µs por
   página de media). Segura si se hace bien (otra tarea nativa, dos
   semáforos), más compleja.
3. **Ráfagas o menos ciclos de espera en el FlexBus, páginas mayores o dos
   ventanas**: dependen de la temporización y la memoria del FPGA, que no
   conocemos. No son seguras.

Para decidir sin adivinar, core 2.16.0 mide el envío: `/mod-status` palabras
29..31 (ticks del temporizador de MAIN `fc07000c` desde la primera página
hasta el último *kick*, ticks propios de la tarea emisora en ese tramo, y
páginas). `python -m elekloader.sdk.syntakt.mods status` lo imprime como
"Boot transfer". Si el tiempo propio de MAIN domina, conviene 1 y 2; si domina
la espera por AUDIO, el límite es el bus y la vuelta de AUDIO, y lo que queda
es la latencia de la interrupción y el planificador.

## Siguientes pasos posibles

- **Lectura en paralelo con el buzón.** La eMMC trabaja por DMA y la tarea solo
  espera semáforos: una tarea lectora propia que llenara un anillo de ventanas
  mientras la emisora atiende a AUDIO ocultaría también el tiempo de datos de la
  eMMC (~80 µs por página). Más complejo (crear una tarea nativa, dos
  semáforos); conviene medir primero cuánto queda.
- **CRC más rápido en el arranque** (slicing-by-4 con tablas en el heap
  durante el arranque) si las páginas HZFS siguen limitadas por CPU.
- **El lado de AUDIO** (copia de 2 KiB por página, fija en su receptor de
  arranque) no se ha tocado: cambiarlo exige parchear el arranque de AUDIO.
