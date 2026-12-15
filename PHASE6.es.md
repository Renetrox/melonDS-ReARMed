# Rasterización 3D por bandas

Base de experimental/jit-renderer en edcf56c5394d6b8062545dd6e2ef4629875c5fc3.

En Vídeo, 3D Raster Workers permite seleccionar 1 (original), 2 o 4. El hilo que inicia el trabajo cuenta como uno. En Cortex-A55 conviene comparar primero 2 con 1 para dejar tiempo a la emulación y al audio. El perfil de compilación odroidc4 aplica las opciones de Cortex-A55. Falta medir el rendimiento en hardware ARM64.

Cada ayudante persistente recibe una señal por cuadro. Las bandas de 96 o 48 líneas recorren los polígonos en orden y conservan los interpoladores locales. La caché decodificada se prepara antes de empezar y cada trabajador usa su propio banco de paletas comprimidas. Un solo hilo realiza el pase final y espera la banda siguiente antes de procesar el borde. Se conserva la ruta original para sombras, coordenadas superiores negativas o fallos al crear ayudantes.

Ejecutar make -j2 all rasterizer-test y luego build/rasterizer-test. La prueba compara ambos planos de color, profundidad y atributos con transparencias, niebla, bordes, antialiasing y profundidad Z y W. Para medir audio se mantienen las instrucciones de AUDIO-PROFILE.es.md.
