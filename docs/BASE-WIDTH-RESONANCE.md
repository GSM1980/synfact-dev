# Resonancia (Q) en el filtro BASE/WDTH: coste y viabilidad

**Construido** en [Digital Filters](../mods/filter-st/README.md): opción A, con
mando propio a la derecha de WDTH, que en pantalla se llama RESO. Esta página conserva la evaluación previa, del
2026-12-22 y para OS 1.42; las cifras y límites de lo construido están en aquel
README. Lo que cambió respecto a lo previsto:

- Coste: 1.231 quieto y 1.541 en movimiento con los dos cortes; 856 y 1.006 con
  uno; casi nada con ninguno.
- Pico máximo de unos +16 dB por corte, y de +13 dB con los dos cortes juntos,
  porque el nivel se compensa cuando se solapan.
- No hizo falta guardado propio ni `state-st`: sí había un hueco, la palabra 0
  del Sound. A cambio Q no es destino de LFO.
- Los canales R de las pistas estéreo también lo tienen.

Las cifras de abajo son del prototipo:
instrucciones por pista y bloque de 32 muestras en analog-emu, no ciclos ni
porcentajes de CPU; nada se ha medido en el aparato.

## Conclusión de la evaluación

- **El sonido es viable.** Un Q que resuene en los dos cortes a la vez se
  consigue sin tocar el filtro stock ni su pendiente.
- **No sale gratis.** BASE/WDTH stock es muy barato (unas 330 instrucciones).
  Con Q suma unas 1.300 a 1.550, entre un 50 y un 60 % de un filtro multimodo.
  Fundiendo los bucles en ensamblador se estiman unas 1.000, sin comprobar.
  Con Q a 0 el coste es el de stock.
- **Lo caro de hacer es el mando.** Los doce huecos del filtro en el Sound están
  todos usados, así que Q necesita un parámetro propio con guardado en el Kit,
  p-locks y envío a AUDIO.
- **Alternativa barata:** un tipo más de filtro, "B/W Q", que use RESO como Q de
  los dos cortes de BASE/WDTH. Sustituye al multimodo, así que quedaría por
  debajo del coste stock (unas 1.400), y el mando ya existe. A cambio, esa pista
  se queda sin filtro multimodo.

## Qué hace el filtro stock

`0x40002320` pasa las ocho pistas por un paso bajo de un polo (BASE + WDTH) y
luego un paso alto de un polo (BASE), 6 dB por octava cada uno
([MACHINE-REFERENCE.md](MACHINE-REFERENCE.md)). Un polo no puede resonar: hace
falta añadir algo.

## Opciones

| Opción | Resultado | Coste extra por pista |
|---|---|---|
| **A. Dos resonadores en paralelo** (paso banda en cada corte, sumados al filtro stock) | Un pico en cada corte; pendientes intactas; Q 0 es stock exacto | 1.324 quieto, 1.543 en movimiento (prototipo en C) |
| B. Cambiar los dos polos por dos filtros resonantes de 2 polos | Dos picos, pero la pendiente pasa de 6 a 12 dB: cambia el sonido de los proyectos guardados | parecido a A |
| C. Una sola realimentación alrededor de los dos polos | Un único pico, entre los dos cortes: no es lo pedido | bajo |

La recomendada es la A.

## Respuesta medida del prototipo A

BASE en 141 Hz y corte superior en 4.869 Hz:

| Q | pico en 141 Hz | pico en 4.869 Hz |
|---|---|---|
| 0 | −3,3 dB | −3,3 dB |
| 25 % | +8,1 dB | +8,4 dB |
| 50 % | +13 dB | +13,3 dB |
| 100 % | +18,3 dB | +18,6 dB |

El centro de la banda se queda cerca de 0 dB. Con los dos cortes muy juntos (18 y
234 Hz) los picos se solapan y el centro sube unos 15 dB, así que haría falta
limitar el Q o compensar el nivel.

## Qué haría falta para un mando Q propio

1. Un parámetro de módulo, como los de LFO3: las ID 58 a 71 del Sound ya cubren
   los huecos `1b` a `26`, sin sitio libre.
2. Guardado en el Kit y soporte de p-locks (servicio `state-st`).
3. Un envío propio de MAIN a AUDIO, un valor por pista y bloque.
4. Un sitio en la página FLTR.
5. En AUDIO, el resonador junto a BASE/WDTH, también para el canal R de las
   pistas estéreo, que lo ejecuta el motor de `samplers-st`.

Todo ello está hecho; el punto 2, con el guardado nativo del Sound.
