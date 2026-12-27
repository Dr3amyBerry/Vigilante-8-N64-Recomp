# Pendientes

El detalle técnico de cada punto está en [docs/ESTADO.md](docs/ESTADO.md).

## Prioridad actual: 60 FPS, pantalla ancha y fidelidad visual

1. **60 FPS sostenidos en Android** en una partida, también en combate, con el modo Ultra. El TECNO va a 45-50 en zonas ligeras y a 19-23 en las cargadas. Lo siguiente es el trabajo de CPU del hilo gráfico: huellas de texturas y `checkRDRAM`. En Windows ya va a 60 reales en partida.
2. **Confirmar en el TECNO** la pantalla ancha, los efectos y el parpadeo, ya corregidos en Windows.
3. **Z-fighting** y destellos en bordes finos.
4. **Logo de «PULSA START»** al volver de la demo: confirmado en Windows, falta verlo en el TECNO.
5. **Choques entre coches**: averiguar cuándo un coche atraviesa a otro. No se ha podido reproducir; hace falta saber la arena o tener un vídeo.
6. **HUD en pantalla ancha**: aprovechar los lados sin quedar debajo de los botones táctiles. Después, que el usuario pueda recolocarlo.

## Pruebas que faltan

- Recorrer entero cada mapa. Las 11 arenas se han visto en Windows, pero solo cerca de la salida. En el TECNO se han visto cinco; faltan Canyonlands, Dreamland, Oil Field, Sand Factory, Aircraft Graveyard y Valley Farms.
- Una partida completa con un mando real.
- Importar la ROM desde cero en Android.

## Para después (sin prioridad)

- Multijugador local entre Windows y Android, con una vista propia por dispositivo y sin pantalla dividida.
- Mejorar la IA de los enemigos.
- Botones accesibles para ejecutar los combos de las armas.
