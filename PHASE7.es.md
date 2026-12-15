# Fase 7 · Trabajo gráfico omitido

Base e313aba90d86b84ce9f535de1c5dd3bd9c6db0f4 de experimental/jit-renderer.

## Auditoría

En investigacion/pseudocodigo/0x20790.txt, la rama de la línea 0xd7 llama a sub_fe00 antes de elegir entre sub_6a2a0 y sub_6a810. En 0xfe00.txt se ven los selectores en 0x19a8 y 0x19ac, la medida de tiempo y las escrituras de la bandera en 0x9a4. El contador fijo y el límite por atraso se detallan en Frameskip.md. Esto respalda decidir antes de enviar trabajo. No demuestra que DraStic pueda descartar de forma segura una captura concreta de DS.

En melonDS la línea 215 prepara el cuadro siguiente. PreferEarly3D anticipa el trabajo cuando ambos límites obligan a presentar. Si todavía se puede omitir, la instantánea de texturas queda pendiente. Antes, tanto una petición de FIFO o DMA al inicio como descartar una línea con captura podían provocar una rasterización completa. Ahora el modo experimental comprueba el consumo en GetLine. La ruta convencional conserva la protección inicial de Safe Frameskip. Se mantienen el calendario de DMA y FIFO, la geometría, las CPU y el audio. Su coste y las capturas obligatorias limitan la aceleración.

| Captura con destino LCDC y fila dentro de altura | Trabajo necesario |
|---|---|
| Solo B | Copiar VRAM o FIFO incluso si el selector de A indica 3D |
| A directa o mezcla directa | Obtener la línea 3D actual aunque BG0 esté apagado |
| A compuesta o mezcla compuesta | Componer el motor A y obtener 3D si BG0 3D está activo y no hay blanco forzado |
| Fuera de altura o banco sin mapear | Sin escritura |

El motor B puede omitir sprites salvo la preparación anticipada de la línea cero. Se conservan ventanas, mosaico y avances afines. La reutilización independiente lee el último búfer completo mientras no se necesite precisión de captura. Una captura tardía puede resolver el cuadro pendiente. Al guardar o cargar se conserva la sincronización existente.

Las capturas de 64 y 128 filas dejan de exigir composición fuera de altura. No se recorta el conjunto de bandas 3D tras la primera lectura. El pase de bordes consulta una fila vecina, las sombras arrastran estado y pueden cambiar DISPCAPCNT y VCOUNT. Para recortar haría falta reanudar con esas dependencias y distinguir un búfer parcial de uno reutilizable.

## Cómo medir

Activar diagnóstico y consultar parallel y serial para ejecuciones reales. requested cuenta una petición por cuadro. En modo acoplado effective exige evitar una rasterización que no fuese ya idéntica. En modo solo 2D cuenta la omisión aceptada. bands_avoided expresa bandas configuradas equivalentes, no hilos despertados ni una estimación de tiempo. 3D_capture distingue A directa, 3D_latch la composición con BG0 en la ruta experimental. Una petición adaptativa sin ahorro 3D fuerza una pausa de un cuadro en ese selector.

Desde melonDS, compilar el ejecutor y usar un directorio temporal con lego.nds, kart.nds y giana.nds. Preparar cada estado una vez con el mismo núcleo de referencia. Sustituir D por la ruta absoluta del directorio y CORE por la de la biblioteca.

```sh
gcc -O2 -rdynamic -DAUDIO_BENCH -DWALL_BENCH -DMELONDS_TEST_EPOCH=1700000000 -DFRAMES=60 -Isrc/libretro/libretro-common/include tools/frameskip-test/smoke.c -ldl -o "$D/bench"
for g in lego kart giana; do
  mkdir -p "$D/$g"
  TZ=UTC MELONDS_TEST_FAST_MEMORY=1 MELONDS_TEST_CACHE=1 MELONDS_TEST_CYCLES=1 MELONDS_TEST_ROM="$D/$g.nds" AUDIO_STATE="$D/$g.state" AUDIO_PREPARE=1 "$D/bench" "$CORE" "$D/$g" disabled 1 0 0 1 0 1
done
python3 tools/frameskip-test/matrix.py "$D/bench" "$D" "$CORE"
```

El ejecutor resta el tiempo de hash de audio y vídeo del reloj monotónico dentro de retro_run. Cada proceso restaura el cuadro 1350 sin entradas, con JIT, memoria rápida, caché, SIMD, renderizador con hilo y límite dos. Se comparan las muestras y hashes PCM por cuadro y la imagen nueva frente al mismo instante sin omisión. Una repetición puede ocultar una imagen congelada. Estas ventanas no acreditan jugabilidad interactiva ni sustituyen la inspección visual.

La prueba sintética de 12 cuadros con cuatro trabajadores y restauración de estado conservó los contadores ARM9/ARM7, píxel de VRAM y PCM entre desactivado y fijo en los siete casos de smoke.c (0–6). También pasó build/rasterizer-test.

## Cuadros emulados por segundo en x86-64

Cada celda indica fase 6 → fase 7. Una pasada por configuración, sin compilar en paralelo. Se alternaron las bibliotecas en el mismo equipo de dos CPU lógicas. Las diferencias pequeñas y la variación entre ejecuciones sin omisión impiden atribuir cada cambio al código. No se midió la velocidad en AArch64.

| Juego | Trabajadores | Desactivado | Fijo | Adaptativo |
|---|---:|---:|---:|---:|
| LEGO Batman | 1 | 22.47 → 25.84 | 27.5 → 26.22 | 28.15 → 28.72 |
| LEGO Batman | 2 | 31.31 → 26.82 | 31.77 → 31.14 | 27.99 → 32.11 |
| LEGO Batman | 4 | 35.17 → 33.97 | 34.32 → 36.03 | 36.72 → 35.45 |
| Mario Kart DS | 1 | 40.31 → 55.13 | 62.35 → 59.46 | 58.36 → 61.81 |
| Mario Kart DS | 2 | 49.35 → 45.95 | 66.07 → 67.96 | 59.48 → 52.63 |
| Mario Kart DS | 4 | 47.73 → 51.01 | 68.83 → 64.78 | 59.67 → 57.75 |
| Giana Sisters DS | 1 | 34.33 → 33.74 | 37.12 → 54.86 | 52.76 → 50.97 |
| Giana Sisters DS | 2 | 32.79 → 33.52 | 54.55 → 49.13 | 50.65 → 50.55 |
| Giana Sisters DS | 4 | 35.37 → 37.56 | 59.92 → 62.17 | 49.26 → 58.46 |

En fase 7 ambas modalidades superaron la velocidad sin omisión en las nueve combinaciones. Frente a fase 6 mejoraron cuatro de nueve en cada modalidad. La mediana de los cambios por pareja fue −2,0 % en fijo y −0,2 % en adaptativo. No se demuestra una aceleración general sobre fase 6. LEGO siguió requiriendo capturas 3D directas y compuestas. Los 54 recorridos pasaron la comparación automatizada de PCM e imágenes nuevas.

rebuild_check aprobó compilación y arranque gráfico. La ficha de mecánicas describe tres propiedades internas del JIT que no se midieron en ejecución. Los dos nombres de biblioteca AArch64 contienen el mismo núcleo ReARMed.
