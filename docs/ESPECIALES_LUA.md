# Programa tu arma especial

Un coche propio puede traer un arma especial que no existía en el juego. Se escribe en [Lua](https://www.lua.org/manual/5.4/), un lenguaje pequeño y fácil de aprender. No hace falta compilar nada: es un archivo de texto que se llama `special.lua` y va en la carpeta del coche, junto a su modelo.

El mismo script funciona en Vigilante 8 y en 2nd Offense. Cómo se hace el resto del coche está en [COCHES_PROPIOS.md](COCHES_PROPIOS.md).

## La primera

```lua
ammo = 5        -- Disparos que trae
reload = 2      -- Segundos entre uno y otro

function fire()
    shoot{ speed = 50, damage = 80 }
end
```

Con eso el coche ya dispara un misil recto. `fire()` es lo único obligatorio: el juego la llama cuando el jugador dispara el arma especial.

Para ponerla en un coche, abre **Mods** en el launcher, elige el coche y en **Armas** toca **Archivo** en la fila **Programa propio (Lua)**. Si algo está mal escrito, el editor dice en qué línea. También puedes copiar el archivo a mano en la carpeta del coche: si tiene un error, el coche no sale en el selector y la línea queda en el registro del juego.

Después, abre el juego y elige el coche. Si falla a media partida, sale `SPECIAL.LUA ERROR` en pantalla, el arma deja de funcionar y la partida sigue.

Hay tres ejemplos completos para copiar y cambiar:

| Archivo | Qué hace |
| --- | --- |
| [enjambre.lua](especiales/enjambre.lua) | Cinco misiles que salen en abanico y persiguen a los rivales |
| [meteoros.lua](especiales/meteoros.lua) | Bolas de fuego que caen sobre el rival al que apuntas |
| [onda.lua](especiales/onda.lua) | Aparta a los que están cerca y repara tu coche |

## Con su propia forma

El arma y sus disparos pueden ser piezas de tu modelo. El juego las reconoce por el nombre del objeto, o el del material:

| Pieza | El nombre empieza por |
| --- | --- |
| El arma que lleva el coche | `special`, `especial`, `weapon` o `arma` |
| El disparo | `shot`, `disparo` o `bullet` |

Si no se llaman así, en el editor puedes marcarlas en **Partes**, tocándolas hasta que ponga **Arma especial** o **Disparo**.

- **El arma** sale donde esté puesta en el modelo. Se quita del coche al gastar la munición y vuelve al recoger otra.
- **El disparo** puede estar en cualquier sitio del archivo, porque solo cuenta su forma. Tiene que mirar hacia el mismo lado que el coche. Es el que usa `shoot` si no se pone `model`.
- El arma puede tener hasta 1500 triángulos y el disparo, hasta 400. El editor los reduce si hace falta.
- La forma no cambia el tamaño con el que choca un disparo. Eso lo dice `size`.
- Lo que no pongas sale con la forma del juego: el arma, con la del piloto de `special`; el disparo, con la de un misil.
- Sin un `special.lua`, esas piezas son parte de la carrocería.

## Medidas

- Las distancias van en **metros**. Un coche mide unos 5.
- `x` y `z` son el suelo e `y` es la altura, **hacia arriba**.
- Las velocidades van en metros por segundo. Un coche rápido va a unos 30.
- El tiempo va en segundos. El juego da 60 pasos por segundo.
- El daño va en puntos. Un misil normal hace 80, y 100 puntos quitan entre un 12 y un 17 % de la vida, según el coche.

## Lo que se escribe fuera de las funciones

| Nombre | Qué es | Si no se pone |
| --- | --- | --- |
| `ammo` | Disparos que trae, de 1 a 99 | 3 |
| `reload` | Segundos entre un disparo y otro | 3 |
| `range` | Metros a los que tiene sentido usarla. Lo usa el piloto automático | 50 |

El juego los lee una vez, al empezar la partida.

## Funciones que escribes tú

- **`fire()`**: al disparar. Si devuelve `false`, no gasta munición. Sirve, por ejemplo, para cuando no hay a quién apuntar.
- **`update()`**: opcional. Se llama 60 veces por segundo mientras tu coche siga en pie.

Lo que guardes en una variable dura toda la partida.

## Coches

- **`me()`**: tu coche.
- **`target()`**: el coche al que apuntas, o `nil` si no hay ninguno.
- **`cars()`**: la lista de rivales que siguen en pie. Tu equipo no sale.

Cada coche es una tabla:

| Campo | Qué es |
| --- | --- |
| `x`, `y`, `z` | Dónde está |
| `vx`, `vy`, `vz` | Su velocidad; `speed` es la misma en un solo número |
| `fx`, `fy`, `fz` | Hacia dónde mira |
| `rx`, `ry`, `rz` | Hacia dónde queda su derecha |
| `health` | Vida, de 0 a 100 |
| `mine` | `true` si es el tuyo |

Es una foto del momento: cambiar esos números no mueve el coche. Para tener los nuevos, vuelve a pedirlo.

- **`hurt(coche, puntos)`**: le hace daño a un rival. El escudo lo para.
- **`repair(coche, puntos)`**: lo repara.
- **`push(coche, vx, vy, vz)`**: lo empuja, hasta 40 metros por segundo.

## Disparos

**`shoot{ ... }`** crea un disparo y lo devuelve. Todo es opcional:

| Campo | Qué es | Si no se pone |
| --- | --- | --- |
| `speed` | Velocidad, que se suma a la del coche | 40 |
| `angle` | Grados hacia la derecha; negativo, a la izquierda | 0 |
| `lift` | Grados hacia arriba | 0 |
| `x`, `y`, `z` | De dónde sale | El arma del coche |
| `vx`, `vy`, `vz` | Velocidad exacta, en lugar de `speed`, `angle` y `lift` | |
| `gravity` | Cuánto cae. La de la Tierra es 10 | 0 |
| `damage` | Daño al chocar, hasta 1000 | 50 |
| `life` | Segundos que dura, hasta 60 | 5 |
| `size` | Radio con el que choca | 0.5 |
| `through` | `true`: atraviesa los coches. A cada uno le da una vez | `false` |
| `explosion` | `false`: termina sin explosión | `true` |
| `model` | Forma: `"missile"`, `"plasma"`, `"fireball"`, `"mine"` o `"shot"`, que es [la de tu modelo](#con-su-propia-forma) | `"shot"` si el modelo la trae; si no, `"missile"` |
| `step` | Función que se llama 60 veces por segundo con el disparo | |
| `hit` | Función que se llama al chocar | |

Dentro de `step` y de `hit` puedes leer y cambiar `x`, `y`, `z`, `vx`, `vy`, `vz`, `damage`, `gravity` y `life`. También puedes guardar en el disparo tus propios datos.

`hit(disparo, coche)` recibe el coche al que le ha dado, o `nil` si ha sido el suelo o el decorado. Si devuelve `true`, el disparo sigue. Esto hace una pelota que rebota en el suelo:

```lua
shoot{
    model = "fireball", speed = 25, lift = 20, gravity = 15, life = 6,
    hit = function(shot, car)
        if car then return false end
        shot.y = ground(shot.x, shot.z) + 0.6
        shot.vy = math.abs(shot.vy) * 0.8
        return true
    end,
}
```

- **`turn(disparo, sitio, grados)`**: lo gira hacia un sitio, como mucho esos grados. Llamada desde `step`, hace que persiga: `turn(shot, target(), 3)`.
- **`remove(disparo)`**: lo quita sin explosión.

Un coche puede tener 48 disparos a la vez. Si ya están todos en el aire, `shoot` devuelve `nil`.

## Explosiones, sonido y texto

- **`explode{ x=, y=, z=, radius=8, damage=0, push=0, look= }`**: una explosión. Hace todo el daño en el centro y la mitad en el borde. A tu coche no le hace nada. `look` es el aspecto: `"blast"` (grande), `"fire"`, `"smoke"`, `"dust"`, `"ice"` o `"hit"`. Si no se pone, es `"blast"` desde 8 metros de radio y `"fire"` por debajo.
- **`sound(nombre)`** o **`sound(nombre, sitio)`**: `"shot"`, `"missile"`, `"rocket"`, `"cannon"`, `"explosion"`, `"blast"`, `"hit"`, `"shield"`, `"repair"`, `"bonus"` o `"weapon"`. También vale el número de un sonido del juego, de 0 a 166, pero **los números no son los mismos en los dos juegos**: con los nombres suena lo equivalente en cada uno. `"shot"` es el `shot.wav` de tu coche, si lo trae. Si `fire()` no hace ningún ruido, suena ese.
- **`say(texto)`**: un aviso en la pantalla de quien lleva el coche. Hasta 24 letras, sin acentos ni eñes.
- **`print(...)`**: escribe en el registro del juego. Es la forma de ver qué está pasando.

## Otras

- **`ground(x, z)`**: la altura del suelo en ese punto.
- **`distance(a, b)`**: metros entre dos coches, disparos o sitios.
- **`time()`**: segundos desde que empezó la partida.
- **`after(segundos, función)`**: la llama más tarde.
- **`math`**: `sin`, `cos`, `atan`, `sqrt`, `exp`, `log`, `abs`, `min`, `max`, `floor`, `ceil`, `deg`, `rad`, `pi`, `huge` y `random`.
- **`table.insert`**, **`table.remove`**, **`pairs`**, **`ipairs`**, **`type`**, **`tostring`**, **`tonumber`**, **`error`** y **`assert`**, como en Lua. `pairs` va siempre en el mismo orden.

## Límites

Tu script se ejecuta en el dispositivo de otras personas, así que corre encerrado:

- No puede leer ni escribir archivos, usar la red, mirar el reloj ni cargar otros scripts.
- Tiene 2 MB de memoria y unas 40.000 instrucciones por paso. Es de sobra para 48 disparos que piensan, pero no para un bucle sin fin. Si se pasa, el arma se apaga.
- El archivo puede ocupar hasta 64 KB.
- No está la biblioteca `string`. Para unir textos usa `..`.

El juego calcula la partida entera en cada dispositivo, y todos tienen que llegar a lo mismo. Con estas funciones siempre es así: `math.random` da los mismos números a todos y los cálculos salen iguales en un PC y en un teléfono.

En una sala, `special.lua` viaja con el coche. Los demás no tienen que instalar nada.

## Por dentro

Para quien quiera tocar el juego y no solo hacer armas:

- [v8_script.cpp](../src/v8_script.cpp) ejecuta el script. Lua 5.4.8 va compilado dentro, sin las bibliotecas peligrosas y con sus propias funciones matemáticas, para que no dependan del sistema.
- [v8_special.cpp](../src/v8_special.cpp) lo une al juego. El script nunca toca su memoria.
- Cada disparo es un objeto del juego de clase 7, como los de las armas originales. Su función está en una dirección que el juego no usa (`0x80FD0010`), registrada con `add_loaded_function`. La del arma está en `0x80FD0000`.
- `v8_hook_special_function` pone la función del arma al crear el coche (`func_80146ACC`) y al recuperarla de una caja (`func_80155428`). `v8_hook_special_step` llama a `update()` antes de que se mueva nada (`func_8013B458`). `v8_hook_special_forget` borra todo al crear un mundo nuevo (`func_8013CAB8`).
- **Forma propia.** `build` en [v8_mods.cpp](../src/v8_mods.cpp) añade dos piezas al final del modelo del coche. La del arma se cuelga de la marca `0x801F`, en el lugar de la original. La del disparo no cuelga de nada: se crea con `func_80137028`, como cualquier otra. La tabla de animaciones va por número de pieza, así que se copia con dos huecos más.
- **Choques.** El juego llama a la función de los dos objetos, y primero a la del más antiguo de la lista. Por eso el disparo lleva daño 0 hasta que el script ha visto el choque; entonces se avisa al otro objeto con el daño de verdad. Así cada coche lo recibe una sola vez, en cualquier orden.
- **`hurt` espera al paso siguiente.** Destruir un coche cambia las listas que el juego puede estar recorriendo en ese momento.
- La comprobación de las partidas en red incluye el estado de los scripts.
- **2nd Offense** usa los mismos archivos, con otra tabla de direcciones al principio de `v8_special.cpp`. Sus mapas pasan de 5.000 metros, así que un disparo puede llegar a 20.000. Los disparos de las armas especiales llevan allí las marcas `0x60000000`: sin `0x40000000` quitan vida, pero no pueden acabar con un coche.
