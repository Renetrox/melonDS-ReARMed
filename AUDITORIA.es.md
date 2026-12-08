# Auditoría de melonDS-ReARMed

El núcleo auditado pertenece a `test/simd-rasterizer`. La referencia es
`upstream/master` en `4081e83`. Se conservaron las ramas experimentales y
los valores predeterminados de las opciones.

## Fallos corregidos

| Cambio | Comportamiento comprobado |
| --- | --- |
| `ff630a9` | El reinicio volvía a leer el búfer entregado por el frontend. Libretro solo garantiza ese búfer durante la carga si no se negocia persistencia. El núcleo usa el búfer confirmado como persistente por el frontend o conserva una copia hasta el cierre (`9e5aece`). |
| `fb3fd88` | El núcleo copiaba directorios y el nombre del usuario a campos de tamaño fijo sin límite. Las copias ahora respetan sus tamaños y la inicialización limpia los directorios previos. |
| `30a3c44` | La compilación sin JIT dejaba reservadas las tres áreas de memoria de la CPU tras cerrar. |
| `9905a88` | Un cartucho demasiado corto podía cargar por la ruta en memoria y el banner se leía usando un desplazamiento y una longitud sin verificar. También faltaban límites para lecturas de arranque y tamaños de archivo. |
| `f6fcfdd`, `08218ef` | El cierre omitía la finalización del rasterizador. Al añadirla, GDB reprodujo un fallo en `pthread_detach` tras `sthread_join`, que ya libera el identificador interno. El cierre espera al trabajador antes de liberar el renderizador y su estado. |
| `969786f` | El búfer secundario de guardado se reservaba como arreglo y se liberaba como objeto individual. Se corrige la liberación y se escribe el guardado pendiente al descargar el núcleo. |
| `72c5b9e` | Escribir un savestate vaciaba la caché de texturas que podía estar leyendo el trabajador. La invalidación se reserva para la restauración. |
| `382085b`, `0fe6c1d` | UBSan detectó un recuento de ceros sobre una palabra vacía del mapa de VRAM y un desplazamiento de muestras de audio negativas. Se conserva el resultado aritmético para las entradas válidas. |
| `ffe5119` | Libretro aceptaba estados con cabeceras inválidas y dejaba abierto su flujo de memoria. El frontend recibe un fallo explícito. |
| `99ffe02` | La ROM del slot GBA podía desbordar el cálculo de tamaño o dejar bytes de relleno sin inicializar. Se comprueba el tamaño antes de cargar y se rellena con ceros, como en la ruta de archivo. |

## Rasterizado, audio y frameskip

La decisión 2D se toma antes de emular el cuadro. El cuadro omitido mantiene
los eventos LCD, la CPU, el audio, las interrupciones, DMA y la preparación de
sprites. Preserva el último búfer completo y permite dibujar las líneas
necesarias para captura. En software, el rasterizador 3D obtiene la instantánea
de texturas en la línea 215 y puede diferir la producción de píxeles hasta
que los pida el motor 2D. La captura tardía resuelve el cuadro diferido y
espera la línea que consume. Antes del intercambio de geometría en VBlank se
espera cualquier trabajo en curso. Los semáforos publican la disponibilidad
de las líneas y el final de la tarea. El cierre espera al trabajador antes
de destruir semáforos, planos y estado del núcleo.

SSE2 y NEON procesan cuatro píxeles del mismo ancho y mantienen los
desplazamientos y el redondeo entero original. El brillo maestro 2D tiene
una ruta NEON propia en ARM64. Se conservan las rutas escalares para fondos
de VRAM, bordes, niebla, geometría e interpolación en perspectiva. El
frameskip 3D sigue siendo una opción experimental de software.

## RetroPie e inicio en Orange Pi 4A

El módulo local `lr-melonds.sh` de RetroPie-Extra descarga
`libretro/melonDS` y registra su `melonds_libretro.so` como emulador de NDS.
Al sustituirlo con la biblioteca de la rama experimental se pierde esa
separación. Ambos núcleos comunican el nombre `melonDS`, usan claves
`melonds_*` y RetroArch guarda la configuración por nombre de núcleo en
`config/melonDS/melonDS.opt`. Dos rutas de biblioteca evitan sobrescribir
el binario. Para una comparación controlada hacen falta también directorios
de configuración y guardado independientes y los mismos BIOS y firmware.
Se conserva el módulo instalado y el nombre que esperan las
configuraciones existentes.

La caída de Giana Sisters en Orange Pi 4A no se reprodujo en el Pentium.
Los fallos del trabajador y el puntero de ROM sí se identificaron en rutas
de cierre, cambio de contenido o reinicio. Son candidatos si el frontend
mantiene cargada la biblioteca entre intentos. La causa del fallo en un
proceso nuevo de la Orange Pi sigue abierta. Un registro de RetroArch del
intento fallido y una traza del sistema distinguirían un fallo del
cargador, de firmware, de JIT o de opciones persistentes.

## Pruebas de ejecución

- Debian 12.15 en Pentium T4500. Seis ciclos de carga fallida, carga de
  Giana Sisters, liberación del búfer del frontend, reinicio, 12 cuadros y
  cierre con el trabajador 3D activado. Se verificaron dos ciclos con la
  memoria rápida del JIT. Antes de cada cierre había 85 mapeos de la
  memoria rápida y después quedaban cero.
- Comparación de Giana Sisters con el núcleo original usando los mismos
  BIOS, firmware y arranque directo. Coincidieron las sumas de audio y vídeo
  de los primeros 180 cuadros con las opciones experimentales desactivadas.
- La prueba nativa de equivalencia de planos pasó. La matriz sintética
  comparó 18 ejecuciones en x86-64 con y sin trabajador, y sin captura, con
  captura en VBlank y con captura tardía. Coincidieron vídeo, audio,
  contadores de las CPU y captura al alternar el rasterizado diferido y SIMD.
  La prueba con trabajador registró 7 omisiones 3D sin captura, 10 vetos
  de omisión 2D al armar la captura en VBlank, y 7 recuperaciones de cuadros
  diferidos al armar la captura durante el área visible.

Quedan pruebas físicas de Cortex-A55 y su sistema de vídeo y audio, tiempo
de arranque con compilaciones del frontend usadas en RetroPie, y más juegos
con estados guardados, captura, 3D acelerado y escrituras excepcionales a
VCOUNT. La comparación de 180 cuadros cubre el arranque de ese juego.

## Experimento de estabilidad JIT (test/jit-memory-stability)

Backport selectivo de la reserva persistente de memoria virtual de melonDS
[`99ce9599`](https://github.com/melonDS-emu/melonDS/commit/99ce959913bd678781d066dc78a9e30e1daf5f05),
relacionado con [melonDS DS #315](https://github.com/JesseTG/melonds-ds/issues/315).
En POSIX se conservan las dos ventanas de 4 GiB y el respaldo físico hasta
el cierre; al retirar un espejo se restaura PROT_NONE en vez de dejar un hueco.
Los errores de inicialización se propagan a Libretro y se limpian los recursos
adquiridos. El manejador de SIGSEGV valida la dirección y delega fallos ajenos.
La implementación sigue limitada a páginas de 4 KiB en POSIX; el backport no
incluye el nuevo JIT multiinstancia ni la adaptación de páginas de 16 KiB.
No cambia las opciones ni el algoritmo de frameskip 3D v2. Pendiente de
compilación completa y reproducción del fallo en RetroPie/Orange Pi 4A.
