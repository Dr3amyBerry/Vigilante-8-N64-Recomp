# Pendientes

El detalle técnico de cada punto está en [docs/ESTADO.md](docs/ESTADO.md).

## Prioridad actual: 60 FPS, pantalla ancha y fidelidad visual

1. **60 FPS sostenidos en Android** en una partida, también en combate, con el modo Ultra. Medidas las 11 arenas en el TECNO: cuatro van fijas a 60 y las demás entre 58 y 60 de media, con bajones cortos. El tirón de varios segundos de Ski Resort y Secret Base ya está corregido. Falta medir el retraso de los controles. En Windows ya va a 60 reales en partida.
2. **Confirmar en el TECNO** la pantalla ancha, los efectos y el parpadeo, ya corregidos en Windows.
3. **Z-fighting** y destellos en bordes finos.
4. **Logo de «PULSA START»** al volver de la demo: confirmado en Windows, falta verlo en el TECNO.
5. **Choques entre coches**: averiguar cuándo un coche atraviesa a otro. No se ha podido reproducir; hace falta saber la arena o tener un vídeo.
6. **HUD en pantalla ancha**: aprovechar los lados sin quedar debajo de los botones táctiles. Después, que el usuario pueda recolocarlo en la misma pantalla que los botones táctiles. **Va justo después de medir el retraso.**
7. **Configurar los controles desde el launcher**: sensibilidad, asignación de botones y posición de los botones táctiles, para mando, teclado y pantalla táctil.
8. **Modo «High» del menú de pausa** en pantalla ancha: la imagen solo ocupa tres cuartos del ancho.
9. **Cierre con fallo al salir con MENU** en Android: visto una vez, sin repetirse. El cuelgue al salir («no responde») era otro fallo y ya está corregido.
10. **Combos con mando y teclado**: los dos botones de combo solo existen en la pantalla táctil. Con mando siguen funcionando las direcciones originales.

## Pruebas que faltan

- Recorrer entero cada mapa. Las 11 arenas se han visto en Windows, pero solo cerca de la salida. En el TECNO también se han visto las 11.
- Una partida completa con un mando real.
- Importar la ROM desde cero en Android.

## Para después (sin prioridad)

- Multijugador local entre Windows y Android, con una vista propia por dispositivo y sin pantalla dividida.
- Mejorar la IA de los enemigos.
