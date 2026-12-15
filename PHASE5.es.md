# Entrega de líneas 3D sobre la fase 4

Se trabajó en experimental/jit-renderer, desde 0011d8f. El registro local melonds-lego-fase4.log contiene 297 intervalos y 285.302 llamadas al semáforo, con máximo de 4.376. No pude identificar la selección de 27.960 eventos. El intervalo de 2.514 aparece en la línea 456, con 21 cuadros emulados, 17 omitidos, 21 rechazos por captura y 587,745 ms de espera agregada. La suma de cuadros registrados llega entonces a 3.341. Hay reinicios en el registro y el diagnóstico se puede apagar. Esa suma orienta la prueba, pero no identifica una escena exacta.

## Qué se sincroniza

RenderFrame recibe la instantánea coherente en VCount 215. El hilo RenderThreadFunc espera la orden, borra los planos, rasteriza en orden y señala el final. Se conserva la barrera en VCount 144. El hilo ya arranca en 215 cuando no cabe omitir, o al confirmar la visualización en StartFrame. Adelantarlo antes de fijar texturas y paletas podría leer datos distintos. Especular cuando aún cabe omitir puede perder el ahorro de fase 4.

En el camino normal por software el motor A prepara el fondo, las ventanas y el mosaico de sprites antes de pedir la línea. Sin BG0 3D evita la lectura. Se conservan las consultas originales para captura y omisión experimental, porque también resuelven decisiones pendientes. Se mantiene el número físico de línea incluso cuando cambia VCount.

GetLine consulta el prefijo terminado con acquire. Si falta la línea, hace hasta 32 lecturas adicionales y registra en la misma palabra el final que necesita. PublishScanlines conserva la petición hasta completar ese prefijo con el pase de bordes. Así, tras saltar líneas, el consumidor duerme una vez y el productor evita publicar cada línea intermedia. En lectura secuencial publica de inmediato. Cada petición consume su señal antes de retornar, lo que permite quitar el reinicio por cuadro del semáforo de líneas. El protocolo requiere un consumidor y un productor. La prueba CheckPublication fuerza una petición de la línea 143 desde cero.

DSperate reparte trabajo 3D y difiere tareas 2D mediante colas y almacenamiento intermedio, según el estudio local de EXPERIMENTS.es.md. En esta rama las bandas de ocho líneas organizan polígonos. Los planos de color, profundidad y atributos permiten entregar solo lo terminado sin copiar otra imagen. Pendientes, sombras y bordes dependen de líneas vecinas. Aplazar cada publicación hasta el final de una banda añadiría latencia frente a un lector secuencial. En DraStic hay evidencia de preparación por canal y escrituras agrupadas, pero Renderer.md, Frameskip.md y Rasterizer-Optimization.md no prueban una altura de banda, doble búfer 3D ni un protocolo concreto de publicación. No se asumieron esas propiedades.

## Medición

Con diagnósticos y MELONDS_TRACE_LINES=1, stderr registra cada fallo inicial de disponibilidad. data_ns mide desde el inicio de la medición hasta el fin del pase de la línea, con mínimo cero. sync_ns cubre el resto hasta observar los píxeles, incluida planificación del sistema, publicación, despertar y coste instrumental. No aísla el coste puro del semáforo. total_ns suma ambos. semaphore indica si se llamó a la espera, que puede encontrar una señal ya disponible. La traza altera la ejecución y debe apagarse para medir rendimiento. El contador 3D_wait_ms también incluye uniones finales.

RecordBlock solo guarda el primer rechazo por retro_run. La consulta prioriza captura, latch, FIFO y DMA. Los ceros con omisión desactivada no demuestran inactividad. La prueba sintética de captura y restauración produce píxeles capturados con esos contadores a cero.

## Reproducción

Compilar el núcleo con make y ejecutar make rasterizer-test y build/rasterizer-test. Para repetir la comparación con reloj controlado en Linux, conservar una copia de la biblioteca de fase 4 y ejecutar en procesos separados con la misma ROM y directorio de sistema vacío.

```sh
gcc -O2 -rdynamic -DMELONDS_TEST_EPOCH=1700000000 -DFRAMES=3600 -Isrc/libretro/libretro-common/include tools/frameskip-test/smoke.c -ldl -o /tmp/rtc5
export MELONDS_TEST_FAST_MEMORY=1 MELONDS_TEST_CYCLES=1 MELONDS_TEST_ROM="$ROM" MELONDS_TEST_3D_MODE=disabled MELONDS_TEST_CACHE=1 MELONDS_TEST_LIMIT=5
/tmp/rtc5 "$BASE" "$SYS" disabled 1 0 0 1 0 1 >base.out 2>base.err
/tmp/rtc5 "$CORE" "$SYS" disabled 1 0 0 1 0 1 >new.out 2>new.err
python3 tools/frameskip-test/check-lines.py base.out new.out 3600
```

Para comparar omisión fija usar MELONDS_TEST_3D_MODE=fixed y argumentos fixed 1 0 0 0 1 1. Para resumir una traza añadir --trace new.err al comparador. Se comparan muestras y hashes por cuadro de audio y de las dos pantallas. Un cuadro omitido sin vídeo nuevo queda en cero en ambos registros.

## Resultados en x86-64

Pasaron la prueba del rasterizador, la petición directa de la línea 143 y la prueba sintética con captura y restauración. Se usó la ROM local de LEGO Batman, FreeBIOS, arranque directo, JIT, SIMD y un trabajador, sin entradas grabadas ni estado de la partida. La configuración de RetroArch encontrada usa omisión adaptativa, límite cinco, captura sin protección de omisión 2D y caché decodificada. La cadencia fija permite comparar las mismas entregas de vídeo pese a la carga del anfitrión.

En una primera ejecución con reloj del sistema, sin omisión, con traza en la candidata y sin caché decodificada, coincidieron las 4.200 cantidades de muestras y hashes de audio. Hubo 722 diferencias de vídeo en los cuadros 1.464–1.823 y 3.282–3.643. Estas ejecuciones no establecen equivalencia. Se repitió la comparación con reloj reproducible, caché y memoria rápida.

La traza de 4.200 cuadros registró 113.322 faltas iniciales, 113.062 llamadas al semáforo y 260 resueltas sin él. Los percentiles corresponden a cada columna por separado y no son aditivos.

| Duración en µs | Mediana | P95 | Máximo |
|---|---:|---:|---:|
| Hasta terminar los datos | 100,575 | 483,666 | 96.533,549 |
| Desde disponibilidad hasta reanudar | 14,807 | 2.970,514 | 52.062,943 |
| Total | 117,755 | 5.104,533 | 101.906,050 |

La ejecución compartió CPU con otras pruebas. No se infiere un aumento de FPS ni se extrapolan estos tiempos a ARM. La escena interactiva original requiere la secuencia de entradas o un estado de partida que no se encontró.

Con reloj controlado y sin omisión, coincidieron los 3.600 cuadros de vídeo y los 3.600 bloques de audio, incluidas las cantidades de muestras. Los intervalos completos registraron 56.041 llamadas en 3.595 cuadros de fase 4 y 54.488 en 3.587 de la candidata (15,59 y 15,19 por cuadro). El diagnóstico no vuelca el último intervalo parcial. La carga concurrente varió entre pasadas. Es una observación de una ejecución, sin atribución causal.

En la pasada fija de 3.600 cuadros con reloj libre coincidió todo el audio y hubo 659 diferencias de vídeo. Para controlar la hora y la semilla se repitieron ambas pasadas con el mismo reloj de prueba.

Con reloj controlado y omisión fija coincidieron los 3.600 cuadros, los hashes de audio y las cantidades de muestras. Fase 4 registró 112.543 esperas y 3.508 bloqueos por captura en 3.597 cuadros. La candidata registró 101.209 esperas y 3.506 bloqueos por captura en 3.595 cuadros. FIFO quedó en cero en ambas. La carga fue menor durante la segunda pasada y no se puede atribuir la diferencia de tiempos a la modificación. rebuild_check confirmó compilación y arranque gráfico. Las mediciones de la ficha JIT siguen sin verificar.
