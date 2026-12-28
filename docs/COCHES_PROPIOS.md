# Coches propios

Un coche propio es una carpeta con un modelo `.obj`. El juego lo lee y lo convierte solo, en Windows y en Android.

**Estado (28 de diciembre de 2026):** los coches se leen, se convierten, se eligen en el selector y se juegan. Pueden llevar el arma especial de cualquier piloto y sus propios sonidos. La física es todavía la de su base. Ver [Falta](#falta).

## Cómo se hace uno

La carpeta va en `v8_userdata/cars/NOMBRE/` en Windows y en `Android/data/com.v8recomp.launcher/files/cars/NOMBRE/` en Android.

| Archivo | Qué es |
| --- | --- |
| `model.obj` | El modelo. Es lo único obligatorio |
| `.mtl` e imágenes | Los que nombre el `.obj`. Valen PNG, JPG, TGA y BMP. Sin `.mtl` se usa `texture.png` |
| `car.json` | Opcional, con lo que se quiera cambiar |
| `engine.wav`, `voice.wav`, `shot.wav` | Opcionales: el motor, la voz y el disparo del arma especial |

```json
{ "name": "Mustang GT", "driver": "Dr3amy", "photo": "photo.png", "base": "chassey", "front": "-z", "up": "y", "scale": 1.0 }
```

- **`name`** es el nombre del coche. Sin él se usa el de la carpeta.
- **`driver`** es el nombre del piloto y **`photo`**, su foto. Si hay un `photo.png` o `photo.jpg` se usa sin indicarlo. Lo que falte es de la base. Los nombres solo pueden llevar letras sin tildes ni eñes, que son las que tiene el juego.

- **`base`** es el coche del juego que pone lo que falte: arma especial, motor, voces, física y resistencia. Si no se indica, es Chassey. Valen `chassey`, `clyde`, `sheila`, `torque`, `dave`, `convoy`, `loki`, `houston`, `boogie`, `beezwax`, `molo` y `sid`.
- **`special`** es el piloto que presta su arma especial: `"special": "torque"`. Sale con su forma, sus disparos y su munición. Vale cualquiera de los de `base`.
- **`engine`** y **`voice`** son el motor y la voz. Pueden ser los de otro piloto (`"engine": "convoy"`) o un archivo (`"engine": "v8.wav"`). **`shot`** es el archivo que suena al disparar el arma especial. Ver [Sonidos](#sonidos).
- **`front`** y **`up`** son los ejes del archivo. Los que hay por defecto son los de Blender al exportar.
- **`scale`** cambia el tamaño. Con 1, el coche mide de largo lo mismo que su base.
- **Ruedas:** los objetos o materiales que se llamen `wheel`, `rueda`, `tire`, `tyre` o `llanta` no se dibujan. Marcan dónde van las ruedas del juego.
- **Triángulos:** el máximo es 8.000 y lo aconsejable, 4.000.

## Sonidos

Tienen que ser WAV sin comprimir, de 8, 16, 24 o 32 bits, a cualquier frecuencia y en mono o estéreo. El juego los pasa a mono y los pone al volumen de los suyos, así que no hay que ajustarlo.

| Sonido | Dura como mucho | Consejo |
| --- | --- | --- |
| Motor | 10 s | Grabado a medio gas y constante. Al ralentí suena más o menos como el archivo, y al acelerar el juego sube el tono hasta el doble o más. Se repite solo, y la unión entre el final y el principio se suaviza |
| Voz | 6 s | Se oye al destruir a un rival |
| Disparo | 6 s | Cambia los sonidos del momento de disparar. Los que el arma hace después, como la explosión, son los suyos |

Lo que pase de ese tiempo se corta. Un WAV que no se puede leer rechaza el coche, y el registro dice por qué.

## Elegirlo

Los coches propios salen en el selector después del último piloto: desde Chassey, a la izquierda. No quitan a nadie y están siempre disponibles, aunque su base sea un piloto que aún no se ha desbloqueado. Funciona en las cuatro pantallas: un jugador, versus de dos, cooperativo y tres o cuatro jugadores.

Dos jugadores no pueden llevar el mismo coche, igual que en el juego. Sí pueden llevar dos coches distintos con la misma base, o uno propio y el de su base.

Para probar sin pasar por el menú: `V8_CAR=carpeta,carpeta` en Windows y `debug.v8.car` en Android, un nombre por jugador.

## Cuánto aguanta el teléfono

Medido en el TECNO, en Ultra, con un solo coche. En Super Dreamland, la arena con menos margen:

| Triángulos | Media | Mínimo |
| --- | --- | --- |
| Coche del juego | 59,7 | 58,9 |
| 16.000 | 59,7 | 58,5 |
| 32.000 | 57,2 | 54,3 |

De ahí salen los límites. Cuatro coches de 4.000 suman lo que no se nota; cuatro de 8.000, lo que ya quita unos 3 FPS. Con cuatro jugadores de verdad no se ha medido.

## La idea

Para el juego, un coche propio **es uno de los originales con otra carrocería**. El coche guarda el número de su piloto en `+0xD0` y de ahí salen el arma especial, el motor, el HUD y la campaña. Si ese número sigue siendo el del coche base, nada de eso se entera del cambio.

Así no hay que ampliar ninguna tabla de 13 elementos, que están repartidas por el juego y los menús. Cada cosa se consulta en un solo sitio, así que un coche podrá traer la suya sin tocar el resto.

## Dónde se engancha

Todo está en `src/v8_mods.cpp`, con los enganches en `src/v8_hooks.cpp`. Para la partida:

- `v8_hook_arena_mode`, al salir del menú: pone la base como piloto en `0x80186AE0`. Tiene que ser ahí, porque el juego **solo carga los modelos de los pilotos de la partida**. Hacerlo después lo cerraba.
- `v8_hook_car_place`, en `func_8013C0CC` y `func_8013C164`: dice de qué jugador es el coche que se va a crear.
- `v8_hook_car_model`, en `func_8014839C`: recibe el modelo en `a0` y su fila de datos en `a2`, y devuelve el modelo propio.

### El selector

Está en `Shell.dll` y tiene cuatro versiones: `dll_shell_063B8` (un jugador), `dll_shell_06BFC` (versus), `dll_shell_07768` (cooperativo) y `dll_shell_083F0` (tres o cuatro). Todas llevan los mismos enganches: abrir, foto, los dos nombres, modelo, mover y cerrar. El número de piloto que ve el juego es siempre el de la base.

- **Mover:** el juego pasa al siguiente piloto que no esté bloqueado, y ahí se añaden los coches propios. En la de un jugador, **aceptar también pasa por ese bucle**, sin izquierda ni derecha. Con la base bloqueada no terminaba nunca y el juego se paraba; ahora sale si no hay movimiento.
- **Modelo:** el menú usa coches más ligeros (`SHELL\VEHICLES.EXP`), con la carrocería en la pieza 0 y las ruedas como hijas. Los jugadores que miran el mismo coche comparten modelo. El nuevo va al sitio que lleva más tiempo libre, porque la pantalla puede estar usando el anterior.
- **Foto:** se pinta sobre la que el juego acaba de leer, en `func_801363B0`. Va en cuadros de 16 × 16 píxeles y en formato YUV (`U Y V Y`), no en RGB.
- **Nombres:** se escriben en `0x80FF0000`.

### El arma especial

Es un objeto con su propio modelo y una función que recibe mensajes (crear, un paso, disparar…). Las funciones están en `0x80186F3C`, una por piloto. **El arma busca sus piezas y sus disparos en el modelo de su objeto, no en el del coche.** Por eso puede llevarla cualquiera si se crea con el modelo de su dueño:

- `v8_hook_cars_loaded`, en `0x8012B494`: el juego carga también el modelo del piloto que presta el arma, aunque nadie lo conduzca.
- `v8_hook_special_model` y `v8_hook_special_driver`, al crear las armas del coche (`func_80146ACC`) y al recuperar la especial de una caja (`func_80155428`). La pieza del arma cuelga de la marca `0x801F` del modelo.

### Los sonidos

El juego usa la biblioteca *libmus*. Un sonido es una secuencia de órdenes que toca una onda, y todo cuelga de la cabecera de un banco. `0x801D3CCC` permite indicar otro banco **solo para el sonido siguiente**. Cada coche tiene el suyo a partir de `0x808A0000`, con `0x58000` bytes por jugador y las ondas sin comprimir. El juego sigue llevando el volumen, la distancia y el tono.

- `v8_hook_car_sound` cambia el número al arrancar el motor (`func_801456B8`) y la voz (`func_801471C8`); `v8_hook_special_shot` marca el momento del disparo (`func_80146C44`), y `v8_hook_sound` pone el banco en `func_8015C0D8`.
- La nota es la 48 y el juego va a 22 050 Hz, así que la afinación de una onda es `12·log2(frecuencia / 22050) − 48`.
- **Por encima de 44 100 Hz, *libmus* silencia el sonido.** El motor sube hasta dos octavas y por eso se guarda a 11 025 Hz, como los del juego.

Para probarlos, `V8_AUDIO=archivo` guarda en Windows lo que suena, en estéreo de 16 bits a 22 050 Hz.

### El modelo

El modelo son tres punteros: piezas, animaciones y sonido. Solo cambian las piezas; los otros dos son los del coche base. El nuevo se escribe a partir de `0x80B00000`, con `0x130000` bytes por jugador. Está por encima de los 8 MB, donde el juego y RT64 leen sin problemas.

## Formato del modelo (`BIN `)

Todos los números son big endian y las posiciones son relativas. Al cargar, `func_80136830` las convierte en direcciones.

- **Cabecera**, 28 bytes: modelos y su lista, paletas y su lista, texturas y su lista, y número de piezas.
- **Pieza**, 28 bytes: tipo y modelo (`0x7FF` es ninguno), posición, giro, identificador (`+0x16`), hermana siguiente (`+0x18`) e hija (`+0x1A`). `0xFFFF` es ninguna. Si el tipo empieza por 1 en binario, la pieza no se crea sola: marca un sitio u otra versión.
- **Modelo:** número de vértices, posición de los vértices, posición de la lista de dibujo y, en `+0x14`, la escala y el radio. La escala es una potencia de dos: `8` es la normal, `9` es la mitad de unidad, y así hasta `0xB`. **Cada coche tiene la suya** (Houston, Loki, Sheila y Boogie no usan la normal). La lista es F3DEX2; los vértices están en el segmento 1 y las texturas en el 2, que empieza en la primera textura.
- **Vértices:** los de N64, con la normal en lugar del color. `x` es el lado, `y` va hacia **abajo** y `z` hacia delante. Las posiciones de las piezas llevan 8 bits más que las de los vértices.

### Qué pieza es cada cosa

Es igual en los 12 coches. El alienígena es distinto y no vale como base. Entre las hijas de la pieza 0:

| Tipo | Qué es |
| --- | --- |
| `0xxx` con identificador 0, 1 o 2 | Delante, medio y detrás. Su hija `Fxxx` es la versión dañada |
| `8000` a `8003` | Ruedas: delante izquierda, delante derecha, detrás izquierda y detrás derecha. Cuenta **la primera** de cada una; algunas armas especiales repiten el número |
| `Cxxx` | El coche visto de lejos |
| `Fxxx` | Los restos, con las marcas de los trozos que saltan |
| `Bxxx` | La sombra |

En un coche propio, toda la carrocería va en la pieza de delante y las otras dos quedan vacías. La dañada y los restos usan los mismos puntos con los colores más oscuros. Lo demás se conserva, así que las armas salen en su sitio.

En algunas bases la pieza de delante no está en el origen (Clyde, Convoy). El modelo se hace para esa posición.

## Texturas

La memoria de texturas de la consola admite 64 × 64 píxeles con 16 colores. Las imágenes de hasta 64 píxeles usan un trozo, las de hasta 128 usan 2 por lado y las mayores, 4. Cada trozo lleva sus 16 colores. Los triángulos que pasan de un trozo a otro se cortan por el borde, y por eso puede haber más de los que tenía el archivo.

Los materiales sin imagen comparten un trozo cada 16 colores.

## Compartirlos en una sala

No hay que copiar nada. Al entrar en una sala, cada uno recibe los coches de los demás a través del servidor, y todos salen en el selector de todos. La sala muestra el progreso y no deja empezar hasta que todos los tienen. Quien vuelve a una partida empezada los recibe igual.

- Un coche viaja como un **paquete** (`V8CAR`): su nombre y solo los archivos que el lector ha usado. Se conoce por la huella de su contenido, así que un coche que ya tienen varios no se repite.
- Hasta 32 coches por jugador, 64 por partida, 16 MB por coche y 128 MB en total. Lo que no cabe o no es válido se queda fuera, y la sala dice cuántos.
- Los recibidos se guardan en `cars_cache`, junto a `cars`, para no pedirlos otra vez. Ocupa 256 MB como mucho y borra lo que lleva más tiempo sin usarse. Solo salen en partidas donde alguien los trae.
- Todos los juegos usan la misma lista en el mismo orden. Si no, el selector se movería distinto en cada uno y separaría las partidas.

En la red (`v8_net.cpp`), `HELLO` lleva los coches de cada uno y `WELCOME`, la lista de la sala. Quien recibe pide las partes con `ASK`, 64 cada vez, y llegan con `PART`. Lo que se pierde se vuelve a pedir. 10 MB del PC al TECNO por Wi-Fi tardan menos de 3 segundos.

## Archivos de otras personas

**Un coche recibido se trata como si viniera de un enemigo.** Se comprueba en memoria antes de escribir nada:

1. La huella tiene que ser la anunciada.
2. Los nombres no pueden llevar rutas, unidades ni caracteres raros, y solo se admiten las extensiones de un coche.
3. Lo lee el mismo lector que los coches locales, con sus límites de tamaño, puntos, triángulos e imágenes.
4. No puede sobrar nada: si trae un archivo que el coche no usa, se rechaza.

En el disco solo queda el paquete cerrado, con la huella como nombre. Sus archivos nunca se sacan.

Se probaron unos 580 coches estropeados a propósito, y un jugador falso que ofrecía 31 paquetes tramposos (rutas hacia fuera, ejecutables, tamaños falsos, datos a medias) mientras enviaba basura. El juego no se cerró y no se escribió nada fuera de la caché.

## Datos (`VEHICLES.BIN`)

13 filas de 36 bytes, en el orden de los pilotos. También están en `0x80186CCC`, de donde los toma la partida. Los dos primeros valores son las ruedas de delante y de detrás, el byte `+0xD` es el piloto y los tres de `+0x20` son las barras del menú.

## Falta

- Armas especiales nuevas, programadas por quien hace el coche.
- Un editor en el launcher: importar el modelo, colocarlo, poner las ruedas y reducir polígonos.
- Que un coche traiga su física y su resistencia. Hoy son las de la base.
- `V8_CAR` no vale para la campaña: los rivales dependen del piloto que se elige en el menú, y cambiarlo al salir cierra el juego. Eligiendo el coche en el selector sí funciona.
- Simplificar solo los modelos que pasen del límite.
