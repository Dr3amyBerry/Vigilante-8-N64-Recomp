# Pistas propias

Una pista propia se hace en el launcher, pintándola o a partir de un modelo 3D. Por dentro es una carpeta con un dibujo de las alturas y otro del suelo. El juego la usa en el lugar de una de sus arenas (la **base**), que pone el cielo, la luz, la niebla y la música.

**Estado (28 de diciembre de 2026):** la pista se hace en **Mods → Pistas**, en Windows y en Android, se elige en el menú de escenarios del juego, detrás de las 11 arenas, y se juega con rivales y armas. En red, la sala la comparte. Ver [Falta](#falta).

## Hacer una en el launcher

En **Mods → Pistas** hay dos formas de empezar, y las dos acaban en el mismo editor:

- **Pista nueva:** un terreno plano de 508 × 508 metros, para pintarlo.
- **Importar un terreno:** un modelo `.glb`, `.fbx`, `.obj` o `.zip`, una imagen con las alturas en grises, o un `.zip` con la carpeta de una pista.

| Apartado | Qué se hace |
| --- | --- |
| Terreno | Subir, bajar, alisar y aplanar con el pincel. En rojo, las cuestas por las que no pasan los rivales |
| Suelo | Pintar hasta 8 tipos, con texturas del editor o propias. Cada uno puede frenar o resbalar |
| Cosas | Tocar pone una salida, un rival, un arma o una ayuda; arrastrar la mueve. Las apagadas son las que pondrá el juego si no se ponen |
| Forma | Medidas, girar, colinas al azar y altura. Con un modelo, también su tamaño |
| Datos | Nombre, base, muro, cuántas armas hay y foto del menú |

- **En Windows:** el botón izquierdo pinta, el derecho gira, la rueda acerca y Mayús + arrastrar mueve. Ctrl + Z deshace.
- **En Android:** un dedo pinta, y dos mueven, acercan y giran. Fuera del terreno, un dedo gira.

De un modelo se toma lo que se ve **desde arriba**, con Y hacia arriba y −Z al norte:

- Cada punto tiene una sola altura, la del sitio más alto: los puentes quedan macizos y las cuevas se tapan.
- Si mide entre 128 y 1536 metros, conserva su tamaño. Si no, mide 636 metros por el lado más largo.
- Una textura que se repite pasa a ser un tipo de suelo. De las demás se sacan los colores principales, hasta 5.

## La carpeta de una pista

En la carpeta de datos del juego, `tracks/MiPista/`:

| Archivo | Qué es |
| --- | --- |
| `height.png` | **El único obligatorio.** Las alturas en grises: negro es lo más bajo y blanco lo más alto. Cada píxel son 4 metros. De 32 a 384 píxeles por lado (de 128 metros a kilómetro y medio) |
| `ground.png` | El suelo, visto desde arriba. Cada color es un tipo de suelo de `track.json`; se usa el más parecido |
| `track.json` | El nombre, la base, los tipos de suelo y lo que hay en la pista |
| Las texturas | Un `.png` o `.jpg` por cada tipo de suelo |
| `photo.png` o `photo.jpg` | La foto del menú. Es una tira de 88 × 23 píxeles; otra más grande se reduce y se recorta. Sin ella, el juego dibuja una vista del terreno |

La parte de arriba de los dibujos es el norte.

```json
{
  "name": "Mi pista",
  "place": "EN CASA",
  "base": "canynlnd",
  "hills": 40,
  "edge": 12,
  "wall": "#78787D",
  "grounds": [
    { "color": "#508C3C", "texture": "hierba.png" },
    { "color": "#46464A", "texture": "asfalto.png" },
    { "color": "#BEA064", "texture": "arena.png", "slow": 20 },
    { "color": "#78787D", "texture": "roca.png", "slippery": 30 }
  ],
  "things": [
    { "what": "start", "x": 64, "y": 100, "turn": 0 },
    { "what": "special", "x": 64, "y": 50 }
  ]
}
```

| Dato | Para qué |
| --- | --- |
| `name`, `place` | El título, hasta 24 letras, y el texto que sale al empezar, hasta 40. Sin acentos: las letras del juego no los tienen |
| `base` | `airgrave`, `canynlnd`, `casnocty`, `dreamlnd`, `hoovrdam`, `oilfield`, `sandfact`, `scrtbase`, `skiresrt`, `vallyfrm` o `wildwest` |
| `hills` | Metros que hay del negro al blanco. 30 si no se pone; hasta 150 |
| `smooth` | Cuántas veces se suaviza el terreno, de 0 a 8. 1 si no se pone. Con 0 salen escalones rectos |
| `edge`, `wall` | Metros del muro que rodea la pista y color de su tipo de suelo |
| `grounds` | Hasta 8 tipos de suelo. `slippery` (resbala) y `slow` (frena) van de 0 a 100. Sin `texture`, el suelo es del color |
| `weapons`, `powers` | Cuántas armas y cuántas ayudas hay a la vez. Si no se ponen, dependen del tamaño |
| `things` | Hasta 200 cosas. `x` e `y` en píxeles del dibujo; `turn` en grados, en el sentido del reloj desde el norte |

Lo que puede ser `what`:

| Valor | Qué es |
| --- | --- |
| `start` | Salida de un jugador, hasta 4 |
| `enemy` | Sitio por donde entran los rivales, hasta 9 |
| `weapon`, `power`, `any` | Un arma cualquiera, una ayuda cualquiera o las dos cosas |
| `cannon`, `rocket`, `missile`, `mortar`, `mines`, `special` | Esa arma |
| `health`, `shield`, `jammer`, `upgrade` | Esa ayuda |

- Son **sitios posibles**: el juego elige en cuáles pone algo, y cuando se recoge lo pone en otro. Conviene poner bastantes más que `weapons` y `powers`.
- Lo que no se ponga se coloca solo, en sitios llanos y separados. Con `height.png` ya hay una pista completa.
- El paso de un suelo a otro se suaviza solo. Con más de 6 u 8 parejas de suelos que se toquen no caben todos los bordes, y algunos quedan rectos.
- Con 4 tipos de suelo o menos, una textura de 64 píxeles o más ocupa 2 × 2 celdas y se repite menos.
- Los rivales no pasan por cuestas de más de 2 metros por celda (unos 27°).

## Jugarla

En el menú de escenarios, las pistas propias salen después de la última arena: desde Oil Fields, hacia arriba. No dependen de las arenas desbloqueadas, aunque su base lo esté. En el mapa se marca el sitio de la base.

En una sala no hay que copiar nada: cada uno recibe las pistas de los demás, igual que los coches y con las mismas comprobaciones (ver [Compartirlos en una sala](COCHES_PROPIOS.md#compartirlos-en-una-sala)). Todos ven la misma lista, y en ese menú manda cualquiera: vale la primera que se acepte.

## Falta

- Edificios y objetos propios, o los de la base. Ahora solo hay terreno.
- Una imagen propia para la pantalla de carga: sale la de la base.
- Las misiones: una pista propia se juega siempre en Arcade o en los modos de varios jugadores.

## El menú

La pantalla de escenarios (`dll_shell_0415C`) tiene una lista de números y una tabla de 20 bytes por arena: modelo de la foto, nombre, lugar, punto del mapa y archivo. Las dos se copian por encima de la memoria del juego, con las pistas propias al final (`v8_hook_arenas_*`).

- Las fotos son piezas de `LOCATNS.N64`: un rectángulo con una imagen de 88 × 23 y 256 colores. Las propias son copias con otra imagen. Las filas impares van con las mitades de cada 8 bytes cambiadas.
- Al elegir una, el juego recibe el número de su base y sigue como siempre. `v8::track::choose` guarda cuál es, y el menú principal lo olvida.

## Por dentro

Cada arena del juego es `NOMBRE.EXP`, un archivo IFF (`FORM TERR`) comprimido en LZSS, y `NOMBRE.DLL`, con el código de sus objetos. `src/v8_track.cpp` descomprime el de la base, cambia lo suyo y deja el resto. Lo hace en el aparato, con la ROM del usuario: **en la carpeta de la pista no hay nada del juego**.

El juego lee el resultado como si estuviera después del final del cartucho (`v8_hook_file_open` y `v8_hook_file_read`), sin comprimir, porque también lo admite.

| Trozo | Contenido |
| --- | --- |
| `TITL`, `TEXT` | Título, y lugar y hora |
| `XLSC` | Pantallas de carga: un número y un JPEG |
| `HEAD` | 13 números de 16 bits. El 3.º es cuántos cruces de carretera hay (0 en las propias); el 7.º, cuántas armas hay a la vez, y el 8.º, cuántas ayudas |
| `XOBF` | Los modelos: el primero, los de la arena; el segundo, los objetos que se recogen |
| `SUNA`, `COLS`, `XBGM` | Sol, colores y cielo |
| `XBMP` | La imagen del suelo: 320 × 128 con 256 colores, o sea, 40 baldosas de 32 píxeles |
| `TINF` | 256 tipos de celda: sitio en la imagen, orientación (de 0 a 7), agarre, freno y clase. La clase 7 es fuera de la pista |
| `ZONE` | 64 × 64 celdas de 4 metros: altura (más es más bajo, 12,5 cm por unidad, con 0x200 sumado), luz (5 bits) y tipo de celda. Caben 63 |
| `ZMAP` | Qué zona hay en cada sitio de un mundo de 32 × 32 zonas |
| `AIMP` | El mapa de la IA: cuadrados que se parten en cuatro. Cada nodo son cinco números: distancia al padre y las cuatro partes. Una parte es 0 (cerrada), la distancia a otro nodo, o `0x8000` más las salidas (`0x100` x−, `0x200` x+, `0x400` z+, `0x800` z−) y el coste (`0x80` normal) |
| `RECT`, `JUNC`, `RSEG`, `XRTP` | Zonas de los objetos y carreteras |
| `OBJ` | Un objeto: tipo, número, avisos, posición, giro, modelo, vida y nombre de su función |

- **Salidas:** objetos `PlaceHolder` con el número −1 a −4. Los rivales entran por los de 1 a 9.
- **Lo que se recoge:** objetos de tipo 5 con el número 256 o más. Los avisos dicen qué puede salir ahí: bit 19 mejora, 20 escudo, 21 inhibidor, 22 salud, 25 cohetes, 26 misiles, 27 cañón, 28 mortero, 29 minas y 30 especial.
- Cada arena tiene su función, que mueve sus cosas y reparte las armas. En una pista propia se usa la general del juego (`0x8013C60C`): la de Sand Factory y la de Ski Resort buscan objetos de su arena y cerraban el juego.

El editor es `src/v8_track_editor.cpp`, el mismo en los dos launchers: `v8_editor.cpp` le pasa todo después de `editor::tracks(true)`. Guarda las alturas en 766 niveles, usando grises con un tono de diferencia entre sus tres colores, y `smooth` a 0 para no cambiarlas cada vez que se abre.

Para probar una: `V8_TRACK=MiPista` en Windows, o `debug.v8.track` en Android.
