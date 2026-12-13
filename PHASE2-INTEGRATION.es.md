# Integración de la fase 2 de DraStic

Base estable: 13c42084078b933b154c2daac880adf6dd27e451. Cambios de Craft: bd5ca4d3d30a04c6998c7db90380e7c4c7955fd3. La rama original de Craft no se modifica.

Se aplican los 12 archivos del commit de Craft sobre master, reconciliando los conflictos de GPU3D_Soft, FrameskipDiagnostics y libretro. Se conservan la cadencia adaptativa, el frameskip 3D independiente, LastRasterAvailable, la preparación temprana, los bloqueos de captura/FIFO y los tiempos de espera. El contador de líneas usa adquisición/publicación y un único consumidor; se conserva el reinicio del semáforo al comenzar un trabajo. La ruta de cuadro idéntico conserva LastRasterAvailable y evita despertar al trabajador.

Se incorporan agrupación de polígonos por franjas, caché de paletas comprimidas e invalidación al reset/cambio de VRAM/carga de estado, composición alfa NEON, borrado SIMD, corrección DMA y diagnósticos ARM9/ARM7. Los tiempos de intérprete no incluyen JIT. Los guardados antiguos no se sobrescriben.

Las pruebas citadas en EXPERIMENTS.es.md corresponden al commit original de Craft, NO a esta integración. Pendientes: compilación x86-64 y ARM64; pruebas de rasterizador, cadencia, entrada, guardado/restauración y ciclos de vida; comparar 300 cuadros con una base que incluya la misma corrección DMA; pruebas de captura tardía, FIFO, VCount, reset, hilos y frameskip independiente; medir Cortex-A55 con la misma configuración y ROM. No se ha demostrado aún una ganancia de rendimiento ni la estabilidad de TTY en esta rama.
