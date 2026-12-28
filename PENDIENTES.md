# Pendientes

El detalle técnico de cada punto está en [docs/ESTADO.md](docs/ESTADO.md).

## Prioridad actual: 60 FPS, pantalla ancha y fidelidad visual

1. **60 FPS sostenidos en Android** en una partida, también en combate, con el modo Ultra. Medidas las 11 arenas en el TECNO: cuatro van fijas a 60 y las demás entre 58 y 60 de media, con bajones cortos. En las cuatro repetidas después, que son de las más pesadas, el mínimo es ya 59,6; falta repetir las demás. El tirón de varios segundos de Ski Resort y Secret Base ya está corregido. El retraso de los controles ya está medido: 75-83 ms en el TECNO; antes eran 110-118. En Windows ya va a 60 reales en partida.
2. **Confirmar en el TECNO** la pantalla ancha, los efectos y el parpadeo, ya corregidos en Windows.
3. **Z-fighting** y destellos en bordes finos.
4. **Logo de «PULSA START»** al volver de la demo: confirmado en Windows, falta verlo en el TECNO.
5. **Choques entre coches**: averiguar cuándo un coche atraviesa a otro. No se ha podido reproducir; hace falta saber la arena o tener un vídeo.
6. **HUD movible en Windows**: en Android ya se coloca a los lados y el usuario puede moverlo junto con los botones táctiles. En Windows va a los lados, pero falta una pantalla para moverlo.
7. **Configurar los controles en Windows**: el teclado y el mando tienen los botones fijos, y no hay pantalla para cambiarlos ni para mover el HUD. En Android ya se puede desde el launcher.
8. **Modo «High» del menú de pausa** en pantalla ancha: la imagen solo ocupa tres cuartos del ancho.
9. **Menú de elegir piloto con dos jugadores**: en el TECNO va muy lento mientras caen los dos coches. **Prioridad**: el usuario lo ha señalado dos veces. Medido: entre 27 y 56 FPS, también al elegir escenario. No es por los cuadros intermedios (quitarlos no cambia nada). Lo más probable es el doble dibujado, que en los menús sigue activo porque el juego recupera de su memoria trozos del fondo.
10. **Combos con mando y teclado en Windows**: los botones de combo solo existen en Android, en la pantalla táctil y en el mando (L3 y R3).

## Pruebas que faltan

- Recorrer entero cada mapa. Las 11 arenas se han visto en Windows, pero solo cerca de la salida. En el TECNO también se han visto las 11.
- Una partida completa con un mando real, también con los botones cambiados, las palancas y la zona muerta. Hasta ahora los botones se han probado con pulsaciones simuladas.
- Importar la ROM desde cero en Android.
- Una partida a pantalla dividida con el HUD nuevo: no debería cambiar nada, pero no se ha jugado.

## Para después (sin prioridad)

- **Multijugador en red local**, hasta cuatro jugadores, cada uno con su pantalla. Un teléfono o un PC es el servidor. Con todos los modos y también la campaña, que en el original llega a dos jugadores. **Hecho:** partida de dos entre el TECNO y el PC, cada uno con su vista, en Versus y en la campaña de dos. **Falta:** pantalla para crear o unirse (Android y Windows), tres y cuatro jugadores, pistas y coches propios compartidos antes de empezar, cooperativo, y probar pausa, varias misiones seguidas, desconexión y combos. Ver [ESTADO](docs/ESTADO.md#multijugador-en-red-local).
- **Lo que pidió el usuario para el multijugador** (28 de diciembre de 2026):
  - Reconexión automática. Si alguien pierde la señal, los demás siguen jugando y ven «jugador desconectado, reintentando…». Un error de uno no puede cerrar la sala ni parar al servidor.
  - Avisos en pantalla de señal, desconexión y regreso, y un chat que también los registre.
  - Nombre de cada jugador encima de su coche.
  - Sala para crear o unirse. Falta decidir si va en el launcher o dentro del juego.
- **Apartado de configuración en el launcher**: ya tiene demasiados botones en la primera pantalla.
- **Piloto automático de pruebas**: que cumpla los objetivos de la misión, y que con mucho daño escape, recoja un arma y vuelva, o vaya a curarse.
- **Pistas y coches personalizados**, con las mismas versiones en todos los aparatos de la partida. Solo se sabe qué archivos habría que sustituir; no hay nada hecho.
- Mejorar la IA de los enemigos.
