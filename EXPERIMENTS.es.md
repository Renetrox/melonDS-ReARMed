# Núcleo experimental de melonDS Libretro

Los resultados de arranque, cierre, compatibilidad y sanitizadores están en la [auditoría de la rama SIMD](AUDITORIA.es.md).

Rama `test/frameskip-3d`, con la implementación 2D y sus diagnósticos preservados en `fa82bf2` de `test/drastic-inspired-optimizations`. La investigación previa se basó en [libretro/melonDS](https://github.com/libretro/melonDS/tree/4081e83). La implementación parte del código abierto del núcleo y usa las observaciones funcionales de la [investigación sobre DraStic](../Frameskip.md) para elegir la cadencia, el límite y la protección de captura.

## Compilación y opciones

En Linux, desde este directorio, ejecuta `make -j2`. El archivo resultante es `melonds_rearmed_libretro.so`. La compilación cruzada de prueba se distribuye en `build/aarch64/melonds_rearmed_libretro.so`. En x86_64, `make -j2 DISABLE_OPENGL=1` permite compilar sin las bibliotecas de desarrollo de OpenGL. Para cambiar de arquitectura o de variante de compilación, usa un clon limpio. Para compilación cruzada Linux AArch64 con toolchain GNU instalado, ejecuta:

```sh
make -j2 ARCH=arm64 CC=aarch64-linux-gnu-gcc CXX=aarch64-linux-gnu-g++
```

En RetroArch, carga el archivo mediante **Cargar núcleo**, abre contenido de Nintendo DS y entra en **Menú rápido → Opciones del núcleo → Video**. Usa el renderizador por software para frameskip.

| Opción | Valor inicial | Comportamiento |
| --- | --- | --- |
| Frameskip | Disabled | Fixed dibuja un cuadro y omite hasta el límite. Adaptive omite hasta el límite cuando el último cuadro emulado completo supera aproximadamente 16,7 ms, medidos en el núcleo antes de presentar o entregar audio. |
| Frameskip Limit | 1 | Limita a entre 1 y 5 las omisiones consecutivas. |
| Safe Frameskip | Enabled | Veta la omisión cuando al comenzar el cuadro haya captura armada o activa, uso del FIFO de pantalla o DMA de ese FIFO. Solo interviene si se activa Frameskip. |
| Experimental 3D Frameskip | Disabled | Omite el rasterizado por software en cuadros descartados por Frameskip cuando ningún consumidor necesita los píxeles 3D. |
| Frameskip Diagnostics | Disabled | Registra los cuadros emulados, dibujados y omitidos, los vetos del modo seguro, las líneas 2D evitadas, las omisiones y vetos del rasterizador 3D y los tiempos de emulación y renderizado en intervalos de un segundo real. |
| Experimental ARM64 NEON | Disabled | Visible en compilaciones AArch64 con NEON. Vectoriza el brillo maestro y la conversión a BGRA de las líneas que se dibujan por software. |

El tiempo de emulación es el promedio por cuadro. Los tiempos 2D y 3D son acumulados en milisegundos por intervalo, y pueden solaparse si se activa el hilo 3D. En OpenGL se mide el tiempo en el núcleo al enviar el trabajo al controlador. Para comparar el coste de frameskip, mantén activado el diagnóstico en ambas mediciones y usa la misma escena y configuración de vídeo.

## Qué ejecuta un cuadro omitido

El motor omite la preparación de fondos, la composición 2D y la escritura de píxeles del cuadro en las líneas prescindibles. Actualiza las referencias afines, el mosaico y los bordes de ventana, mantiene la preparación de sprites y consume los avisos por línea del rasterizador 3D, incluso con el hilo de renderizado. El último framebuffer completo sigue disponible. Se conserva la secuencia de CPU ARM7 y ARM9, DMA, interrupciones, HBlank, VBlank y audio. La ruta de captura de pantalla A sigue renderizando sus líneas si la captura se arma durante un cuadro omitido.

El [fork Android de melonDS con Lua](https://github.com/RicksCodes/MelonDS_Android_wLuaScript#2-fast-forward-frameskip) adelanta la decisión para omitir también el rasterizado 3D y coordina el inicio, la espera y la invalidación del resultado. La opción experimental aplica esa coordinación al rasterizador por software. [DeSmuME](https://github.com/TASEmulators/desmume/blob/master/desmume/src/NDSSystem.cpp) lleva la cadencia por separado de los eventos del emulador y protege la captura y las transiciones de pantalla mediante su controlador de frameskip.

La línea 215 conserva la actualización de texturas y paletas para la imagen 3D que verá el siguiente cuadro. La geometría, los registros e intercambios de bancos de VBlank y los eventos de LCD se procesan con su temporización habitual. Cuando el cuadro siguiente se descarta, el motor 2D puede liberar las líneas sin iniciar el hilo 3D. Si una captura se arma después de que Libretro decide el frameskip, la primera solicitud de píxeles activa el rasterizado con la preparación conservada. La captura y el FIFO pueden vetar la omisión 3D aun con Safe Frameskip desactivado. El hilo solo se espera cuando hay un trabajo encolado. Si cambian las entradas de una imagen omitida, se invalida la reutilización de píxeles para el próximo cuadro que los necesite.

`3D_skipped` cuenta los cuadros que liberaron líneas sin enviar trabajo al rasterizador, incluidos los que podrían reutilizar el búfer. `3D_safe_blocked` incluye los vetos del modo seguro en Libretro y los casos en que, sobre un cuadro descartado, la captura, el FIFO o un cambio de estado obligaron a resolver la imagen diferida. OpenGL conserva su ruta habitual.

La ruta NEON procesa cuatro píxeles por iteración y conserva la aritmética entera del brillo de mezcla con blanco o negro, así como la expansión de 6 a 8 bits. La ruta escalar sigue disponible. Para futuras mediciones, los tramos con coeficientes de mezcla iguales ofrecen una segunda oportunidad. En rasterizado 3D, perfilar primero la interpolación de color y profundidad por tramo y los bucles de borrado y pasada final. La interpolación en perspectiva, las divisiones y las decisiones por píxel deben conservar exactamente el redondeo, las comparaciones de profundidad y la cobertura.

## Pruebas y riesgos

1. En software, compara desactivado con fijo en el mismo punto de un juego. Prueba límites de 1 y 5, con y sin renderizado por hilo. Revisa fluidez del audio, vídeo, menús y transiciones. Comprueba que el cuadro vuelva a avanzar al desactivar frameskip durante la partida.
2. Con un título que use captura de pantalla, compara ambas pantallas con y sin el modo seguro. Prueba también el intercambio de pantallas, guardar y cargar estados y el cierre y reapertura de la tapa. La protección de inicio de cuadro es conservadora y puede reducir el ahorro. En pruebas visuales puede desaparecer una animación de un solo cuadro aunque el juego siga ejecutándola.
3. En una máquina con carga elevada, compara Fixed y Adaptive. Adaptive mide la emulación, por lo que una carga externa variable puede alterar la cadencia y una espera del frontend fuera de la emulación queda fuera de la medida. Si el cuello de botella es 3D, la reducción de trabajo 2D puede tener poco efecto.
4. En AArch64, compara NEON activado y desactivado con frameskip desactivado. Comprueba escenas con ambos sentidos del brillo, captura, pantalla apagada y modos VRAM/FIFO. Mide rendimiento en hardware ARM64, ya que emular AArch64 sirve para comprobar resultados y no representa el coste real del núcleo.

La sonda de Libretro usa un cartucho sintético original. Envía un triángulo al FIFO de geometría, cambia el color 3D de borrado en VBlanks alternados, genera un tono y actividad en ambas CPU y permite comparar la secuencia de píxeles, el número y contenido de muestras de audio y los contadores de ARM7 y ARM9.

```sh
cc -Wall -Wextra -Werror -I src/libretro/libretro-common/include \
  tools/frameskip-test/smoke.c -ldl -o /tmp/melonds-smoke
system_dir=$(mktemp -d)
for mode in disabled fixed adaptive; do
  /tmp/melonds-smoke ./melonds_rearmed_libretro.so "$system_dir" "$mode" 1 0 0 1
  /tmp/melonds-smoke ./melonds_rearmed_libretro.so "$system_dir" "$mode" 1 0 1 1
  /tmp/melonds-smoke ./melonds_rearmed_libretro.so "$system_dir" "$mode" 1 0 1 0
done
```

Los cuatro últimos argumentos activan, en orden, el renderizado por hilo, NEON en AArch64, la captura de pantalla del cartucho y el modo seguro. Las líneas `frame` muestran índice, contadores ARM9 y ARM7, píxel leído de la captura, número de muestras estéreo y sumas de audio y vídeo. En modo fijo con límite 2, la suma de vídeo se repite dos veces entre cuadros nuevos. Los contadores y el audio deben coincidir entre modos para el mismo cuadro. En AArch64, las sumas de vídeo deben coincidir entre NEON y la ruta escalar.

Para probar el rasterizado diferido, añade un argumento final `0` o `1`. Esto activa los diagnósticos y selecciona el valor de Experimental 3D Frameskip. En el argumento de captura, `1` arma una captura 3D durante VBlank y `2` la arma al comenzar el área visible, después de la decisión de Libretro. Compara los contadores ARM9/ARM7, el audio, los píxeles de captura y el vídeo de los cuadros presentados con la opción activada y desactivada. Con captura en VBlank y Safe Frameskip activado debe haber vetos y cero omisiones 3D. Con captura tardía y Safe Frameskip desactivado, las capturas deben coincidir y el contador de vetos 3D debe aumentar sin un veto 2D.

La comparación pasó en x86_64 y en AArch64 bajo QEMU, con y sin hilo de renderizado. En los seis casos por arquitectura (sin captura, captura en VBlank y captura tardía, cada uno con las dos configuraciones de hilo), las líneas `frame` coincidieron al cambiar la opción 3D. Sin captura se omitieron siete rasterizados de los once cuadros registrados. La captura en VBlank con modo seguro vetó el frameskip. La captura tardía con modo seguro desactivado permitió las omisiones 2D y activó a tiempo el rasterizado 3D.

El trabajo aplazado llega más tarde al hilo en cuadros visibles y puede reducir su solapamiento con la emulación. Adaptive puede cambiar de cadencia según el coste del siguiente cuadro completo. Las escrituras inusuales a VCOUNT, el estado de vídeo al cargar partidas, los flujos de captura comerciales y el rendimiento en RetroArch sobre hardware ARM64 requieren pruebas de juego. El contenido de los búferes del rasterizador sigue siendo transitorio y el formato de savestate se conserva.

## SIMD del rasterizador 3D

La rama `test/simd-rasterizer` parte de `test/frameskip-3d` en `4003462` y sigue las prioridades de [Rasterizer-Optimization.md](../Rasterizer-Optimization.md). En Libretro, **Experimental SIMD Rasterizer** está en **Video**, con valor inicial **Disabled**. Se aplica al rasterizador por software con NEON en AArch64 y SSE2 en x86_64, independientemente de Frameskip y Experimental ARM64 NEON. El rasterizador lee la opción al iniciar un borrado, antes de procesar las filas del cuadro.

El fondo uniforme escribe cuatro píxeles contiguos por iteración en los planos superiores de color, profundidad y atributos. El suavizado procesa cuatro píxeles contiguos después del marcado de bordes y la niebla. Los productos por canal caben en 16 bits y mantienen el desplazamiento entero original. La cobertura cero copia el píxel inferior, la cobertura máxima preserva el superior, y con alfa inferior cero se conserva su RGB mientras se interpola el alfa. Los fondos de VRAM, los bordes del búfer, la niebla, la interpolación en perspectiva, los tests complejos de profundidad y las sombras siguen sus rutas escalares.

### Compilaciones y diagnóstico

Compila en árboles limpios separados para evitar reutilizar objetos con opciones distintas. GCC activa la vectorización automática a `-O3`; la compilación de referencia la desactiva explícitamente.

| Variante | Opciones adicionales de Make |
| --- | --- |
| Referencia | `AUTO_VECTORIZE=0` (valor implícito) |
| Vectorización automática | `AUTO_VECTORIZE=1` |
| Muestreo por etapa | `RASTERIZER_PROFILE=1`, combinable con cualquiera de las variantes |
| Comprobaciones durante el renderizado | `RASTERIZER_VERIFY=1`, para pruebas de equivalencia |

Usa `make -j2` en x86_64. En compilación cruzada usa también `ARCH=arm64 CC=aarch64-linux-gnu-gcc CXX=aarch64-linux-gnu-g++`. En cada compilación se puede alternar la opción de Libretro para comparar los intrínsecos con la ruta en C++. Para aislar el efecto de la vectorización automática, mantén la opción de Libretro desactivada en ambas compilaciones.

El modo de muestreo conserva un símbolo independiente para `ClearBuffers`, `RenderPolygonScanline`, `RenderPixel`, `TextureLookup` y `ScanlineFinalPass`. No lee el reloj dentro de los bucles de píxeles. En Linux con acceso a eventos de rendimiento, ejecuta una escena con polígonos texturizados y recoge muestras de CPU con:

```sh
perf record -e cpu-clock -F 997 --call-graph dwarf -- retroarch -L ./melonds_rearmed_libretro.so escena.nds
perf report --stdio --no-children --percent-limit 0 |
  grep -E 'ClearBuffers|RenderPolygonScanline|RenderPixel|TextureLookup|ScanlineFinalPass'
```

`--no-children` muestra el coste propio de cada etapa sin atribuir el mismo tiempo al sombreado y a su llamada de textura. Usa también el árbol de llamadas si necesitas el coste acumulado. Los símbolos sin muestras requieren una ejecución más larga o una escena que use esa etapa. El modo de muestreo impide que el compilador integre esas cinco funciones en sus llamadas. Para comparar tiempo total, usa compilaciones normales con las mismas opciones y la misma escena.

### Equivalencia

`make -j2 rasterizer-test` genera `build/rasterizer-test`. Compara ambos planos completos de color, profundidad y atributos con datos deterministas, bordes, todas las coberturas y alfas inferiores, marcado de bordes y niebla RGB o de alfa. Con `RASTERIZER_VERIFY=1` el núcleo verifica cada fila SIMD de borrado y suavizado durante la ejecución; esta variante añade trabajo y se usa solo para validación.

La sonda Libretro acepta un segundo argumento opcional al final, después de Experimental 3D Frameskip, para alternar SIMD. Compara las líneas `frame` para comprobar vídeo, audio, contadores de las CPU y píxeles leídos de la captura.

```sh
cc -Wall -Wextra -Werror -I src/libretro/libretro-common/include \
  tools/frameskip-test/smoke.c -ldl -o /tmp/melonds-smoke
system_dir=$(mktemp -d)
for simd in 0 1; do
  /tmp/melonds-smoke ./melonds_rearmed_libretro.so "$system_dir" fixed 1 0 2 0 1 "$simd" |
    sed -n '/^frame /p' > "/tmp/melonds-simd-$simd"
done
diff -u /tmp/melonds-simd-0 /tmp/melonds-simd-1
```

### Identidad independiente y diagnóstico de arranque

El binario de esta rama se llama `melonds_rearmed_libretro.so`, el nombre de biblioteca es `melonDS-ReARMed` y las claves de las opciones de Libretro utilizan el prefijo `melonds_rearmed_`. Esto permite coexistir con melonDS original, incluso si se usa un archivo de opciones global. RetroArch puede seleccionar rutas de configuraciones y partidas por nombre de núcleo; conserva las partidas anteriores y copia manualmente las que quieras reutilizar, sin sobrescribir las existentes. Los BIOS mantienen sus nombres originales. No se realiza migración automática.

Para investigar cierres en ARM64, el núcleo registra las opciones efectivas y las etapas de inicialización con el prefijo `[melonDS-ReARMed]`. No se ha confirmado aún la causa del cierre en Orange Pi 4A. Las pruebas de equivalencia de la fase SIMD deben repetirse en ARM64, así como las mediciones de rendimiento. No se consideran completadas por la compilación del visor de Craft Anything.

## Composición 2D y reutilización 3D

En el renderizador por software AArch64, **Experimental ARM64 NEON** también
procesa la mezcla alfa EVA/EVB de fondos y objetos opacos en grupos de cuatro
píxeles. La máscara de ventana y las dos máscaras de destino se aplican por
píxel. Los grupos con sprites semitransparentes o píxeles 3D conservan la
composición escalar. Se omiten la aritmética de brillo con factor cero y la
composición de líneas con los bits de control de efectos a cero.

Los extractos AArch64 de DraStic muestran aritmética entera y escrituras
agrupadas. La función exacta de esos bloques sigue abierta. En lr-desmume,
`SoftRasterizerRenderer_SSE2::ClearUsingValues_Execute` confirma el patrón
de difusión de constantes y avance de 16 píxeles. melonDS emplea ese mismo
ancho para escribir los planos de color, profundidad y atributos con NEON.
[Véase el análisis de DraStic](../Rasterizer-Optimization.md) y [el código
SSE2 de lr-desmume](../lr-desmume/desmume/src/rasterize.cpp).

El marcado de bordes NEON descarta grupos sin candidatos. El suavizado SIMD existente sigue activo al
habilitar la opción 3D. La densidad de niebla depende de búsquedas por píxel y
el borrado por imagen debe resolver el mapeo de VRAM, por lo que ambas rutas
siguen siendo escalares. El renderizador reutiliza un cuadro 3D que ya había
identificado como idéntico sin arrancar al trabajador ni publicar semáforos
de línea. Los cuadros nuevos conservan la entrega por línea para la captura.

**Frameskip Diagnostics** añade tiempos acumulados separados de los intérpretes
ARM9 y ARM7 a los tiempos de renderizado 2D y 3D existentes. Los tiempos de CPU
excluyen las ejecuciones del recompilador. El tiempo de la GPU 3D corresponde
al renderizado, incluida la preparación de VRAM, y puede solaparse con el de la
CPU cuando se usa el trabajador. Las opciones experimentales y los diagnósticos
siguen desactivados por defecto.

La prueba del rasterizador pasó en x86_64 nativo y AArch64 bajo QEMU.
Las sondas Libretro compararon vídeo, audio, contadores ARM y captura con
rasterizado síncrono y en segundo plano, además de salto fijo con captura
tardía. En AArch64 también se comprobó el brillo para todos los valores RGB666
y la mezcla de pares de canales de 6 bits con los pesos EVA/EVB de 0 a 16.
Los tiempos por subsistema se comprobaron con el intérprete activado.
`rebuild_check` validó la compilación y la captura del visor en el anfitrión
x86_64. El binario ARM64 comprobado bajo QEMU está en
`build/aarch64/melonds_rearmed_libretro.so`.

## Fase 2 de DraStic para Cortex-A55

La rama `test/drastic-phase-2` usa como referencia la metodología de DSperate y su recompilador ARM→AArch64. DSperate y melonDS tienen licencias compatibles GPLv3. Las rutas de esta fase se implementaron sobre el rasterizador de melonDS. [Metodología y mediciones](https://github.com/beebono/DSperate/blob/main/docs/techniques/00-method-and-measurements.md) · [Recompilador](https://github.com/beebono/DSperate/blob/main/docs/techniques/01-arm-to-aarch64-jit.md)

| Área | Comparación e implementación |
| --- | --- |
| Trabajadores 3D | DSperate reparte el raster entre tres trabajadores. melonDS solapa la emulación con un trabajador de software. Sus pendientes avanzan entre líneas y las máscaras de sombra conservan estado. El marcado de bordes consulta las líneas vecinas. La clasificación por franjas reduce trabajo dentro de ese trabajador y deja esas dependencias en orden. |
| Clasificación | melonDS ya recorta y ordena en `GPU3D.cpp`, con reglas de orden para opacos y translúcidos. Ahora el raster agrupa por franjas de ocho líneas, descarta los degenerados durante la preparación y recorre en el orden de la lista recibida. Las líneas horizontales siguen cubriendo una línea. |
| Texturas | DSperate cachea texturas decodificadas. melonDS decodifica texeles en el bucle de píxeles. La fase añade una caché acotada de cuatro colores decodificados por descriptor de paleta comprimida. Los selectores y descriptores se leen de la copia de VRAM de cada cuadro, y la imagen aplanada de las paletas invalida la caché cuando cambia. |
| Interpolación NEON | DSperate vectoriza atributos. En melonDS las rutas NEON existentes cubren borrado, etapas finales 3D y composición 2D. La interpolación de atributos sigue siendo escalar y conserva el redondeo entero, la división en perspectiva y los casos lineales de DS. |
| Profundidad y transparencias | melonDS prueba profundidad antes de sombrear y mantiene una segunda capa para bordes y sombras. El descarte por franjas mantiene la secuencia de polígonos que consume este procesamiento. |
| Motores 2D diferidos | DSperate acumula escrituras y dibuja en lote, con el motor B en otro hilo. melonDS dibuja ambos motores por línea en `GPU.cpp`, donde integra los efectos de cambios de registro, captura y FIFO. Diferir ese trabajo requiere reproducir las escrituras con su orden original. |
| Sincronización CPU/GPU | melonDS prepara VRAM para 3D en la línea 215 y publica píxeles tras el paso final de cada línea. La nueva publicación usa un contador atómico y despierta al hilo de emulación cuando está esperando píxeles pendientes. La barrera de fin de cuadro sigue protegiendo la copia de VRAM. |
| JIT ARM64 | melonDS ya tiene Fastmem, detección de bucles inactivos y especialización de cargas literales. DSperate documenta caché de saltos indirectos y un camino dedicado para GXFIFO. Los cambios en el JIT requieren trazas de instrucciones y mediciones en el dispositivo. |

La carga de referencia es la parrilla de una carrera de Mario Kart DS con varios vehículos visibles. Para medirla en Cortex-A55, usa la misma secuencia de mandos y la misma configuración de JIT y SIMD en ambas compilaciones, con frameskip desactivado. Compara el tiempo de cuadro y el tiempo del rasterizador, y valida el resultado visual por separado. Identifica el tramo por número de cuadro para que la salida y el primer giro se puedan repetir.

Un guardado rápido tomado en la parrilla expuso un fallo existente al restaurar DMA activo. El archivo guardaba el índice de la ráfaga y omitía el puntero a su tabla de tiempos. Al cargar se reinicia la selección de la tabla en la siguiente transferencia. Se conserva la disposición del archivo, incluidos los guardados existentes.

En x86-64 se reprodujeron 300 cuadros desde el mismo guardado de la parrilla de 50 cc, con frameskip desactivado, JIT activo y renderizado 3D en un hilo. Las dos compilaciones incluían la corrección de restauración de DMA y produjeron la misma huella acumulada de vídeo en dos pasadas cada una (`5158e3ca47754cc6`). Las duraciones variaron entre pasadas y resultaron inconcluyentes como medida de velocidad. Queda pendiente medir el rasterizador en un Cortex-A55. También pasaron la prueba de equivalencia del rasterizador, la sonda Libretro con captura y guardado rápido, y `rebuild_check`.

## Frameskip 3D v2 (experimental)

Base: test/simd-rasterizer (31a2830). No modifica RetroPie ni ES-X. Independent 3D Frameskip (Experimental) ofrece Disabled (predeterminado), Fixed y Adaptive; con Frameskip general Disabled, conserva el 2D actual y puede reutilizar la última imagen 3D completa. Independent 3D Frameskip Limit: 1–5 (predeterminado 1). Software únicamente. Una captura/FIFO, incluso tardía, obliga a resolver el rasterizado actual; una captura tardía puede provocar discontinuidades visuales. Adaptive acumula deuda acotada con todos los cuadros, incluidos los omitidos. El hilo 3D puede comenzar en VCount215 si la cadencia obliga a renderizar el cuadro siguiente. Diagnósticos: 3D_reused, 3D_early, 3D_wait_ms, adaptive_debt_ms. No se altera la geometría ni la temporización emulada.

Pruebas pendientes: ejecutar la sonda existente con MELONDS_TEST_3D_MODE=fixed y adaptive, Frameskip general disabled, captura 0/1/2, con y sin hilo y SIMD. Comparar CPU/audio/captura; el vídeo puede diferir intencionadamente. Probar cambios de opciones y estados. Prueba aislada del controlador: `c++ -std=c++17 tools/frameskip-test/cadence.cpp -o /tmp/melonds-cadence && /tmp/melonds-cadence`. No se declara validación en hardware de esta revisión.

## Búsqueda de bloques JIT en línea

ARM9 y ARM7 consultan la misma tabla de bloques en línea. La dirección base se guarda al finalizar correctamente la inicialización del JIT y se descarta al cerrarlo. Se mantienen las comprobaciones de temporización entre bloques.
