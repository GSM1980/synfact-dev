[Synfact docs](README.md) › MAIN CPU opportunities

# Dónde se puede recortar todavía la CPU de MAIN

Análisis de 2026-12-06, sobre el sistema **real**: core 2.12.1 y el banco
normal completo (samplers, FM TONE, DIGIMONO, MD KIT, SP WAVETBL, Playhead,
Recorder, LFO3, ARP, POLY, System info, Sample Manager, Chorus, COMP, kitload,
mix-fast, icache-lock, modulation-skip), proyecto por defecto en PLAY. Ya
estaban hechos el modulation skip, el bloqueo de I-cache (icache-lock) y los
kernels de mezcla rápidos (mix-fast 0.1). La pregunta era qué más se puede
quitar, por poco que sea, **sin cambiar el resultado** (bit a bit).

Lo que gana y es exacto ya está hecho: core 2.12.2 y modulation-skip 1.2.7,
y core 2.12.3 (abajo, "Lo implementado"). El resto de la página dice qué queda y por qué no
se ha hecho.

Todo son estimaciones del emulador con el modelo de
[STOCK-MAIN-CPU-PROFILE.md](STOCK-MAIN-CPU-PROFILE.md) (**ciclos ≈ 0,85 ×
instrucciones + 40 × fallos de caché**, 166.667 ciclos por bloque). Solo la
comparación en la unidad da el número real. La experiencia del icache-lock
(el modelo predijo unos 5 puntos y la unidad dio 1-2) sugiere que un fallo
real cuesta menos de 40 ciclos: las cifras de fallos de abajo son un techo.

## Método

[tools/stock-profile/REAL-SYSTEM-PROFILE.md](../tools/stock-profile/REAL-SYSTEM-PROFILE.md):
la tarjeta con el banco, una instantánea en PLAY y 300 M instrucciones
perfiladas sin JIT con el modelo de caché (36.000 bloques de audio).

**Dos correcciones del perfilador.** El parche XPROF solo contaba el código
que pasa por el compilador de bloques del emulador. El core (`0x46…`) y el
banco (DDR) quedan fuera de esa ventana y se ejecutan instrucción a
instrucción, así que no aparecían en el perfil. De ahí salió la conclusión
anterior de que "los mods no son fuente de fallos". Además, en ese camino las
palabras de instrucción se leían como datos: contaban fallos D (el doble de
los reales) en vez de fallos I. El parche corrige las dos cosas. Con él, MAIN
queda en **77,0 %** en el modelo (128.255 ciclos por bloque): stock 112.049,
banco 10.923 (de ellos 7.900 los kernels de mix-fast), core 5.283.

Para el coste por función, `report.py rank` no sirve en el core ni en el banco:
atribuye el código al que se entra con `jmp` (los kernels de mix-fast, las
colas que vuelven a stock) a quien llamó. Hay que pasar las líneas
`self`/`selfm` del perfil por los `nm` del core (`.run` en 0x46000000) y del
banco (su base es donde cae `mixfast_k8`).

Para comparar dos variantes hay que usar **el mismo banco** (o deshacer el
cambio con `--poke16`/`--poke` en el lado A). Dos bancos con distinta
disposición se mueven ±0,5 % solo porque las líneas de código caen en otros
conjuntos de la caché.

## Lo implementado (exacto)

Medido paso a paso, cada paso con el mismo banco que el anterior salvo el
módulo que cambia:

| cambio | qué quita | ciclos/bloque (modelo) |
|---|---|---:|
| core 2.12.2: el rechazo del emisor de parámetros se hace en el ensamblador de `core_machine_frame_tail`, antes de llamar a C, con el estado del emisor en un registro contiguo (`core_machine_sender`); y `core_machine_raw` / `_length` no llaman a `core_machine_present` cuando el tipo tiene el bit 6 a cero (0..63 o −128..−65: nunca una máquina presente) | la llamada a `core_machine_snapshot` → `publish_block` en cada bloque sin máquina extendida activa, y 20 llamadas por bloque a `core_machine_present` | −1.294 |
| modulation-skip 1.2.7: el estado que lee la entrada de ceros es un registro de 40 bytes leído con un registro base, y la proyección va en línea en vez de llamar a `modulation_skip_project_all` | una llamada y unas líneas de código | −80 |
| core 2.12.2: los caminos calientes de `core_machine_raw`/`_length`, `core_native_type`/`_src_type` y `core_audio_idle_begin` caen hacia delante; el código frío va detrás | líneas de I-cache | −84 |
| **total** | | **128.255 → 126.797 (−1.458; 77,0 % → 76,1 %)** |
| core 2.12.3: los puentes de PUBLISH y de los dos cursores de TYPE se desenlazan mientras nadie quiere la operación (el core vuelve a escribir los bytes de stock en el sitio y enlaza el puente de nuevo cuando alguien la pide) | tres `jmp` al core que solo reproducían los bytes de stock, en cada bloque | −383 |

Los dos últimos pasos están dentro del ruido de disposición de un banco
distinto (±0,5 %), pero por función bajan donde deben: la entrada de ceros
de modulation-skip pasa de 1.076 a 946 ciclos, el pegamento del core de 4.119
a 3.999.

Cómo se comprobó que el resultado es el mismo:

- `tests/test_st_machine_frame_tail_emu.py` ejecuta en Unicorn la cola de
  marco enlazada: cada rechazo (sin máquina extendida, emisor inactivo,
  compuerta 43bdd824 cerrada, ningún tipo con el bit 6) reinicia el emisor
  como lo hacía el rechazo en C y cuenta el bloque; un bloque aceptado llama
  al snapshot con D3; A0 sale con el puntero nativo y nada más cambia. El
  test de host `test_st_parameters.c` pasa sus bloques con la compuerta
  cerrada por el mismo contrato. La única diferencia observable es de
  telemetría: un bloque rechazado ya no suma tiempo del emisor
  (`machine_telemetry[1]`); el contador de bloques (`[0]`, el reloj de ARP)
  sigue igual.
- Las reordenaciones y la entrada de modulation-skip se compararon en Unicorn
  con la versión anterior sobre estados aleatorios (7.500 y 40.000
  ejecuciones): misma salida, registros, flags, pila viva, memoria y
  llamadas. `test_st_modulation_skip_cfbench.py` sigue agotando las 65.536
  entradas de la proyección.

**Core 2.12.3, los puentes ociosos.** Los puentes de PUBLISH (`0x400a4b56`) y
de los dos cursores de TYPE (`0x400a4c46`, `0x400a4d0e`) solo observan: con su
byte de interés a 0 reproducen los 8 bytes de stock y vuelven. El core los
desenlaza (escribe los bytes de stock en el sitio) mientras el byte es 0 y los
enlaza otra vez en cuanto un suscriptor lo pide: al arrancar
(`core_native_initialize`), con la API 5 (`core_native_interest_set`) y en el
bind, con `core_event_publish` (IRQ enmascaradas, D-cache volcada, I-cache
invalidada) y solo si un sitio cambia. Se ejecutan las mismas instrucciones
de stock en los dos casos. El fichero sigue llevando los puentes enlazados.
Para que quepa, `modules.c` se compila para tamaño (`cold.h`) salvo
`core_event_view`: quedan 612 bytes libres en la reserva residente (antes 20).
`tests/test_st_native_hooks_emu.py` comprueba los sitios tras cada camino.
Medido: con `--poke` de los bytes de stock sobre 2.12.2, −383 ciclos, solo en
los tres puentes; con la compilación 2.12.3, los tres puentes pasan a 0
(−368) y el total del modelo baja a 125.725 (75,4 %), pero unos −700 de esa
bajada son la nueva disposición del core en la caché (`core_track_send_table`
−304, stock −557): ruido de disposición, que en la unidad puede ir en
cualquier sentido.

No se pueden desenlazar igual `core_native_modulation`/`_lfo` (miran primero
`core_audio_idle_active`, estado por bloque) ni `core_render_out` (lleva la
contabilidad del reloj de MAIN).

Que el modelo diga −1,0 punto no quiere decir eso en la unidad: casi todo es
fallos de caché, que allí cuestan menos. La comparación en la unidad (core
2.12.1 contra 2.12.2 con el mismo banco salvo modulation-skip) es la medida.

## Reparto por bloque (core 2.12.1)

Árbol bajo la rutina de bloque `400a38ce`; las filas de stock no dependen de
las correcciones del perfilador:

| qué | % de MAIN | instr/bloque | fallos I | fallos D |
|---|---:|---:|---:|---:|
| mezclador (`core_main_mix` → stock `4008f242`), con FX y kernels | 38,5 | 29.431 | 520 | 159 |
| · reverb (`core_reverb_in` → `40096eb4`) | 8,6 | 8.246 | 100 | 17 |
| · delay (`core_delay_in` → `40096908`) | 3,6 | 2.722 | 55 | 10 |
| suavizador de parámetros `400979ca` | 6,2 | 7.748 | 32 | 13 |
| `4009f1be` | 5,8 | 2.147 | 106 | 44 |
| LFO `4011942a` | 5,5 | 3.798 | 53 | 54 |
| `40090442` | 5,5 | 1.391 | 125 | 32 |
| `4008ec34` | 4,4 | 2.603 | 85 | 7 |

### El pegamento del core: 3,2 % de MAIN en 2.12.1, 2,4 % en 2.12.2

Pocas instrucciones, pero cada función y cada variable está en su propia línea
de caché, y el DSP de stock las expulsa entre bloque y bloque.

| función del core | 2.12.1 | 2.12.2 | instr | fallos I | fallos D |
|---|---:|---:|---:|---:|---:|
| `core_track_send_table` (escribe `core_track_sends` para Chorus) | 714 | 660 | 136 | 5 | 9 |
| `publish_block` + `core_machine_snapshot` + `core_machine_present` | 1.077 | 0 | | | |
| `core_render_out_table` | 294 | 321 | 13 | 5 | 3 |
| `core_machine_frame_tail` | 172 | 275 | 24 | 6 | 0 |
| `core_fx_cv_table` | 232 | 272 | 31 | 6 | 0 |
| `core_machine_raw` / `_length` | 525 | 246 | 100 | 4 | 0 |
| `core_native_type` / `_src_type` | 362 | 242 | 96 | 4 | 0 |
| `st_pool_preview_mix` | 173 | 173 | 9 | 4 | 0 |
| el resto (tablas de eventos, `core_native_*`, `core_meta_copy`) | ~1.700 | ~1.800 | | | |
| **total** | **5.283** | **3.999** | | | |

### Los suscriptores del banco por bloque

Las listas de eventos (en el heap, apuntadas por el operando del `lea` de cada
stub del core) contienen, con el banco normal:

| evento | suscriptores |
|---|---|
| `ev_render_in` | `receive` (stereo), `arp_frame` (ARP), `poly_frame` (POLY) |
| `ev_main_mix` | `st_pool_preview_mix` (core), `main_mix` (stereo), `recorder_audio` (Recorder), `chorus_master_return` (Chorus) |
| `ev_track_send` | `chorus_sends` (Chorus) |
| `ev_delay_in` | `delay_in` (stereo), `chorus_before_delay` (Chorus) |
| `ev_reverb_in` | `reverb_in` (stereo), `chorus_before_reverb` (Chorus) |

En el proyecto por defecto ninguno hace trabajo útil (sin pistas estéreo, sin
grabación, Chorus sin envío, sin ARP ni POLY activos), pero todos se llaman
cada bloque.

### Techo medido: sin llamar a los suscriptores ociosos, −2,8 puntos

Con la misma instantánea y el mismo banco, vaciando las cinco listas por bloque
con `--poke` (la primera palabra de cada lista a 0, que es lo que ve el stub
del core cuando no hay nadie suscrito): **128.255 → 123.547 ciclos por bloque
(77,0 % → 74,1 %)**. Reparto:

| de dónde sale | ciclos/bloque |
|---|---:|
| stereo de los samplers (`receive`, `main_mix`, `delay_in`, `reverb_in` y su estado) | 1.300 |
| POLY (`poly_frame` → `poly_sync`) | 470 |
| Recorder (`recorder_audio`) | 220 |
| vista previa del pool del core (`st_pool_preview_mix`) | 170 |
| ARP (`arp_frame`) | 170 |
| Chorus (sus ganchos y la tabla `core_track_sends`) | 120 + parte del core |
| los stubs de despacho del core | 850 |
| stock: menos expulsiones de datos y código del DSP | 1.340 |

Es un techo, no una propuesta exacta: ver abajo por qué casi nada de él se
puede quitar sin cambiar el resultado.

## Lo que no gana o no es exacto

**Reescribir código de stock que corre una vez por bloque pierde.** Dos
pruebas exactas (XDIFF sin diferencias), medidas con el mismo banco y el
cambio deshecho por `--poke16` en el lado A:

| cambio | instrucciones | resultado en el modelo |
|---|---|---|
| bucle del suavizador `400979ca` desenrollado y `bzero` rápido, juntos | 8.127 → 7.007 por llamada; 225 → 93 de media | peor |
| copia de cola del suavizador (0x64c bytes, `jsr memcpy` en `40097a38`) con MOVEM de 40 bytes | −600 por bloque | +191 ciclos (peor) |

Con unos 22 KB de código caliente y 8 KB de I-cache, el código nuevo que corre
una vez por bloque cuesta más en fallos de lo que ahorra, salvo que quite
cientos de instrucciones por línea añadida. Eso descarta la microoptimización
de los bucles DSP de stock (reverb, delay, mezclador, LFO), que ya son EMAC
bien planificado.

**Dar de baja a los suscriptores ociosos**, revisado módulo a módulo para
que sea exacto:

- Stereo (samplers): `receive` y los demás leen estado que cambia en el mismo
  bloque (las pistas estéreo se activan desde AUDIO), y la ventana AUDIO no
  deja comprobarlo sin la llamada. No es exacto sin rediseñar el transporte.
- POLY: `poly_sync` compara datos de stock cada bloque para detectar el
  cambio; saltarlo cambia cuándo lo ve.
- Recorder: su reloj de muestras (`sam_clock`) avanza en la llamada; un
  bloque saltado lo desplaza.
- ARP, la vista previa del pool y parte de Chorus sí se pueden apagar
  exactamente, pero suman 300-500 ciclos y piden una API nueva del core (alta
  y baja por bloque) y una versión de cada módulo. No compensa ahora; queda
  anotado.

**Otros:**

- Reverb/delay dormidos cuando no se usan (hasta unos 12 puntos): la cola
  residual se corta, la salida no es idéntica. Es decisión del usuario.
- Saltar filas del suavizador: necesita unos 3,7 KB de SRAM que no hay, o
  enganchar a todos los escritores de parámetros.
- LFO con profundidad 0: el RNG y la fase hacen difícil que sea exacto.
- Juntar todo el código caliente del core en unas pocas líneas: el código
  por bloque del core son unos 844 bytes repartidos en 70 líneas; juntos
  serían unas 53. Pero parte está en `mods/core/core.s` (compartido con
  elekloader) y el resto en una docena de ficheros; moverlo todo es un cambio
  grande para unos 15 fallos por bloque. Se hizo la parte barata (los caminos
  calientes de cada rutina, contiguos).
- Las pruebas con el core 2.12.1 favorecían la tabla original. Las tablas de
  [ICACHE LOCK 0.2.1](../mods/icache-lock-st/README.md#full-bank-profiles-021)
  se ajustaron al banco completo y a los planes SRAM del core 2.17.1.
- Llevar modulation-skip, icache-lock y mix-fast al core (ampliando la reserva
  residente): no gana. El core y el banco están en la misma DDR con las mismas
  cachés, así que el sitio no cambia el coste. Los kernels de mix-fast se
  alcanzan con un `jmp` directo desde el sitio de stock, sin pegamento que
  quitar. icache-lock no cuesta nada por bloque (reaplica el bloqueo cada 30
  ticks de UI); recalcular sus 256 líneas con el perfil del sistema real da
  270 fallos por bloque contra 267. Fundir la entrada de modulation-skip con
  `core_native_modulation` ahorraría unos 150-200 ciclos a cambio de una
  versión del core, del banco y de su API; no se ha hecho. Ampliar la reserva
  toca la ventana fijada en `elekloader/devices/syntakt.py`, `js/` y sus
  tests, y el contenedor flash solo tiene unos 22,6 KB de margen.
