# Estado del proyecto

Actualizado el 27 de diciembre de 2026. Las prioridades están en [PENDIENTES.md](../PENDIENTES.md).

## Qué es

Una **recompilación estática**. N64Recomp traduce el código MIPS de la ROM a C, y ese C se compila de forma nativa para Windows x64 y Android ARM64. N64ModernRuntime sustituye los servicios de la consola y RT64 dibuja los gráficos. No se parte del código fuente original ni se emula el procesador principal.

Los escenarios y menús de Vigilante 8 son 13 módulos DLL comprimidos que el juego carga en direcciones variables. `src/v8_hooks.cpp` intercepta esa carga y registra las funciones recompiladas donde el juego las coloca.

## Equipos de prueba

| Equipo | Gráficos | API | Límites conocidos |
| --- | --- | --- | --- |
| PC con Windows 10 | AMD Radeon integrada | Vulkan | **D3D12 cuelga esta GPU** (error de Windows 0x141). No usar `--api d3d12` |
| TECNO CK6n, 2400 × 1080 a 60 Hz | Mali-G52 MC2 | Vulkan 1.1 | Sin `VK_EXT_descriptor_indexing`, `dualSrcBlend` ni `depthClamp` |

## Qué funciona

- Arranque, menús, demos y audio en Windows y Android.
- Launcher de Android a pantalla completa, con selección de ROM verificada por SHA-256.
- Controles táctiles y mandos. Traducción al español de menús y pantallas de carga.
- Modos 60 FPS y Clásico. En Windows se alternan con `F10`; en Android, desde el launcher.
- Detección del Expansion Pak (ver más abajo).

## Qué falta

| Problema | Qué se sabe |
| --- | --- |
| 60 FPS sostenidos | En Ultra, el TECNO presenta 47 imágenes por segundo de media en la demo de prueba; en Normal, 57,8. Ver [Rendimiento](#rendimiento) |
| El coche se corta en pantalla ancha | El juego no envía el terreno que queda fuera de su cámara 4:3. Para no mostrar huecos se amplía la imagen y se recorta la vista vertical, con un desplazamiento fijo (`cameraOffset`, en `rt64_framebuffer_renderer.cpp`). La solución de fondo es ampliar el descarte del propio juego y dejar de recortar |
| Efectos en 4:3 | Los efectos se distinguen del HUD con una regla aproximada (`worldEffect`: usan profundidad o mezcla aditiva). Los que no la cumplen se quedan en 4:3 |
| Explosiones con el borde inferior recto | Visible en el TECNO. Falta comparar con el juego original para saber si es un fallo |
| Parpadeo de texturas y z-fighting | Sin causa confirmada |
| Logo al volver de la demo | Arreglo aplicado; falta confirmarlo con una captura del título |
| Línea negra en el borde inferior | Último cambio (`VideoInterfacePS.hlsl`). Compila en ambas plataformas; falta confirmarlo en imagen |
| HUD agrupado en el centro | Conserva su posición 4:3. Falta llevarlo a los lados sin que lo tapen los botones |
| Idioma | Cambiarlo con el juego abierto no restaura los textos ya traducidos en memoria |
| Fidelidad 1:1 | Sin comparar con una consola real |

**Arenas.** El juego tiene 11. Con los cambios actuales se han revisado Oil Field, Valley Farms y Wild West. Faltan Sand Factory, Canyonlands, Casino City, Hoover Dam, Aircraft Graveyard, Secret Base, Ski Resort y Dreamland. Canyonlands carga y corre en la demo, pero no se ha revisado su imagen. Ski Resort se vio en una versión anterior.

Tampoco se ha jugado una partida completa con un mando real ni se ha importado la ROM desde cero en Android.

## Expansion Pak

Ya está activo: el runtime informa al juego de 8 MB. Con más de 6,3 MB, el juego añade **Resolution** al menú de pausa, con las opciones Normal, High y Ultra.

**Cada arena empieza en Ultra.** El valor se guarda en un byte en `0x80190158` (0 Normal, 320 píxeles de ancho; 1 High, 480; 2 Ultra, 640) y los menús lo ponen a 0 cada vez que se abren. `sync_resolution`, en `src/v8_hooks.cpp`, lo fija al cargar la arena y conserva para la siguiente lo que el jugador elija en pausa. Esa conservación no se ha probado a mano todavía.

Para comparar modos sin recompilar, usa la variable `V8_RESOLUTION=0|1|2` en Windows o `adb shell setprop debug.v8.resolution 0|1|2` en Android y vuelve a abrir el juego.

Este ajuste es distinto de la opción HD 2× del launcher, que multiplica la resolución interna de RT64.

## Rendimiento

Todo se midió con `tools/medir_android.py` en el TECNO, con pantalla completa, 60 FPS y resolución 1×.

### Por resolución del juego

Primera arena de la demo, 30 segundos por modo:

| Modo | Presentadas por segundo | Generadas por el juego | Cuadros de más de 20 ms |
| --- | --- | --- | --- |
| Normal | 57,8 | 52,4 | 4,8 % |
| High | 50,1 | 42,8 | 20,9 % |
| Ultra (predeterminado) | 47,0 | 39,1 | 26,1 % |

El rendimiento baja al subir la resolución, lo que apunta a la GPU como límite principal. Aun así, Normal tampoco llega a 60 fijos, así que hay otro coste que no depende de los píxeles.

### Sesión de 3 minutos en Normal

Son 3 minutos del bucle de demos, incluidas Canyonlands y Oil Field. Los menús estáticos no cuentan.

| Medida | Resultado |
| --- | --- |
| Imágenes presentadas por segundo | media 56,6; mínimo 21,4; máximo 60,5 |
| Cuadros generados por el juego por segundo | media 51,5 |
| Tiempo de cuadro | media 17,49 ms; p95 16,98 ms; p99 33,22 ms; máximo 166 ms |
| Cuadros de más de 20 ms | 413 de 8406 (4,9 %) |
| Temperatura de CPU y GPU | 46,5 °C al empezar, 49,5 °C al terminar, 54,4 °C de máximo |
| Temperatura exterior y batería | 41 °C y 37 °C, estables |

- La temperatura exterior se mantuvo estable, así que en esta prueba las caídas no parecen deberse al calor. Falta una sesión larga.
- La mayoría de los cuadros tardíos duran 33 ms: el cuadro pierde un refresco completo de la pantalla.
- El juego genera menos cuadros de los que se presentan. El siguiente paso es medir por separado el tiempo de CPU y de GPU.

En Windows, una prueba con la ventana oculta dio entre 59 y 60,5 presentaciones por segundo en Oil Field, Valley Farms y Wild West. Es anterior a los últimos cambios y falta repetirla.

## Errores resueltos

| Síntoma | Causa | Solución | Dónde |
| --- | --- | --- | --- |
| Letras repetidas, 3D negro y `VK_ERROR_DEVICE_LOST` en la Mali-G52 | RT64 elige texturas dentro de una tabla de 8192 y esta GPU no admite ese acceso | Enlazar las texturas de cada dibujo por separado en Android | `rt64.patch` |
| Recuadros negros en explosiones, humo y destellos | Se perdía la mezcla aditiva de la N64 | Detectarla y usar `dstBlend = ONE` | `rt64.patch` |
| Colores incorrectos en texturas YUV de 16 bits | La N64 guarda color y brillo en mitades distintas de su memoria de texturas | Carga, hash y lectura específicos para ese formato | `rt64.patch` |
| Pantalla negra al cambiar de modo de vídeo | `osViSetMode` conservaba el estado «negro» anterior | Limpiar ese estado | `N64ModernRuntime.patch` |
| HUD y «DEMO MODE» intermitentes | El modo de presentación `SkipBuffering` mostraba el búfer equivocado | Usar el modo `Console` | `src/rt64_render_context.cpp` |
| Título sin logo al volver de la demo (por confirmar) | La copia de texturas desde el búfer de la GPU devolvía contenido incorrecto | `copyWithGPU = false` | `src/rt64_render_context.cpp` |
| Huecos en el cielo y los bordes en pantalla ancha | El juego no dibuja fuera de su cámara 4:3 | Conservar el campo horizontal y recortar el vertical. Provoca el corte del coche | `rt64.patch` |
| Franja de píxeles ajenos en el borde inferior | Se mostraban filas que el juego no había escrito | Limitar la imagen a la altura escrita | `rt64.patch` |
| Ritmo irregular en Windows | `Sleep()` redondea y puede saltarse un cuadro entero | Temporizador de alta resolución | `N64ModernRuntime.patch` |
| Pausas al presentar | La CPU esperaba a la GPU antes de enviar la imagen, y las colas esperaban en bucle activo | Presentar con semáforo y usar variables de condición | `rt64.patch` |
| Cierre por división entre cero | La N64 no se detiene al dividir entre cero; un PC sí | Reproducir el resultado de la consola | `N64Recomp.patch` |
| Bloqueo en los menús por el Controller Pak | El juego consultaba directamente un hardware que no existe | Responder «sin memoria conectada» | Configuración local de N64Recomp |

**Probado y descartado:** omitir presentaciones según el búfer visible bajó Windows a 30 FPS, porque el juego alterna búferes durante la demo.

## Cambios en las librerías

| Parche | Repositorio | Revisión base |
| --- | --- | --- |
| `N64Recomp.patch` | N64Recomp/N64Recomp | `598ce2080004a5672d604dceadbda436045307b7` |
| `N64ModernRuntime.patch` | N64Recomp/N64ModernRuntime | `e4342ae030a9d94aa97a81aafd3368ed7daa74df` |
| `rt64.patch` | rt64/rt64 | `d9817c68ffd7328cd0af383af124971489366e18` |
| `plume.patch` | renderbag/plume (submódulo de RT64) | `d890ac899e505fb30040e037a4037cdeca68f033` |
| `zstd.patch` | facebook/zstd (submódulo de RT64) | `0ff651dd876823b99fa5c5f53292be28381aee9b` |

`python tools/preparar_libs.py` descarga las bases y aplica los parches. Después de modificar algo en `lib/`, ejecuta `python tools/preparar_libs.py --exportar` y guarda el resultado en el mismo commit.

`plume.patch` incluye el diagnóstico que se usó con el cuelgue de D3D12. Está siempre activado (`V8_D3D12_DEBUG_DRED`) y solo afecta a esa API.

## Cómo probar

**Compilar.** Sigue el [README](../README.md#compilación-local).

**Windows.** Estas opciones van después de la ruta de la ROM:

| Opción | Efecto |
| --- | --- |
| `--4:3` | Formato original en lugar de pantalla ancha |
| `--classic` | Cadencia del juego, sin objetivo de 60 FPS |
| `--test-gameplay` | Entra solo en una partida |

Con la variable de entorno `V8_DEMO_CAPTURE=1` la ventana queda oculta, el juego llega solo al título y guarda imágenes `build/title-*.raw` (BGRA, 854 × 480). Hay que cerrar el proceso a mano. Las capturas reducen el rendimiento: no midas FPS con esta opción.

**Demos.** Deja el título sin tocar unos 15 segundos. Van rotando de arena y permiten revisar la imagen siempre en las mismas condiciones.

**Android.** Instala con `.\android\build_apk.ps1 -Install`, abre el juego y ejecuta:

```powershell
python tools/medir_android.py --minutos 3 --salida medicion.csv
```

Solo observa: no toca la pantalla ni reinicia el juego. Para ver los registros, usa `adb logcat -s V8Recomp V8Stdio`.

**Qué revisar en cada cambio.** Regreso de la demo al título, humo y explosiones, bordes laterales e inferior, HUD completo y tiempo de cuadro antes y después.
