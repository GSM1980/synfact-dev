# Caché y SRAM de AUDIO para MD y SY MnM

La base examinada incluye Synfact OS 1.42, core 2.9.3, MD 0.3 y SY MnM 0.8.2 en
`68bac0d`. CPU AUDIO es el segundo MCF54415. Su caché, registros de control
y SRAM son independientes de MAIN.

## Bloqueo de instrucciones

Se puede usar el mismo mecanismo que en MAIN. La sección 7 de OS 1.42
escribe `CACR = 0xa50ce100` en `0x400010d0` y `ACR0 = 0x4007e020` en
`0x400010da`. La tabla de MAIN, su comprobación del DMA y el tick de UI
pertenecen a MAIN. En el ColdFire, `INTOUCH` puede precargar dos líneas de
16 bytes por cada uno de los 128 conjuntos. `IHLCK` reserva las dos primeras
vías globalmente, hasta 4 KiB de líneas precargadas y 4 KiB para todo lo
demás, aunque queden huecos en la mitad bloqueada. [NXP, capítulo 6][nxp].

Ya hubo un ensayo en la unidad con MD 0.39. Invalidaba, ejecutaba un render
de MD para llenar las vías iniciales y después las bloqueaba. Con PI-RC
solo y con los proyectos pesados probados, el usuario observó prácticamente
la misma lectura que en 0.38. La sonda se retiró. El modelo de voz aislada
había sugerido un ahorro cercano a un tercio al bloquear media I y media D.
En otro A/B de la misma investigación, mezclar voces stock distintas
costó más que la suma de sus medidas aisladas. Véase el
[registro de MD](../mods/md-st/WORK.md).

| Variante | Juicio para AUDIO |
|---|---|
| I fija con las primeras líneas de una voz | Ya se probó con MD. Sus líneas de entrada y preparación compiten por la reserva con los bucles que de verdad fallan. |
| I fija con perfil de todo el IRQ | Primera variante plausible. Elegir por fallos por conjunto en pistas mezcladas, incluyendo stock y banco. Validar con proyectos distintos al usado para seleccionar. Mantener el modo desbloqueado para A/B. |
| I fija solo para MD/MnM | Sirve como comparación. Puede desplazar código común incluso si reduce los fallos aislados. |
| I por familia o mezcla activa | Técnicamente posible mediante tablas generadas junto con el banco. El refresco vacía también líneas útiles y tiene un coste en el bloque de cambio. Medir peor bloque y frecuencia de cambios antes de considerar activar con histéresis. |
| Solo D o I+D | `DHLCK` reserva otras dos vías, en D. Solo merece replay con tablas de lectura inmutables. PCM, estado, pila y tráfico compartido compiten por las dos vías restantes. Una variante real necesita modelar el writeback y la coherencia con DMA. |
| Fases de enlace y tamaño de código en DDR | El índice de conjunto usa los bits 10:4. Ensayar cambios de fase de 16 bytes con el ELF real, agrupación de bucles y separación de inicialización. Es reversible y retiene las cuatro vías. Ya se usa una afinación de fases en FM TONE. |

En AUDIO, el contexto principal espera en `0x4000106e`. El audio corre en
una IRQ de bloques de 32 cuadros a 48 kHz, con un presupuesto de unos
166.667 ciclos. Un prototipo fijo debe instalarse tras validar el banco
SMA3, con direcciones del enlace final de AUDIO, dentro del ciclo de
instalación del banco y antes de publicar la variante. Verificar el orden
con `audio_machine_install`, el arranque nativo y cualquier
`cpushl %bc` del estéreo. La ruta DDR sigue disponible si falla la
validación. El coste de precarga importa si hay que precargar
cientos de líneas dentro de un bloque periódico. La versión 0.1 de MAIN
ya mostró clics cuando retrasaba su IRQ.

Con System Info, el build base ocupa 1.440 de 1.440 bytes en la reserva
principal de servicios AUDIO y 236 de 240 en la superior. Para un
prototipo de firmware haría falta recuperar espacio para el punto de
entrada y alojar el precargador y la tabla fuera de esas ventanas. La
tabla debe pertenecer a la composición de banco que se midió, y los
valores CACR de invalidación solo deben tocar I y la caché de saltos.

## SRAM de AUDIO

El mapa está en [AUDIO Memory Map](AUDIO-MEMORY-MAP.md) y la
[referencia de máquinas](MACHINE-REFERENCE.md#audios-sram).
La inspección de stock 1.42 volvió a comprobar las dos copias iniciales.
El mapa describe las 64 KiB que AUDIO ve en `0x80000000–0x8000ffff`.
LFO3, COMP y los huecos de Chorus de `syntakt/sram.h` son de MAIN.

| Opción | Espacio y coste de oportunidad |
|---|---|
| Huecos del mapa estéreo | Por aritmética del código actual, los intervalos semiabiertos son `[8000f398,8000f400)`, `[8000f940,8000fb50)` y `[8000fd80,8000fe00)`. Son 760 bytes nominales, 752 al alinear el inicio de cada tramo a 16 bytes, y **528 bytes contiguos** en el tramo mayor. Validar primero los huecos con guardas bajo estéreo activo. Si el perfil lo justifica, cabría un bucle de hasta 528 bytes. La prueba histórica de la cola se hizo antes de asignarla al estéreo. |
| Compactar el estéreo | Reordenar sus buffers podría reunir hasta 752 bytes alineados sin llevar datos calientes a DDR. El multimodo usa desplazamientos ensamblados y relaciones con el canal L. Preservar esas relaciones, el alineamiento del búfer de eDMA, y el PCM/estado de los 8 canales con cambios mono/estéreo. |
| Mover el estado del estéreo | La copia de drive antes de L y los filtros/cadena de R son candidatos CPU-only, 160, 128 y 160 bytes respectivamente. El búfer R de las ocho pistas ocupa 1.024 bytes y los tres buffers temporales del multimodo, 384. Estos últimos se recorren varias veces y son candidatos peores. Medir con ocho pistas estéreo antes de decidir. |
| Mover el búfer de DMA estéreo | Libera 560 bytes, pero el eDMA 46 lee el área y MAIN depende del orden de publicación y la cadencia. DDR exige una política explícita de escritura/coherencia. Dejarlo para después de probar estado CPU-only y compactación. |
| Scratch de FM DTONE a DDR | Traslado total de 2.808 bytes o parcial del prefijo de 756 bytes. La comparación de ocho voces de la sección siguiente favorece el parcial como experimento. Mantener ambos tramos en SRAM es la referencia de rendimiento. |
| Banco sin estéreo o sin FM DTONE | Un banco de diagnóstico puede prestar la cola estéreo de 3.176 bytes o el scratch de 2.808 bytes cuando su dueño está ausente. Si faltan ambos, los tramos contiguos suman **5.984 bytes**. Útil para demostrar la mejor ganancia posible antes de mover un dueño. Una implementación requiere propiedad explícita al construir/validar el banco, con la versión DDR como alternativa. |
| Reutilización dinámica según pistas | Puede retener ambos módulos en el banco, pero no se deduce de un bloque mono o en silencio. Puede haber colas, un cambio de kit, una activación de FM o un DMA pendiente. El préstamo estático en un banco de prueba es primero. |
| Cola inferior stock | `[80007f90,80008000)` son 112 bytes a cero al arrancar. Ausencia de referencias absolutas y cero al arrancar no demuestran exclusividad. Espacio limitado incluso si se confirma. |
| Datos stock, pila, huecos de DDR y ventana MAIN/AUDIO | La pila ya está en DDR. Huecos de DDR pueden alojar el instalador y la copia de respaldo, pero conservan latencia de DDR. La ventana es compartida y transporta comandos/audio. Relocalizar estado de voz stock exige demostrar usos absolutos e indirectos, reinicios y DMA de cada rango. Los candidatos grandes con propiedad identificada son los del estéreo y FM DTONE. |

El bootstrap de AUDIO (sección 6, desplazamientos `0x4ee–0x503`)
construye `0x80000235` y lo escribe en `RAMBAR`. En la tabla 7-3 de
NXP, el byte bajo `0x35` configura la SRAM para datos. `SC` y `UC` inhiben la
SRAM para accesos de código. Un prototipo tendría que habilitar al menos
el fetch supervisor (`SC`), preservando la base, los datos y `BDE`
(el acceso de DMA), y verificarlo en la unidad. Esto se puede intentar
en el arranque del core AUDIO tras el bootstrap stock, con recuperación
por el modo DDR. (2026-12-23: el propio bootstrap corre en SRAM, desde
`0x80000000`, y sigue ejecutándose ahí después de escribir ese valor en
`0x80000500`. El de MAIN hace lo mismo. Ejecutar desde la SRAM ya funciona con
el valor stock. Medido en la unidad: una línea
de 16 bytes que falla cuesta 30,7 ciclos desde DDR y 16 desde SRAM; el código
en SRAM pasa por la I-cache, y quitar `SC` no cambia nada. No hace falta tocar
`RAMBAR`. Ver [la sonda](../examples/audio-sram-probe-st/README.md). Desde ese día,
[`mods/sram-code-st`](../mods/sram-code-st/README.md) pone ahí 16,3 KB de código
de las máquinas.) Reubicar solo datos calientes a SRAM evita ese cambio.
Se pueden enlazar unos pocos kernels independientes a una
dirección SRAM y copiar su carga desde DDR, o hacerlos explícitamente
reubicables y revisar las relocaciones. Copiar a ciegas un bloque C
enlazado en DDR puede romper llamadas PC-relativas, saltos y referencias a
literales. Publicar el puntero solo cuando la copia y la sincronización sean
válidas. La habilitación de fetch es global para toda la SRAM y es un A/B aparte.

## Mantener ocho FM DTONE

La región `[8000e8a0,8000f398)` guarda **datos temporales del DSP**.
El código de FM DTONE ya se ejecuta desde DDR. Las ocho voces mantienen
aparte sus contextos nativos en SRAM, a partir de `80000570` con paso
`0x708`, y escriben sus bloques PCM a partir de `80003840`. Estas
dos áreas siguen fuera de las propuestas de traslado. El perfil
entregado usa ECO fijo en 1×. El motor conserva las rutinas 2× para
diagnóstico. Véanse [bindings](../mods/fm-tone-st/bindings.s),
[adaptador](../mods/fm-tone-st/audio.s) y
[contrato de rendimiento](../mods/fm-tone-st/README.md#performance-contract).

Probé el ELF de AUDIO del banco base con ocho llamadas reales de
actualización y render por bloque en cfbench. Cada uno de los tres
escenarios 1× cubrió los ocho algoritmos. Los escenarios probaron
controles estables sin feedback, feedback y HARM, y cambios de algoritmo,
PHRT, HARM y retriggers. Añadí un escenario 2× de diagnóstico. En cada
escenario comparé las 13.312 palabras PCM de las ocho pistas durante
52 bloques contra el original. Los 208 bloques coincidieron tanto al
trasladar todo el scratch a DDR como al trasladar el prefijo. Las ocho
salidas tuvieron actividad en cada prueba y las instrucciones de régimen
coincidieron. La variante parcial conservó además un patrón de guarda
en cada byte de la SRAM liberada, desde antes del primer update hasta el
final. La inicialización de ambos tramos debe quedar explícita en
cualquier versión instalable. Esto mide el DSP antes de AMP, FLTR y FX.

| Alternativa con las ocho voces | Resultado |
|---|---|
| Dejar todo FM DTONE en SRAM | Referencia para conservar las ocho instancias. Compactar huecos estéreo o ajustar la fase de enlace en DDR sigue siendo una vía independiente. |
| Pasar a DDR el prefijo `[8000e8a0,8000eb94)` | Libera **756 bytes**, con **752 bytes contiguos alineados a 16**. Conserva en SRAM los ocho buffers de 256 bytes y su final de cuatro bytes. El replay de los tres escenarios 1× añade entre **14 y 22 fallos D** y **9 a 18 writebacks** por bloque de ocho voces. Es el primer candidato de FM DTONE si un solo kernel de MD/MnM justifica el cambio. |
| Pasar a DDR la mitad alta `[8000ef94,8000f398)` | Libera 1.028 bytes. El replay aislado estima **38 a 51 fallos D adicionales** por bloque. Falta el A/B funcional de esta partición. |
| Pasar todo el scratch a DDR | Libera 2.808 bytes y conserva el PCM offline. El replay a la misma fase de caché añade **120 a 145 fallos D** y **67 a 114 writebacks** por bloque de ocho voces 1×. El coste le da la peor prioridad mientras el requisito sean las ocho instancias sin cortes. |
| Compactar los ocho buffers en la misma SRAM | En 1× se observaron nueve líneas de 16 bytes por buffer contando la desalineación, y hasta diecisiete en 2×. Reempaquetar solo los punteros con pasos de 128 y 140 bytes corrompió la guarda. Con 140 bytes también cambió el PCM. Los kernels escriben por punteros calculados. Habría que reconstruir esas relaciones y verificar ambos caminos antes de considerar ese hueco como libre. |
| Prestar el tramo solo en un proyecto sin FM DTONE | El préstamo estático sirve de banco de diagnóstico. La conmutación en el mismo banco exigiría despublicar el kernel SRAM, restituir los buffers e invalidar de forma segura antes del primer update con FM DTONE. Queda por detrás de una asignación fija y verificable. |

El replay de D usa trazas independientes del original, del traslado
del prefijo y del traslado completo. Para la mitad alta se estimó el
coste reproduciendo solo los accesos de la ventana trasladada junto con
el resto de DDR. Los resultados son líneas por bloque con la caché
caliente. Las ocho voces se prueban juntas en el motor, con transporte
de parámetros simulado. El tiempo de ejecución y el planificador
se tienen que comprobar en el Syntakt.

El bloqueo de I-cache también toca el presupuesto de FM DTONE. En el
replay de ocho callbacks con feedback, la tabla anterior entrenada
con MD/MnM pasó de **734 a 2.611 fallos I por bloque**. Con un bloque
stock concatenado como control sintético pasó de **1.822 a 3.105**.
El primer prototipo tiene que conservar el modo desbloqueado al usar
ocho FM DTONE. La prueba de la sección siguiente comprueba la
coexistencia con MD y MnM. La tabla conjunta anterior, entrenada con
una escena MD/MnM y ocho FM
sin feedback, también penalizó las pruebas sintéticas con feedback y
modulación en unas 630 a 710 líneas I por bloque. Una tabla entrenada
solo con ocho FM sin feedback penalizó esas dos variaciones en unas
200. La estrategia de una sola tabla fija debe pasar un conjunto de
pruebas más amplio antes de plantear un modo común.

Para aceptar una recolocación, el A/B físico debe conservar las ocho
instancias bajo el mismo ECO, controles, retriggers y FX. Medir el
máximo de bloque de AUDIO y comprobar cortes, cambios de kit y
reactivación de voces. Colocar código en los 752 bytes liberados
tiene además su propia prueba de `RAMBAR`.

## Medición

Se compiló el core 2.9.3 con System Info, se verificaron las seis secciones
protegidas y se instaló el banco de prueba en una tarjeta de analog-emu.
El estado de instalación del core llegó a 0. El banco incluye MD, MnM,
samplers, FM DTONE y estéreo. Cada captura de AUDIO toma 32 bloques y
cada fila medida con entrenamiento externo usa los últimos 28.

La primera escena PI-RC se ejecutó desde el selector del instrumento emulado con
el banco enlazado. El replay con una tabla I entrenada sobre PI-RC y stock
reduce su media de **868 a 767 fallos de instrucciones por bloque**. En
reposo, esa tabla sube la media de **204 a 267**. Sacar idealmente de I-cache
los 944 bytes alineados de `md_render` baja la media de PI-RC a **797**,
con las cuatro vías disponibles. Esa función supera el hueco contiguo de
528 bytes. El modelo no cobra un trampolín, cambios de fetch ni contención
entre instrucciones y datos en SRAM.

Se capturaron además dos disparos de PI-RC y FM+PAR, uno de ellos con
retrigger, y una escena que suma seis pistas stock. La salida de los
ocho canales confirma actividad en la escena de ocho pistas. La tabla
I con stock se entrenó sobre el primer disparo de PI-RC y FM+PAR y fija
252 líneas. Las filas siguientes son trazas distintas a la de
entrenamiento, aunque comparten el mismo banco y los presets.

| Escena del banco enlazado | I libre | I con tabla stock + mods | I con tabla solo mods | SRAM ideal |
|---|---:|---:|---:|---:|
| Reposo | 204 | 246 | nd | 204 |
| PI-RC | 868 | 755 | nd | 797 |
| PI-RC + FM+PAR con retrigger | 1.149 | 954 | 1.427 | 1.000 |
| PI-RC + FM+PAR + seis stock | 1.509 | 1.316 | 1.537 | 1.356 |

La escena de ocho pistas baja de 1.627 a 1.408 en el máximo de fallos I
con la tabla stock + mods. La variante SRAM ideal llega a 1.433.
Saca de I-cache `md_render`, `ramped` y `dm_fm_render`, respectivamente
944, 720 y 608 bytes alineados del ELF real. Son **2.272 bytes** en
conjunto. El scratch de FM DTONE podría alojarlos si se demuestra su
reubicación y se habilita fetch en SRAM. Los 752 bytes que podrían
reunirse al compactar el estéreo solo permitirían probar un candidato
como `ramped` o `dm_fm_render`.

Se probaron también ocho fases de código de banco, desplazando entre
0 y 1.792 bytes en el modelo sin cambiar datos. La fase de +1.024 reduce
la media de **868 a 849**, **1.149 a 1.139** y **1.509 a 1.483** en PI-RC,
la mezcla con retrigger y la mezcla de ocho pistas, respectivamente.
Son cambios menores que la tabla o la SRAM ideal. Una prueba con enlace
real debe volver a medir las referencias de datos que también se muevan.

Como control, se concatenó cada bloque del IRQ stock con bloques aislados
de MD y MnM del mismo tamaño. Es una prueba sintética de presión sobre
conjuntos, con direcciones de un enlace de laboratorio. El orden y el
contenido del IRQ enlazado se miden aparte. El entrenamiento sintético
usa PI-SD con FM+PAR a nota 48; la evaluación cambia notas o subtipos.

| Escena sintética | I libre | I con tabla stock + mods | I con tabla solo mods |
|---|---:|---:|---:|
| PI-SD + FM+PAR | 943 | 800 | 1.369 |
| PI-RC + FM+DYN + DPRO WAVE | 1.110 | 1.036 | 1.723 |
| FM+STAT + FM+PAR + FM+DYN | 711 | 734 | 1.395 |

En la mezcla sintética de PI-RC la tabla stock + mods ahorró 74 fallos I
de media, con un bloque que añadió 10. Bloquear líneas de los coeficientes
del resampler FM+ elevó los fallos D de 719 a 879 y los writebacks de 196
a 326. En FM+PAR aislada ahorró 10 fallos D, con 27 writebacks más.
En la mezcla sintética de las tres FM+, el traslado ideal de `ramped` y
`dm_fm_render` (1.328 bytes alineados en el enlace aislado) pasó de
711 a 569 fallos I de media. Parte de la ganancia de SRAM vendría de
evitar conflictos para las otras pistas.

Pasaron las 51 pruebas unitarias, el test rápido completo de MD en host,
Unicorn y cfbench, y las comparaciones cfbench de FM+ (768 bloques) y
DigiPRO (480 renders). También se contrastó el replay con casos de caché
caliente, contención entre vías, writeback y reubicación ideal.

## MD, MnM y FM DTONE en el mismo proyecto

La condición de aceptación es recuperar margen cuando los tres motores
suenan a la vez y conservar el margen actual para el proyecto de ocho FM
DTONE. La presencia de un FM DTONE no es un motivo para desactivar el
experimento en una mezcla MD/MnM.

Se cargó el mismo banco en el Syntakt emulado y se asignaron **PI-RC,
FM+PAR y FM DTONE** a T1, T2 y T3 por el selector. Las sumas de las
trazas en el ELF confirman que corrieron los tres motores y el WAV de
AUDIO confirma salida en las tres pistas. Una segunda captura ejercitó
el retrigger de PI-RC. Otra activó también cinco pistas stock, con
señal en los ocho canales. Se eligieron las líneas de precarga en una
toma separada de los tres motores y se reprodujeron las otras tomas
con las mismas direcciones enlazadas.

| Escena del banco enlazado | I libre media / máximo | I bloqueada media / máximo | Solo `ramped` fuera de I, media / máximo |
|---|---:|---:|---:|
| PI-RC + FM+PAR + FM DTONE, con retrigger | 1.638 / 1.740 | **1.383 / 1.506** | 1.607 / 1.701 |
| Los tres motores + cinco stock | 1.856 / 1.933 | **1.628 / 1.706** | 1.833 / 1.957 |
| PI-RC + FM+PAR + seis stock, sin FM DTONE | 1.509 / 1.627 | **1.355 / 1.530** | 1.463 / 1.553 |
| Reposo | 204 / 226 | 296 / 341 | 204 / 226 |

El máximo incremento por bloque individual en las dos mezclas con
FM DTONE fue de −112 y −160 líneas I, respectivamente. La tabla de
los tres motores ganó en cada uno de los bloques medidos de esas dos
escenas. En reposo, el coste de mantener media caché reservada
justifica un modo de prueba controlado.

Una segunda simulación probó 435 fases de enlace para el código de
MnM y MD. Se aprovecharon los 462 bytes de relleno antes de las tablas de
FM DTONE, dejando su código en la fase existente. La pareja
`+160` MnM y `+352` MD mejoró media y máximo en las cuatro capturas
activas probadas. Su mejora fue de unos **11 a 34 fallos I por bloque**,
menor que la del bloqueo. Simular `ramped` en SRAM también dio una
ganancia menor y en la escena de ocho pistas elevó el máximo.
Por ese motivo se prioriza la I-cache mixta para el primer A/B. El
ensayo usa la SRAM original de FM DTONE y mantiene sus ocho
instancias como control con caché libre.

Para cubrir hasta seis pistas FM DTONE junto a MD y MnM, se añadió un
estrés sintético. A las capturas del IRQ con PI-RC y FM+PAR se añadieron
los accesos a instrucciones de seis callbacks FM DTONE sobre pistas
distintas. Se excluyó el código del arnés del conjunto precargable.
La tabla entrenada con un solo FM empeoró esos tres escenarios. Se
compararon 369 tablas usando ventanas de entrenamiento separadas de
las ventanas reportadas. La tabla conjunta seleccionada conserva
un margen menor con un FM y también mejora el replay con seis.

| Validación de la tabla conjunta | I libre media / máximo | I bloqueada media / máximo |
|---|---:|---:|
| Tres motores, con retrigger | 1.638 / 1.740 | **1.517 / 1.596** |
| Tres motores + cinco pistas stock | 1.856 / 1.933 | **1.689 / 1.774** |
| MD + MnM + seis FM, sintético sin feedback | 1.982 / 2.052 | **1.784 / 1.848** |
| MD + MnM + seis FM, sintético con feedback | 2.291 / 2.380 | **2.056 / 2.131** |
| MD + MnM + seis FM, sintético con modulación | 2.283 / 2.456 | **2.115 / 2.274** |

La tabla conjunta es la candidata para el primer A/B. La prueba de
seis FM comparte las condiciones del arnés y requiere confirmación
con las ocho pistas reales del instrumento. El replay con tres
motores se hizo sobre capturas directas del IRQ emulado.

Comparar el mismo proyecto en ambos modos, con la misma voz, retrigger,
FX y banco. El A/B de firmware necesita un punto de activación
controlado, con el transporte parado. Medir CPU AUDIO media y máxima,
el primer bloque al activar o desactivar, y el regreso al proyecto
con ocho FM DTONE. Los ahorros de esta tabla proceden del replay de
líneas a demanda. El coste del rellenado y los ciclos físicos quedan
para la prueba con la caché del instrumento.

## Firmware experimental conmutando desde el panel

El core `2.9.3-icab` y el banco `synfact-audio-icache-ab.smz4` se
instalan una vez. El core arranca con I-cache libre. Con el transporte
parado, abrir **SETTINGS → SYSTEM INFO** y pulsar **FUNC + YES**.
También se puede pulsar **YES** sobre la fila **I-CACHE**. La pantalla
muestra **ON** u **OFF** cuando responde AUDIO. **RETRY** indica que
una interrupción durante la precarga obligó a volver a OFF.

Para comparar en la unidad, activar **METERS** y anotar **CPU A** al
reproducir el mismo patrón con ambos modos. La escena de referencia
combina PI-RC, FM+PAR y FM DTONE a la vez. Repetir con las ocho pistas
ocupadas y volver a **OFF** para el control de ocho FM DTONE. El A/B
conserva la SRAM de AUDIO y las ocho voces de FM DTONE.

La tabla se acepta solo si el bloque SMA3 del banco coincide en tamaño
y checksum con el que se perfiló. AUDIO aplica el cambio después de
la IRQ, desde el bucle de espera, y publica el estado aplicado.
La precarga invalida I-cache y la caché de saltos. Los bits de D-cache
conservan su configuración de arranque.

El core y el banco definitivos arrancaron juntos en analog-emu. Con
los medidores activos, el panel y el bit `IHLCK` de AUDIO coincidieron
en OFF → ON → OFF. El emulador también confirmó que el atajo se
rechaza con el transporte en marcha y funciona de nuevo después de
STOP. Pasaron las 51 pruebas de `tests/test_units.py`, y las seis
secciones protegidas del SYX se conservaron byte a byte. El emulador
comprueba la conmutación. Los ciclos de caché y la carga de CPU A se
tienen que medir en la unidad.

Para reconstruir, aplicar
[audio-cache-toggle.patch](../tools/stock-profile/audio-cache-toggle.patch)
en una copia limpia de `68bac0d`. Seguir las
[instrucciones de compilación](SYNTAKT-BUILD.md) para SGDK 2.11,
importar los donantes del banco y compilar el core con `--system-info`.
En el mismo checkout, construir el banco con este orden:

```sh
python -m elekloader.sdk.syntakt.smz \
  mods/samplers-st mods/fm-tone-st mods/digimono-st mods/md-st \
  --module mods/playhead-st --module mods/recorder-st --module mods/lfo3-st \
  --module mods/arp-st --module mods/poly-st --module mods/system-info-smz-st \
  --module mods/sample-manager-st --module mods/chorus-st --module mods/kitload-st \
  --module mods/mix-fast-st --module mods/icache-lock-st --module mods/modulation-skip-st \
  --stock "$SYNTAKT_STOCK" --out out/synfact-audio-icache-ab.smz4
```

## Cómo reproducir el replay

Aplicar [analog-emu-audio-trace.patch](../tools/stock-profile/analog-emu-audio-trace.patch)
a una copia de analog-emu `4177ad4` y compilar `dtboot` y `cfbench`.
Para un SYX de desarrollo 1.42 usar `DTEMU_ST142_MODIFIED=1` como en la
[receta anterior](../tools/stock-profile/REAL-SYSTEM-PROFILE.md).
`AUDIO_TRACE_OUT` habilita la captura, `AUDIO_TRACE_AFTER` fija el reloj
DSP a partir del cual se arma y `AUDIO_TRACE_BLOCKS` fija cuántos bloques
completos se guardan (32 por defecto). `AUDIO_TRACE_ENTRY` acepta en hex
la dirección del callback para `cfbench`. Con `dtboot` toma por defecto
`40000934`, entrada de la IRQ de AUDIO. La captura escribe al alcanzar
el comienzo del bloque siguiente. Una palabra cero marca el inicio de
cada bloque. Los registros son palabras little-endian con lectura de instrucciones, lectura
de datos o escritura de datos en el nibble alto (4, 5, 6) y el
desplazamiento de línea relativo a `0x40000000` en los bits bajos.

```sh
AUDIO_TRACE_OUT=out/audio.trace AUDIO_TRACE_AFTER=3400000000 \
  dtboot "$SYNTAKT_STOCK" --load out/stock.snap --instr 12M
python tools/stock-profile/audio_cache_replay.py out/audio.trace \
  --out out/audio-cache.json
```

El replay calienta la caché con los primeros bloques y compara los
restantes. Se pueden especificar trazas distintas con `--train`, acotar
las líneas precargadas mediante `--code` y `--data`, y simular una
colocación ideal de código con `--sram`. Todas las ventanas son rangos
alineados de DDR y el extremo superior se excluye. Usa fallos de líneas
a demanda y writebacks de líneas sucias expulsadas. Ignora el prefetch
especulativo, el coste de rellenado y contención de bus/DMA, y las
invalidaciones explícitas durante la captura. Los resultados se expresan
en líneas por bloque. En la prueba del banco, T1 usó MD KIT → PI-RC y
T2 usó SY MnM → FM+PAR. Se dispararon las pistas con las teclas de trig
emuladas y se contrastó cada captura con el WAV multicanal de `--dsp-wav`
y las direcciones de las funciones en `bank.work/audio.elf`.

## Orden de pruebas

1. Medir las escenas con el banco completo. MD PI-SD, PI-RS y PI-RC son los
   primeros candidatos por el historial de la unidad. La prueba rápida
   enlazada también sitúa PI-MT, PI-ML y TRX-CY por encima de 12.000
   instrucciones por bloque con sus parámetros de prueba. Incluir PI-CC/HH
   y EFM-CY en la cobertura. En MnM empezar por
   FM+PAR, después STAT/DYN y DPRO WAVE/DDRW/DENS. El peor FM+PAR publicado
   tiene 13.437 instrucciones de render por bloque. STAT y DYN están cerca
   de 11.000. La prueba histórica de 99 % con las tres FM+ y cinco ONE SHOT
   era de 0.6.1, anterior al backend equilibrado. Véanse
   [FM+](../mods/digimono-st/fmplus/README.md) y
   [DigiPRO](../mods/digimono-st/dpro/README.md).
2. Comparar el mismo PCM y los mismos estados con I fija, fases DDR y
   reubicación ideal. Para el A/B de una variante física, conservar versión
   de core, banco, patrón, ruteo y temperatura de caché comparables. Incluir
   mezcla con siete stock heterogéneas, mezcla MD+MnM, cambios de
   subtipo/kit, estéreo y FM DTONE simultáneos, silencios, varios retriggers
   y notas/modulación extremas. Mirar el máximo de bloque además del
   porcentaje medio. Usar el medidor de AUDIO existente.
3. Solo si memoria y enlace no recuperan margen, perfilar y aligerar
   aritmética. En MD reducir primero el tráfico de los delays, usar el EMAC
   en los modos que lo permitan con las mismas palabras y deduplicar
   código y tablas.
   En MnM atacar el bucle de operadores de FM+PAR y el resampler 16-tap
   conservando coeficientes, subpasos y realimentación. DDRW necesita medir
   cambios de forma consecutivos. Los recortes de subpasos, modos,
   sobremuestreo y taps ya tienen precedentes audibles y quedan como último
   recurso, con A/B de PCM, espectro y escucha.

[nxp]: https://www.nxp.com/docs/en/reference-manual/MCF54418RM.pdf
