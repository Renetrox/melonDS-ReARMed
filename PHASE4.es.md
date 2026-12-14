# Fase 4 — rasterización y sincronización

Base `experimental/jit-renderer` en `1e3316911fac40cb66b37daebcecb4557e2fb348`.

## Auditoría

En la base, `should_skip_frame` y la rama independiente de `retro_run` podían sumar dos rechazos por el mismo cuadro. Además, `ResolveDeferredFrame` agrupaba el arranque tardío, la falta de imagen previa y la sincronización de estado. El número 755 por sí solo no identifica 755 esperas. En LEGO con ambas opciones fijas se observó un intervalo de 25 cuadros con 8 rechazos 2D y 16 contabilizados en 3D. En la nueva versión se observó un intervalo de 38 cuadros con 38 rechazos por captura y 12 esperas de línea. Son ejemplos de contabilidad, no intervalos equivalentes.

Ahora se consulta una vez al decidir ambas cadencias. Se registra la primera causa por llamada a `retro_run`, en orden de prioridad, entre captura solicitada, captura retenida, FIFO de pantalla/captura, DMA de pantalla y falta de imagen reutilizable. Una causa puede ocultar otra simultánea. Las líneas diferidas vuelven a comprobar los registros porque la CPU puede escribirlos durante la imagen. `3D_state_sync` cuenta resoluciones por sincronización de estado, `3D_line_waits` llamadas al semáforo de línea y `3D_joins` barreras finales, incluso si ya había señal. El tiempo acumulado se mantiene en `3D_wait_ms`.

Se conserva el arranque en la línea 215 cuando los límites ya impiden omitir. Si al comenzar el cuadro se confirma que hay que mostrarlo, el trabajador arranca antes de la primera lectura (`3D_visible_starts`). Una línea descartada sin lector ya no espera al productor. La captura posterior exige datos actuales en GetLine. Se conservan la barrera de VCount144, la instantánea de VRAM y el orden de escritura.

## Trabajo por píxel

En Z lineal se calcula primero el desplazamiento. El cociente de perspectiva sólo se necesita tras superar la profundidad de una de las dos capas. Las máscaras de sombra en Z no necesitan ese cociente. En W se mantiene el cálculo previo. La prueba de equivalencia compara ambas secuencias, incluidas pendientes invertidas, ancho cero, fragmentos rechazados y coordenadas negativas.

Según el análisis local de DraStic r2.5.2.0 en Frameskip.md y Renderer.md del proyecto contenedor, la línea 215 decide la omisión, hay preparación selectiva por canal y operaciones SIMD enteras. Quedan sin confirmar la interpretación exacta de captura, la división del raster por hilos, la reutilización del framebuffer y el uso concreto de SIMD para profundidad. [DSperate](https://raw.githubusercontent.com/beebono/DSperate/main/src/core/gpu/gpu.cpp) separa opcionalmente A y B y espera según qué motores pueden observar una escritura. El estudio local en EXPERIMENTS.es.md describe sus trabajadores 3D, caché e interpolación NEON. La caché decodificada de esta rama ya conserva datos hasta que cambia la instantánea.

Se conservan las franjas de ocho líneas en orden. Paralelizarlas exige reconstruir pendientes, aislar plantillas de sombras y cachés, y terminar las líneas vecinas antes de resolver bordes. El descarte SIMD debe considerar la segunda capa y el redondeo entero. No se añadieron esas rutas ni otra especialización RGB constante, pues Interpolate ya devuelve directamente el atributo constante y no se midió un beneficio adicional.

## Pruebas x86-64

Se compiló tools/frameskip-test/smoke.c con `gcc -O2 -DFRAMES=300 -Isrc/libretro/libretro-common/include tools/frameskip-test/smoke.c -ldl -o /tmp/smoke`. Se ejecutó cada variante en proceso nuevo, FreeBIOS, arranque directo, sin entradas, un ciclo, renderer con hilo y SIMD activado. Se usó la misma ROM por juego, sin estados de partida. Ejemplo para ambos modos fijos, con límite dos y protección activa.

```sh
time MELONDS_TEST_JIT=1 MELONDS_TEST_CYCLES=1 MELONDS_TEST_ROM="$ROM" MELONDS_TEST_3D_MODE=fixed /tmp/smoke "$CORE" "$SYS" fixed 1 0 0 1 1 1
```

Para ambos desactivados, sustituir los dos valores fixed por disabled y usar los argumentos finales `1 0 0 1 0 1`. En la serie sin JIT se omite MELONDS_TEST_JIT. El banco usa la caché decodificada por defecto apagada. Comparar las líneas que comienzan por cycle, con número de muestras y hashes de audio y vídeo.

LEGO Batman, 300 cuadros desde arranque con JIT. Segundos reales y CPU de proceso (usuario + sistema).

| Variante | Sin omisión, real | CPU | Ambas fijas, real | CPU |
|---|---:|---:|---:|---:|
| Base | 12,199 | 4,420 | 11,627 | 4,268 |
| Sólo profundidad | 13,228 | 4,406 | 10,653 | 4,290 |
| Profundidad y sincronización | 12,563 | 4,379 | 10,810 | 4,266 |

Una pasada por variante con carga concurrente variable. El tiempo real empeoró un 3,0 % sin omisión y mejoró un 7,0 % con las dos activas. La CPU cambió menos de 1 % en ambos casos. No se demuestra aceleración sostenida. Los intervalos completos de la última prueba fija cubren 261 de 300 cuadros, con 230 rechazos, todos por captura. El tiempo de espera por cuadro registrado aumentó de 1,04 a 1,30 ms frente a la base. Estos intervalos excluyen las colas parciales y dependen de la planificación del anfitrión.

La prueba sintética con MELONDS_TEST_ROUNDTRIP=1 y argumentos `disabled 1 0 1 1 0 1` comprueba restauración, captura, contadores ARM9/ARM7, muestras y vídeo. Pasaron las pruebas de rasterizador SSE2 y NEON (QEMU AArch64). Los núcleos se encuentran en build/x86-64 y build/aarch64. Se recompilaron los objetos afectados de ARM64 con GCC 12 y -mcpu=cortex-a55. Quedan por medir un A55 físico, la introducción completa y la parrilla con entradas reproducibles. Las pruebas desde arranque no garantizan equivalencia en esas escenas ni en todos los estados.

En los 300 cuadros iniciales sin JIT ni omisión coincidieron las 300 filas de cada juego (LEGO Batman, Mario Kart DS y Giana Sisters DS) entre las tres variantes. También coincidieron las filas de LEGO con JIT entre variantes para cada configuración y las 300 filas sintéticas entre base y final sin omisión, incluida la restauración. rebuild_check confirmó compilación y arranque gráfico; la ficha de mecánicas JIT quedó sin validación dinámica.
