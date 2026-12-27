"""Graba la pantalla del móvil a intervalos y separa los cuadros con posibles fallos visuales.

    python tools/vigilar_android.py --minutos 1 --salida capturas

Cada 10 segundos graba 5 a resolución completa. Solo mira: no toca la pantalla ni el juego.
Grabar consume GPU, así que no midas FPS a la vez.

Por cada grabación deja en la carpeta de salida:
    clip-NN.mp4             vídeo completo
    clip-NN-resumen.png     cuadros repartidos por toda la grabación
    clip-NN-salto-CCC.png   cuadro anterior, sospechoso y siguiente, a resolución completa

Un salto es un cuadro distinto de sus dos vecinos cuando estos se parecen entre sí. También salta
con destellos normales del juego: hay que mirar las imágenes. Los fallos que duran muchos cuadros
no dan salto y se buscan en el resumen. Necesita ADB, opencv-python y numpy.
"""
import argparse
import os
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

import cv2
import numpy as np

REMOTO = "/sdcard/v8_vigilar.mp4"


def buscar_adb():
    adb = shutil.which("adb") or os.path.expandvars(r"%LOCALAPPDATA%\Android\Sdk\platform-tools\adb.exe")
    if not Path(adb).exists():
        sys.exit("No encuentro adb.")
    return adb


def texto(img, valor):
    cv2.putText(img, valor, (12, 34), cv2.FONT_HERSHEY_SIMPLEX, 1, (0, 0, 0), 5)
    cv2.putText(img, valor, (12, 34), cv2.FONT_HERSHEY_SIMPLEX, 1, (0, 255, 255), 2)
    return img


def analizar(video, minimo, maximo_saltos):
    """Primera pasada en pequeño para buscar; segunda a tamaño completo solo para lo que se guarda."""
    captura = cv2.VideoCapture(str(video))
    distintos, mini = [], []
    n = 0
    while True:
        ok, cuadro = captura.read()
        if not ok:
            break
        p = cv2.resize(cuadro, (600, 600 * cuadro.shape[0] // cuadro.shape[1]), interpolation=cv2.INTER_AREA)
        if not mini or cv2.absdiff(p, mini[-1]).mean() > 0.4:
            distintos.append(n)
            mini.append(p)
        n += 1
    captura.release()
    if not mini:
        return f"{video.name}: vídeo vacío"

    saltos = []
    for i in range(1, len(mini) - 1):
        antes = cv2.absdiff(mini[i], mini[i - 1]).max(axis=2) > 40
        despues = cv2.absdiff(mini[i], mini[i + 1]).max(axis=2) > 40
        vecinos = cv2.absdiff(mini[i + 1], mini[i - 1]).max(axis=2) < 16
        # Sin puntos sueltos: nieve, chispas y bordes finos.
        zona = cv2.erode((antes & despues & vecinos).astype(np.uint8), np.ones((3, 3), np.uint8))
        porcentaje = 100.0 * zona.mean()
        if porcentaje >= minimo:
            saltos.append((porcentaje, i))
    total = len(saltos)
    saltos = sorted(saltos, reverse=True)[:maximo_saltos]

    guardar = {distintos[j] for _, i in saltos for j in (i - 1, i, i + 1)}
    completos = {}
    captura = cv2.VideoCapture(str(video))
    for k in range(max(guardar, default=-1) + 1):
        ok, cuadro = captura.read()
        if ok and k in guardar:
            completos[k] = cuadro
    captura.release()
    base = video.with_suffix("")
    for porcentaje, i in saltos:
        filas = [texto(completos[distintos[j]].copy(), f"cuadro {distintos[j]}" + (f"  SALTO {porcentaje:.1f} %" if j == i else ""))
                 for j in (i - 1, i, i + 1)]
        cv2.imwrite(f"{base}-salto-{distintos[i]:03d}.png", np.vstack(filas))

    elegidos = np.linspace(0, len(mini) - 1, min(12, len(mini))).round().astype(int)
    celdas = [texto(mini[i].copy(), str(distintos[i])) for i in elegidos]
    while len(celdas) % 3:
        celdas.append(np.zeros_like(celdas[0]))
    cv2.imwrite(f"{base}-resumen.png", np.vstack([np.hstack(celdas[i:i + 3]) for i in range(0, len(celdas), 3)]))
    return f"{video.name}: {n} cuadros, {len(distintos)} distintos, {total} saltos"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--minutos", type=float, default=1)
    ap.add_argument("--cada", type=float, default=10, help="segundos entre el inicio de dos grabaciones")
    ap.add_argument("--duracion", type=int, default=5, help="segundos de cada grabación")
    ap.add_argument("--minimo", type=float, default=0.15, help="porcentaje de pantalla para contar un salto")
    ap.add_argument("--max-saltos", type=int, default=6, help="saltos que se guardan por grabación")
    ap.add_argument("--salida", type=Path, default=Path("capturas"))
    a = ap.parse_args()
    if a.cada < a.duracion + 1 or a.duracion < 1:
        sys.exit("--cada debe superar a --duracion al menos en 1 segundo.")
    if a.salida.exists() and any(a.salida.glob("clip-*")):
        sys.exit(f"{a.salida} ya tiene grabaciones. Usa otra carpeta.")

    adb = buscar_adb()

    def correr(*args):
        return subprocess.run([adb, *args], capture_output=True, text=True)

    if "com.v8recomp.launcher/.GameActivity" not in correr("shell", "dumpsys activity activities | grep -i resumed").stdout:
        sys.exit("El juego no está en primer plano en el móvil.")
    a.salida.mkdir(parents=True, exist_ok=True)

    turno = threading.Lock()   # Un análisis a la vez, para no ocupar el PC

    def tarea(video):
        with turno:
            print(analizar(video, a.minimo, a.max_saltos), flush=True)

    hilos, inicio, fallos = [], time.monotonic(), 0
    clips = max(1, round(a.minutos * 60 / a.cada))
    for c in range(clips):
        time.sleep(max(0, inicio + c * a.cada - time.monotonic()))
        video = a.salida / f"clip-{c:02d}.mp4"
        g = correr("shell", f"screenrecord --time-limit {a.duracion} --bit-rate 40000000 {REMOTO}")
        p = correr("pull", REMOTO, str(video))
        if g.returncode or p.returncode:
            fallos += 1
            print(f"clip {c:02d}: fallo al grabar: {(g.stderr or p.stderr).strip()[:200]}", flush=True)
            continue
        hilos.append(threading.Thread(target=tarea, args=(video,)))
        hilos[-1].start()
    correr("shell", f"rm -f {REMOTO}")
    for h in hilos:
        h.join()
    return 1 if fallos else 0


if __name__ == "__main__":
    sys.exit(main())
