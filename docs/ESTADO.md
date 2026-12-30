# Estado del proyecto

Actualizado el 29 de diciembre de 2026. Trata de Vigilante 8; la segunda parte está en [SEGUNDA_OFENSA.md](SEGUNDA_OFENSA.md). Las prioridades están en [PENDIENTES.md](../PENDIENTES.md).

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
- Launcher en Android y en Windows, con selección de ROM verificada, multijugador y la configuración plegada en tres partes (Gráficos, Controles y General).
- Controles táctiles y mandos. C▲ mira hacia atrás mientras se mantiene, como en el original. Un dedo que se desliza desde otro botón ya no lo activa. Traducción completa al español, con tildes y eñes.
- Configuración de los controles en Android, con «Configurar controles» en el launcher: sensibilidad de la palanca táctil y de la del mando, zona muerta, visibilidad de los botones táctiles y qué botón del mando hace cada acción. Los combos están en L3 y R3 de fábrica, y el tercero de 2nd Offense, en SELECT. Al asignar un botón que ya se usaba, la otra acción lo pierde y se ve como «sin asignar».
- Un toque más corto que un cuadro ya no se pierde en Android: se guarda hasta que el juego lee los botones.
- Modos 60 FPS y Clásico. En Windows se alternan con `F10`; en Android, desde el launcher.
- Detección del Expansion Pak (ver más abajo).

## Qué falta

| Problema | Qué se sabe |
| --- | --- |
| 60 FPS sostenidos en Android | El juego dibujaba el doble de cuadros de los que se veían. Ya está corregido. El TECNO va a entre 57 y 60 de media en las 11 arenas, con bajones cortos en algunas. Ver [Última pasada](#última-pasada) |
| Pantalla ancha en Android | Corregida y comprobada en Windows en las 11 arenas. En el TECNO se ha visto en cinco: Ski Resort, Casino City, Secret Base, Hoover Dam y Wild West |
| Parpadeo de texturas y z-fighting | Una causa probable, ya corregida: el juego dibujaba sobre la imagen que se estaba mostrando. En 60 cuadros seguidos de Oil Field no hay parpadeo; en Ski Resort solo queda el de los bordes finos de árboles y huellas. Falta confirmarlo en el TECNO |
| Logo al volver de la demo | Confirmado en Windows con una captura del título. Falta verlo en el TECNO |
| Datos de música corruptos | Una vez el juego se cerró al leer un comando de música imposible. Hay una causa probable ya corregida: la lista de audio se reescribía mientras se leía (ver [Errores resueltos](#errores-resueltos)). `v8_hook_music_invalid` sigue deteniendo la pista en lugar de cerrar el juego. Falta ver si vuelve a pasar |
| El coche atraviesa a otro coche | Visto por el usuario en el TECNO, sin reproducir. En las partidas medidas los choques se detectan en ambos equipos, y la simulación avanza siempre a 1/60 s, sin depender de los FPS |
| Idioma | Se elige en el launcher, antes de abrir el juego. Las imágenes del juego no se traducen: solo llevan nombres y el aviso legal. Los finales con diapositivas se han comprobado por sus textos, sin verlos en pantalla |
| Fidelidad 1:1 | Sin comparar con una consola real |

**Arenas.** Las 11 cargan y llenan la pantalla ancha en Windows. Ocho se revisaron con 12 capturas de una partida automática cada una, a 800 × 360: Wild West, Sand Factory, Canyonlands, Casino City, Hoover Dam, Aircraft Graveyard, Secret Base y Dreamland. No aparecieron cortes ni huecos. Son partidas de poco más de un minuto cerca de la salida: falta recorrer cada mapa entero. En el TECNO se grabaron cinco arenas, unos 20 segundos de partida en cada una, sin cierres ni cuadros a medias; faltan las otras seis.

**No es un error:** cuando algo aplasta el coche, este queda deformado y con las ruedas torcidas durante un rato. El juego original también lo hace.

Tampoco se ha jugado una partida completa con un mando real ni se ha importado la ROM desde cero en Android.

## Pantalla ancha

El juego decide qué dibujar según el ancho de su cámara 4:3 (`0x801981C4`). RT64 abre el campo horizontal, así que ese ancho tiene que crecer donde el juego descarta cosas, y solo ahí. `v8_hook_cull_width` lo multiplica por la proporción de la ventana.

| Qué | Dónde se engancha |
| --- | --- |
| Terreno y objetos | `0x801380F0`, `0x8013B5E8`, `0x801415D8`, `0x801415F4` |
| Franja del horizonte | `0x80141E48` |
| Cielo: copias extra del panorama a los lados | `0x80142018`, `v8_hook_sky_panels` |
| Destellos de lente | `0x80142748`; la profundidad se lee dentro del 4:3 (`0x80142228`) o, en Android, la contesta `DepthProbe` también en los lados (`0x801422F8`) |
| Esquinas lejanas del terreno | `0x80141728`, `v8_hook_terrain_corners` |
| Última columna y última fila de la vista | Instrucciones `0x80137978` y `0x801379B4`: el recorte era un píxel menor |

Estos enganches van en la configuración local de N64Recomp, que no se publica. Con pantalla partida en columnas o en cuatro, cada vista llena su parte de la ventana ancha. RT64 no lo hacía: solo ensancha lo que ocupa todo el ancho de la pantalla, y una de las dos mitades quedaba con un borde negro. El juego avisa con `sideViews` y el renderizador trata cada mitad como una pantalla (`sideOfScreen`); el marcador se centra en su mitad.

**Búferes más grandes.** Con más terreno a la vista, los búferes originales se quedan cortos: los vértices del terreno llegaron a 0x28E00 bytes de 0x14000 disponibles. Por eso se mueven por encima de los 8 MB, una zona que el juego no usa:

| Búfer | Dirección nueva | Tamaño de cada uno | Instrucciones cambiadas |
| --- | --- | --- | --- |
| Vértices del terreno | `0x80800000` | 0x50000 | `0x8014193C`, `0x80141940`, `0x80141944` |
| Listas de dibujo | `0x80A04000` | 0x40000 | `0x801282A4`, `0x801282AC`, `0x80128474`, `0x80128478`, `0x8012D1C8` |

**Mapa de la memoria por encima de los 8 MB.** Todo lo que añade este proyecto va aquí. Antes de usar un trozo nuevo hay que mirar esta tabla: los textos traducidos estuvieron un tiempo encima de los vértices del terreno, y solo se notó al leer el registro.

| Desde | Hasta | Qué hay |
| --- | --- | --- |
| `0x80800000` | `0x808A0000` | Vértices del terreno, dos búferes |
| `0x808A0000` | `0x80A00000` | Sonidos de los coches propios, uno por jugador |
| `0x80A00000` | `0x80A04000` | En 2nd Offense, los nombres del selector y, desde `0x80A01000`, los datos de los coches propios |
| `0x80A04000` | `0x80A84000` | Listas de dibujo, dos búferes |
| `0x80A90000` | `0x80AF0000` | Textos traducidos. En 2nd Offense llegan a `0x80AD0000`, y de ahí a `0x80B00000` van sus fuentes con acentos |
| `0x80B00000` | `0x80FC0000` | Modelos de los coches propios, uno por jugador |
| `0x80FC0000` | `0x80FFFFFF` | Carteles de las pistas, armas especiales y nombres del selector. En 2nd Offense, desde `0x80FC1000`, los vértices de las olas |
| `0x81000000` | | Memoria del runtime |

### Guardado automático

La partida se guarda sola en los dos juegos; el jugador no hace nada. Está en [v8_save.cpp](../src/v8_save.cpp).

- **Qué:** lo mismo que cada juego escribía en el Controller Pak. Misiones, botones, volumen, dificultad y posición de la imagen; en 2nd Offense, además, las mejoras de los coches y los nombres.
- **Cuándo:** al ganar una misión, mientras salen los resultados, y en los menús cuando algo cambia. Salir a mitad de una misión no la da por hecha.
- **Dónde:** `v8_us.sav` y `v82_us.sav`, en `v8_userdata`. Cada copia lleva una suma de comprobación y se escribe aparte antes de sustituir a la anterior, que queda como `.old` y se usa si la nueva está dañada.
- **En red:** todos juegan con el progreso del anfitrión y solo él guarda. El archivo de los invitados no se toca. Por eso la red pasó a la versión 15 y no conecta con copias anteriores.
- **Al arrancar** ya no salen las pantallas del Controller Pak. En Opciones, su página dice «Guardado (automático)».
- El juego no apunta la misión ganada hasta volver al menú. `add_quest` calcula antes lo mismo que apuntará, por si se cierra el juego en los resultados.
- `V8_SAVE=0` ni lee ni escribe la partida, para pruebas.

Comprobado en Windows, con los dos juegos: varias misiones seguidas, reinicio, dificultad y volumen, y un archivo dañado; y en el primero, la misión de dos en red. En Android compila, pero falta probarlo.

### Traducción

Está en `src/v8_i18n.cpp`, y los textos, en `src/v8_texts.cpp`. **Se traduce al dibujar**: ocho enganches en las funciones que miden, parten y pintan texto cambian la dirección que reciben por la del texto en español. No se toca nada de lo que el juego guarda, así que da igual lo largo que sea el nuevo, y dos jugadores con idiomas distintos siguen iguales en red.

- El juego mete códigos dentro de los textos, para el color y la posición. Se traduce cada trozo entre códigos y los códigos se quedan donde estaban.
- Los textos con números o nombres usan `*` y `#`: `* destroyed!` vale para cualquier coche.
- Las historias, los consejos y los finales no se publican en inglés. Se reconocen por su huella.
- **Las letras.** Las fuentes del juego traen las del francés y el alemán. Las que faltan (á, í, ó, ú, ñ, ¿, ¡ y sus mayúsculas) se componen al cargar cada fuente con piezas de las que hay.

Comprobado en Windows: el menú principal, los modos de uno, dos y varios jugadores, los selectores, Opciones por dentro, los créditos, la historia de una misión, la pausa y los resultados. También tres partidas en red jugadas solas anotando todos los textos, y otras dos con una copia en español y otra en inglés: 0 diferencias. Ninguna historia ocupa más líneas que la original. En el TECNO se han visto los menús y los selectores.

### HUD

En una partida de un jugador, el HUD va a los lados de la pantalla. Son cuatro piezas que se mueven enteras: radar, arma, vida y rival. En Windows, y en Android con mando, quedan a la misma distancia del borde que en el original. Con los botones táctiles a la vista, se colocan junto a ellos para que no las tapen.

En Android, **Mover HUD y botones** abre desde el launcher una pantalla para arrastrar cada pieza del HUD y cada botón táctil (`LayoutActivity`). Los cuatro botones C se mueven juntos. La pantalla completa y la 4:3 guardan colocaciones distintas; en 4:3 solo se mueven los botones. En Windows todavía no hay una pantalla para esto: `V8_HUD="x,y;x,y;x,y;x,y"` lo permite en pruebas, con el centro de cada pieza de 0 a 1.

El juego dibuja todo el HUD en `func_801431DC`. `v8_hook_hud` añade una orden `SetRectAlign` de RT64 al empezar cada pieza, y el juego no se entera. La posición se da respecto a un punto de la pantalla (el «origen» de RT64), porque si se da como un simple desplazamiento RT64 recorta lo que sale del recuadro 4:3. En pantalla dividida y en 4:3 no se añade ninguna orden.

## Expansion Pak

Ya está activo: el runtime informa al juego de 8 MB. Con más de 6,3 MB, el juego añade **Resolution** al menú de pausa, con las opciones Normal, High y Ultra.

**Cada arena empieza en Ultra.** El valor se guarda en un byte en `0x80190158` (0 Normal, 320 píxeles de ancho; 1 High, 480; 2 Ultra, 640) y los menús lo ponen a 0 cada vez que se abren. `sync_resolution`, en `src/v8_hooks.cpp`, lo fija al cargar la arena y conserva para la siguiente lo que el jugador elija en pausa. Esa conservación no se ha probado a mano todavía.

Para comparar modos sin recompilar, usa la variable `V8_RESOLUTION=0|1|2` en Windows o `adb shell setprop debug.v8.resolution 0|1|2` en Android y vuelve a abrir el juego.

El HD 2× del launcher es distinto: conserva el modo Ultra y dobla la resolución interna de RT64.

**High falla en pantalla ancha.** La imagen ocupa tres cuartos del ancho, porque el juego usa un búfer de 640 y solo dibuja 480. Por eso el launcher no lo ofrece, aunque sigue en el menú de pausa.

## Perfiles gráficos en Android

El botón **Perfil**, dentro de Gráficos en el launcher, cambia de una vez la resolución, la pantalla y los FPS. El perfil no se guarda: se deduce de los ajustes (`LauncherPrefs.getProfile`), así que al tocar uno a mano aparece «Personalizado». Medido en el TECNO en Ski Resort, unos 25 segundos por perfil y sin grabar:

| Perfil | Resolución | Pantalla | FPS del juego |
| --- | --- | --- | --- |
| Fluido | 320 × 240 | Completa | 56 |
| Equilibrado (por defecto) | 640 × 480 | Completa | 55-59 |
| Calidad | HD 2× | Completa | 24 |
| Consola original | 320 × 240 | 4:3 | 59 |

En el TECNO, Fluido no gana nada, porque la GPU no es el límite. Está pensado para teléfonos con una GPU más débil, pero no se ha probado en ninguno.

## Multijugador en red local

**Ya funciona entre dos aparatos**, cada uno con su vista, su HUD y su blanco a pantalla completa. La sala se crea desde **Multijugador** en el launcher. Con cuatro jugadores se ha probado entre cuatro copias en el PC: cada una con su coche, a 60 FPS y con la misma partida. Probado entre el TECNO y el PC por Wi-Fi, a 60 FPS casi fijos: Versus (11.400 pasos iguales, y otra partida entera hasta volver al menú) y la **campaña de dos** (2 JUGADORES → Misión, 6.979 pasos iguales en Ski Resort, con rivales).

Orden acordado: partida de dos, launcher para conectarse (Android y Windows), hasta cuatro jugadores, pistas y coches propios compartidos antes de empezar, y campaña de dos.

### Cómo funciona

- Cada aparato ejecuta el juego entero, menús incluidos, y **solo viajan los botones** ([v8_net.cpp](../src/v8_net.cpp), UDP, puerto 27864). El servidor reparte la semilla y **decide los botones de todos en cada paso**. Los demás solo usan lo que vuelve del servidor, incluso sus propios botones.
- Los pasos, el reloj, la huella y la vista única están en [v8_steps.cpp](../src/v8_steps.cpp), común a los dos juegos. Las direcciones que siguen son las del primero.
- El juego avanza un paso cada vez que lee los mandos, y espera hasta tener los botones de todos para ese paso. Cada botón se usa 2 pasos después de pulsarlo (33 ms), que es el margen para que llegue.
- El reloj del juego (`0x80181740`) deja de contar refrescos de pantalla y avanza con los pasos.
- Vista única: se fuerza una sola vista (`0x80181530`) y se elige el coche del jugador local (`0x8012C714`).
- Cada 60 pasos se compara una huella de la partida. El registro escribe `same match` o `THE MATCHES ARE DIFFERENT`.
- En red, todos usan el mismo modo de resolución del juego, porque forma parte de su estado.

### La sala

- Las pistas propias se pintan o se importan en **Mods → Pistas**, y se les ponen edificios. En el TECNO, dibujar la vista del editor cuesta 7 ms de mediana, y la pista hecha allí va a 60 FPS. Ver [PISTAS_PROPIAS](PISTAS_PROPIAS.md).
- Los coches propios (se hacen en **Mods**, en el launcher) de cada uno se comparten antes de empezar, y se comprueban al recibirlos. Ver [COCHES_PROPIOS](COCHES_PROPIOS.md). Un arma especial en Lua viaja con su coche: entre el TECNO y el PC, con un arma distinta cada uno, la partida sale igual y a 60 FPS. Ver [ESPECIALES_LUA](ESPECIALES_LUA.md). La física propia de cada coche, igual: TECNO contra PC, con un coche al máximo en todo y otro muy cambiado, la partida coincide.
- **Es común a los dos juegos.** Cada sala dice a cuál se juega y la lista enseña las de los dos. Al tocar una del otro juego, el launcher cambia solo, si tiene su ROM; también al escribir una dirección. Una partida es siempre de un solo juego.
  - En Android hay dos pantallas iguales, `LobbyActivity` y `SecondLobbyActivity`, cada una en el proceso de su juego. Compila; **sin probar en un teléfono**.
  - En Windows el launcher es del primer juego. Para una sala de 2nd Offense abre `Vigilante82Recomp.exe --room` sin ventana, le habla por una tubería y enseña lo que responde ([v8_room.h](../include/v8_room.h)). Al empezar, ese mismo programa abre su ventana. Si el launcher se cierra antes, él también. Su registro es `v8_userdata/log_2nd.txt`.
  - Probado en el PC: entrar desde el otro juego por la lista y por dirección, en los dos sentidos; empezar; salir; dos salas en el mismo equipo; cerrar el launcher a la fuerza; y volver a una partida tras cerrarse el juego.
- Vive en `v8_net.cpp`, así que Android y Windows comparten todo menos los botones: `search`, `start`, `roster`, `begin_match`. `describe` da el estado en texto para la pantalla.
- Quien busca pregunta cada 0,7 s a todas las direcciones de difusión de sus redes, y cada sala responde con su nombre, jugadores y versión. Si la red no deja pasar eso, se puede escribir la dirección que muestra la sala.
- Empieza el dueño, con quienes estén. Si alguien se va o pierde la señal, su hueco queda libre a los 3 segundos y al empezar los números se juntan. Una sala llena, jugando o con otra versión lo dice.
- Al salir se avisa a los demás (`BYE`), que no esperan a que pase el tiempo límite.
- En Android, `LobbyActivity` corre en el proceso del juego (`:game`) para que la conexión siga abierta al empezar.
- **Diseño del launcher**, igual en Android y en Windows: a la izquierda las acciones, a la derecha una lista que se desplaza sola, y la franja en un hueco propio, así que nunca cruza nada. Los textos se encogen o pasan a otra línea antes de cortarse. Las piezas comunes de Android están en [LauncherStyle.java](../android/app/src/main/java/com/v8recomp/launcher/LauncherStyle.java); en las tabletas crece todo.
- Al dibujar la ventana de Windows, un cuadro cuesta unos 3 ms a pantalla grande, y girar una pista en el editor unos 16 ms. En Android, menos del 1 % de los cuadros llega tarde al abrir apartados o arrastrar la lista (en el emulador).
- El launcher de Android se ha probado en el **emulador**: Android 15, los dos idiomas, cinco tamaños de pantalla y letra grande, manejo con mando, edificios puestos con el dedo, y una sala con el PC. Después se ha recorrido entero en el **TECNO**, con los dos editores: todo cabe y funciona al tacto. El juego no arranca en ese emulador, porque su gráfica virtual no llega a lo que pide RT64. El emulador de Android 11 tampoco sirve con coches propios: su traductor de ARM no conoce una instrucción.
- **Informe de errores (Android).** Está en General, y se ofrece solo la vez siguiente a un fallo. Trae el modelo, la gráfica y lo que le falta, cómo acabó cada proceso, dónde falló y el registro del juego. No sale del teléfono si el usuario no lo comparte, y no lleva direcciones de red.
  - El juego escribe `log.txt`, `log_before.txt` y `problem.txt` en su carpeta privada (`android_main.cpp`); [Report.java](../android/app/src/main/java/com/v8recomp/launcher/Report.java) los junta.
  - Si la gráfica no llega a lo que pide RT64 o la ROM no se puede leer, el juego vuelve al launcher y lo explica, en vez de cerrarse o quedarse en negro.
  - Si lo que falla es el launcher, la próxima vez se abre primero el informe.
  - Probado en el TECNO con fallos provocados (`debug.v8.fallo` 1 y 2, y `am crash`), y en el emulador con un fallo real de la gráfica. Sin probar: enviarlo desde otra aplicación.
- **HONOR:** hubo un error del que no hay datos. Hace falta el informe de ese teléfono con esta versión.
- En Windows, [v8_launcher_win.cpp](../src/v8_launcher_win.cpp) se abre al arrancar sin argumentos. Con argumentos va directo al juego, como antes. Guarda los ajustes en `v8_userdata/launcher.txt` y el registro en `v8_userdata/log.txt`. `V8_LAUNCHER_SHOT=archivo.png` lo deja oculto y lo dibuja en ese archivo al recibir `WM_APP`, para probarlo.
- Probado: TECNO de servidor con el PC dentro, PC de servidor con el TECNO dentro, y en el PC una sala de cuatro con una caída y un quinto que no cabe. **Sin probar:** zona Wi-Fi de un teléfono y mando en el launcher de Windows.

### Cuando alguien pierde la señal

- El servidor espera 2 segundos. En ese rato se paran todos. Después sigue con los mandos de ese jugador en reposo.
- El servidor guarda los botones de toda la partida. El que vuelve recibe los que le faltan y calcula esos pasos lo más rápido que puede, sin dibujar ni sonar, con el aviso «Poniéndote al día…». Al terminar, recupera su coche.
- Salir de la aplicación en Android se trata igual, sin esperar los 2 segundos.
- Si el juego se cerró, la sala aparece como «Volver a la partida» para quien entre con el mismo nombre. Lo recalcula todo desde el principio, así que tarda más cuanto más larga sea la partida.
- Si el servidor se va, o no da señales en 60 segundos, los demás siguen cada uno por su cuenta.
- Medido: en el PC, un corte de 5 segundos se recupera en unos 2, y volver tras cerrarse recalculó 1.484 pasos. En el TECNO, tras 6 segundos fuera, recuperó 1.080 pasos en 3 segundos. Siempre con la misma partida después.

### Avisos y chat

- El servidor guarda una lista ordenada de mensajes (texto, caídas, regresos, salidas) y la envía con los botones, así que todos ven lo mismo.
- Se dibujan fuera del juego, porque este no dibuja mientras espera a la red: [MatchView.java](../android/app/src/main/java/com/v8recomp/launcher/MatchView.java) en Android y [v8_notices_win.cpp](../src/v8_notices_win.cpp) en Windows, una ventana transparente encima de la del juego.
- En Android se escribe con el botón CHAT. En Windows, T abre, Enter envía y Esc cancela.
- **Sin probar:** el chat de Windows con un teclado de verdad y a pantalla completa.

### Nombres encima de los coches

- Se dibujan con el texto del propio juego, al final de cada vista (`draw_names` en [v8_hud.cpp](../src/v8_hud.cpp), común a los dos juegos), con un color por jugador. En pantalla ancha usan el mismo sistema que las piezas del HUD.
- La posición sale de `func_8012ECD4` con la matriz de la vista (`0x80198210`) y el coche en `+0x24`, donde se dibuja. `+0x48` es la de apuntar y queda desplazada. La pantalla 4:3 cubre x/z = 160/256 e y/z = 120/256.
- La letra del juego no tiene acentos: «Íñigo» sale «Inigo». Sin letras que se puedan dibujar, sale «P2».
- No se ocultan detrás de montañas ni edificios.
- Probado en 16:9 y 4:3 en el PC y en el TECNO, a 60 FPS y con la misma partida.

### Fallos que ya se encontraron

- **Partidas que se separaban** (2 de 8). Entre escribir los botones de un paso y leerlos, el juego cedía el turno, y a veces entraba una lectura del mando local. Ahora no se cede en ese punto: 9 partidas seguidas idénticas, comparadas paso a paso.
- **Rivales que dependían de la velocidad del aparato.** Su búsqueda de caminos (`func_8013F07C`) se rinde al pasar un cuadro de tiempo real. El juego también sabe contar vueltas (lo hace en las demos), y en red se usa esa cuenta.
- **Cierre en Windows** a los 98 segundos. `recvfrom` con tiempo límite puede terminar después de rendirse y escribir en la pila del hilo. Ahora se espera con `WSAPoll`.

- **Campaña de dos que se separaba siempre.** El apuntado automático (`func_801487D0`) mira desde la cámara de cada jugador (`0x80198258`, 32 bytes por jugador), y el juego solo la calcula al dibujar esa vista. Ahora cada aparato coloca las cámaras de todos y dibuja solo la suya.
- **Aviso falso de partidas distintas.** La huella incluía los canales de sonido del motor (byte 5 del coche) y del terreno (byte `0xD3`), que cada aparato reparte a su manera. Ya no cuentan. Se vio en Hoover Dam.
- **Dibujar no debe cambiar la partida.** Cada aparato dibuja otra cosa, así que el azar se guarda antes de dibujar y se restaura después, y la marca de coche oculto (bit 2) se limpia en todos los coches.

- **Casino City y Wild West se separaban siempre.** Cada sonido con posición cambia un poco de tono al azar (`func_8015C168`), y cada aparato solo reproduce los que están cerca de su coche. El que sonaba en uno y no en otro gastaba un número del azar de la partida. En red, el sonido ya no lo gasta (`v8_hook_sound_seed`).
- **Partida parada para siempre.** El menú de pausa solo obedece a quien lo abrió. Si ese jugador se desconectaba, nadie podía cerrarlo. Ahora se pulsa START por él, en cuanto se le da por ausente.
- **Cierre al ponerse al día.** Al cambiar de música, el juego espera dos cuadros a que el sonido suelte la canción y carga otra encima. Quien se pone al día no espera los cuadros. Ahora se espera al sonido (`v8_hook_song_stopped`). Se vio en 2nd Offense; el primero tiene el mismo código.
- **Sin explicar:** una partida de Casino City se separó hacia el paso 7.000 en una tanda de diez copias, cuando Windows se quedó sin memoria. No se ha repetido en las 19 siguientes de esa arena.

Cuando dos partidas se separan, el registro guarda en líneas `[D]` los coches de esa comprobación. Comparando las de los dos aparatos se ve qué dato cambió.

### Modos y arenas probados

La IA de pruebas jugó sola con el modo rápido, y se comparó la huella de cada copia cada 60 pasos. Cada partida duró entre 7.800 y 17.400 pasos (de 2 a casi 5 minutos de juego):

| Modo | Arenas | Resultado |
| --- | --- | --- |
| Versus, dos copias en el PC | Las 11 | Iguales, también cada combo |
| Cooperativo, dos copias en el PC | Las 11 | Iguales, también cada combo |
| Multijugador, tres copias | Wild West | Iguales, 86 combos |
| Multijugador, cuatro copias | Casino City | Iguales, 122 combos |
| Versus, TECNO y PC por Wi-Fi | Casino City | Iguales, 4.800 pasos a 60 FPS |

La pausa se ve en todos los aparatos y la maneja quien la abrió; los demás ven el aviso «… pausó la partida». Probado en Versus y en cooperativo: abrir, moverse, cerrar, abrirla luego el otro y salir con «Quit», que lleva a todos al título.

### Para probarlo

`V8_NET=host:2` en el servidor y `V8_NET=join:IP` en el otro (`debug.v8.net` en Android). `V8_DRIVE=1` conduce solo, y `V8_TRACE=1` escribe el estado de cada paso para comparar dos registros. `V8_DRIVE=2` pasa además las pantallas entre partidas, para encadenar misiones. `V8_FAST=paso` (`debug.v8.fast`) avanza desde ese paso sin dibujar ni sonar, tan rápido como pueda: unos 7 minutos de juego por minuto en el PC. `host:2:2:PUERTO` y `join:IP:PUERTO` permiten varias parejas a la vez. `V8_ARENA` cambia la arena también en red y respeta el modo, salvo la campaña de dos, que pasa a cooperativo. `V8_COMBO=1` hace que la IA lance combos y apunta cada uno (`[Combo]`), y `V8_WEAPONS` da armas iniciales a todos; los dos tienen que ser iguales en todas las copias. Cada copia reserva mucha memoria: con diez a la vez, Windows se quedó sin ella. `V8_NAME` pone el nombre, `V8_NET_CUT=paso:ms` simula una pérdida de señal y `V8_NOTICES_SHOT=prefijo` guarda en imágenes los avisos de Windows.

### Lo comprobado antes de empezar

- **Dos aparatos calculan la misma partida.** Con la misma semilla de azar, un paso por cuadro y los mismos botones, dos copias en el PC y el TECNO dieron huellas idénticas: 2.640 pasos entre las dos del PC y 2.100 entre el PC y el teléfono, sin ninguna diferencia. Solo se ha probado en Ski Resort, con un jugador y rivales de la máquina.
- **Basta con enviar botones.** La partida avanza en pasos fijos de 1/60 s y en cada uno lee una muestra de los cuatro mandos (`func_80128A3C`, muestras en `0x801911D8`, 6 bytes por mando). Ahí se pueden poner los botones que llegan por la red.
- **Semilla del azar** en `0x801829A0`. Todo el azar visto sale de `func_80133254`.
- **Vistas.** El número de vistas depende del modo (`0x80181561`): menos de 4, una; de 4 a 7, dos; 8 o más, tres o cuatro. Los coches de los cuatro jugadores están en `0x80198370`.

Para repetir la prueba: `V8_SYNC=1` en Windows con `--test-gameplay`, o `debug.v8.sync 1` y `debug.v8.autoplay 1` en Android. El registro (`[Sync]`) muestra una huella cada 60 pasos y debe ser igual en los dos. `V8_ARENA` distingue mayúsculas: `SKIRESRT` cierra el juego y `SkiResrt` funciona.

## Rendimiento

**Los FPS reales no son las imágenes presentadas.** Cada cuadro del juego envía dos listas de dibujo, y las demos están fijadas a 30 FPS por el propio juego (repiten una partida grabada). La línea `Perf` del registro termina en `game/s`, que cuenta los cuadros reales. Para medir 60 FPS hay que jugar una partida o usar `--test-gameplay`.

En partida el juego no esperaba al refresco: en Windows dibujaba 120 cuadros por segundo para mostrar 60. `v8_hook_wait_tick` (en `0x8012B8B8`) espera al siguiente refresco. Medido en Ski Resort, con la ventana oculta a 1200 × 540: 60 cuadros por segundo, y 60 imágenes distintas en 60 capturas seguidas. Se mantiene en 60 con el terreno ampliado y con rivales cerca.

### Qué limita al TECNO en partida

RT64 dibuja cada escena **dos veces**: una para la memoria del juego y otra para la pantalla. En la primera, el hilo gráfico (`Gfx Thread`) se quedaba esperando a la GPU, y el resto del juego lo esperaba a él.

En Android ya no se hace la primera cuando la imagen solo va a la pantalla (`skipDisplayBuffers`). Las imágenes que el juego dibuja para usarlas después, como el icono del coche, se siguen copiando. Medido el 27 de diciembre de 2026 alternando las dos variantes cada 4 segundos dentro de la misma partida, en Ultra y 60 FPS, con la batería a 40 °C:

| Zona | Con la copia | Sin la copia |
| --- | --- | --- |
| Ligera | 24 a 25 FPS | 45 a 50 FPS |
| Pesada | 14 a 18 FPS | 19 a 23 FPS |

Después se quitó trabajo repetido, sin cambiar la imagen:

- **Presentaciones repetidas.** El 55 % enviaba la misma imagen otra vez (758 de 1384). Ahora solo se presenta si se dibujó en la imagen visible o si hay una retenida.
- **Texturas que volvían a subirse.** Casi todas las subidas eran de texturas borradas poco antes. Las que vuelven se conservan 3600 escenas, mientras haya menos de 2048. La espera pasó de 150-420 ms a menos de 80 ms cada 60 escenas.
- **Copias y huellas de la memoria del juego.** Se comparten en lugar de repetirse, y la carga y la huella de texturas son más rápidas. La huella da el mismo resultado en 200.000 casos comparados en el teléfono.
- **Borrado de profundidad.** Iba en una pasada aparte, y en esta GPU cada pasada obliga a guardar y volver a leer la imagen. Ahora abre la pasada de la escena: de 23,2 a unos 20,5 ms de GPU.

Con la misma partida automática, sin grabar y a 38-39 °C:

| | Antes | Después |
| --- | --- | --- |
| Media | 24,2 FPS | 25,5 FPS |
| Máximo, en zona ligera | 45 FPS | 52 FPS |
| Zona pesada | 19 a 23 FPS | 20 a 24 FPS |

Es una partida por versión, y otras con versiones intermedias dieron entre 28 y 30 de media. La mejora de la zona ligera es clara; **la zona pesada apenas cambia**.

En ese momento el límite de la zona pesada era el hilo que dibuja, porque hacía todo en fila. Sus 42 ms se repartían así:

| Paso | Tiempo aproximado |
| --- | --- |
| La CPU prepara la escena | 10 ms |
| Espera a que la GPU la dibuje | 22 ms |
| Espera a la presentación anterior | 5,5 ms |
| HUD | 4 ms |

#### Preparar una escena mientras la GPU dibuja la anterior

En Android la CPU ya no espera a que la GPU termine para empezar con la escena siguiente. Mismo APK y misma partida en Ski Resort, sin grabar:

| | Esperando a la GPU | Solapando |
| --- | --- | --- |
| Media | 26,8 FPS | 57,6 FPS |
| Mínimo | 19,7 FPS | 54,7 FPS |
| GPU por lista de dibujo | 12,5 ms | 4 a 5 ms |

En una partida de unos 5 minutos la media fue de 54,7 FPS: 3 de 117 lecturas bajaron de 45, con un mínimo de 23. No hubo cierres, la memoria se mantuvo en unos 545 MB y la batería pasó de 39 a 41 °C.

La mejora es mayor que la que daba quitar las esperas, porque la GPU también tarda menos de la mitad. Lo más probable es que Android le baje la velocidad cuando la ve parada a ratos; no se ha podido comprobar, porque el teléfono no deja leer esa frecuencia sin root.

Cómo funciona (`rt64_workload_queue.cpp`):

- Hay tres juegos de recursos (`RenderSlot`): la escena que se prepara, la que se dibuja y su HUD. `RT64 Completion` recoge lo que la GPU va terminando.
- **Solo se solapan las escenas normales**, tras 30 seguidas sin nada raro. Menús, cuadros intermedios, copias, cambios de formato o de tamaño vacían antes la GPU, como siempre (`isRegularWorkload`, `targetsAreReady`).
- Una escena no llega a la GPU mientras la pantalla tenga pendiente mostrar la imagen donde va a dibujar (`waitForFramebuffers`).
- Las texturas retiradas se borran cuando terminan las escenas que podían usarlas. Con el solape siempre hay alguna en marcha, así que ya no se espera a que no quede ninguna.

Comprobado: 20 de 20 capturas idénticas píxel a píxel en Windows con y sin solape, y cuatro arenas grabadas desde el arranque en el TECNO sin errores visibles.

Para volver a esperar a la GPU: `adb shell setprop debug.v8.sinsolape 1` y abrir de nuevo el juego. En Windows está apagado, porque ya va a 60; se enciende con `V8_SOLAPE=1`.

#### Última pasada

Medido el 27 de diciembre de 2026 en el TECNO: Ultra, 60 FPS, sin grabar, unos 20 segundos por arena y a 39-41 °C.

| Arena | Media | Mínimo |
| --- | --- | --- |
| Secret Base, Wild West, Sand Factory, Valley Farms | 60,0 | 60,0 |
| Oil Fields | 59,9 | 59,0 |
| Aircraft Graveyard | 59,8 | 58,5 |
| Canyonlands | 59,7 | 58,1 |
| Hoover Dam | 59,1 | 53,2 |
| Ski Resort (10 partidas) | 58,9 | 40,9 |
| Casino City | 58,5 | 56,3 |
| Super Dreamland | 58,2 | 54,6 |

Qué se cambió:

- **Ritmo fijo en partida.** Tras unos cuadros lentos, RT64 creía que el juego iba a 30 FPS. Empezaba a crear cuadros intermedios y apagaba el solape, y ya no se recuperaba: Canyonlands se quedaba en 30. Ahora una partida siempre se trata como un juego de 60 (`v8_match_running`).
- **Menos huellas de memoria.** Calcularlas ocupaba 300 de cada 1000 ms del hilo gráfico. Las de texturas se guardan (0 diferencias en unos 2,9 millones de comparaciones) y, en partida, los búferes que van a la pantalla se comprueban por muestras. Solo en Android.
- **Texturas nuevas.** El hilo gráfico esperaba entre 2 y 16 ms a que se subieran. Ahora espera el que dibuja, que es quien las necesita.
- **La GPU espera a la pantalla por sí sola.** Se quedaba parada 4 o 5 ms por cuadro hasta que la CPU confirmaba la presentación. Con un semáforo, Canyonlands pasó de 58,1 a 59,5 de media en tres partidas alternas.
- **Núcleos rápidos** para el hilo gráfico: de 57,8-58,5 a 59,0-59,4. Moviendo también el hilo que dibuja, el resultado era peor.

En una partida seguida de unos 5 minutos en Ski Resort la media fue de 59,0 (antes 54,7): 87 de 118 lecturas en 59 o más, y una sola por debajo de 50 (49,0). Sin cierres, con la memoria estable en unos 425 MB y la batería a 38-39 °C.

**El tirón de 2 a 4 segundos, resuelto.** Se atribuyó al icono del coche y no era eso. RT64 recuerda las imágenes que el juego dibujó en los menús y en la pantalla de carga. En la partida, el juego reutiliza esa memoria para sus variables, y cada cambio, a veces de 6 píxeles, se subía a la GPU. Eso obligaba a dibujar el HUD dos veces y apagaba el solape. Ahora, en partida, si cambia la memoria de una imagen que ya nadie dibuja, RT64 la olvida (`storeAndCheckRAM`). Se excluyen las que van a la pantalla, porque su copia en RAM no está al día (`RAMOutdated`). En siete partidas de 34 a 40 segundos no hubo ni un segundo con dibujos sin solapar.

| Arena, con el arreglo | Media | Mínimo |
| --- | --- | --- |
| Secret Base | 60,0 | 60,0 |
| Ski Resort (4 partidas) | 59,5-60,0 | 54,0 |
| Casino City | 59,5 | 56,7 |
| Super Dreamland | 58,8 | 54,0 |

**Lo que queda.** La GPU tiene trabajo pendiente del 65 al 80 % del tiempo, y es lo más ajustado. El procesador usa unos 2 núcleos de 8. Los bajones de la tabla se corrigieron después, al reducir el retraso de los controles.

**Retraso de los controles.** Medido en el TECNO: desde que el juego lee el mando hasta que la imagen aparece en pantalla. No incluye lo que tarda Android en entregar el toque ni la espera hasta la siguiente lectura.

| Mediana | Al principio | Primer arreglo | Ahora |
| --- | --- | --- | --- |
| Ski Resort | 110-118 ms | 75-83 ms | 55-60 ms |
| Casino City | 116-118 ms | 82 ms | 58-62 ms (un tramo, 79) |
| Super Dreamland | sin medir | 79-84 ms | 56-62 ms |
| Hoover Dam | sin medir | 75-81 ms | 64-72 ms |

El 5 % de imágenes más lentas pasa de 61 ms en Ski Resort, de 74-79 en Super Dreamland y de 85-92 en Hoover Dam. En un tramo de Ski Resort llegó a 103. La media sigue en 60 FPS, con mínimos de 59,0 a 59,5. Los retrasos se midieron con marcas en el código; en la versión final, sin marcas, solo se repitieron los FPS.

El primer arreglo fueron dos cambios:

- **Mostrar cada imagen en cuanto el juego la entrega** (`set_show_on_swap`, solo en partida). Antes se esperaba a los dos refrescos siguientes con la imagen ya terminada. Mientras está activo, el aviso de cada refresco lleva la imagen nueva: si llevara la anterior, las imágenes irían y volverían.
- **Soltar `workloadMutex` en cuanto se envía la imagen a la GPU.** El hilo que muestra lo retenía hasta que la GPU acababa, y el que prepara la escena siguiente se quedaba parado. El orden ya lo garantiza el semáforo. También quitó los bajones que quedaban en Casino City, Super Dreamland y Hoover Dam.

El segundo, cuatro más:

- **El HUD va sobre la escena recién dibujada.** El juego lo dibujaba encima de la imagen anterior y mostraba esa, así que todo salía un cuadro tarde. Ahora se envía primero la escena y luego su HUD (`v8_hook_hud_target`, `v8_hook_submit`). Solo con una vista; la pantalla dividida no cambia.
- **El juego sigue el ritmo real de la pantalla.** La del TECNO no va a 60 exactos, sino a unos 60,25 Hz. Con un ritmo fijo, las imágenes acababan haciendo cola. `PresentQueue::updateRefreshDelay` mira cuánto le sobra a cada imagen (`VK_GOOGLE_display_timing`) y retrasa o adelanta el refresco del juego para que sobren entre 2,5 y 8 ms. Solo en partida y con pantallas de 60 Hz o múltiplos.
- **El hilo que muestra ya no espera a la GPU.** Espera la propia GPU, con un semáforo por escena.
- **Android entrega los toques al momento**, sin guardarlos hasta el refresco siguiente (`requestUnbufferedDispatch`).

Dibujar el HUD antes tuvo tres efectos en el juego:

- **Destellos del sol.** Se apuntan en dos listas que se turnan, y el HUD dibuja la de la escena anterior. Al dejar de turnarse desaparecían; lo corrige `v8_hook_flare_list`.
- **Menú de pausa.** Se dibuja sobre la imagen que estaba en pantalla, que ya no es la misma, y no se veía. Lo corrige `v8_hook_pause_picture`. Comprobado en el TECNO (abrir, cerrar, moverse y salir) y en Windows (abrir y moverse).
- **Animación de salida.** Usa la última imagen, que ahora incluye el HUD. En el original no salía. Es la única diferencia visual conocida.

Para comparar: `V8_LATE_HUD=1` (`debug.v8.late_hud 1`) recupera el orden original del HUD, y `V8_SINFASE=1` (`debug.v8.sinfase 1`) deja de seguir a la pantalla.

**Descartado:**

- Adelantar solo el aviso de refresco bajaba Ski Resort a 48 FPS, y el modo «mailbox» no mejoró nada.
- El mando no llega tarde al juego: el dato que lee tiene unos 0,4 ms.
- Con un límite de 20 ms en `v8_hook_wait_tick`, un refresco retrasado hacía que el juego dibujara dos veces el mismo instante. Ahora son 60.

Quitar la copia obligó a resolver tres cosas:

- **Destellos de lente.** El juego lee la profundidad de unos pocos píxeles para saber si algo tapa la luz. `DepthProbe` contesta con los triángulos de la escena, sin usar la GPU. Coincidió con la copia en 146 de 148 lecturas; las otras 2 pueden venir de texturas con huecos, que la sonda trata como macizas.
- **Vértices en la CPU.** En la Mali-G52, el cálculo de vértices en la GPU deja a veces datos de una escena anterior, sobre todo mientras se graba la pantalla. En Android lo hace ahora la CPU (`processOnCPU`), en 1,1 a 1,4 ms por escena. Se compararon unas 5.400 escenas con la GPU: solo hubo diferencias reales en dos, con un objeto cada una. En la que se pudo revisar, el dato malo era el de la GPU.
- **Orden de las tareas.** Ver «Escenas sin HUD» en [Errores resueltos](#errores-resueltos).

Para comparar con la variante antigua: `adb shell setprop debug.v8.copia 1` y volver a abrir el juego. Windows conserva la copia, porque ya va a 60.

**Descartado con datos:** el emparejado de cuadros no llega al 1 %. Quitar el descarte por profundidad de cada píxel tampoco baja el tiempo de GPU. Con un sombreado mínimo la escena sigue costando unos 15,7 ms, así que la mayor parte no son las texturas. El sonido usa el 20 % de un núcleo, pero va en paralelo y no frena.

Para repetirlo, el APK permite usar `simpleperf` por USB sin root.

**Las tablas siguientes son anteriores a ese cambio y se tomaron en demos.** Sirven para comparar modos entre sí, pero no indican los FPS en partida. Hay que repetirlas.

Todo se midió con `tools/medir_android.py` en el TECNO, con pantalla completa, 60 FPS y resolución 1×.

#### Selección de piloto con dos jugadores

En el TECNO iba a unos 30 FPS, y los coches caían a cámara lenta: el juego avanza un paso por cuadro, así que cada cuadro tardío alarga la caída. Ahora va a 60 desde que se entra, también mientras caen. En 44 segundos cambiando de coche cada 1,5 s se procesaron entre 100 y 120 listas por segundo (cada paso son dos), casi siempre 117 o más, y se mostraron entre 59,0 y 60,5 imágenes por segundo.

Había varios frenos encadenados. Al quitar uno aparecía el siguiente:

- **Esperas de más.** Cada trozo de pantalla esperaba a la GPU por si leía algo dibujado antes. Ahora solo espera si de verdad lo lee (`loadsFromPairs`).
- **Doble dibujado.** El coche se dibuja aparte y se pega en la pantalla. Se copia en la propia GPU (`copyOnlyWithinList`), y no se repite en la memoria del juego mientras nadie la lea (`skipMenuBuffers`). Si algo la necesita, se recupera de lo que se ve (`updateSkippedBuffers`).
- **Área de dibujo.** Las pasadas se limitan a lo que cambia, en lugar de a toda la pantalla.
- **La pantalla esperaba a la CPU.** Estos menús dibujan siempre sobre la imagen que se está mostrando. Presentar y dibujar se turnan ahora con semáforos, sin que la CPU espere a la GPU (`waitForSubmittedPicture`).
- **Una dirección nueva por cuadro.** Mientras el coche cae, el juego guarda su imagen cada vez en un sitio distinto. Crear la textura obligaba a pararlo todo unos 20 ms.
- **Cuadros intermedios.** Tras unos cuadros lentos, RT64 creía que el menú iba a 30 y ya no se recuperaba, igual que pasaba en las partidas.
- **Restos del menú anterior.** El juego reutiliza la memoria de profundidad de una pantalla que ya no se ve, y cada cambio se subía a la GPU.

**La memoria crecía sin parar.** Las texturas de esas direcciones no se borraban nunca: la memoria gráfica pasaba de 277 a 440 MB en 44 segundos. Ahora se borran las que llevan 120 listas sin usarse (`destroyUnusedPictures`) y se queda entre 235 y 255 MB.

Comprobado: imagen igual que en el modo normal en Windows, salida del selector grabada en el TECNO, partida a 60,0 FPS y 5.400 pasos iguales en red entre el TECNO y el PC. Para volver al modo anterior, `adb shell setprop debug.v8.menus 1` y abrir de nuevo el juego. En Windows también está encendido y se quita con `V8_MENUS=1`: la media ya daba 60, pero medido paso a paso 1 de cada 7 pasos de la caída salía lento (hasta 101 ms), y ahora 2 de 840.

Para medirlo, `debug.v8.autoplay 3` conecta un segundo mando. Una vez en el selector, al cambiarlo a `4` cae un coche cada 1,5 segundos sin tocar el teléfono. No sirve hacerlo con toques de `adb`: cada uno arranca un proceso que frena al propio juego.

#### Selección de piloto con un jugador

Aquí los coches también caían a cámara lenta en el TECNO, los propios y los del juego: iba a unos 25 pasos por segundo. Lo anterior no servía porque esta pantalla hace las cosas al revés: primero pega en la pantalla el coche del cuadro anterior y después dibuja el nuevo. Cada cuadro tenía que pasar por la memoria del juego, con sus esperas.

El arreglo está en el código del juego y no en RT64: se dibuja primero y se pega después, como en las otras tres versiones del selector y como esta misma hace al salir. Son un `nop` en `0x805068EC` y un enganche en `0x80506918` que llama a `func_8013678C`. Ahora va entre 57 y 60 cambiando de coche cada segundo y medio. Se han mirado las demás pantallas del juego que pegan imágenes, y era la única con ese orden.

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
| Cierres sueltos en el hilo de sonido, sobre todo con el equipo cargado | El RSP de la consola hace una tarea cada vez. `ultramodern` daba por terminadas al instante las de gráficos, y el juego tomaba ese aviso por el del sonido. Como solo tiene una lista de audio, la reescribía mientras se leía | El aviso de una tarea de gráficos espera a las tareas anteriores. Con el PC cargado pasaba en 9 de 12 copias, y con el arreglo en ninguna de 12. El cierre en sí no se pudo repetir a voluntad | `N64ModernRuntime.patch` |
| Letras repetidas, 3D negro y `VK_ERROR_DEVICE_LOST` en la Mali-G52 | RT64 elige texturas dentro de una tabla de 8192 y esta GPU no admite ese acceso | Enlazar las texturas de cada dibujo por separado en Android | `rt64.patch` |
| Durante un cuadro desaparece el terreno y los objetos salen en el sitio de otros: rueda gigante, árbol negro, coche enterrado, vista cambiada | Con el ritmo irregular, RT64 deja cuadros sin emparejar con el anterior, pero subía igualmente las posiciones mezcladas, que eran restos de un cuadro viejo. A 60 FPS fijos no ocurre, y por eso no se veía en Windows | Subir las posiciones mezcladas solo si el cuadro se emparejó | `rt64.patch` |
| Restos del logo o de la nieve de colores parpadeando en los menús | Los menús solo redibujan lo que cambia, y los cuadros intermedios se pintaban sobre una imagen vieja | Guardar la imagen de partida y empezar cada cuadro intermedio desde ella | `rt64.patch` |
| Imagen verde y morada al empezar la partida | La memoria de profundidad ocupa la de la última pantalla del menú, que aún se está mostrando | Mostrar negro en lugar de convertir la profundidad en color | `rt64.patch` |
| Al cambiar de menú: tira de restos, imagen ampliada o rayada y un cuadro negro. HUD sobre negro al empezar la partida | Los menús usan la misma memoria para imágenes de distinto tamaño, y se mostraba antes de dibujar la nueva. El cuadro negro es del juego: el primero de cada giro se dibuja con brillo 0 | `shouldHoldPresent` mantiene la imagen anterior mientras la nueva no es válida, 15 refrescos como máximo | `rt64.patch` |
| Destellos a toda la pantalla que oscurecían al apagarse | Se mezclaban como una transparencia, y suman su color entero | `usesWholeColorBlend`: `srcBlend = ONE` | `rt64.patch` |
| Recuadros negros en explosiones, humo y destellos | Se perdía la mezcla aditiva de la N64 | Detectarla y usar `dstBlend = ONE` | `rt64.patch` |
| Colores incorrectos en texturas YUV de 16 bits | La N64 guarda color y brillo en mitades distintas de su memoria de texturas | Carga, hash y lectura específicos para ese formato | `rt64.patch` |
| Pantalla negra al cambiar de modo de vídeo | `osViSetMode` conservaba el estado «negro» anterior | Limpiar ese estado | `N64ModernRuntime.patch` |
| HUD y «DEMO MODE» intermitentes | El modo de presentación `SkipBuffering` mostraba el búfer equivocado | Usar el modo `Console` | `src/rt64_render_context.cpp` |
| Título sin logo al volver de la demo | La copia de texturas desde el búfer de la GPU devolvía contenido incorrecto | `copyWithGPU = false` | `src/rt64_render_context.cpp` |
| Triángulos sin dibujar a los lados en las cuestas, en 4:3 | El juego elige las celdas con una sola esquina de la vista por lado. El arreglo de la pantalla ancha no se aplicaba en 4:3 | Aplicarlo siempre | `v8_hook_terrain_corners` |
| Coche cortado y huecos en pantalla ancha | El juego no dibuja fuera de su cámara 4:3 y se recortaba la imagen para taparlo | Ampliar el descarte del juego y dejar de recortar | `src/v8_hooks.cpp`, `rt64.patch` |
| Explosiones, humo y destello de impacto en 4:3 | Se recortaban al centro; al destello le faltaba un píxel para contar como pantalla completa | Recorte a todo el ancho y vista de tamaño completo | `rt64.patch`, configuración local |
| Explosiones y humo cortados en línea recta contra el suelo | Son imágenes planas y la comparación de profundidad las corta en seco | Desvanecerlas cerca de lo que tienen detrás (`usesSoftDepth`). Sin probar en el TECNO | `rt64.patch` |
| Línea negra a la derecha y abajo | El recorte de la vista del juego era un píxel menor | Corregir las dos instrucciones | Configuración local |
| Escenas sin HUD o repetidas en Android | La cola de tareas gráficas no garantizaba el orden entre hilos, y un cambio de pantalla podía adelantarse a la lista de dibujo | Cola estricta por orden de llegada (`ActionQueue`) | `N64ModernRuntime.patch` |
| Objetos o luces de otra escena en un cuadro suelto | El cálculo de vértices de la GPU a veces dejaba datos de la escena anterior | Hacerlo en la CPU en Android | `rt64.patch` |
| Escritura fuera de la memoria de texturas (sin efecto visible conocido) | Al saltar filas en una carga, RT64 sumaba la dirección en lugar de asignarla y podía escribir hasta 4 KB fuera | Asignarla, y saltar filas solo cuando van seguidas | `rt64.patch` |
| «La aplicación no responde» al salir con Atrás o MENU | Se cerraba el sonido con su candado cogido, y el sonido necesitaba ese candado para terminar | Cerrar el sonido sin el candado. Seis salidas seguidas sin fallo | `src/android_main.cpp` |
| Cierre con fallo al salir, unas veces sí y otras no | Se liberaba la memoria de la consola con los hilos del juego todavía leyéndola | No liberarla: el proceso termina justo después. Antes fallaron 2 salidas de 2; ahora, 12 de 12 bien, 4 en plena partida | `N64ModernRuntime.patch` |
| Cierre al salir del juego a la pantalla de inicio | Android retira la superficie, no se puede recrear la cadena de imágenes y se seguía dibujando en ella | No presentar mientras no sea válida | `rt64.patch` |
| Pantalla negra al volver al juego en Android | Al volver, Android entrega una superficie distinta y el motor seguía con la antigua | Pausar juego y sonido al salir, cambiar la superficie al volver y enviar otra vez la imagen, aunque el juego no la redibuje | `android_main.cpp`, `rt64.patch`, `plume.patch` |
| Recuadro negro con el texto legal en el menú principal | El menú guarda trozos de su fondo desde la memoria del juego, que en Android ya no se actualizaba | Saltarse la copia solo tras 4 escenas 3D seguidas, reconocibles porque borran la profundidad de toda la pantalla | `rt64.patch` |
| Arranque en negro hasta pulsar A | El aviso «Sin Controller Pak» solo se dibuja una vez, y la retención de imágenes de los menús esperaba un segundo dibujado | Mostrar la imagen retenida si el juego deja de dibujar durante 15 refrescos | `rt64.patch` |
| Cuadros dibujados dos veces en partida | El bucle no esperaba al refresco de pantalla | `v8_hook_wait_tick` | `src/v8_hooks.cpp` |
| Franja de píxeles ajenos en el borde inferior | Se mostraban filas que el juego no había escrito | Limitar la imagen a la altura escrita | `rt64.patch` |
| Ritmo irregular en Windows | `Sleep()` redondea y puede saltarse un cuadro entero | Temporizador de alta resolución | `N64ModernRuntime.patch` |
| Un cuadro del menú ampliado y a rayas al cambiar de pantalla | Mientras se dibujaban cuadros intermedios, cualquier imagen se daba por buena sin comprobarla, aunque fuera otra que aún no estaba dibujada | `shouldHoldPresent` solo se salta la comprobación en la imagen que se está dibujando. Visto una vez en el TECNO; tras el arreglo no ha salido en 6 grabaciones | `rt64.patch` |
| Al cambiar de piloto quedaban restos del anterior: tira de otro color, texto y flecha dobles. Solo en pantalla ancha | El juego redibuja sin borrar, y la proporción cambiaba entre los dos dibujos: 320×240 da 1,333 y 640×476 da 1,345 | Tratar como 4:3 toda señal que se acerque a esa proporción, y cubrir la ventana si faltan unas pocas líneas | `rt64.patch` |
| Pausas al presentar | La CPU esperaba a la GPU antes de enviar la imagen, y las colas esperaban en bucle activo | Presentar con semáforo y usar variables de condición | `rt64.patch` |
| Cierre por división entre cero | La N64 no se detiene al dividir entre cero; un PC sí | Reproducir el resultado de la consola | `N64Recomp.patch` |
| Bloqueo en los menús por el Controller Pak | El juego consultaba directamente un hardware que no existe | Responder «sin memoria conectada». La partida se guarda aparte | Configuración local de N64Recomp |

**Probado y descartado:** omitir presentaciones según el búfer visible bajó Windows a 30 FPS, porque el juego alterna búferes durante la demo. Lo que sí funciona es presentar solo si se dibujó en la imagen visible: Windows sigue en 60.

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
| `V8_INPUT="100:8000,300:0100:16"` | Variable de entorno que pulsa botones sola: cuadro, máscara en hexadecimal y duración. Sirve para llegar a cualquier menú |
| `--classic` | Cadencia del juego, sin objetivo de 60 FPS |
| `--test-gameplay` | Entra solo en una partida, persigue al rival más cercano y dispara |
| `--size 1200x540` | Tamaño de la ventana, para probar otras proporciones |

`V8_CAPTURE_MS=700` guarda como mucho una imagen cada 700 ms, para recorrer menús. Una pantalla que se dibuja una sola vez se la puede saltar. `V8_ENGLISH=1` abre el juego en inglés, `V8_TEXTS=1` anota cada texto (`es`, traducido; `same`, igual que en el original) y `V8_FAST_TO` dice en qué paso deja de correr `V8_FAST`. `V8_WIN=2` gana cada partida poco después de empezar, y `V8_WIN=-2` la pierde.

Con `V8_DEMO_CAPTURE=primero:largo:paso` la ventana queda oculta y se guardan imágenes `captura-NNNNNN-ANCHOxALTO.raw` (BGRA) en la carpeta actual. Por ejemplo, `700:60:1` guarda 60 cuadros seguidos desde el 700. Llega solo al título y a las demos o, con `--test-gameplay`, a una partida. Hay que cerrar el proceso a mano.

**Pista propia.** Se elige en el menú de escenarios. Para que sea siempre la misma, `V8_TRACK=carpeta` en Windows o `debug.v8.track` en Android. Ver [PISTAS_PROPIAS](PISTAS_PROPIAS.md).

**Elegir arena.** `V8_ARENA` en Windows, o `adb shell setprop debug.v8.arena` en Android, abre esa arena en modo Arcade en lugar de la elegida en el menú. Nombres: `AirGrave`, `CanynLnd`, `CasnoCty`, `DreamLnd`, `HoovrDam`, `OilField`, `SandFact`, `ScrtBase`, `SkiResrt`, `VallyFrm` y `WildWest`. No sirve en modo Misión, porque cada misión coloca objetivos que solo existen en su arena.

**Combos.** Están en [v8_combos.cpp](../src/v8_combos.cpp), común a los dos juegos. En red, el número del combo viaja en los dos bits que el mando de N64 no usa. `v8_hook_combo` lee el arma seleccionada en cada paso del juego y publica cuál es y si puede disparar. La pantalla táctil lo consulta diez veces por segundo. Al pulsar un botón, el gancho escribe la secuencia de esa arma y activa el botón de la ametralladora solo para esa comprobación, así que el juego valida la munición y la recarga como siempre. La tabla de combos es un archivo local, `include/v8_combos.h`: sin él todo compila, pero no salen los botones. Probados los diez combos en Windows, y los botones en el TECNO en pantalla ancha y 4:3.

Para probarlos, `V8_WEAPONS` o `debug.v8.weapons` indica con qué armas se empieza: suma 1 (ametralladora) y hasta tres de 2, 4, 8, 16 y 32. Por ejemplo, 15. `V8_COMBO=1` o `debug.v8.combo` los dispara todos por turnos y anota la munición; con 2 o 3, solo ese de cada arma. En red los lanza el piloto automático. `V8_HIDDEN=1` esconde la ventana de Windows sin quitarle el teclado.

**Demos.** Deja el título sin tocar unos 15 segundos. Van rotando de arena y permiten revisar la imagen siempre en las mismas condiciones.

**Android.** Instala con `.\android\build_apk.ps1 -Install`, abre el juego y ejecuta:

```powershell
python tools/medir_android.py --minutos 3 --salida medicion.csv
```

Solo observa: no toca la pantalla ni reinicia el juego.

Para buscar errores visuales, ejecuta esto durante la partida:

```powershell
python tools/vigilar_android.py --minutos 2 --salida vigilancia
```

Graba 5 segundos de cada 10 a resolución completa y guarda cada vídeo, una hoja de resumen y los cuadros que cambian de golpe. Necesita `opencv-python` y `numpy`. Grabar baja los FPS, así que no se debe usar a la vez que `medir_android.py`.

**Caja negra.** Sirve para saber qué pasó en un cuadro concreto. Con `V8_BLACKBOX=1` en Windows, o `adb shell setprop debug.v8.blackbox 1` en Android, cada cuadro lleva su número en cuadrados blancos y negros en la esquina inferior izquierda, y el registro (`V8Box`) guarda una línea con el mismo número: ritmo, emparejamiento, objetos y triángulos. Guarda el vídeo como `v.mp4` y el registro como `log.txt` en una carpeta y ejecuta:

```powershell
python tools/cuadros_rotos.py carpeta
```

Lista los cuadros sueltos que no encajan con sus vecinos, cada uno con su línea del registro. Hay que grabar desde antes de abrir el juego. En 80 segundos de Ski Resort en el TECNO, la versión sin arreglar marcó 25 cuadros, y la actual ninguno en 60 segundos, incluidos los menús. El registro también indica qué memoria se dibuja (`draw`), cuál se muestra (`show`) y qué imágenes se retienen (`hold`).

Para que el teléfono juegue solo, ejecuta `adb shell setprop debug.v8.autoplay 1` y vuelve a abrir el juego. Con `0` se desactiva. Con `2` solo recorre los menús y luego deja el control a la pantalla táctil, para probar los botones. Es el mismo piloto que `--test-gameplay`, en `include/v8_autopilot.h`. Desde el 28 de diciembre de 2026 decide cuatro veces por segundo qué hacer (`chase`, en `src/v8_hooks.cpp`): se cura con menos del 40 % de vida, escapa a por un arma si pierde un 10 % en unos segundos, busca armas si no tiene, destruye los objetivos de la misión si lleva a un coyote y, si no, pelea con el rival más cercano. Retrocede si se atasca y deja lo que no consigue acercar en 7 segundos. No sabe rodear montañas ni barrancos: en Hoover Dam no llega a los objetivos. El registro lo cuenta en las líneas `[Drive]`. Antes giraba cerca de la salida, y al principio solo subía la montaña del borde: las cifras de rendimiento de cada piloto no se pueden comparar entre sí.

Para ver los registros, usa `adb logcat -s V8Recomp V8Stdio`.

**Qué revisar en cada cambio.** Regreso de la demo al título, humo y explosiones, bordes laterales e inferior, HUD completo y tiempo de cuadro antes y después.
