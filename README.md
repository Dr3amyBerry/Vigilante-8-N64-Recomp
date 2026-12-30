# Vigilante 8 N64 Recomp

Proyecto independiente de recompilación estática de **Vigilante 8 (USA) para Nintendo 64**. El objetivo es ejecutar el juego en Windows y Android ARM64 con un motor común, controles adaptados a cada plataforma y opciones de pantalla e idioma.

**Estado del repositorio** — Esta publicación contiene el launcher de Android, la integración nativa de ambas plataformas y los scripts de compilación. Para construir el juego completo hace falta preparar los componentes locales descritos abajo. El proyecto está en desarrollo y todavía no hay releases.

- [Estado del proyecto](docs/ESTADO.md): qué funciona, qué falla, errores resueltos y cómo probar.
- [Pendientes](PENDIENTES.md): prioridades e ideas para después.

## Créditos

Gracias al equipo de [N64Recomp](https://github.com/N64Recomp/N64Recomp). Su herramienta ha sido de gran ayuda para convertir las funciones MIPS de la ROM en código C que se puede compilar para ambas plataformas. El proyecto también se apoya en [N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime) para los servicios de la consola y en [RT64](https://github.com/rt64/rt64) para los gráficos.

Vigilante 8 y sus recursos pertenecen a sus respectivos titulares. Este proyecto es independiente y requiere una copia propia del juego.

## Android

El [launcher](android/app/src/main/java/com/v8recomp/launcher/LauncherActivity.java) permite elegir una ROM estadounidense en formato Z64. Verifica el tamaño y el SHA-256 antes de guardar una copia en el almacenamiento privado de la aplicación. También puede reutilizar una copia válida de una instalación anterior.

- Español e inglés, pantalla 4:3 o completa, 60 FPS o modo Clásico y resolución interna 1× o 2×.
- Controles táctiles automáticos, siempre visibles u ocultos. En modo automático se ocultan al conectar un mando.
- Dos botones táctiles, C1 y C2, con los combos del arma seleccionada. Cambian con el arma, se atenúan mientras recarga o si falta munición, y solo disparan esa arma.
- Con un mando, usa la cruceta para elegir una opción, A para activarla y START para iniciar el juego.

## Windows

Al abrir `Vigilante8Recomp.exe` sin argumentos aparece el launcher, con la ROM, el multijugador y los ajustes de imagen, ventana, monitor, resolución, FPS e idioma. Con la ruta de la ROM como argumento va directo al juego. La partida se guarda sola: misiones, mejoras y opciones, sin pulsar nada.

## Multijugador en red local

Hasta cuatro jugadores, cada uno en su teléfono o PC y con su propia pantalla. Todos tienen que estar en la misma red. En **Multijugador**, uno crea la sala y los demás la ven en su lista; si no aparece, se puede escribir la dirección que muestra. Empieza el dueño de la sala. Todavía está en pruebas.

Si alguien pierde la señal o se le cierra el juego, la partida sigue y puede volver a su coche. Hay chat (botón CHAT en Android, tecla T en Windows) y cada coche lleva encima el nombre de su jugador.

## Combos con un botón

Los botones C1 y C2 lanzan los dos combos del arma elegida, sin hacer la secuencia. En 2nd Offense hay un tercero, C3. Se iluminan cuando hay munición para lanzarlos.

| | C1 | C2 | C3 |
| --- | --- | --- | --- |
| Pantalla táctil | C1 | C2 | C3 |
| Mando | L3 | R3 | SELECT |
| Teclado (Windows) | 1 | 2 | 3 |

En Android se pueden cambiar los del mando en «Configurar controles». La tabla de secuencias no se publica: una copia compilada sin ella no tiene estos botones.

## Coches propios

En **Mods**, dentro del launcher, se importa un modelo `.glb`, `.fbx`, `.obj` o `.zip`, se coloca viéndolo en 3D, se le reducen los polígonos y se le pone nombre, foto, arma especial, sonidos y física. Quien sepa programar un poco puede hacer un arma especial nueva en Lua. Sale en el selector como un coche más, y en red se comparte solo con los demás jugadores. Ver [Coches propios](docs/COCHES_PROPIOS.md) y [Programa tu arma especial](docs/ESPECIALES_LUA.md).

## Pistas propias

En **Mods → Pistas** se pinta una pista nueva (terreno, suelo, salidas, armas y edificios) o se importa el terreno de un modelo 3D o de una imagen de alturas. Sale en el menú de escenarios, detrás de las 11 arenas, y en red también se comparte sola. Ver [Pistas propias](docs/PISTAS_PROPIAS.md).

## Vigilante 8: 2nd Offense

La segunda parte usa el mismo motor y ya se juega en Windows (las ocho arenas y la campaña, a 60 FPS y en pantalla ancha, y en red local hasta cuatro) y arranca en Android, donde se ha probado poco. Se elige en el mismo launcher, arriba. Los coches propios valen para los dos juegos. Todavía no tiene pistas propias. Está en español e inglés. Ver [2nd Offense](docs/SEGUNDA_OFENSA.md).

## Integración

| Ruta | Función |
| --- | --- |
| `android/app/src/main/` | Launcher, preferencias, entrada táctil y mandos |
| `src/android_main.cpp` | Puente JNI, ventana nativa y audio AAudio |
| `src/main.cpp` | Ventana, audio y entrada en Windows mediante SDL2 |
| `src/v8_launcher_win.cpp` | Launcher de Windows |
| `src/v8_net.cpp` | Sala, partida en red, reconexión y chat |
| `src/v8_notices_win.cpp` | Avisos y chat sobre el juego en Windows |
| `src/v8_car.cpp` y `src/v8_mods.cpp` | Lectura de los coches propios y su paso al juego |
| `src/v8_track.cpp` | Pistas propias. Ver [Pistas propias](docs/PISTAS_PROPIAS.md) |
| `src/v8_import.cpp` y `src/v8_editor.cpp` | Importador y editor de coches de los dos launchers |
| `src/v8_track_editor.cpp` | Editor de pistas de los dos launchers |
| `src/v8_script.cpp` y `src/v8_special.cpp` | Armas especiales en Lua: el script encerrado y su unión con el juego |
| `src/v82_hooks.cpp` y `src/v82_cars.cpp` | Unión con el juego de 2nd Offense, y sus coches propios |
| `src/v8_combos.cpp` | Botones de combos de los dos juegos |
| `src/v8_selector.cpp` | Coches propios en el selector de los dos juegos |
| `src/v8_room_win.cpp` | Sala de 2nd Offense en Windows: el launcher y el juego hablan por una tubería |
| `src/v8_steps.cpp`, `src/v8_hud.cpp` | Partidas en red y nombres sobre los coches, comunes a los dos juegos |
| `src/rt64_render_context.cpp` | Configuración gráfica y presentación de cuadros |
| `patches/` | Cambios propios sobre N64Recomp, N64ModernRuntime, RT64, plume y zstd |
| `tools/preparar_libs.py` | Descarga las librerías en su revisión base y aplica los parches |
| `tools/medir_android.py` | Registra FPS, tiempo de cuadro y temperatura por ADB |
| `tools/vigilar_android.py` | Graba 5 segundos de cada 10 por ADB y separa los cuadros con saltos sospechosos |
| `src/v8_hooks.cpp` y `src/register_overlays.cpp` | Registro de módulos del juego al cargarlos en memoria |

## Compilación local

Una clonación de este repositorio por sí sola es insuficiente para construir el juego. La preparación de la ROM, los símbolos, las tablas de módulos y la generación del código se realizan fuera del repositorio público. Los siguientes archivos son necesarios para la compilación completa.

- `lib/`, con N64Recomp, N64ModernRuntime, RT64, meshoptimizer, cgltf, ufbx y Lua en su revisión base y con los parches de este repositorio. Se prepara con `python tools/preparar_libs.py`, que necesita Git y Python 3.
- `RecompiledFuncs/` con las funciones C generadas localmente, `lookup.cpp` y `recomp_overlays.inl`.
- `include/v8_dlls.h` y `src/n_aspMain_rsp.cpp`, que contienen la tabla de módulos y el código del procesador de señal.

Los dos últimos grupos salen de la ROM y no se publican. Con esos componentes preparados, usa CMake 3.20 o posterior y un compilador C++20. En Windows, desde una consola de desarrollo de Visual Studio para x64 con Ninja disponible:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\Vigilante8Recomp.exe "ruta\a\Vigilante 8 (USA).z64"
```

Para Android, el script de empaquetado usa el SDK en `%LOCALAPPDATA%\Android\Sdk`, la plataforma 35, Build Tools 35.0.0, NDK 27.1.12297006 y un JDK con `javac` y `keytool` en el PATH.

```powershell
$ndk = "$env:LOCALAPPDATA\Android\Sdk\ndk\27.1.12297006"
cmake -S . -B build-android-arm64 -G Ninja -DCMAKE_BUILD_TYPE=Release `
  "-DCMAKE_TOOLCHAIN_FILE=$ndk\build\cmake\android.toolchain.cmake" `
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_shared
cmake --build build-android-arm64
.\android\build_apk.ps1
```

El APK de desarrollo se firma con una clave local y se guarda en `android/build/`. Para instalarlo por ADB, añade `-Install` al script. La selección de la ROM se hace en el dispositivo.

## Contribuciones

Mantén las ROM, los recursos del juego, el código decompilado o recompilado, los símbolos extraídos, las claves de firma y los binarios fuera de las contribuciones. Para informar de un fallo, indica la plataforma, el dispositivo, los ajustes gráficos y los pasos para reproducirlo.

## Licencia

El código propio de este repositorio se distribuye bajo la [GNU GPL versión 3](LICENSE), la misma licencia que N64ModernRuntime, con el que se enlaza. Los archivos de `patches/` conservan la licencia del proyecto que modifican.

La licencia no cubre Vigilante 8, su código ni sus recursos, que pertenecen a sus titulares.

| Componente | Licencia |
| --- | --- |
| N64ModernRuntime | GPL-3.0 |
| N64Recomp, RT64, plume, re-spirv, hlslpp, o1heap, miniz, im3d, sse2neon, nlohmann/json, meshoptimizer, cgltf, ufbx, Lua | MIT |
| SPIRV-Cross | Apache-2.0 |
| zstd, xxHash, concurrentqueue | BSD |
| SDL2, nativefiledialog | zlib |
