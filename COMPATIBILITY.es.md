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
