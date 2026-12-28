"""Prepara lib/ con las revisiones base y aplica los parches de patches/.

Uso: python tools/preparar_libs.py            clona lo que falte y aplica los parches
     python tools/preparar_libs.py --exportar regenera patches/ desde los cambios actuales de lib/

Nunca descarta cambios: si una librería está en otra revisión o el parche no encaja, se detiene.
"""
import argparse
import os
import subprocess
import sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PARCHES = os.path.join(RAIZ, "patches")

# (parche o librería sin cambios, carpeta, revisión base, repositorio; None = llega como submódulo del anterior)
LIBS = [
    ("N64Recomp", "N64Recomp", "598ce2080004a5672d604dceadbda436045307b7",
     "https://github.com/N64Recomp/N64Recomp.git"),
    ("N64ModernRuntime", "N64ModernRuntime", "e4342ae030a9d94aa97a81aafd3368ed7daa74df",
     "https://github.com/N64Recomp/N64ModernRuntime.git"),
    ("rt64", "rt64", "d9817c68ffd7328cd0af383af124971489366e18", "https://github.com/rt64/rt64.git"),
    ("plume", "rt64/src/contrib/plume", "d890ac899e505fb30040e037a4037cdeca68f033", None),
    ("zstd", "rt64/src/contrib/zstd", "0ff651dd876823b99fa5c5f53292be28381aee9b", None),
    ("meshoptimizer", "meshoptimizer", "9e1f07b159d3cb777f1c67ed31fc11fd117986f4",
     "https://github.com/zeux/meshoptimizer.git"),
    ("cgltf", "cgltf", "360db1a95480fe102ae9c69b27c5d101167ff5ba", "https://github.com/jkuhlmann/cgltf.git"),
    ("ufbx", "ufbx", "29903ab594e6c569e41ec1bf683aff23a5356116", "https://github.com/ufbx/ufbx.git"),
    ("lua", "lua", "6e22fedb74cf0c9b6656e9fce8b7331db847c605", "https://github.com/lua/lua.git"),
]
SIN_CAMBIOS = {"meshoptimizer", "cgltf", "ufbx", "lua"}  # Se usan tal cual, sin parche


def git(carpeta, *args, check=True):
    r = subprocess.run(["git", "-C", carpeta, *args], capture_output=True)
    if check and r.returncode:
        raise SystemExit(f"git {' '.join(args)} falló en {carpeta}:\n{r.stderr.decode(errors='replace')}")
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--destino", default=os.path.join(RAIZ, "lib"))
    ap.add_argument("--exportar", action="store_true")
    ap.add_argument("--solo", help="trabajar con una sola librería")
    args = ap.parse_args()
    for nombre, ruta, base, url in LIBS:
        if args.solo and args.solo != nombre:
            continue
        carpeta = os.path.join(args.destino, *ruta.split("/"))
        parche = os.path.join(PARCHES, nombre + ".patch")
        if not os.path.exists(os.path.join(carpeta, ".git")):
            if args.exportar or url is None:
                raise SystemExit(f"Falta {carpeta}")
            print(f"{nombre}: clonando {url}")
            subprocess.run(["git", "clone", "--no-checkout", url, carpeta], check=True)
            git(carpeta, "checkout", "--detach", base)
            subprocess.run(["git", "-C", carpeta, "submodule", "update", "--init", "--recursive", "--jobs", "8"],
                           check=True)
        actual = git(carpeta, "rev-parse", "HEAD").stdout.decode().strip()
        if actual != base:
            raise SystemExit(f"{nombre}: está en {actual}, se esperaba {base}")
        # Una descarga interrumpida deja submódulos vacíos ("-") o en otra revisión ("+").
        estado = git(carpeta, "submodule", "status", "--recursive").stdout.decode().splitlines()
        malos = [e for e in estado if e[:1] in "+-U"]
        if malos:
            raise SystemExit(f"{nombre}: submódulos incompletos; ejecuta 'git submodule update --init "
                             f"--recursive' en {carpeta}\n" + "\n".join(malos))
        if nombre in SIN_CAMBIOS:
            print(f"{nombre}: lista, sin parche")
        elif args.exportar:
            nuevos = git(carpeta, "ls-files", "--others", "--exclude-standard").stdout.decode().split("\n")
            nuevos = [n for n in nuevos if n]
            if nuevos:
                print(f"{nombre}: AVISO, archivos nuevos fuera del parche (usa git add -N): {nuevos}")
            datos = git(carpeta, "diff", "--binary", "--full-index", "--ignore-submodules=all", "HEAD").stdout
            with open(parche, "wb") as f:
                f.write(datos)
            print(f"{nombre}: exportado ({len(datos)} bytes)")
        elif git(carpeta, "apply", "--reverse", "--check", parche, check=False).returncode == 0:
            print(f"{nombre}: el parche ya estaba aplicado")
        else:
            git(carpeta, "apply", "--whitespace=nowarn", parche)
            print(f"{nombre}: parche aplicado")


if __name__ == "__main__":
    sys.exit(main())
