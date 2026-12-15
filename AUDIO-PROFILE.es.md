# CPU de audio en LEGO Batman

Desde melonDS en Linux, con la ROM local y las dependencias del núcleo instaladas, ejecutar

```sh
bash tools/audio-test/run.sh "/ruta/LEGO Batman - The Videogame.nds"
```

El script imprime el directorio temporal de resultados. Conviene usar una compilación limpia de la arquitectura anfitriona. En copias temporales se recompilan las dos unidades afectadas, revirtiendo exclusivamente el cambio 55f5679 → 5c2f912 para obtener fase 5. Se conservan los objetos gráficos. El perfil solo se incluye con MELONDS_AUDIO_PROFILE. No se instala ninguna biblioteca de prueba.

Se arranca fase 5 sin entradas hasta el cuadro 1350, se guarda una vez y se restaura en procesos nuevos con directorios vacíos. La época de time() es 1700000000 UTC más los cuadros transcurridos divididos por 60. JIT y memoria rápida, renderizado con hilo, caché y SIMD gráficos activos, sin omisión. El reloj emulado está controlado. La frecuencia física del procesador queda a cargo del sistema. FRAMES permite cambiar la ventana de 240 cuadros. Se alterna el orden y se exige igualdad de recuento estéreo y hashes de PCM y vídeo en cada cuadro.

Se mide CPU del proceso dentro de retro_run, incluidos sus hilos, descontando los hashes de prueba. El denominador es la mediana de tres pasadas sin sondas de audio. El numerador suma Mix completo (incluida programación del siguiente evento), TransferOutput y la lectura hasta entregar el bloque al callback. Excluye el trabajo del frontend externo y los accesos a registros desde la CPU emulada. Se usa CPU del hilo, descontando el coste medio de dos lecturas consecutivas. Las copias se miden cada cuadro. Se muestrea una de cada 31 llamadas de las regiones frecuentes y se extrapola por recuento. El coste de las sondas, cachés y planificación limita la precisión, sobre todo en operaciones breves.

El modo 0 mide Mix, el 1 los 16 canales desde DoRun hasta el último PanOutput y el 2 la generación de muestras PCM, ADPCM, PSG o ruido dentro del avance del temporizador. La mezcla incluye decodificación e interpolación. Son tiempos anidados de pasadas independientes y no se suman. La resta de tiempos pequeños tampoco aísla con precisión el paneo.

## Prueba local x86-64

ROM SHA-256 `b44d5ba89af5e039ee75dce330f7dff63c2de6c2daeff8b8975a0f871b9d78e7`. La restauración deja el primer bloque vacío en ambas variantes. Los 239 siguientes tienen audio distinto de cero, con 130.748 pares estéreo en total. Es una ventana de la introducción, sin intervención del jugador.

| CPU sin sondas, ms | 1 | 2 | 3 | Mediana |
|---|---:|---:|---:|---:|
| Fase 5 | 7360,75 | 7340,11 | 7380,40 | 7360,75 |
| Copias optimizadas | 7323,54 | 7371,28 | 7290,05 | 7323,54 |

La diferencia de medianas es del 0,51 %. Los intervalos se solapan y una de tres parejas invierte el resultado. La lectura completa cuesta menos de lo que separa las medianas. No se puede atribuir la variación global a las copias.

| Región | Fase 5, ms | Optimizada, ms | CPU optimizada |
|---|---:|---:|---:|
| SPU inclusiva | 234,91 | 222,25 | 3,03 % |
| Canales, dentro de SPU | 212,17 | 223,90 | 3,06 % |
| Decodificación, dentro de canales | 83,64 | 85,58 | 1,17 % |
| Transferencia interna | 1,097 | 1,133 | 0,015 % |
| Lectura Libretro | 0,858 | 0,873 | 0,012 % |
| Audio total | 236,82 (3,22 %) | 224,30 | 3,06 % |

Las 16 ejecuciones produjeron la misma traza por cuadro (SHA-256 `38d9528e3336a9ada757475b86b5105fb4d3e83ebd1cc9120ef696b913f4716f`). Ver [mediciones](tools/audio-test/lego-x64.txt). Se usaron tres pasadas por versión para el total de audio, cinco para copias y una por separado para canales y decodificación. La mediana de las sumas puede diferir de la suma de medianas. El intervalo de audio optimizado fue 222–242 ms frente a 236–244 ms. Que la estimación de canales supere levemente a la de SPU ilustra el error de muestreo y de instrumentación. La conclusión defendible es alrededor del 3 % en esta escena.

## NEON y SSE2

Incluso eliminar ambas transferencias ahorraría alrededor del 0,03 % de CPU. El candidato para un prototipo sería agrupar el paneo de canales independientes dentro del mismo instante. NEON permite multiplicación ensanchada con signo. SSE2 requeriría corregir signos o descomponer los productos para respetar los intermedios de 64 bits. Hay que mantener el desplazamiento de cada producto antes de acumular, los canales excluidos, la captura y el orden temporal. El coste de reunir los datos de 16 objetos puede superar el beneficio. ADPCM depende del predictor y del índice anteriores, y los canales avanzan a ritmos distintos. No se propone anticipar muestras. Incluso duplicar la velocidad de toda la decodificación ahorraría aproximadamente 0,6 % del total. No se ejecutó en ARM ni se midió un prototipo SIMD. Se mantuvo el cálculo original.
