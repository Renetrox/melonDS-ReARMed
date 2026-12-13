# Fase de compatibilidad (experimental)

Base: 7f77854ebb62a15199588cf16e110a936cde7c89. Conserva las opciones de frameskip independiente, SIMD y reserva persistente JIT. No cambia ES-X ni Runcommand.

- Metadatos Libretro con nombre propio y soporte básico de estados en modo DS (DSi no soportado).
- SRAM: limpieza de punteros y contadores al descargar, protección de buffers y mutex de Libretro (véase libretro/melonDS#216).
- JIT A64: corrección de precedencia de ImmFits12Bit.
- Serialización: comprobar estado de carga, errores de escritura/lectura y tamaño; prueba optativa MELONDS_TEST_ROUNDTRIP en smoke.c.
- Rasterizador: si falla la creación de semáforos, usar ejecución sin hilo. Protección de asignación del buffer de pantalla y limpieza en retro_deinit.

## Validación pendiente
Compilar x86_64 y ARM64 con DISABLE_OPENGL=1. Ejecutar smoke con MELONDS_TEST_SERIALIZE=1 y MELONDS_TEST_ROUNDTRIP=1, sin frameskip primero; repetir con JIT, memoria rápida, hilos y modos experimentales. Usar directorio de prueba, no partidas existentes. En RetroArch real comprobar nombre, guardar y cargar, cerrar y reabrir. En Orange Pi 4A comparar el núcleo original y esta rama desde la misma TTY con la misma ROM, configuración y controlador; no usar XINIT. Los cambios no demuestran que se haya resuelto el fallo TTY. No se ha recuperado todavía una ruta de rasterización idéntica al original: evitar revertir a ciegas la sincronización.

El archivo .info describe la compilación de software del módulo RetroPie; puede necesitar reinstalarse tras actualizar los metadatos de RetroArch.

## Corrección adicional de estados 3D
Los índices de LastStripPolygon y VertexRAM se calculaban dividiendo por sizeof después de una resta de punteros tipados. La resta ya devuelve elementos. Se corrige la doble división y se comprueban los índices al cargar. El formato conserva su versión, pero los estados antiguos pueden contener índices erróneos que no se pueden reconstruir. Crear estados nuevos; no sobrescribir respaldos anteriores. Se comprueba también la finalización del encabezado antes de indicar éxito.

## Táctil analógico
El modo predeterminado para configuraciones nuevas es Mouse + Joystick (derecho, R3). Seleccionar Joystick o Mouse + Joystick en configuraciones existentes que tengan Mouse. Touch Analog Stick permite derecho, izquierdo o ambos; Touch Button permite R3, L3 o Either. Si L3 se usa para el lápiz, deja de cerrar la tapa en ese modo. El cursor se centra al iniciar y respeta la pantalla inferior realmente visible (incluido el intercambio de pantallas). Se conserva Mouse y Touch por separado. No depende de X11. Si RetroArch convierte el analógico izquierdo a cruceta, desactivar Analog to Digital Type para esa prueba. Pendiente validación con mandos físicos.

Prueba aislada del código de entrada real (callbacks simulados, no sustituye un mando físico):

```sh
c++ -std=c++17 -Isrc -Isrc/libretro -Isrc/libretro/libretro-common/include tools/input-test/touch.cpp src/libretro/input.cpp -o /tmp/melonds-touch-test
/tmp/melonds-touch-test
```

## Fast Memory en ARM64: resultado de prueba física (12/12/2026)
En Orange Pi 4A, RetroArch 1.19.1, Asphalt Urban GT arrancó desde TTY nativa al desactivar únicamente JIT Fast Memory en la configuración de diagnóstico (vídeo multihilo y shaders personalizados ya desactivados). Con Fast Memory activa, el mismo núcleo se bloqueaba en KMS aunque funcionaba en X11. El usuario no percibió pérdida de rendimiento. No es una medición de FPS ni una confirmación de la causa interna exacta.

Fast Memory queda desactivada por defecto en ARM64 Libretro; JIT sigue habilitado por defecto. En x86_64 se mantiene el valor anterior. La opción sigue disponible para pruebas y se aplica al cargar contenido, no en caliente. Las opciones existentes guardadas explícitamente por RetroArch prevalecen; si conservan enabled, seleccionar disabled y reiniciar el contenido. El módulo no sobrescribe preferencias. Falta validar desde ES-X/Runcommand con las decoraciones y ajustes habituales; el fallo interno de Fast Memory queda pendiente de auditoría.

## Promoción a master (12/12/2026, Paraguay)
El usuario confirmó funcionamiento desde ES-X en TTY después de la actualización con Fast Memory desactivada por defecto en ARM64. Se promueve la revisión probada a master. La emulación táctil por analógicos sigue sin funcionar en el equipo del usuario; las opciones y pruebas simuladas introducidas anteriormente no constituyen una corrección física validada. Pendiente revisar asignación de RetroPad puerto 1, ejes, R3/L3 y modo táctil efectivo. Los registros anteriores mostraban sunxi_ir_recv como pad 0 y Gamepad como pad 1 (puerto 2 de RetroArch); es una hipótesis, no una causa confirmada. La estabilidad prolongada, guardados rápidos y causa interna de Fast Memory siguen pendientes.
