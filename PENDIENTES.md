# Pendientes

El detalle técnico de cada punto está en [docs/ESTADO.md](docs/ESTADO.md).

## Prioridad actual: 60 FPS, pantalla ancha y fidelidad visual

1. **60 FPS sostenidos en Android** en una partida, también en combate, con el modo Ultra. Medidas las 11 arenas en el TECNO: cuatro van fijas a 60 y las demás entre 58 y 60 de media, con bajones cortos. En las cuatro repetidas después, que son de las más pesadas, el mínimo es ya 59,6; falta repetir las demás. El tirón de varios segundos de Ski Resort y Secret Base ya está corregido. El retraso de los controles en el TECNO es ya de 55-72 ms según la arena; al principio eran 110-118. En Windows ya va a 60 reales en partida.
2. **Confirmar en el TECNO** la pantalla ancha, los efectos y el parpadeo, ya corregidos en Windows.
3. **Z-fighting** y destellos en bordes finos.
4. **Logo de «PULSA START»** al volver de la demo: confirmado en Windows, falta verlo en el TECNO.
5. **Choques entre coches**: averiguar cuándo un coche atraviesa a otro. No se ha podido reproducir; hace falta saber la arena o tener un vídeo.
6. **HUD movible en Windows**: en Android ya se coloca a los lados y el usuario puede moverlo junto con los botones táctiles. En Windows va a los lados, pero falta una pantalla para moverlo.
7. **Configurar los controles en Windows**: el teclado y el mando tienen los botones fijos, y no hay pantalla para cambiarlos ni para mover el HUD. En Android ya se puede desde el launcher.
8. **Modo «High» del menú de pausa** en pantalla ancha: la imagen solo ocupa tres cuartos del ancho.
9. ~~**Menú de elegir piloto**~~: hecho, con uno y con dos jugadores. En el TECNO va a 60 también mientras caen los coches, y ya no acumula memoria. Falta medirlo con tres y cuatro. Falta medir el menú de elegir escenario.
10. ~~**Combos con mando y teclado en Windows**~~: hecho en los dos juegos, con L3, R3 y SELECT o las teclas 1, 2 y 3. Falta probar el mando de verdad.

## Pruebas que faltan

- Recorrer entero cada mapa. Las 11 arenas se han visto en Windows, pero solo cerca de la salida. En el TECNO también se han visto las 11.
- Una partida completa con un mando real, también con los botones cambiados, las palancas y la zona muerta. Hasta ahora los botones se han probado con pulsaciones simuladas.
- Importar la ROM desde cero en Android.
- Ver en pantalla los finales de la campaña en español. Los textos están traducidos y su longitud comprobada, pero no se ha llegado a ninguno.
- **El error del HONOR.** No hay datos de qué pasó. Instalar esta versión en él, repetirlo y compartir **General → Informe de errores**.
- Una partida a pantalla dividida con el HUD nuevo: no debería cambiar nada, pero no se ha jugado.

- La pausa a pantalla dividida, y el retraso de los controles en las arenas que faltan: solo se ha medido en cuatro.
- **Sonido durante la carga:** alguna vez se corta de una a tres veces antes de empezar la partida; durante la partida, ninguna. Falta saber si ya pasaba antes.

## 2nd Offense

Se juega en Windows y arranca en Android, con un launcher común a los dos juegos. El estado completo está en [docs/SEGUNDA_OFENSA.md](docs/SEGUNDA_OFENSA.md).

1. **Fallos visuales** que ve el usuario al jugar. Hechos: agua cortada a los lados, rendija en el horizonte, rayas del marcador, fondo de la carita, destellos y cámara bajo el suelo al terminar. Escuchar el sonido, ya sin desbordes.
2. ~~Partidas largas y campaña~~: hecha con dos pilotos hasta el final. Faltan los demás pilotos, y la misión de dos hasta el final.
3. ~~Guardar la partida~~: hecho en los dos juegos, automático. Falta probarlo en el TECNO.
4. ~~Traducción~~: hecha. Faltan por ver en pantalla los finales y varios avisos de la partida.
5. En el TECNO: siete arenas, los demás modos y el sonido. Y repasar Vigilante 8 a pantalla partida, que cambió en RT64.
6. **Red:** hecha en todos los modos, hasta cuatro copias en el PC, con una sala común a los dos juegos en el launcher. Falta probarla en el TECNO (la sala, la partida contra el PC y los avisos).
7. ~~Coches propios~~: hechos en Windows, también en red. Son los mismos del primero. Falta probarlos en el TECNO.
8. Coches de Vigilante 8 en 2nd Offense, sacados de la ROM de cada jugador.
9. ~~Combos~~: hechos, con tres botones. Falta probarlos en el TECNO y con un mando de verdad.
10. Pistas propias y HUD movible.

## Para después (sin prioridad)

- **Multijugador en red local**, hasta cuatro jugadores, cada uno con su pantalla. Un teléfono o un PC es el servidor. Con todos los modos y también la campaña, que en el original llega a dos jugadores. **Hecho:** partida de dos entre el TECNO y el PC, cada uno con su vista, en Versus y en la campaña de dos; sala para crear o unirse en los launchers de Android y Windows; cuatro jugadores entre cuatro copias en el PC; reconexión, avisos, chat y nombres. **Falta:** tres o cuatro aparatos de verdad y probar la zona Wi-Fi de un teléfono, pausa, varias misiones seguidas y combos. Ver [ESTADO](docs/ESTADO.md#multijugador-en-red-local).
- **Coches propios.** Se importa un `.glb`, `.fbx`, `.obj` o `.zip` desde **Mods** en el launcher, se coloca viéndolo en 3D, se le reducen los polígonos y se juega, en Windows y en el TECNO, con cualquiera de los 12 coches como base. Salen en el selector con su nombre y su foto, en todos los modos. La sala los comparte sola antes de empezar. Pueden llevar el arma especial de cualquier piloto y sus propios sonidos (motor, voz y disparo) en WAV. También pueden traer un arma especial nueva, programada en Lua, con su propia forma y la de sus disparos; todo se pone desde el editor. Y su propia física: velocidad, blindaje, aceleración, giro, peso, suspensión y tracción, de 1 a 20. Ver [COCHES_PROPIOS](docs/COCHES_PROPIOS.md) y [ESPECIALES_LUA](docs/ESPECIALES_LUA.md).
- **Lo que pidió el usuario para el multijugador** (28 de diciembre de 2026):
  - ~~Reconexión automática~~: hecha. Los demás esperan 2 segundos y siguen; el que vuelve recupera su coche, también si se le cerró el juego.
  - ~~Avisos y chat dentro del juego~~: hechos. Falta probar el chat de Windows con teclado y a pantalla completa.
  - ~~Nombre de cada jugador encima de su coche~~: hecho.
  - ~~Sala para crear o unirse~~: hecha, en el launcher.
- ~~**Apartado de configuración en el launcher**~~: hecho. Tres partes plegadas: Gráficos, Controles y General. El launcher entero se rediseñó después en Windows y Android: nada se solapa y todo se mueve suave.
- ~~**Piloto automático de pruebas**~~: hecho. Pelea, busca armas, escapa, se cura y destruye objetivos con los coyotes. Falta que sepa rodear obstáculos: en Hoover Dam no llega a los objetivos. Con él se han probado en red los combos, la pausa, el modo cooperativo y las 11 arenas.
- **Pistas propias.** Se pinta en **Mods → Pistas** o se importa de un modelo 3D o de una imagen de alturas, en Windows y en Android, sobre cualquiera de las 11 arenas. Se elige en el menú de escenarios, detrás de las 11 arenas y con su foto, y la sala la comparte como los coches. Se le ponen edificios: diez hechos, o modelos propios. Al cargar se ve un dibujo de la pista, o la imagen que se elija. Sin probar: importar desde el selector de archivos de Android. Ver [PISTAS_PROPIAS](docs/PISTAS_PROPIAS.md).
- Mejorar la IA de los enemigos.
