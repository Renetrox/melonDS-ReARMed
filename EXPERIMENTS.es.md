# Núcleo experimental de melonDS Libretro

Rama `test/drastic-inspired-optimizations`, basada en [libretro/melonDS](https://github.com/libretro/melonDS/tree/4081e83). La implementación parte del código abierto del núcleo y usa las observaciones funcionales de la [investigación sobre DraStic](../Frameskip.md) para elegir la cadencia, el límite y la protección de captura.

## Compilación y opciones

En Linux, desde este directorio, ejecuta `make -j2`. El archivo resultante es `melonds_libretro.so`. La compilación cruzada de prueba se distribuye en `build/aarch64/melonds_libretro.so`. En x86_64, `make -j2 DISABLE_OPENGL=1` permite compilar sin las bibliotecas de desarrollo de OpenGL. Para cambiar de arquitectura o de variante de compilación, usa un clon limpio. Para compilación cruzada Linux AArch64 con toolchain GNU instalado, ejecuta:

```sh
make -j2 ARCH=arm64 CC=aarch64-linux-gnu-gcc CXX=aarch64-linux-gnu-g++
```

En RetroArch, carga el archivo mediante **Cargar núcleo**, abre contenido de Nintendo DS y entra en **Menú rápido → Opciones del núcleo → Video**. Usa el renderizador por software para frameskip.

| Opción | Valor inicial | Comportamiento |
| --- | --- | --- |
| Frameskip | Disabled | Fixed dibuja un cuadro y omite hasta el límite. Adaptive omite hasta el límite cuando el último cuadro emulado completo supera aproximadamente 16,7 ms, medidos en el núcleo antes de presentar o entregar audio. |
| Frameskip Limit | 1 | Limita a entre 1 y 5 las omisiones consecutivas. |
| Safe Frameskip | Enabled | Veta la omisión cuando al comenzar el cuadro haya captura armada o activa, uso del FIFO de pantalla o DMA de ese FIFO. Solo interviene si se activa Frameskip. |
| Frameskip Diagnostics | Disabled | Registra en la terminal los cuadros emulados, dibujados y omitidos, los vetos del modo seguro, las líneas 2D evitadas y los tiempos de emulación y renderizado cada segundo de juego. |
| Experimental ARM64 NEON | Disabled | Visible en compilaciones AArch64 con NEON. Vectoriza el brillo maestro y la conversión a BGRA de las líneas que se dibujan por software. |

El tiempo de emulación es el promedio por cuadro. Los tiempos 2D y 3D son acumulados en milisegundos por intervalo, y pueden solaparse si se activa el hilo 3D. En OpenGL se mide el tiempo en el núcleo al enviar el trabajo al controlador. Para comparar el coste de frameskip, mantén activado el diagnóstico en ambas mediciones y usa la misma escena y configuración de vídeo.

## Qué ejecuta un cuadro omitido

El motor omite la preparación de fondos, la composición 2D y la escritura de píxeles del cuadro en las líneas prescindibles. Actualiza las referencias afines, el mosaico y los bordes de ventana, mantiene la preparación de sprites y consume los avisos por línea del rasterizador 3D, incluso con el hilo de renderizado. El último framebuffer completo sigue disponible. Se conserva la secuencia de CPU ARM7 y ARM9, DMA, interrupciones, HBlank, VBlank y audio. La ruta de captura de pantalla A sigue renderizando sus líneas si la captura se arma durante un cuadro omitido.

El [fork Android de melonDS con Lua](https://github.com/RicksCodes/MelonDS_Android_wLuaScript#2-fast-forward-frameskip) adelanta la decisión para omitir también el rasterizado 3D y coordina el inicio, la espera y la invalidación del resultado. Esa coordinación motivó conservar aquí la producción 3D y el consumo de sus líneas. [DeSmuME](https://github.com/TASEmulators/desmume/blob/master/desmume/src/NDSSystem.cpp) lleva la cadencia por separado de los eventos del emulador y protege la captura y las transiciones de pantalla mediante su controlador de frameskip.

La ruta NEON procesa cuatro píxeles por iteración y conserva la aritmética entera del brillo de mezcla con blanco o negro, así como la expansión de 6 a 8 bits. La ruta escalar sigue disponible. Para futuras mediciones, los tramos con coeficientes de mezcla iguales ofrecen una segunda oportunidad. En rasterizado 3D, perfilar primero la interpolación de color y profundidad por tramo y los bucles de borrado y pasada final. La interpolación en perspectiva, las divisiones y las decisiones por píxel deben conservar exactamente el redondeo, las comparaciones de profundidad y la cobertura.

## Pruebas y riesgos

1. En software, compara desactivado con fijo en el mismo punto de un juego. Prueba límites de 1 y 5, con y sin renderizado por hilo. Revisa fluidez del audio, vídeo, menús y transiciones. Comprueba que el cuadro vuelva a avanzar al desactivar frameskip durante la partida.
2. Con un título que use captura de pantalla, compara ambas pantallas con y sin el modo seguro. Prueba también el intercambio de pantallas, guardar y cargar estados y el cierre y reapertura de la tapa. La protección de inicio de cuadro es conservadora y puede reducir el ahorro. En pruebas visuales puede desaparecer una animación de un solo cuadro aunque el juego siga ejecutándola.
3. En una máquina con carga elevada, compara Fixed y Adaptive. Adaptive mide la emulación, por lo que una carga externa variable puede alterar la cadencia y una espera del frontend fuera de la emulación queda fuera de la medida. Si el cuello de botella es 3D, la reducción de trabajo 2D puede tener poco efecto.
4. En AArch64, compara NEON activado y desactivado con frameskip desactivado. Comprueba escenas con ambos sentidos del brillo, captura, pantalla apagada y modos VRAM/FIFO. Mide rendimiento en hardware ARM64, ya que emular AArch64 sirve para comprobar resultados y no representa el coste real del núcleo.

La sonda de Libretro usa un cartucho sintético original. Cambia el color en VBlank, genera un tono y actividad en ambas CPU y permite comparar la secuencia de píxeles, el número y contenido de muestras de audio y los contadores de ARM7 y ARM9.

```sh
cc -Wall -Wextra -Werror -I src/libretro/libretro-common/include \
  tools/frameskip-test/smoke.c -ldl -o /tmp/melonds-smoke
system_dir=$(mktemp -d)
for mode in disabled fixed adaptive; do
  /tmp/melonds-smoke ./melonds_libretro.so "$system_dir" "$mode" 1 0 0 1
  /tmp/melonds-smoke ./melonds_libretro.so "$system_dir" "$mode" 1 0 1 1
  /tmp/melonds-smoke ./melonds_libretro.so "$system_dir" "$mode" 1 0 1 0
done
```

Los cuatro últimos argumentos activan, en orden, el renderizado por hilo, NEON en AArch64, la captura de pantalla del cartucho y el modo seguro. Las líneas `frame` muestran índice, contadores ARM9 y ARM7, píxel leído de la captura, número de muestras estéreo y sumas de audio y vídeo. En modo fijo con límite 2, la suma de vídeo se repite dos veces entre cuadros nuevos. Los contadores y el audio deben coincidir entre modos para el mismo cuadro. En AArch64, las sumas de vídeo deben coincidir entre NEON y la ruta escalar.
