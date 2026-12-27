"""Busca cuadros sueltos que no encajan con sus vecinos y los une con el registro de la caja negra.

Uso: python tools/cuadros_rotos.py CARPETA

CARPETA contiene log.txt y, además, un v.mp4 grabado con screenrecord o imágenes captura-*.raw de V8_DEMO_CAPTURE.
La partida se debe grabar con la caja negra activa: V8_BLACKBOX=1 en Windows o debug.v8.blackbox 1 en Android.
Los cambios de pantalla de los menús también pueden aparecer en la lista: conviene mirar cada cuadro.
"""
import collections
import glob
import os
import re
import sys

import cv2
import numpy as np


def cuadros(carpeta):
    capturas = sorted(glob.glob(os.path.join(carpeta, "captura-*.raw")))
    if capturas:
        for ruta in capturas:
            numero, ancho, alto = map(int, re.search(r"captura-(\d+)-(\d+)x(\d+)\.raw$", ruta).groups())
            yield numero, np.fromfile(ruta, np.uint8).reshape(alto, ancho, 4)[..., :3]
        return
    video = cv2.VideoCapture(os.path.join(carpeta, "v.mp4"))
    numero = 0
    while True:
        correcto, imagen = video.read()
        if not correcto:
            return
        alto, ancho = imagen.shape[:2]
        if alto > ancho:  # Grabado en vertical: el juego ocupa una franja de 20:9 en el centro.
            franja = ancho * 9 // 20
            imagen = imagen[(alto - franja) // 2:(alto + franja) // 2]
        yield numero, imagen
        numero += 1


def leer_marca(imagen):
    """Número del cuadro, escrito como cuadrados en la esquina inferior izquierda."""
    lado = imagen.shape[0] / 40
    fila = imagen[int(imagen.shape[0] - lado / 2)]
    puntos = [fila[int((b + 0.5) * lado)] for b in range(19)]
    if not (puntos[0][0] > 150 and puntos[0][2] > 150 and puntos[0][1] < 110):
        return None
    valor = 0
    for punto in puntos[1:]:
        valor = valor * 2 + int(punto.mean() > 127)
    return valor >> 2


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    carpeta = sys.argv[1]
    registro = collections.defaultdict(list)
    with open(os.path.join(carpeta, "log.txt"), errors="ignore") as archivo:
        for linea in archivo:
            dato = re.search(r"V8Box.*?bits=(\d+) (.*)", linea)
            if dato:
                registro[int(dato[1])].append(dato[2])

    diferencia = lambda a, b: cv2.absdiff(a, b).mean()
    vistos = []
    for numero, imagen in cuadros(carpeta):
        pequena = cv2.resize(imagen, (300, 135), interpolation=cv2.INTER_AREA)
        if not vistos or diferencia(pequena, vistos[-1][1]) > 0.4:
            vistos.append((numero, pequena, leer_marca(imagen)))

    total = 0
    for antes, actual, despues in zip(vistos, vistos[1:], vistos[2:]):
        salto = min(diferencia(antes[1], actual[1]), diferencia(actual[1], despues[1]))
        if salto > 6 and salto > 1.35 * diferencia(antes[1], despues[1]):
            total += 1
            print(f"cuadro {actual[0]} salto {salto:.1f} marca {actual[2]}: {(registro.get(actual[2]) or ['sin registro'])[-1]}")
    print(f"{len(vistos)} cuadros distintos, {total} no encajan con sus vecinos")


if __name__ == "__main__":
    main()
