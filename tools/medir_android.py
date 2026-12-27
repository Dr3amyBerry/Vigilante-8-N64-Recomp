"""Registra FPS, tiempo de cuadro y temperatura del juego en un Android por ADB.

Solo observa: no instala, no toca la pantalla y no reinicia el juego.
Uso: python tools/medir_android.py --minutos 1 --salida medicion.csv
"""
import argparse
import csv
import os
import re
import shutil
import statistics
import subprocess
import time

NUNCA = 9223372036854775807
CAMPOS = ["seg", "dl_s", "presentes_s", "cuadros", "media_ms", "p95_ms", "p99_ms", "max_ms",
          "tarde_20ms", "cpu_c", "gpu_c", "piel_c", "bateria_c"]


def buscar_adb():
    sdk = os.path.join(os.environ.get("LOCALAPPDATA", ""), "Android", "Sdk", "platform-tools", "adb.exe")
    adb = shutil.which("adb") or (sdk if os.path.exists(sdk) else None)
    if not adb:
        raise SystemExit("No se encontró adb")
    return adb


def percentil(valores, p):
    orden = sorted(valores)
    return orden[min(len(orden) - 1, int(len(orden) * p))]


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--minutos", type=float, default=1)
    ap.add_argument("--intervalo", type=float, default=1.5, help="menor de 2 s: SurfaceFlinger guarda ~127 cuadros")
    ap.add_argument("--serie", help="número de serie si hay varios dispositivos")
    ap.add_argument("--salida", default="medicion.csv")
    args = ap.parse_args()
    base = [buscar_adb()] + (["-s", args.serie] if args.serie else [])

    def sh(orden):
        r = subprocess.run(base + ["shell", orden], capture_output=True, text=True,
                           encoding="utf-8", errors="replace", timeout=30)
        return r.stdout

    capas = [c.strip() for c in sh("dumpsys SurfaceFlinger --list").splitlines()
             if "SurfaceView" in c and "com.v8recomp.launcher" in c and "BLAST" in c]
    capas = [re.search(r"SurfaceView\[.*?\]\(BLAST\)#\d+", c) for c in capas]
    capas = [c.group(0) for c in capas if c]
    if not capas:
        raise SystemExit("El juego no está en pantalla")
    capa = capas[-1]

    def cuadros():
        t = []
        for linea in sh(f"dumpsys SurfaceFlinger --latency '{capa}'").splitlines()[1:]:
            p = linea.split()
            if len(p) == 3 and 0 < int(p[1]) < NUNCA:
                t.append(int(p[1]))
        return t

    inicio = time.time()
    previo = cuadros()
    ultimo = previo[-1] if previo else 0
    filas, todos = [], []
    while time.time() - inicio < args.minutos * 60:
        time.sleep(args.intervalo)
        t = [x for x in cuadros() if x >= ultimo]
        ms = [(b - a) / 1e6 for a, b in zip(t, t[1:])]
        if t:
            ultimo = t[-1]
        perf = re.findall(r"Perf: ([\d.]+) DL/s, [\d.]+ VI/s, ([\d.]+) presents/s",
                          sh("logcat -d -t 400 | grep Perf:"))
        dl, pres = map(float, perf[-1]) if perf else (0.0, 0.0)
        termico = sh("dumpsys thermalservice")
        actual = termico.split("Current temperatures from HAL:")[-1]
        temp = {n: float(v) for v, n in re.findall(r"mValue=([\d.]+), mType=\d+, mName=(\w+)", actual)}
        fila = dict(zip(CAMPOS, [round(time.time() - inicio, 1), dl, pres, len(ms)] + [""] * 9))
        if ms:
            fila.update(media_ms=round(statistics.mean(ms), 2), p95_ms=round(percentil(ms, .95), 2),
                        p99_ms=round(percentil(ms, .99), 2), max_ms=round(max(ms), 2),
                        tarde_20ms=sum(x > 20 for x in ms))
        fila.update(cpu_c=temp.get("CPU", ""), gpu_c=temp.get("GPU", ""),
                    piel_c=temp.get("SKIN", ""), bateria_c=temp.get("BATTERY", ""))
        filas.append(fila)
        # Los menús estáticos presentan ~2 imágenes por segundo: no son caídas de rendimiento.
        if dl > 20:
            todos += [x for x in ms if x < 250]

    with open(args.salida, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, CAMPOS)
        w.writeheader()
        w.writerows(filas)
    juego = [f for f in filas if f["dl_s"] > 20]
    if not todos:
        raise SystemExit("No hubo escenas en movimiento durante la medición")
    pres = [f["presentes_s"] for f in juego]
    print(f"Muestras en movimiento: {len(juego)} de {len(filas)}; cuadros: {len(todos)}")
    print(f"Presentaciones/s: media {statistics.mean(pres):.1f}, min {min(pres):.1f}, max {max(pres):.1f}")
    print(f"Listas de dibujo/s (juego): media {statistics.mean(f['dl_s'] for f in juego):.1f}")
    print(f"Tiempo de cuadro ms: media {statistics.mean(todos):.2f}, p95 {percentil(todos, .95):.2f}, "
          f"p99 {percentil(todos, .99):.2f}, max {max(todos):.1f}")
    print(f"Cuadros de mas de 20 ms: {sum(x > 20 for x in todos)} ({100 * sum(x > 20 for x in todos) / len(todos):.1f} %)")
    for k in ("cpu_c", "gpu_c", "piel_c", "bateria_c"):
        v = [f[k] for f in filas if f[k] != ""]
        if v:
            print(f"{k}: inicio {v[0]}, fin {v[-1]}, max {max(v)}")


if __name__ == "__main__":
    main()
