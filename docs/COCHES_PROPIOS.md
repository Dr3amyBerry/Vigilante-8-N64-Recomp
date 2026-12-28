# Coches propios

Notas para que el juego admita coches hechos por los usuarios. **Todavía no está en el juego.** El 28 de diciembre de 2026 se probó en Windows: un coche hecho con un `.obj` y un `.png` propios jugó una partida entera en Ski Resort, con ruedas, armas, daño y física.

## La idea

Para el juego, un coche propio **es uno de los 13 originales con otra carrocería y otros datos**. El coche guarda el número de su piloto en `+0xD0` y de ahí salen el arma especial, el motor, el HUD y la campaña. Si ese número sigue siendo el del coche base, nada de eso se entera del cambio.

Así no hay que ampliar ninguna tabla de 13 elementos, que están repartidas por el juego y los menús.

## Dónde se engancha

- `func_8014839C` crea cada coche. Recibe **el modelo** en `a0` y **su fila de datos** en `a2` por separado, así que basta con cambiar esos dos valores.
- El modelo son tres punteros: piezas, animaciones y sonido. Los de animaciones y sonido pueden seguir siendo los del coche base.
- `0x801A0460` es la lista de modelos cargados: del 0 al 12 los coches, 13 las ruedas, 14 los efectos y 15 las armas.
- Los archivos cargados desplazan sus posiciones a direcciones (`func_80136830`). El modelo de prueba estaba en `0x80B00000`, por encima de los 8 MB, y el juego y RT64 lo leen sin problemas.

## Formato del modelo (`BIN `)

Todos los números son big endian y las posiciones son relativas.

- **Cabecera**, 28 bytes: modelos y su lista, paletas y su lista, texturas y su lista, y número de piezas.
- **Pieza**, 28 bytes: tipo y modelo (`0x7FF` es ninguno), posición, giro, identificador (`+0x16`), hermana siguiente (`+0x18`) e hija (`+0x1A`). `0xFFFF` es ninguna. Si el tipo empieza por 1 en binario, la pieza no se crea sola: marca un sitio o una versión dañada.
- **Modelo:** número de vértices, posición de los vértices, posición de la lista de dibujo y, en `+0x14`, `0x08` y el radio. La lista es F3DEX2; los vértices están en el segmento 1 y las texturas en el 2, que empieza en la primera textura.
- **Vértices:** los de N64, con la normal en lugar del color. `x` es el lado, `y` va hacia **abajo** y `z` hacia delante.

En Chassey Blue, la carrocería son los modelos 0, 2 y 9 (delante, medio y detrás). Los dañados son 1, 3, 10 y 11, el lejano es el 8 y los restos el 7. Las piezas 1 a 4 marcan las ruedas. Los números cambian en cada coche.

En la prueba, toda la carrocería propia va en el modelo 0, los otros tramos quedan vacíos y los dañados repiten el intacto. Las piezas del coche base se conservan, así que las armas salen en su sitio.

## Datos (`VEHICLES.BIN`)

13 filas de 36 bytes, en el orden de los pilotos. También están en `0x80186CCC`, de donde los toma la partida. Los dos primeros valores son las ruedas de delante y de detrás, el byte `+0xD` es el piloto y los tres de `+0x20` son las barras del menú.

## Falta

- Convertir el `.obj` dentro de la aplicación, en C++, para Android y Windows.
- Elegirlo en el selector: modelo del menú (`SHELL\VEHICLES.EXP`), nombre y foto.
- Compartir los archivos en la sala y comprobar que todos tienen los mismos. Lo que llega de otro aparato se tiene que revisar: tamaño, número de triángulos e índices.
- Medir cuántos triángulos aguanta el TECNO a 60 FPS. No hay ninguna medida todavía.
- Más de una textura y texturas grandes: la prueba usa una de 64 × 64 y 16 colores.
