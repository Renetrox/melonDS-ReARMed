# Fase 8 · Captura persistente y presentación

Base a5712a8ddd508c936af8f45693ff9aef70307330 en experimental/jit-renderer.

En el pseudocódigo de DraStic, investigacion/pseudocodigo/0x20790.txt, líneas 83–110, la rama 0xd7 llama a sub_fe00 antes de seleccionar el trabajo gráfico. En 0xfe00.txt, líneas 17–18 y 85–161, aparecen los selectores 0x19a8 y 0x19ac y escrituras de 0x9a4. Esto respalda decidir antes del envío. No confirma predicción de capturas ni recorte vertical en DraStic.

En la línea 215, dos cuadros consecutivos con demanda 3D de captura adelantan el siguiente rasterizado experimental con hilo. Un cuadro sin demanda cancela la predicción. Una predicción errónea puede costar trabajo extra. La instantánea de texturas y las esperas de lectura siguen activas. Se conserva la decisión por línea de la fase 7 para VRAM, FIFO, mezcla, blanco y BG0. El núcleo vuelve a entregar a RetroArch el búfer ya convertido cuando puede repetirlo sin redibujar el cursor ni cambiar la disposición. Las capturas internas siguen su calendario aunque la presentación se repita.

El modo adaptativo compara medias móviles de la duración de RunFrame con y sin omisión (peso 1/8 de la última muestra). Si no se ahorró rasterización, exige líneas 2D evitadas y una diferencia estimada de al menos 0,5 ms para permitir otra omisión consecutiva dentro del límite. El umbral es heurístico. La diferencia incluye ruido de planificación y cambios de escena.

## Diagnóstico y bandas

Cada intervalo suma tiempos en ms. Dividir por emulated para obtener ms por cuadro. 3D_deferred_wait_ms es la parte de 3D_wait_ms asociada a trabajos lanzados al pedir una línea. No estima cuánto habría tardado el mismo trabajo de iniciarse antes. 3D_predicted cuenta lanzamientos adicionales. 3D_identical cuenta cuadros con raster válido idéntico, 3D_skipped rasterizaciones distintas evitadas, 2D_effective cuadros con al menos una línea 2D omitida y host_repeats entregas desde la copia ya convertida. Estos contadores pueden coincidir en un cuadro.

raw_rows y composite_rows clasifican la demanda de captura 3D. rows_* la agrupa por dimensiones de DISPCAPCNT, excluyendo B sola, bancos sin mapear y filas fuera de altura. Con dos trabajadores las bandas son 0–95 y 96–191. Una captura de 64 filas permitiría estudiar la primera banda más el vecino del pase de bordes. Las dos variantes de 128 filas ya cruzan ambas bandas y el desplazamiento X puede requerir píxeles fuera del ancho escrito. Una petición posterior, un cambio de VCOUNT o una sombra pueden exigir reanudar el trabajo. Se mantiene el raster completo para evitar reutilizar un resultado incompleto.

## Reproducción

Desde melonDS, ejecutar `python3 tools/frameskip-test/long-run.py DIRECTORIO NUCLEO7 NUCLEO8` con lego.nds y kart.nds. El ejecutor arranca de cero, fija el reloj, activa JIT, memoria rápida, caché, SIMD, dos trabajadores y omisión fija con límite uno. Pulsa A en Mario Kart para llegar a la parrilla. Compara cantidad de muestras, hash PCM y hash de ambas pantallas en cada cuadro, incluidas las repeticiones.

## Resultados locales en x86-64

Coincidieron las muestras y los hashes de audio y vídeo cuadro a cuadro en los primeros 3.000 cuadros de cada juego. La referencia de LEGO continuó hasta 6.000. Se inspeccionaron imágenes cada 120 cuadros para identificar la introducción y el menú de LEGO y la parrilla, cuenta atrás y salida en Mario Kart. En los intervalos completos registrados por la fase 8, las 561.984 filas de captura 3D de LEGO (280.896 directas y 281.088 compuestas) y las 24.768 de Mario Kart (compuestas) correspondieron a 256 × 192. No se observó una oportunidad de recorte por altura en estos recorridos.

| Juego | Espera 3D media fase 7 → 8 (ms) | Espera diferida fase 8 (ms/cuadro) | Anticipadas | Omisiones 2D | Rasterizaciones evitadas | Idénticos |
|---|---:|---:|---:|---:|---:|---:|
| LEGO Batman | 2,42 → 1,10 | 0,007 | 1458 | 1494 | 15 | 28 |
| Mario Kart DS | 0,23 → 0,26 | 0,005 | 64 | 1488 | 836 | 1164 |

Los intervalos de un segundo excluyen la cola final (2978 y 2988 cuadros para LEGO, 2977 y 2976 para Kart). Hubo carga concurrente desigual en las pruebas largas, así que estos tiempos no permiten atribuir una mejora ni una regresión.

En una pasada adicional por núcleo sin compilación ni otra emulación concurrente, desde el estado de LEGO de fase 7 en el cuadro 1350, con 180 cuadros, dos trabajadores y límite dos, el tiempo total descontando hashes pasó de 5,90 a 5,42 s en fijo y de 5,92 a 5,38 s en adaptativo. La espera 3D por cuadro en intervalos completos pasó de 3,61 a 1,87 ms y de 2,89 a 1,60 ms respectivamente. Cambió la cadencia adaptativa. Cada imagen nueva y el PCM coincidieron con la referencia sin omisión. No son medidas del T4500.

Pasaron rasterizer-test y los siete casos sintéticos con restauración de estado, comparando contadores ARM9/ARM7, píxel de captura y audio. Se verificaron arquitectura y sumas de los binarios. AArch64 se compiló sin ejecutar. rebuild_check aprobó compilación y arranque, sin medir las tres propiedades JIT de mechanics.json.
