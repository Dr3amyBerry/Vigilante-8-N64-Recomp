# Coches propios

Un coche propio es una carpeta con un modelo `.obj`. El juego lo lee y lo convierte solo, en Windows y en Android.

**Estado (28 de diciembre de 2026):** los coches se leen, se convierten y se juegan. Todavía no salen en el selector: para probarlos hay que elegirlos con `V8_CAR` (Windows) o `debug.v8.car` (Android). Ver [Falta](#falta).

## Cómo se hace uno

La carpeta va en `v8_userdata/mods/cars/NOMBRE/` en Windows y en `Android/data/com.v8recomp.launcher/files/mods/cars/NOMBRE/` en Android.

| Archivo | Qué es |
| --- | --- |
| `model.obj` | El modelo. Es lo único obligatorio |
| `.mtl` e imágenes | Los que nombre el `.obj`. Valen PNG, JPG, TGA y BMP. Sin `.mtl` se usa `texture.png` |
| `car.json` | Opcional, con lo que se quiera cambiar |

```json
{ "name": "Mustang GT", "base": "chassey", "front": "-z", "up": "y", "scale": 1.0 }
```

- **`base`** es el coche del juego que pone lo que falte: arma especial, motor, voces, física y resistencia. Si no se indica, es Chassey. Valen `chassey`, `clyde`, `sheila`, `torque`, `dave`, `convoy`, `loki`, `houston`, `boogie`, `beezwax`, `molo` y `sid`.
- **`front`** y **`up`** son los ejes del archivo. Los que hay por defecto son los de Blender al exportar.
- **`scale`** cambia el tamaño. Con 1, el coche mide de largo lo mismo que su base.
- **Ruedas:** los objetos o materiales que se llamen `wheel`, `rueda`, `tire`, `tyre` o `llanta` no se dibujan. Marcan dónde van las ruedas del juego.
- **Triángulos:** el máximo es 8.000 y lo aconsejable, 4.000.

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

Todo está en `src/v8_mods.cpp`, con tres enganches en `src/v8_hooks.cpp`:

- `v8_hook_arena_mode`, al salir del menú: pone la base como piloto en `0x80186AE0`. Tiene que ser ahí, porque el juego **solo carga los modelos de los pilotos de la partida**. Hacerlo después lo cerraba.
- `v8_hook_car_place`, en `func_8013C0CC` y `func_8013C164`: dice de qué jugador es el coche que se va a crear.
- `v8_hook_car_model`, en `func_8014839C`: recibe el modelo en `a0` y su fila de datos en `a2`, y devuelve el modelo propio.

El modelo son tres punteros: piezas, animaciones y sonido. Solo cambian las piezas; los otros dos son los del coche base. El nuevo se escribe a partir de `0x80B00000`, con `0x130000` bytes por jugador. Está por encima de los 8 MB, donde el juego y RT64 leen sin problemas.

## Formato del modelo (`BIN `)

Todos los números son big endian y las posiciones son relativas. Al cargar, `func_80136830` las convierte en direcciones.

- **Cabecera**, 28 bytes: modelos y su lista, paletas y su lista, texturas y su lista, y número de piezas.
- **Pieza**, 28 bytes: tipo y modelo (`0x7FF` es ninguno), posición, giro, identificador (`+0x16`), hermana siguiente (`+0x18`) e hija (`+0x1A`). `0xFFFF` es ninguna. Si el tipo empieza por 1 en binario, la pieza no se crea sola: marca un sitio u otra versión.
- **Modelo:** número de vértices, posición de los vértices, posición de la lista de dibujo y, en `+0x14`, `0x08` y el radio. La lista es F3DEX2; los vértices están en el segmento 1 y las texturas en el 2, que empieza en la primera textura.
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

## Archivos de otras personas

Se revisa todo antes de usarlo: tamaño, número de puntos y triángulos, índices y coordenadas. Un coche solo puede leer archivos de su carpeta. Se probaron unos 430 coches estropeados a propósito y el juego no se cerró con ninguno.

En una partida en red con un coche propio distinto cada uno, los dos juegos siguieron iguales durante 18.000 pasos. Los dos tenían ya los archivos.

## Datos (`VEHICLES.BIN`)

13 filas de 36 bytes, en el orden de los pilotos. También están en `0x80186CCC`, de donde los toma la partida. Los dos primeros valores son las ruedas de delante y de detrás, el byte `+0xD` es el piloto y los tres de `+0x20` son las barras del menú.

## Falta

- Elegirlos en el selector: modelo del menú (`SHELL\VEHICLES.EXP`), nombre y foto.
- Que un coche traiga su arma especial, sonido del motor, voces y física. Hoy todo eso es de la base.
- En la campaña, los rivales dependen del piloto que se elige en el menú. Hay que elegir la base allí: cambiarla al salir del menú cierra el juego.
- Compartir los archivos en la sala y comprobar que todos tienen los mismos.
- Simplificar solo los modelos que pasen del límite.
