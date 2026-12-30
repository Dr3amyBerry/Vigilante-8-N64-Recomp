# Notas para Vigilante 8: 2nd Offense

Lo aprendido con el primer juego, ordenado para no repetir el camino. Salvo en «Estado» y donde se indique, todo se refiere a Vigilante 8 (USA).

## Estado

**Arranca y se juega en Windows** desde el 29 de diciembre de 2026. ROM: versión USA, SHA-256 `46bc15e6fa247275c6c5683cbd4f32646247de9952da68078582eee43d30b4ce`, 12 MB. El ejecutable es `build/Vigilante82Recomp.exe` y solo se compila si existe el código traducido, que es local.

**También arranca y se juega en el TECNO** desde el mismo día: menús, demos y una partida arcade de medio minuto en Bayou, a 55-60 FPS con una bajada a 51. Las otras siete arenas y los demás modos no se han probado en el teléfono.

**El launcher es común a los dos juegos**, en Windows y en Android: arriba se elige el juego y cada uno recuerda su ROM.

Comprobado con partidas automáticas:

- Avisos, logotipos, título, menús, selección de piloto y de rivales, pantalla de carga y demostración.
- Partida arcade en las ocho arenas, a 60 FPS en el PC de pruebas y sin cierres.
- Todos los modos hasta entrar en la partida: arcade, misión y supervivencia; versus, cooperativo y misión de dos; y pelea de cuatro, también a 60 FPS. Equipos y Acoso (*Smear*) se han probado en red, con tres copias.
- **La campaña entera**, con dos pilotos: las ocho misiones seguidas, la ruta en el mapa y el final de cada uno con sus imágenes y su texto. Se ganó con el interruptor `V8_WIN`, que destruye a los rivales; nadie la ha ganado jugando.
- Perder, repetir y volver al menú; los resultados de arcade y supervivencia; y una partida de siete minutos en Harbor, siempre a 60 FPS y sin cortes de sonido.
- **La partida se guarda sola**, con las misiones, las mejoras de los coches y las opciones. Es común a los dos juegos: ver [ESTADO](ESTADO.md#guardado-automático).
- El usuario ha jugado una partida completa con un mando en Windows, y fue bien.
- Menú de pausa, salida al título y páginas de opciones: estado, memoria, dificultad, mandos.
- Pantalla ancha: terreno, objetos, cielo, agua y destellos llegan a los lados, también con la pantalla partida. Resolución Ultra de fábrica.

**Está en español**, como el primero: menús, opciones, consejos, objetivos, avisos de la partida, las 120 historias de los pilotos y los finales. Los créditos y los nombres de coches y pilotos quedan igual. Comprobado en Windows en los menús, casi todas las páginas de opciones, la misión de uno y de dos, la pausa, la carga, los resultados y dos finales. Los demás finales y muchos avisos de la partida no se han visto en pantalla. Los consejos que enseñan combos solo están en las copias locales.

**Se juega en red** entre varias copias en el PC desde el 30 de diciembre, con el mismo sistema que el primero ([ESTADO](ESTADO.md#multijugador-en-red-local)): duelo en las ocho arenas, cooperativo en cuatro, la misión para dos, y los tres modos de varios jugadores (pelea con cuatro; equipos y acoso con tres). Se compararon hasta 22.000 pasos por partida (6 minutos de juego), varias partidas seguidas, la pausa abierta por cada jugador y un corte de señal de 6 segundos, sin una sola diferencia. Cada uno ve su coche a pantalla completa y los nombres de los demás. La sala del launcher es la misma para los dos juegos ([ESTADO](ESTADO.md#la-sala)). **Sin probar:** en el teléfono, nada de la red del segundo juego; y en Windows, los avisos y el chat de la partida vistos en pantalla.

**Los coches propios funcionan** en Windows desde el 30 de diciembre: los mismos que en el primero, con su modelo, su foto, su física, sus sonidos y su arma especial, prestada o en Lua. Se han probado en el selector (uno, dos y cuatro jugadores), en arcade y en tres misiones seguidas, con turbinas, hélices, esquís y el coche mejorado del todo, y en red (duelo de 24.000 pasos y cooperativo de 22.200), donde se reparten solos y no hubo ninguna diferencia. Ver [COCHES_PROPIOS](COCHES_PROPIOS.md#en-2nd-offense).

**Los combos tienen botón**, como en el primero, pero aquí son tres por arma y seis armas: 18. Cada uno pide su munición, y el botón solo se enciende si la hay. Comprobados los 18 en Windows, también en red (19.200 pasos sin diferencias) y con las teclas de verdad. Falta probarlos con un mando de verdad y en la pantalla táctil del teléfono. Ver [ESTADO](ESTADO.md#cómo-probar).

Falta o no está comprobado:

- **Fallos visuales.** Arreglados el agua cortada a los lados, las rayas del marcador, el fondo pixelado de la carita, los destellos a toda la pantalla y la cámara que se metía bajo el suelo al terminar. Puede haber más. Queda una rendija de un píxel entre dos paredes de la central nuclear: el hueco está en el modelo original.
- El sonido salía hecho un caos hasta el 29 de diciembre: el juego fabricaba casi el doble de audio y se tiraba el sobrante varias veces por segundo. Ahora no sobra ni falta nada en un minuto de partida, pero falta escucharlo.
- Pistas propias y HUD movible: `src/v82_hooks.cpp` los deja vacíos.
- En Android: siete arenas, los demás modos, el sonido de oído, y cómo quedan los botones táctiles sobre los menús.

Lo que se sabe del juego:

- **Es el mismo motor.** De 1.113 funciones del binario principal de Vigilante 8, 573 aparecen idénticas si no se cuentan las direcciones. Otras 258 se parecen mucho.
- **Mismos formatos:** compresión LZSS, árbol de archivos (raíz en `0x80195040`) y módulos reubicables.
- **Microcódigos:** gráficos F3DEX 2.08 (el primero usa 2.06) y audio `n_aspMain` idéntico, en `0x442E0` de la ROM.
- **28 módulos:** 8 arenas en `LEVELS` (Harbor, SteelMil, Bayou, Olympic, Nuclear, Launch, Route66 y Oilfield), 18 vehículos en `SHARED` y 2 en `SHELL`. Hay varios cargados a la vez: la arena y los coches de la partida.
- **Traducción:** N64Recomp procesa 1.638 funciones y termina sin errores.

Interruptores de prueba: `V8_ARENA=Bayou` cambia la arena elegida en el menú, `V8_RESOLUTION=0..2` la resolución, `V8_PADS=2` conecta un segundo mando que repite los botones del primero, y `V8_INPUT` y `V8_DEMO_CAPTURE` funcionan como en el primer juego. `V8_WIN=2` gana cada partida poco después de empezar, y `V8_WIN=-2` la pierde.

Cómo conviven los dos juegos:

- **Android:** un solo paquete con dos bibliotecas, `libv8recomp.so` y `libv82recomp.so`. Las dos tienen las mismas funciones JNI, así que el segundo juego va en su propio proceso (`:game2`, `SecondGameActivity`) y `NativeBridge` carga la suya según el proceso. `Game.java` tiene lo que cambia de uno a otro.
- **Windows:** dos programas en la misma carpeta. El launcher está en `Vigilante8Recomp.exe` y abre el segundo con sus opciones (`--size`, `--detail`, `--fullscreen`…). Abrir `Vigilante82Recomp.exe` sin opciones lleva al launcher con el segundo juego elegido.
- `include/v8_game.h` tiene los nombres y el identificador de cada uno.
- La ROM se reconoce por su contenido: se elija donde se elija, va al juego que toca. En Android también sirve copiarla por cable a la carpeta `roms` de la aplicación.
- Prueba en el teléfono: `debug.v8.autoplay 1` entra solo en una partida y conduce, y `debug.v8.arena Bayou` cambia la arena.

## Qué se aprovecha

| Parte | ¿Sirve tal cual? |
| --- | --- |
| Parches de RT64, plume y zstd | Sí, son del renderizador. Conviene repasar los que se ajustaron mirando este juego: profundidad suave, recortes a pantalla completa y `shouldHoldPresent` |
| Parches de N64Recomp y N64ModernRuntime | Sí |
| Launcher de Android, controles, audio, medición y caja negra | Sí. Cambian el SHA-256 de la ROM, el nombre y el identificador del paquete |
| `src/v8_hooks.cpp` | La lógica sí, si el motor es el mismo. **Ninguna dirección** |
| Traducción | El mecanismo sí, los textos no: los suyos están en `src/v82_texts.cpp`. A varias letras de sus fuentes les faltan los acentos, y se dibujan en una copia |
| Símbolos, configuración local y tablas de módulos | No. Se generan de la ROM nueva |

## Orden de trabajo

1. **Comprobar la ROM.** Anotar región, SHA-256, punto de entrada y microcódigos de gráficos y audio. RT64 escribe el gráfico detectado: `matched GBI`.
2. **Separar código y datos** del binario principal y buscar los módulos comprimidos.
3. **Encontrar las funciones de libultra** antes que las del juego. Las que tocan hardware directamente se sustituyen; las del Controller Pak deben responder «sin memoria conectada» o los menús se bloquean.
4. **Enganchar la carga y descarga de módulos.** Sin eso, la primera llamada a una arena cierra el juego.
5. **Arrancar en Windows** hasta los menús. Después una partida, y solo entonces Android.
6. **Montar las herramientas** antes de arreglar nada visual: partida automática, elección de arena, caja negra y `cuadros_rotos.py`. Sin ellas se perdió mucho tiempo mirando vídeos.
7. **Limitar a un cuadro por refresco** y medir los FPS reales con el contador del bucle.
8. **Pantalla ancha**, siempre a la vez que los búferes ampliados.
9. **Rendimiento**, con un perfil delante.

## Qué hay que volver a localizar

Direcciones del primer juego, para saber qué se busca y cómo reconocerlo.

| Qué | Vigilante 8 | Cómo reconocerlo |
| --- | --- | --- |
| Carga y descarga de módulos | `0x80128F5C`, `0x80129078` | Recibe una ruta `TERRAIN\...` o `SHELL.DLL` y devuelve la dirección base |
| Lectura del mando con espera activa | `0x80128A3C` | Bucle que compara dos índices del búfer de mandos. Sin ceder el turno, el audio se queda sin tiempo |
| Contador del bucle principal | `0x80190ACC` | Sube uno por cuadro real. Es la única medida de FPS fiable |
| Espera del refresco | `0x8012B8B8` | Resta dos contadores de refrescos, `0x80181740` y `0x8018152C` |
| Tamaño de la vista | `0x801981C4`, `0x80198230` | Ancho y alto de la cámara, 640 en Ultra |
| Matriz de la cámara | `0x80198238` | Enteros de 16 bits divididos entre 4096 |
| Modo de juego y pantalla dividida | `0x80181561`, `0x80181530` | 0 aventura, 1 arcade |
| Resolución del Expansion Pak | `0x80190158` | 0, 1 o 2 |
| Descarte por ancho de cámara | Ver [Pantalla ancha](ESTADO.md#pantalla-ancha) | Comparaciones con el ancho de la vista |
| Búferes de terreno y listas de dibujo | Ver [Pantalla ancha](ESTADO.md#pantalla-ancha) | Dos copias seguidas que se alternan por cuadro |
| Lectura de la profundidad por la CPU | `0x80142224` | Los destellos miran si algo tapa la luz. Es el único lector de profundidad encontrado |
| Reproductor de música | `0x80162440`, `0x80162470` | Tabla de 45 comandos |

Localizado en 2nd Offense y comprobado en marcha:

| Qué | 2nd Offense |
| --- | --- |
| Carga y descarga de módulos | `0x8012C0C0`, `0x8012C1DC` |
| Ruta de la arena que devuelven los menús | `0x80129D7C`, en `$v0` (`Levels\Route66.exp`) |
| Lectura del mando con espera activa | `0x8012CBE8`; índices en `0x8019F760` y `0x8019FF90` |
| Bucle principal, su contador y la espera del refresco | `0x80129CCC`, `0x801982E4`, `0x8012A378` |
| Contadores de refrescos | `0x8018F570` y `0x8018F0D0` |
| Demostración en marcha | `0x8019FF98` |
| Ancho, alto y distancia focal de la vista | `0x801F69B4`, `0x801F6A20`, `0x801F69B0` |
| Centro y esquina de la vista | `0x801F6AF8`, `0x801F6AFC`, `0x801F6B00`, `0x801F6B04` |
| Matriz de la cámara | `0x801F6A30` |
| Modo de juego y pantalla dividida | `0x8018F0D9`, `0x8018F0D4` |
| Resolución del Expansion Pak | `0x80197FD9` (0, 1 o 2) |
| Número de lista y de imagen | `0x8018F0C8`, `0x8018F0CC` |
| Descarte de objetos por ancho | `0x80144538`, `0x80147A34` |
| Terreno: qué parte del suelo se ve y descarte de cada trozo | `0x80135B58`, `0x80134804` |
| Cielo | `0x801366E0`, `0x801368B0` |
| Planos de agua | `0x8012D474`, `0x8012DD9C` |
| Destellos y lectura de la profundidad | `0x80136FBC`, `0x80136AB4` |
| Vértices del terreno y listas de dibujo | `0x801C38C0` (2 × `0x14000`), `0x80004000` (2 × `0x10000`) |
| Reproductor de música | `0x8016B65C`, también con 45 comandos |
| Lista de coches y objetos, árbol del escenario y personaje | `0x801FEBC8`, `0x801FEBB4`, `0x801FEDE0` (la primera, comprobada; las otras, deducidas) |
| Un coche en esa lista | Nodo: siguiente en `+0`, objeto en `+8`. Objeto: `+8` vale 2, número en `+0xA` (negativo si es un jugador), vida en `+0x1C`, cámara en `+0xEC` |
| Destruir un coche, con aviso y sin él | `0x8014FF8C`, `0x8014FBC4` |
| Repaso de los coches, cada pocos segundos, y su cuenta | `0x8014AF08`, `0x801FEF10` |
| Objetivos de la misión | `0x801F6B80`: `[0]` lo cumplido de B, `[2]` lo que pide, `[3]` cuántos quedan para A. Los marca `0x80148B88` y los comprueba `0x8014882C` |
| Misiones y mejoras | `0x80197FF0`: 10 bytes por piloto, 18 pilotos y 4 jugadores. Los dos primeros son las misiones: el bit más alto es la que toca |
| Piloto, misión en curso, ganada y con todos los objetivos | `0x801FEDE0`, `0x80197FEC`, `0x8018F0DB`, `0x801982F0` |
| Dificultades, nombres y botones de los jugadores | `0x801982EC` y `0x80198304`, `0x801982C0`, `0x8018F0A8` |
| Volumen de música y efectos, y estéreo | `0x801EFF6A`, `0x801EFF68`, `0x8018F558` |
| En los menús | `0x8018F0DC` |
| Resultados y cuenta del final | `0x80128F54`, `0x801982F4` |
| Cámara: su paso, y la altura del suelo en un punto | `0x80160880`, `0x80133204` |
| Un objeto | Función `+0`, marcas `+4`, clase `+8`, número `+0xA`, vida `+0x1C`, ejes `+0x20`, posición `+0x34`, radio `+0x58`, modelo `+0x5C`, cajas de choque `+0x60`. Los disparos son de clase 8 |
| En un coche | Tipo de ruedas `+0xAC` (0 normales, 1 turbinas, 2 hélices, 3 esquís), que cambia `0x80154888`; piloto `+0xDC` |
| Coches de los jugadores | `0x801F6B70` |
| Lo que hace el jugador en cada paso | `0x80151E28`: acciones en `$s4`, coche en `$s3`, mando en `$s7`, con las últimas direcciones en `+4` |
| Armas del coche | Los tres huecos en `+0x120`, el elegido en `+0xAE`, la recarga en `+0xB6`. En el arma, la munición es `+0x1C` |
| Colocar, crear, añadir y quitar un objeto | `0x801429AC`, `0x80141E44`, `0x80146B88` (calcula el radio), `0x80146F00` |
| Reparar, dañar y empujar un coche; explosión | `0x80151344`, `0x801512AC`, `0x80141070`, `0x80163480` |
| Sonido: canal libre, sonar en un sitio, empezar | `0x801377F4`, `0x801381BC`, `0x8016A8F8` |
| Aviso en pantalla, azar y vibración | `0x80127AD0`, `0x80140964`, `0x8012D088` |
| Piloto con las cuatro mejoras completas | `0x8014C7E0`; el coche mejorado es el modelo 21 puestos más allá |
| Color del destello a toda la pantalla | `0x80198870`; se dibuja en `0x8012B498` |

El terreno no necesita el arreglo de las esquinas del primer juego: aquí ya calcula bien qué parte del suelo entra en la vista. Los vértices y las listas se mueven a los mismos sitios altos que en el primero.

### Lo aprendido al arrancarlo

- **Las direcciones de datos salen por votación.** En dos funciones idénticas, cada dirección del primer juego ocupa el mismo lugar que la del segundo. Contando los votos de todas las parejas salió casi toda la tabla de arriba sin leer el código.
- **Mirar el código de salida, no el recuento.** N64Recomp se paró por un nombre que no existía y el recuento de funciones parecía bueno.
- **Hay basura delante y detrás de algunas funciones.** Un inicio o un tamaño mal puestos no fallan al traducir, sino al llamarla: «Failed to find function at…».
- **Si no dibuja nada, mirar primero quién espera.** Faltaba ceder el turno en la lectura del mando.
- **Una arena son dos archivos, el mapa y el módulo.** El primer interruptor de prueba cambiaba solo el módulo, y ocho partidas «en ocho arenas» eran todas la Ruta 66. Se vio al mirar las imágenes: el registro decía el nombre correcto.
- **El ancho de la vista se lee en más sitios que el descarte.** Hay que revisar todas las lecturas: el agua se cortaba a los lados porque calcula ella sola su rectángulo.

## Trampas que costaron tiempo

- **Las imágenes presentadas no son FPS.** Cada cuadro envía dos listas de dibujo (escena y HUD) y las demos van fijas a 30.
- **El ensamblador escrito a mano** de `realloc` y `calloc` vuelve por un registro que no es el habitual y necesita un arreglo manual.
- **Dividir entre cero** no detiene una N64, pero sí un PC.
- **El juego lee parte de lo que dibuja.** El icono del coche sale de ahí. Quitar toda la copia a RAM lo rompe; quitar solo la de las imágenes que van a la pantalla duplica los FPS sin tocarlo (`skipDisplayBuffers`). Es lo primero que hay que activar.
- **La profundidad se puede contestar sin GPU.** Si el juego solo consulta unos píxeles, `DepthProbe` los calcula con los triángulos de la escena. Solo hay que localizar la función que lee.
- **Una cola con varios hilos que escriben puede no respetar el orden.** `moodycamel` no lo garantiza entre productores distintos. Parecía un fallo gráfico y era un cambio de pantalla adelantado.
- **La GPU del móvil puede entregar datos viejos** cuando otra aplicación la usa a la vez, y grabar la pantalla cuenta. Un repaso de barreras y esperas no lo arregló; pasar ese cálculo a la CPU, sí.
- **Hay fallos que dependen de la partida.** Unas grabaciones salen perfectas y otras llenas de errores con el mismo APK. Hacen falta varias partidas antes de dar algo por arreglado.
- **Los menús comparten memoria** entre imágenes de distinto tamaño, y también con la profundidad de la partida.
- **Más terreno a la vista desborda los búferes.** Ampliar la vista sin moverlos corrompe memoria y el fallo sale en otro sitio.
- **Un fallo que solo sale en el móvil puede ser de ritmo.** Las posiciones viejas aparecían solo con FPS irregulares. En Windows se reproducen forzando el desajuste.
- **Comparar dos versiones exige la misma escena.** La primera arena pasa de 25 a 15 FPS al cambiar de zona. Es mejor alternar las dos variantes dentro de una partida.
- **Comprobar que la prueba prueba algo.** Dos veces una comparación dio «todo igual» porque se comparaba algo consigo mismo. Conviene meter un error a propósito y ver que lo detecta.
- **La Mali-G52 no tiene `descriptor_indexing`** y D3D12 cuelga la AMD de pruebas: usar Vulkan en los dos equipos.
- **RT64 podía escribir fuera de la memoria de texturas** al saltar filas en una carga. Ya está corregido en `rt64.patch`; si se parte de un RT64 limpio, hay que llevarse ese arreglo.
- **Una prueba necesita una referencia fiable.** La de texturas daba diferencias porque el código original también fallaba. Se vio al compararlo con una versión sencilla, sin atajos.
- **Una captura buena no demuestra nada si el fallo es intermitente.** El recuadro del menú salía 2 de cada 9 veces, según el instante de pulsar START. Primero hay que saber cuánto falla y repetir otras tantas veces después del arreglo.
- **La proporción de la imagen debe ser la misma en todo un menú.** El modo de vídeo cambia un cuadro después que el dibujo; un 0,8 % de diferencia dejaba restos al cambiar de piloto. Hay que recorrer los menús enteros en pantalla ancha, no solo cruzarlos.
- **Los menús leen de la memoria lo que dibujaron antes.** La copia de la pantalla a la memoria del juego solo se puede quitar en partida.
- **Hay pantallas que el juego dibuja una sola vez.** Cualquier regla que espere «al siguiente cuadro» necesita una salida por tiempo, o la pantalla se queda en negro.
- **Al volver a una app de Android la superficie es otra.** Hay que cambiarla y repintar. El juego cuenta refrescos y no tiempo real, así que basta con parar los refrescos para pausarlo sin saltos.
- **Cambiar el orden del HUD y la escena rompe lo que cuenta con «la imagen anterior».** Fallaron los destellos del sol (dos listas que se turnan) y el menú de pausa (elige la imagen por su número). Antes de tocarlo, buscar quién usa el número de imagen (`0x80181528`) y el de lista (`0x80181524`), y probar la pausa, los destellos y la salida de la partida.
- **Traducir al dibujar, no en memoria.** La primera traducción cambiaba los textos dentro de los módulos: obligaba a caber en el hueco del original y se dejaba la mitad sin traducir. Basta con localizar las funciones que miden, parten y pintan texto. La lista de lo que falta sale sola con `V8_TEXTS=1`.
- **Mirar en qué orden pinta y pega cada menú.** Si pega la imagen del cuadro anterior y luego dibuja la nueva, todo pasa por la memoria y en el móvil va a menos de la mitad. Cambiar el orden en el juego costó dos líneas.
- **Medir cada versión de una pantalla.** El selector tiene cuatro. Se arregló y se midió la de dos jugadores, y la de uno siguió lenta sin que nadie lo notara.
- **Llevar un mapa de la memoria que se añade** (está en `docs/ESTADO.md`). Dos piezas propias llegaron a compartir el mismo sitio.
- **No todo es un fallo.** El coche aplastado con las ruedas torcidas es del juego original. Conviene mirar la consola o un vídeo antes de arreglar.

- **Los combos ya tienen botón en el primer juego.** Para llevarlo hay que localizar estas piezas: la función que lee las acciones del jugador (`func_80147210`), el número de arma seleccionada (coche `+0xB3`), los tres huecos de armas (coche `+0x110`), la munición (arma `+0xC`), la función de cada arma (arma `+0x64`), la recarga (coche `+0xAE`) y las últimas direcciones (mando `+4`). La función que da las armas iniciales (`func_80146ACC`) sirve para probar sin tener que recogerlas. Ya está en los dos juegos: [v8_combos.cpp](../src/v8_combos.cpp) es común y tiene una tabla de posiciones para cada uno.

- **El HUD se mueve sin tocar el juego.** Buscar la función que lo dibuja (tiene muchas órdenes `0xE4`), registrar qué rectángulos salen entre dos puntos de ella y añadir un `SetRectAlign` al empezar cada pieza. Hay que usar los orígenes de RT64 y poner `extAspectRatio` en `Expand`. Las posiciones de los paneles estaban en una tabla (`0x80186C00`), con una fila por tipo de pantalla dividida.

## Rendimiento

Lo medido en el primer juego está en [Rendimiento](ESTADO.md#rendimiento). La regla que sirve para el segundo: primero mirar qué hilo está ocupado todo el tiempo y separar su trabajo de sus esperas. Optimizar cualquier otro hilo no sube los FPS.

Después de cada mejora hay que volver a medir, porque el límite cambia de sitio. En el primer juego pasó de la copia a RAM al hilo gráfico, y de ahí a las esperas del hilo que dibuja.

Lo que conviene comprobar pronto, por orden:

1. **Presentaciones repetidas.** Contar cuántas muestran una imagen que no ha cambiado. Eran más de la mitad.
2. **Texturas que se borran y vuelven.** Contar cuántas subidas son de texturas ya vistas. Eran casi todas.
3. **Pasadas de dibujo separadas.** En la GPU de un móvil, un simple borrado en una pasada aparte cuesta casi 3 ms.
4. **CPU y GPU en fila.** Si el hilo que dibuja espera a la GPU antes de preparar la escena siguiente, los dos tiempos se suman. Solaparlos fue la mayor mejora de todas: de 27 a 57 FPS. Lo hace RT64, así que debería servir tal cual si el segundo juego dibuja de forma parecida.
5. **La GPU parada a ratos también va más lenta.** Al mantenerla ocupada, cada escena pasó a costar menos de la mitad. Un tiempo de GPU alto no siempre significa que la escena sea pesada.
6. **RT64 adivina a cuántos FPS va el juego.** Si se equivoca tras unos cuadros lentos, crea cuadros intermedios y no se recupera. Hay que decirle el ritmo cuando se está en partida.
7. **Las huellas de memoria cuestan más de lo que parece.** Eran un tercio del hilo gráfico.
8. **Buscar esperas en el hilo equivocado.** Quien espera debe ser el que necesita el resultado, y si puede ser la GPU con un semáforo, mejor que la CPU.
9. **Imágenes viejas en memoria reutilizada.** RT64 sigue vigilando las imágenes de los menús aunque el juego use ya esa memoria para otra cosa, y sube cada cambio. Causaba tirones de varios segundos. Antes de culpar a algo que se ve en pantalla, apuntar la dirección y el tamaño de lo que se sube.
10. **Una o dos partidas a 60 no demuestran nada.** Los bajones intermitentes salían en la mitad de las partidas. Hacen falta al menos cuatro o cinco antes de decir que un cambio mejora o empeora.
11. **El retraso de los controles se mide con marcas que viajan con la imagen.** Buscar la imagen por su dirección al mostrarla confunde un cuadro con otro, porque el juego alterna tres. La marca se pone cuando el juego pide mostrarla. Lo que más lo reduce es sostener los 60 FPS y mostrar cada imagen en cuanto el juego la entrega (`set_show_on_swap`).
    Después hay que mirar tres cosas más. Si el juego dibuja el HUD sobre la imagen anterior, todo sale un cuadro tarde. La pantalla de un móvil no va a 60 exactos (la del TECNO, a 60,25), y con un ritmo fijo las imágenes hacen cola. Y el hilo que muestra no debe esperar a la GPU. Con las tres se pasó de unos 80 ms a unos 60.
12. **Tras tocar el orden de las imágenes, comparar cuadros seguidos.** Los FPS salían perfectos mientras las imágenes iban y volvían. Solo se vio comparando cada cuadro con el de dos antes.
13. **Al salir, los hilos del juego siguen vivos.** Nadie los espera. No se puede liberar nada que usen, ni cerrar el sonido con su candado cogido.
14. **Guardar las pulsaciones hasta que el juego las lea.** Si solo se guarda el estado actual, un toque muy corto se pierde. La configuración de los controles de Android no depende del juego y sirve para los dos.
15. **Comprobar pronto si la partida es repetible.** Misma semilla, un paso por cuadro y mismos botones deben dar la misma huella en el PC y en el teléfono. En el primero salió exacta, y eso permite un multijugador que solo envía botones.
    Cada aparato dibuja y **oye** cosas distintas, y ninguna de las dos puede gastar azar de la partida. El tono de los sonidos lo gastaba, y solo se notaba en dos arenas de once. Para encontrarlo: apuntar en cada paso qué función pide números al azar y comparar los dos registros; el primer paso distinto da el nombre. Hay que probar todas las arenas.
16. **Buscar lo que depende del tiempo real antes de hacer el multijugador.** Basta con ver quién llama a `osGetCount`. En el primero, la búsqueda de caminos de los rivales tenía un límite en tiempo y otro en vueltas.
17. **No ceder el turno entre escribir los botones y que el juego los lea.** Otro hilo puede meter una lectura del mando local y separar las partidas.
18. **Comparar el estado paso a paso.** Un interruptor que escriba los coches en cada paso señala el paso exacto en que dos partidas se separan, y casi siempre la causa.
19. **La sala y los launchers no dependen del juego.** `v8_net` y las pantallas sirven tal cual: solo hay que cambiar la huella de la ROM, el título y `kVersion`.
20. **Una sola máquina decide los botones de cada paso.** Si cada aparato usa los suyos sin esperar confirmación, una pérdida de señal separa las partidas. Con el servidor decidiendo y guardándolo todo, volver a la partida es solo recalcular lo que falta.
21. **Para colocar algo sobre un coche, copiar cómo el juego coloca la mira.** Da la matriz, la posición buena y los límites de la pantalla.
22. **Hacer pronto un piloto automático y un modo rápido.** Una hora de partidas en red cabe en unos minutos, y salen fallos que a mano no se ven. Encontró un cierre y un aviso falso en su primer día.
23. **Datos que necesita el piloto.** La lista de coches y objetos sueltos (`0x801A03B0`; coche si el byte 4 es 2, objeto que recoger si el número en `+6` es `0x20` o más), el árbol del escenario (`0x801A0398`), los números del primer y último objetivo (`0x801A038C` y `0x801A056C`) y el personaje (`0x80186AE0`: menos de 6 son vigilantes). La marcha atrás es la cruceta hacia abajo; B es el freno de mano.
24. **Los avisos del RSP deben llegar en orden.** El arreglo está en `ultramodern` y sirve para los dos juegos. Los fallos de este tipo solo salen con el equipo cargado: hay que probar con otros programas ocupando la CPU.
25. **En la huella de la partida no pueden entrar direcciones ni canales de sonido.** Son distintos en cada aparato y no cambian nada.
22. **Hace falta un modo rápido sin dibujar ni sonar.** `v8_catching_up` y `set_fast_refresh` sirven para reconectar, y también para llegar pronto a un punto de la partida en las pruebas.
26. **Un juego parado no siempre está colgado.** Con tres o cuatro jugadores, el primero espera a que alguien pulse A al acabar de cargar, sin dibujar nada. Mirar la pila del hilo del juego dice en un momento si espera un botón o da vueltas.
27. **Cuidado al dejar elegir lo que está bloqueado.** El código del menú da por hecho que no puede pasar, y tenía un bucle que solo acababa en un piloto libre.
28. **Los sonidos son globales, no de cada coche.** Usa *libmus*, con un banco que ya está en memoria. Para meter uno nuevo basta otro banco para un solo sonido. Ojo: por encima de 44 100 Hz la biblioteca lo silencia sin avisar, y parece que no suena.
30. **El lector y el editor de coches valen casi enteros.** `v8_car.cpp`, `v8_import.cpp` y `v8_editor.cpp` no saben nada del juego, salvo las medidas de las bases. Solo hay que rehacer el paso al formato del juego, en `v8_mods.cpp`.
31. **Una textura rayada suele ser el `dxt` de `LoadBlock`**, no la imagen. Con 64 píxeles y 16 colores es `0x200`.
29. **Un objeto busca sus piezas en su propio modelo.** Por eso un arma especial funciona en cualquier coche si se crea con el modelo de su dueño y ese modelo está cargado.
32. **Un arma nueva es un objeto con una función nuestra.** `add_loaded_function` registra una función de C++ en una dirección que el juego no usa, y el juego la llama como a cualquiera de las suyas. Hay que localizar estas piezas: crear un objeto (`func_80137028`), ponerlo en el mundo (`func_8013A918`), quitarlo (`func_8013ABDC`), el choque de dos objetos (`func_80139488`), el daño (`func_801466D4`), el empujón (`func_801337EC`), la altura del suelo (`func_8013F698`) y el recorrido de los objetos en cada paso (`func_8013B458`). El script y sus límites (`v8_script.cpp`) valen sin tocar nada.
33. **En un choque, el juego llama primero al objeto más antiguo.** Un disparo que decide su daño al chocar tiene que llevar 0 hasta ese momento, o el coche lo recibe antes o dos veces.
34. **No destruir nada mientras el juego recorre una lista.** Se apunta y se hace al empezar el paso siguiente.
35. **Un archivo del juego se cambia al abrirlo.** Basta con enganchar la búsqueda y la lectura del cartucho y dar una dirección más allá del final. Sirve para cualquier archivo, sin tocar el código que lo interpreta.
36. **Las arenas son datos casi del todo.** Terreno, suelo, salidas, armas y mapa de la IA van en el `.EXP`; el formato está en [PISTAS_PROPIAS](PISTAS_PROPIAS.md). Primero hay que mirar si la segunda parte usa los mismos trozos.
37. **Los menús se alargan sin rehacerlos.** Las arenas y los pilotos salen de una lista y una tabla. Copiarlas fuera de la memoria del juego, con lo nuevo al final, basta para añadir entradas en todos los modos y también en red.
38. **El editor de pistas no sabe nada del juego.** `v8_track_editor.cpp` guarda dibujos y un `track.json`. Si la segunda parte usa el mismo formato de arena, solo cambian la lista de bases y `build` en `v8_track.cpp`.
39. **Los objetos quietos necesitan su árbol.** Una arena sin el trozo `BSP ` se cierra en cuanto tiene un edificio. Los formatos de modelos, choques y restos están en [PISTAS_PROPIAS](PISTAS_PROPIAS.md#edificios).
40. **Probar los ejes con un dibujo que no sea simétrico.** Cuatro colores, uno por esquina, y mirar también lejos del centro. Las pistas propias salieron en espejo y con zonas cambiadas, y con mapas parecidos por todos lados no se notaba.

41. **Dos funciones casi iguales se cambian de nombre sin que nada falle.** `osAiGetLength` y `osAiGetStatus` solo se diferencian en el registro que leen (`0xA4500004` y `0xA450000C`), y emparejar por parecido las cruzó. El juego arrancaba, sonaba y el registro no daba errores. Lo delató el contador `overflows` de `[Audio]`, que en el primer juego es 0. Tras emparejar, comparar los registros del hardware que toca cada función del sistema.
42. **Los menús solo dibujan un texto cuando cambia.** Para esperar a un texto en una prueba hay que recordar los ya dibujados. Con `V8_INPUT="@JUGADORES<1000/JUGADOR>8000,w100,0400"` se pulsa START hasta que sale un texto y después lo demás; no depende de lo que tarde en cargar.
43. **Una rejilla de tamaño fijo se corta en pantalla ancha.** El agua con olas se hacía con 31 × 31 cuadros como mucho, contados desde una esquina de la caja que encierra la vista (`func_8012DD2C`). En panorámico faltaban los del otro lado y se veía el fondo marrón. Ahora `v8_hook_water_tiles` hace solo los cuadros visibles: 639 como mucho, frente a 961. Además, cada vista tiene sus vértices; antes, en pantalla partida, todas usaban los mismos.
44. **Una esquina en unidades enteras se queda corta.** El mar liso del fondo (`func_8012D410`) redondea sus cuatro esquinas hacia abajo, y a esa distancia una unidad son varios píxeles. Lo rehace `v8_hook_plane_corners`, con margen a los lados y un poco por debajo de las olas.
45. **Una raya de un píxel junto a una imagen es su tamaño mal declarado.** El marcador (`func_8014D538`) daba el ancho redondeado a 16, o sin restar 1, y el filtro mezclaba una columna o una fila ajena. Se corrige en la orden `0xF2` de cada dibujo.
46. **Lo que se guarda y se repone muchas veces tiene que volver idéntico.** Los menús guardan el fondo que hay debajo de la carita y lo reponen en cada cuadro. RT64 añadía tramado al dibujar y otra vez al escribir en la memoria, siempre hacia arriba, y el recuadro acababa blanco. Ahora `DitherTo5Bits` (`rt64_formats.h`) reparte por igual hacia arriba y hacia abajo, y conserva los colores que ya tienen cinco bits. En este juego, además, no se añade ruido al dibujar (`postBlendNoise`). Se comprueba midiendo el brillo del recuadro tras 40 movimientos: no debe cambiar.
47. **Los *shaders* no se recompilan al cambiar una cabecera compartida.** Tras tocar `rt64/src/shared/*.h` hay que tocar también los `.hlsl` que la incluyen, o se prueba el código viejo.
48. **Para ver una campaña entera no hace falta ganarla.** Basta con localizar la función que destruye un coche y los objetivos de la misión. Con `V8_WIN` se recorren las ocho misiones y el final en minutos.
49. **Un destello puede sumar color al cuadro completo.** El de las explosiones (`MEM * A + IN`) se mezclaba como una transparencia normal: al apagarse oscurecía la pantalla en vez de aclararla. Lo detecta `usesWholeColorBlend` (`rt64_blender.h`).
50. **Una cámara bajo el suelo puede ser una excepción pensada para túneles.** El tope contra el terreno se quita si el coche está por debajo del suelo, y un coche destrozado se hunde un poco. `v8_hook_camera_ground` da ese pequeño margen cuando la cámara gira al terminar.
51. **Comparar un arreglo alternándolo dentro de la misma partida.** Los rivales no hacen lo mismo dos veces, así que dos partidas no sirven. Encenderlo y apagarlo cada pocos segundos enseña el mismo sitio de las dos formas.
52. **Para guardar no hace falta imitar el Controller Pak.** Basta con copiar las zonas de memoria que el juego escribía en él y reponerlas cuando el menú ya ha puesto sus valores de fábrica. La lista sale de seguir quién llama a las funciones `osPfs`.
53. **«Se guardó una vez» no dice cuándo.** La primera versión leía el número de misión de una dirección equivocada y aun así guardaba una vez por misión, pero al volver al menú y no al ganar. Se vio al anotar el estado en cada guardado. En el desensamblado, `lui 0x8019` más `0x248` es `0x80190248`, no `0x80191248`.
54. **Lo común a los dos juegos va en un archivo con una tabla de direcciones por juego.** El motor de pasos (`v8_steps.cpp`) y los nombres sobre los coches (`v8_hud.cpp`) se escribieron una vez y se compilan dos, con `V8_SECOND`. Pasar la red al segundo juego fue buscar unas veinte direcciones.
55. **No dar por bueno un campo por parecido.** En el coche casi todo está desplazado 4 bytes, pero no siempre: el canal del motor pasó de `+5` a `+0x18`, y la matriz de `+0x10` a `+0x20`. El aviso de partidas distintas salió en dos arenas de ocho por eso. Para saber qué es un byte, buscar quién lo escribe: aquí, el resultado de la función que reparte canales (`func_801377F4`).
56. **«Esperar dos cuadros» puede ser una espera para otro hilo.** Al cambiar de canción, el juego la detiene, espera dos cuadros y carga la nueva encima. Un aparato que se está poniendo al día no espera los cuadros, y el hilo del sonido seguía leyendo la canción vieja: el juego se cerraba. Ahora se espera a que el sonido la suelte (`v8_hook_song_stopped`), en los dos juegos.
57. **La pausa es un estado, no una llamada.** En el primero, el menú de pausa es una función con su propio bucle. Aquí se llama en cada cuadro, y quién lo abrió está en los tres bits bajos del estado (jugador + 1; 0 es el menú del final).
58. **La conexión de la sala tiene que ser la de la partida.** Cerrar la del launcher y abrir otra al empezar parece más fácil, pero los demás la ven como una caída, y si quien se va es el servidor se acaba todo. Por eso la sala vive siempre en el proceso del juego que se va a jugar.
59. **Un límite puesto para un juego puede romper el otro.** Los disparos en Lua no se veían: se borraban al nacer, porque pasaban de 5.000 metros. Los mapas de aquí son más grandes.
60. **Si algo no suena, mirar primero si hay canales libres.** El coche de prueba hacía 48 explosiones a la vez y la voz no tenía sitio. La función que empieza el sonido devuelve 0 en ese caso. Para comprobarlo de oído ajeno sirve un tono puro y buscarlo en la grabación de `V8_AUDIO`.

**Menús con coches.** Lo aprendido en la selección de piloto:

- La media de FPS engaña. Una animación que avanza un paso por cuadro se ve a cámara lenta aunque la media sea buena: hay que medir cada paso.
- Mirar cuántos cuadros genera RT64. Si salen dos por cada uno del juego, está inventando cuadros intermedios y no se recuperará solo.
- Vigilar la memoria gráfica en sesiones de casi un minuto. El motor cambia de dirección en cada cuadro, y RT64 no borra esas imágenes por su cuenta.
- No medir con toques de `adb`: frenan el teléfono. Los botones de la prueba deben salir del propio juego.
