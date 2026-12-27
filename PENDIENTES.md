# Pendientes

El detalle técnico de cada punto está en [docs/ESTADO.md](docs/ESTADO.md).

## Prioridad actual: 60 FPS, pantalla ancha y fidelidad visual

1. **60 FPS sostenidos en Android** en una partida, también en combate, con el modo Ultra. El TECNO va a una media de 55-58, con bajadas sueltas. Falta medir todas las arenas sin grabar, buscar la causa de esas bajadas y comprobar el retraso de los controles. En Windows ya va a 60 reales en partida.
2. **Confirmar en el TECNO** la pantalla ancha, los efectos y el parpadeo, ya corregidos en Windows.
3. **Z-fighting** y destellos en bordes finos.
4. **Logo de «PULSA START»** al volver de la demo: confirmado en Windows, falta verlo en el TECNO.
5. **Choques entre coches**: averiguar cuándo un coche atraviesa a otro. No se ha podido reproducir; hace falta saber la arena o tener un vídeo.
6. **HUD en pantalla ancha**: aprovechar los lados sin quedar debajo de los botones táctiles. Después, que el usuario pueda recolocarlo.
7. **Texto legal en el menú principal**: al pulsar START muy pronto, a veces queda un recuadro negro con el texto del título debajo de las opciones. Visto en el TECNO.
8. **Configurar los controles desde el launcher**: sensibilidad, asignación de botones y posición de los botones táctiles, para mando, teclado y pantalla táctil.
9. **Perfiles de ajustes gráficos** en el launcher.
10. **Cierre con fallo al salir con MENU** en Android: visto una vez, no se ha repetido en dos intentos. El hilo del juego seguía en marcha mientras se liberaba su memoria.

## Pruebas que faltan

- Recorrer entero cada mapa. Las 11 arenas se han visto en Windows, pero solo cerca de la salida. En el TECNO también se han visto las 11.
- Una partida completa con un mando real.
- Importar la ROM desde cero en Android.

## Para después (sin prioridad)

- Multijugador local entre Windows y Android, con una vista propia por dispositivo y sin pantalla dividida.
- Mejorar la IA de los enemigos.
- Botones accesibles para ejecutar los combos de las armas.
