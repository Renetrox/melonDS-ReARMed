# Estabilización: cadencia de pantalla y ayuda de opciones

Base: 194b7c28e5e69c9be75673e7197025317b91d774 (experimental/jit-renderer).
Rama candidata: test/frameskip-display-phase. No modificar master ni el módulo instalado hasta comprobarla.

## Hallazgo principal

FixedFrameskip seleccionaba un cuadro cada N+1. Si N es impar, su
selección permanece en la misma paridad. Un juego que cambia entre
dos configuraciones de pantalla sucesivas puede quedar mostrando sólo
una de ellas. Que la pantalla superior quede negra es compatible con
este mecanismo, pero todavía no se ha reproducido en el juego del informe.

DSperate identifica expresamente este problema en
[src/core/gpu/gpu.h](https://github.com/beebono/DSperate/blob/6e87946d10732cd6d56b6399bdf4d53029086b42/src/core/gpu/gpu.h#L184-L187),
detecta períodos en
[src/core/gpu/gpu.cpp](https://github.com/beebono/DSperate/blob/6e87946d10732cd6d56b6399bdf4d53029086b42/src/core/gpu/gpu.cpp#L630-L648)
y agrupa dibujo y omisión en
[src/frontend/sdl/main.cpp](https://github.com/beebono/DSperate/blob/6e87946d10732cd6d56b6399bdf4d53029086b42/src/frontend/sdl/main.cpp#L5429-L5459).
Su opción frameskip_capture permite capturas inexactas (VRAM vieja);
no se adopta ese comportamiento. Esta variante implementa su propia
detección sobre los registros ya existentes y mantiene el renderizado
bajo demanda, las escrituras de captura, FIFO, DMA y las esperas de VRAM
de las fases 7–8. No copia el rasterizador de DSperate.

## Cambios

- Muestrear la configuración de pantalla en el HBlank de la primera
  línea visible, incluido un cuadro omitido: selección física del motor,
  modos de pantalla, banco de VRAM si se muestra, BG0 3D, forced blank y
  banco de captura cuando está activa. No se analizan colores ni se
  sustituyen imágenes negras (podrían ser intencionales).
- Detectar períodos de 1 a 4 a partir de ocho muestras consecutivas.
  El frontend conoce el resultado antes de iniciar el cuadro siguiente.
  Cambios de período reinician el modo fijo con dibujo. Reset, cambios
  de configuración de frameskip y restauración de estado borran el historial.
- Con período 1, Fixed mantiene el patrón de 194b7c28. Con período P > 1,
  dibuja P cuadros y solicita omitir N*P, conservando la fracción media de
  trabajo omitido, no el máximo absoluto de cuadros consecutivos. En
  escenas detectadas de período 2, Fixed 5 solicita omitir 10 y dibujar
  2; puede verse menos uniforme. El diagnóstico incluye display_period.
- Adaptive mantiene el límite original en cuadros individuales; tras
  una serie de omisiones exige dibujar un período completo antes de volver
  a saltar. Independent 3D Frameskip deja de reutilizar la única imagen
  3D anterior cuando se detecta período mayor que 1 (podría ser de la otra
  escena), sin desactivar la omisión 3D acoplada al frameskip general.
- No se cambian claves, valores, valores predeterminados ni categorías
  de opciones. Se revisa la descripción inglesa de las 38 opciones
  incluyendo la advertencia de interacción de Safe Frameskip:
  la protección gruesa al inicio sólo decide cuando ambos controles
  experimentales 3D están desactivados. Con 3D experimental, las
  comprobaciones por línea de captura siguen en vigor; no se presentan
  como desactivables para ganar velocidad.

## Alcance y límites

El historial observa las decisiones estructurales al comienzo de la
imagen; no puede identificar todos los ciclos gráficos ni los cambios
que sólo ocurren en líneas posteriores. Una captura alterna o una
pantalla genuinamente negra también pueden tener otra causa, como
un error de lectura de la textura o un fallo del renderizador. Si el
problema persiste con display_period=1, comprobar primero si aparece
con 3D experimental desactivado, luego con hilo desactivado y finalmente
con un trabajador. No usar un detector de píxeles negros que oculte
las transiciones intencionadas.

## Validación

Prueba aislada:
```sh
c++ -std=c++17 -O2 -Wall -Wextra -Werror tools/frameskip-test/cadence.cpp -o /tmp/cadence
/tmp/cadence
```
Incluye los patrones originales en período 1, períodos 2–4, los cinco
límites, transiciones, reinicio, detección y recuperación adaptativa.
También cubre la conservación de ambas paridades en la programación
de la alternancia. Esta prueba no emula una NDS.

Prueba de integración añadida (pendiente de ejecutar contra el núcleo):
```sh
make -j2 platform=unix ARCH=x86_64 DISABLE_OPENGL=1 AUTO_VECTORIZE=0
python3 tools/frameskip-test/display-phase.py ./melonds_rearmed_libretro.so
```
El cartucho sintético alterna POWCNT1 cada VBlank mientras mantiene los
contadores, cambios de color y captura de la prueba original. Compara
los contadores, PCM, píxel de captura y cuadros nuevos frente a
frameskip desactivado, y exige ambas paridades y una relación de dibujo
cercana a la programada. Prueba 1–5, hilo encendido/apagado y captura
apagada/encendida. No constituye una prueba de rendimiento.

Preparar el núcleo AArch64 con el mismo Makefile, sin OpenGL y con JIT
Fast Memory desactivado para TTY. Probar el juego que mostraba la
pantalla negra con fijo 1, 2, 3, 4 y 5, conservando el resto de opciones.
Guardar diagnóstico con display_period y comparar con el núcleo
anterior y sin frameskip; medir velocidad real, audio y ambas pantallas
por al menos 60 segundos en el mismo escenario. Probar también una
escena normal para verificar que period=1 conserva el rendimiento.
Hasta entonces no afirmar que el fallo esté resuelto ni actualizar el
módulo.
