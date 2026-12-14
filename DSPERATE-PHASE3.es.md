# Fase 3, primera etapa: caché de texturas decodificadas

Base: ebd3bb91849a8508a0bc3af6a9f4d74dd14b3566 (fase 2 integrada). Inspiración: [DSperate TextureCache](https://github.com/beebono/DSperate/blob/6e87946d10732cd6d56b6399bdf4d53029086b42/src/core/gpu/texcache.h). Implementación propia sobre el decodificador ya existente de melonDS.

Opción: melonds_rearmed_decoded_texture_cache = "enabled" (desactivada por defecto). El trabajador toma la opción al iniciar la rasterización; cada polígono resuelve su textura en el primer píxel que pasa profundidad. Una entrada almacena color16 y alpha5 en 32 bits; se conserva el wrap/flip original. Máximo 128 entradas, 8 MiB y 65536 texeles por entrada. Sin expulsiones durante una tarea: si se agota el presupuesto, se usa la ruta escalar y se limpia al comenzar la siguiente tarea. Se invalida de forma conservadora ante cualquier actualización de las instantáneas de textura/paleta, reset o sincronización de estado. Esto evita referencias obsoletas y cubre los descriptores de compresión, a costa de posibles recodificaciones. No se alteran tiempos emulados, captura/FIFO, DMA, JIT, táctil o frameskip.

Diagnósticos por intervalo: texcache_hits, texcache_decodes, texcache_fallbacks cuentan resoluciones por polígono, no píxeles. El trabajo de decodificación puede superar el ahorro con texturas grandes o cambiantes. No hay mediciones A55 todavía.

Pruebas añadidas: tools/rasterizer-test/texture-cache.cpp (claves, límites, vida de punteros); equivalence.cpp compara textura escalar y decodificada, siete formatos, transparencia, wrap/flip, direcciones próximas al límite y limpieza. Compilar prueba aislada: c++ -std=c++17 -O2 -Isrc tools/rasterizer-test/texture-cache.cpp -o /tmp/texture-cache-test && /tmp/texture-cache-test. Ejecutar además las pruebas existentes del rasterizador y comparar el mismo estado/carrera con la opción ON/OFF; medir sin modificar frameskip. Pendiente compilación y validación del núcleo en x86-64 y ARM64.

Siguientes etapas (no implementadas): especialización de atributos constantes, SIMD de profundidad/interpolación, rasterización multitrabajador y buffers de trabajo reducidos.
