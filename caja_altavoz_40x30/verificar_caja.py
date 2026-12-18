#!/usr/bin/env python3
"""Comprobaciones de la caja del altavoz 4030 (medidas en mm).

Uso:
    SOLIDCRAFT_CLI=/ruta/a/solidcraft-cli python3 verificar_caja.py

Comprueba lo que importa para el montaje: cuerpos cerrados, medidas
exteriores, volumen interior, situación de todos los taladros, avellanados,
caras de impresión y que el modelo sigue siendo paramétrico.
"""
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

BASE = Path(__file__).resolve().parent
SC = os.environ.get(
    "SOLIDCRAFT_CLI",
    "/tmp/squashfs-root/usr/bin/solidcraft-cli",
)
DESIGN = BASE / "caja_altavoz_40x30.sc"
SOURCE = BASE / "caja_altavoz_40x30.json"

fails = 0
checks = 0

def check(cond, name, expected=None, measured=None):
    global fails, checks
    checks += 1
    if cond:
        print(f"OK   {name}")
    else:
        fails += 1
        print(f"FAIL {name}  esperado={expected!r}  medido={measured!r}")

def near(a, b, tol):
    return abs(a - b) <= tol

def run(args):
    return subprocess.run(args, cwd=BASE, text=True, capture_output=True)

# --- evaluación del modelo ---
with tempfile.TemporaryDirectory() as td:
    ev = Path(td) / "eval.json"
    r = run([SC, "eval", str(DESIGN), "--json-out", str(ev)])
    if r.returncode != 0:
        print(r.stdout)
        print(r.stderr, file=sys.stderr)
        sys.exit("no se pudo evaluar el diseño")
    data = json.loads(ev.read_text())
    bodies = {b["name"]: b for b in data["bodies"]}
    params = {p["name"]: p["value"] for p in data["params"]}

    check(set(bodies) == {"caja", "tapa"}, "dos cuerpos: caja y tapa", {"caja","tapa"}, set(bodies))
    for name in ("caja", "tapa"):
        check(bodies[name]["closed"], f"{name} es un sólido cerrado")
        check(len(bodies[name]["notes"]) == 0, f"{name} sin avisos de medida", [], bodies[name]["notes"])

    # magnitudes exteriores
    cb = bodies["caja"]["bbox"]
    tb = bodies["tapa"]["bbox"]
    def dims(bb):
        return [bb["max"][i] - bb["min"][i] for i in range(3)]
    check(all(near(a,b,0.01) for a,b in zip(dims(cb), [66,56,46])), "caja exterior 66 x 56 x 46", [66,56,46], dims(cb))
    check(all(near(a,b,0.01) for a,b in zip(dims(tb), [66,56,3])), "tapa exterior 66 x 56 x 3", [66,56,3], dims(tb))
    check(all(near(a,b,0.01) for a,b in zip(tb["min"], [ -33,-28,46])), "tapa apoyada en z=46", [-33,-28,46], tb["min"])
    check(near(bodies["caja"]["volume_mm3"], 49701.1, 80), "volumen de material de la caja", 49701.1, bodies["caja"]["volume_mm3"])
    check(near(bodies["tapa"]["volume_mm3"], 10786.44, 25), "volumen de material de la tapa", 10786.44, bodies["tapa"]["volume_mm3"])

    # volumen interior bruto y útil (calculado de los parámetros)
    wx, wy, h = params["caja_x"], params["caja_y"], params["caja_z"]
    wall, baf, rext = params["pared"], params["bafle"], params["radio_ext"]
    import math
    ri = rext - wall
    area_int = (wx - 2*wall) * (wy - 2*wall) - (4 - math.pi) * ri * ri
    vol_bruto = area_int * (h - baf) / 1000.0  # cm3
    check(near(vol_bruto, 122.68, 0.2), "volumen interior bruto ~122,7 cm3", 122.68, vol_bruto)
    check(vol_bruto > 110, "volumen interior suficiente (>110 cm3)", ">110", vol_bruto)

    # --- agujeros ---
    script = Path(td) / "holes.json"
    script.write_text('{"commands":[{"command":"inspect.holes","params":{}}]}')
    r = run([SC, "run", str(script), "--in", str(DESIGN), "--results"])
    if r.returncode != 0:
        print(r.stdout)
        print(r.stderr, file=sys.stderr)
        sys.exit("no se pudieron inspeccionar los taladros")
    hole_data = json.loads(r.stdout)
    # --results envuelve el resultado en una lista; el primer elemento es inspect.holes
    if isinstance(hole_data, list):
        hole_data = hole_data[0]
    holes = hole_data["holes"]
    check(hole_data.get("unchecked", []) == [], "todos los taladros comprobados", [], hole_data.get("unchecked"))
    check(all(not x.get("off_normal") for x in holes), "todos los taladros normales a su cara")

    def find_holes(body, dia, depth=None):
        return [x for x in holes if x["body"] == body and near(x["diameter"], dia, 0.01)
                and (depth is None or near(x["depth"], depth, 0.01))]

    alt = find_holes("caja", 2.1, 8.5)
    tap = find_holes("caja", 2.5, 9.0)
    tapa_screw = find_holes("tapa", 3.4, 3.0)
    cable = find_holes("tapa", 4.0, 3.0)

    check(len(alt) == 4, "4 pilotos de altavoz Ø2,1 x 8,5", 4, len(alt))
    check(len(tap) == 4, "4 pilotos de tapa Ø2,5 x 9", 4, len(tap))
    check(len(tapa_screw) == 4, "4 agujeros de tapa Ø3,4 x 3", 4, len(tapa_screw))
    check(len(cable) == 1, "1 paso de cable Ø4 x 3", 1, len(cable))

    exp_alt = {(x, y) for x in (-16.0, 16.0) for y in (-10.0, 10.0)}
    got_alt = {(round(x["center"][0], 3), round(x["center"][1], 3)) for x in alt}
    check(got_alt == exp_alt, "taladros del altavoz en ±16, ±10", exp_alt, got_alt)
    check(all(x["center"][2] == 0.0 and x["axis"] == [0.0, 0.0, 1.0] for x in alt),
          "pilotos del altavoz entran por el frontal (+Z)")

    exp_tap = {(x, y) for x in (-26.5, 26.5) for y in (-21.5, 21.5)}
    got_tap = {(round(x["center"][0], 3), round(x["center"][1], 3)) for x in tap}
    check(got_tap == exp_tap, "pilotos de tapa en ±26,5, ±21,5", exp_tap, got_tap)
    check(all(x["center"][2] == 46.0 and x["axis"] == [0.0, 0.0, -1.0] for x in tap),
          "pilotos de tapa entran por la cara trasera (-Z)")
    got_screw = {(round(x["center"][0], 3), round(x["center"][1], 3)) for x in tapa_screw}
    check(got_screw == exp_tap, "agujeros de tapa alineados con los postes", exp_tap, got_screw)
    check(all(x["through"] for x in tapa_screw), "agujeros de tapa pasantes")
    check(all(x.get("countersink", {}).get("angle_deg") == 90.0 and near(x.get("countersink", {}).get("diameter", 0), 6.4, 0.01)
              for x in tapa_screw), "avellanado de tapa 90° Ø6,4")
    check(cable[0]["center"] == [0.0, 21.0, 49.0] and cable[0]["through"], "paso de cable en (0, 21) pasante", [0.0,21.0,49.0], cable[0]["center"])

    # --- parámetros: cambiar caja_x y la separación de agujeros del altavoz ---
    ev2 = Path(td) / "eval_param.json"
    r = run([SC, "eval", str(DESIGN), "--param", "caja_x=70", "--param", "alt_agujero_x=36", "--json-out", str(ev2)])
    if r.returncode != 0:
        check(False, "el modelo reconstruye con parámetros cambiados", "rc=0", r.stderr.strip())
    else:
        d2 = json.loads(ev2.read_text())
        b2 = {b["name"]: b for b in d2["bodies"]}
        check(near(b2["caja"]["bbox"]["max"][0], 35.0, 0.01) and near(b2["caja"]["bbox"]["min"][0], -35.0, 0.01),
              "caja_x=70 da 70 mm de ancho", 70.0, dims(b2["caja"]["bbox"])[0])
        rr = run([SC, "run", str(script), "--in", str(DESIGN), "--results",
                  "--param", "caja_x=70", "--param", "alt_agujero_x=36"])
        if rr.returncode == 0:
            hd2 = json.loads(rr.stdout)
            if isinstance(hd2, list): hd2 = hd2[0]
            aa = [x for x in hd2["holes"] if x["body"] == "caja" and near(x["diameter"], 2.1, 0.01)]
            got = {(round(x["center"][0], 3), round(x["center"][1], 3)) for x in aa}
            check(got == {(x, y) for x in (-18.0, 18.0) for y in (-10.0, 10.0)},
                  "alt_agujero_x=36 mueve los 4 taladros del altavoz", "±18 / ±10", got)
        else:
            check(False, "los taladros siguen los parámetros", "rc=0", rr.stderr.strip())

# --- STL de impresión: orientación y medidas ---
def stl_bbox(path):
    with open(path, "rb") as f:
        f.read(80)
        n = struct.unpack("<I", f.read(4))[0]
        data = f.read(n * 50)
    mn = [1e9, 1e9, 1e9]
    mx = [-1e9, -1e9, -1e9]
    for i in range(n):
        off = i * 50 + 12
        vals = struct.unpack_from("<9f", data, off)
        for k in range(3):
            for j in range(3):
                v = vals[3*j + k]
                if v < mn[k]: mn[k] = v
                if v > mx[k]: mx[k] = v
    return mn, mx, n

for fn, expected in (("caja_cuerpo.stl", [66,56,46]), ("caja_tapa.stl", [66,56,3])):
    p = BASE / fn
    if not p.exists():
        check(False, f"{fn} existe")
        continue
    mn, mx, n = stl_bbox(p)
    d = [mx[i] - mn[i] for i in range(3)]
    check(all(near(a, b, 0.02) for a, b in zip(d, expected)), f"{fn} tumbado en su cara de impresión {expected}",
          expected, [round(x, 2) for x in d])
    check(near(mn[2], 0.0, 0.01), f"{fn} apoya en z=0", 0.0, mn[2])
    check(n > 1000, f"{fn} es una malla válida", ">1000 triángulos", n)

print(f"\n{checks - fails}/{checks} comprobaciones OK")
if fails:
    print(f"{fails} FALLOS")
    sys.exit(1)
print("verificar_caja: OK")
