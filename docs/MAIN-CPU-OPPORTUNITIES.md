[Synfact docs](README.md) › MAIN CPU opportunities

# Dónde se puede recortar todavía la CPU de MAIN

Análisis de 2026-12-06, sobre el sistema **real**: core 2.12.1 y el banco
normal completo (samplers, FM TONE, DIGIMONO, MD KIT, SP WAVETBL, Playhead,
Recorder, LFO3, ARP, POLY, System info, Sample Manager, Chorus, COMP, kitload,
mix-fast, icache-lock, modulation-skip), proyecto por defecto en PLAY. Ya
estaban hechos el modulation skip, el bloqueo de I-cache (icache-lock) y los
kernels de mezcla rápidos (mix-fast 0.1). La pregunta era qué más se puede
quitar, por poco que sea.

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

**Corrección del perfilador.** El parche XPROF solo contaba el código que pasa
por el compilador de bloques del emulador. El core (`0x46…`) y el banco (DDR)
quedan fuera de esa ventana y se ejecutan instrucción a instrucción, así que
no aparecían en el perfil. De ahí salió la conclusión anterior de que "los
mods no son fuente de fallos". El parche ahora cuenta también ese camino; con
él, MAIN queda en **85,0 %** en el modelo, del que el core y el banco son
unos 8-9 puntos.

Para comparar dos variantes hay que usar **el mismo banco** y deshacer el
cambio con `--poke16`/`--poke` en el lado A. Dos bancos con distinta
disposición se mueven ±0,5 % solo porque las líneas de código caen en otros
conjuntos de la caché.

## Reparto por bloque

Árbol bajo la rutina de bloque `400a38ce` (81,2 % del total; el resto son
otras interrupciones y tareas):

| qué | % de MAIN | instr/bloque | fallos I | fallos D |
|---|---:|---:|---:|---:|
| mezclador (`core_main_mix` → stock `4008f242`), con FX y kernels | 38,5 | 29.431 | 520 | 159 |
| · reverb (`core_reverb_in` → `40096eb4`) | 8,6 | 8.246 | 100 | 17 |
| · delay (`core_delay_in` → `40096908`) | 3,6 | 2.722 | 55 | 10 |
| suavizador de parámetros `400979ca` (con la copia de cola de la prueba de abajo; 8.127 instr en stock) | 6,2 | 7.748 | 32 | 13 |
| `4009f1be` | 5,8 | 2.147 | 106 | 44 |
| LFO `4011942a` | 5,5 | 3.798 | 53 | 54 |
| `40090442` | 5,5 | 1.391 | 125 | 32 |
| `4008ec34` | 4,4 | 2.603 | 85 | 7 |
| `40095e1c` | 3,2 | 718 | 75 | 16 |
| `40096360` | 2,7 | 2.460 | 32 | 8 |
| `4009b73c` | 2,3 | 1.064 | 48 | 7 |
| modulation skip (`modulation_skip_zero_decide`) | 1,4 | 289 | 19 | 23 |

### El pegamento del core: 5,2 % de MAIN

Todo el código del core que corre en el bloque suma unos **8.650 ciclos por
bloque**, casi todo en fallos: pocas instrucciones, pero cada función y cada
variable está en su propia línea de caché, y el DSP de stock las expulsa entre
bloque y bloque.

| función del core | ciclos/bloque | instr | fallos I | fallos D |
|---|---:|---:|---:|---:|
| `core_track_send_table` | 1.124 | 136 | 6 | 19 |
| `core_render_out_table` | 689 | 13 | 5 | 12 |
| `publish_block` | 685 | 26 | 9 | 8 |
| `core_machine_present` | 582 | 260 | 4 | 5 |
| `core_machine_raw` | 522 | 144 | 5 | 5 |
| `core_machine_snapshot` | 456 | 19 | 5 | 6 |
| `core_machine_frame_tail` | 339 | 12 | 4 | 4 |
| `st_pool_preview_mix` | 336 | 9 | 3 | 5 |
| `core_fx_cv_table` | 333 | 31 | 5 | 3 |
| `core_render_in` | 330 | 9 | 4 | 4 |
| `core_machine_length` | 322 | 96 | 3 | 3 |
| `core_native_type` / `_src_type` | 512 | 96 | 6 | 5 |
| `core_reverb_in_table` / `core_delay_in_table` / `core_main_mix_table` / `core_render_in_table` | 790 | 90 | 9 | 9 |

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
cada bloque. Cada llamada ociosa cuesta pocas instrucciones y unos 4-8 fallos
I más 5-14 fallos D: entre 200 y 900 ciclos. Por ejemplo, `main_mix` del
estéreo: 32 instrucciones, 11 fallos I y 14 D, 0,8 % de MAIN.

### Techo medido: sin llamar a los suscriptores ociosos, −4,8 puntos

Con la misma instantánea y el mismo banco, vaciando las cinco listas por bloque
con `--poke` (la primera palabra de cada lista a 0, que es lo que ve el stub
del core cuando no hay nadie suscrito): **85,1 % → 80,3 %**, −7.990 ciclos por
bloque en el modelo. Reparto:

| de dónde sale | ciclos/bloque |
|---|---:|
| stereo de los samplers (`receive`, `main_mix`, `delay_in`, `reverb_in` y su estado) | 2.170 |
| Chorus (sus cuatro ganchos y la tabla `core_track_sends` de 196 bytes que el core escribe solo porque Chorus está suscrito) | 1.200 |
| POLY (`poly_frame` → `poly_sync`) | 790 |
| Recorder (`recorder_audio`) | 460 |
| vista previa del pool del core (`st_pool_preview_mix`) | 340 |
| ARP (`arp_frame`) | 270 |
| los stubs de despacho del core | 350 |
| stock: menos expulsiones de datos y código del DSP (por ejemplo, el LFO baja de 30,7 a 25,5 fallos D) | 1.900 |

Es un techo para el proyecto por defecto: con una pista estéreo, una
grabación, el Chorus enviando o un grupo de ARP/POLY, ese módulo trabaja y su
coste se queda. Y si un fallo real cuesta menos de 40 ciclos, en la unidad
serán menos puntos (la experiencia del icache-lock apunta a la mitad o menos).

## Lo que se probó y no gana

Dos pruebas de reescrituras **exactas** de código stock (XDIFF sin diferencias), medidas
con el mismo banco y el cambio deshecho por `--poke16` en el lado A:

| cambio | instrucciones | resultado en el modelo |
|---|---|---|
| bucle del suavizador `400979ca` desenrollado y `bzero` rápido, juntos | 8.127 → 7.007 por llamada; 225 → 93 de media | 85,4 % → 85,7 % (peor) |
| copia de cola del suavizador (0x64c bytes, `jsr memcpy` en `40097a38`) con MOVEM de 40 bytes | −600 por bloque | 141.629 → 141.820 ciclos (peor, +191) |

La copia de cola ahorra unos 510 ciclos en instrucciones, pero sus 5 líneas de
código nuevas fallan cada bloque y desplazan datos de otros (más fallos D en
`400a1b30`, en el banco y en el core). **Con 22 KB de código caliente y 8 KB de
I-cache, el código nuevo que corre una vez por bloque cuesta más en fallos de
lo que ahorra**, salvo que quite cientos de instrucciones por línea añadida.
Eso descarta casi toda la microoptimización de los bucles DSP de stock
(reverb, delay, mezclador, LFO), que ya son EMAC bien planificado. Ninguno se
ha quedado en la rama.

## Oportunidades, por orden

1. **No llamar a los suscriptores ociosos** (exacto). Cada módulo sabe cuándo
   no tiene trabajo (sin pista estéreo, sin grabar, Chorus sin envío, ARP/POLY
   sin grupos). Una API del core para que un módulo se dé de baja y de alta
   de un evento por bloque (o una máscara de actividad que el stub compruebe
   con un solo `tst`) quitaría la llamada entera. Techo medido arriba: hasta
   4,8 puntos en el modelo con el proyecto por defecto. Pide un cambio del
   core (API nueva) y de cada módulo afectado: stereo/samplers, Recorder,
   Chorus, ARP, POLY. Los módulos deben volver a darse de alta
   desde el hilo de tareas antes de que haga falta su primer bloque.
2. **Compactar los datos calientes del core** (exacto). La mayoría de los
   fallos del pegamento son de datos dispersos: `core_track_sends` (13 líneas
   escritas por bloque solo porque Chorus está suscrito), `core_clock`, las
   cabeceras de las listas, el estado de `core_machine_*`. Juntar lo que se
   toca en cada bloque en 2-3 líneas contiguas y escribir `core_track_sends`
   solo cuando algún suscriptor lo va a leer (Chorus activo) recortaría del
   orden de 30-50 fallos D por bloque: 1-1,2 puntos en el modelo, solo en el
   core. Lo mismo para el código: los stubs por bloque del core juntos en
   unas pocas líneas.
3. **Modulation skip más barato** (exacto). `modulation_skip_zero_decide`
   cuesta 1,4 % por sí mismo (289 instrucciones, 19 fallos I, 23 D). Vale la
   pena mirar si la decisión puede cachearse por bloque (no cambia mientras
   no cambia el kit o un parámetro) en vez de recorrerse entera.
4. **Reverb/delay dormidos cuando no se usan** (no exacto). La reverb es el
   8,6 % y el delay el 3,6 %. Si ninguna pista envía y la cola ya ha caído por
   debajo del ruido, saltarlos ahorraría hasta unos 12 puntos, pero la salida
   no es idéntica bit a bit (la cola residual se corta). Es decisión del
   usuario.
5. **Saltar filas del suavizador** (exacto, caro). Del orden de 2-3 puntos si
   se suavizan solo las filas que cambian, pero necesita unos 3,7 KB de SRAM
   que ya no hay, o enganchar a todos los escritores de parámetros.
6. **LFO con profundidad 0**: difícil de hacer exacto (estado del RNG y fase).

## Qué no merece la pena

- Reescribir bucles DSP de stock que corren una vez por bloque: el código
  nuevo cuesta más fallos de I-cache que las instrucciones que ahorra (medido
  con el suavizador y `bzero`).
- Otro conjunto de bloqueo de I-cache: el actual ya es el mejor.
- Comparar bancos distintos en el emulador sin deshacer el cambio con pokes:
  el ruido de disposición (±0,5 %) es mayor que la mayoría de ganancias.
