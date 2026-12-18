"""Points de vue des captures de la zone de depart (depart_vues.txt, lu par depart_shots.ps1).
Chaque ligne : nom|tp x y (ou FLY x y z)|cible x y z, en cm. Usage : python -I Tools/Ile/gen_vues.py"""
import json
import math
import os

import numpy as np
from scipy import ndimage as ndi

D = os.path.dirname(os.path.abspath(__file__))
P = json.load(open(os.path.join(D, "depart_points.json"), encoding="utf-8"))
M = json.load(open(os.path.join(D, "ile_meta.json"), encoding="utf-8"))
E = json.load(open(os.path.join(D, "depart_eau.json"), encoding="utf-8"))
r = M["reperes"]
Z = np.load(os.path.join(D, "depart_zone.npz"))["H"]
ZM = json.load(open(os.path.join(D, "depart_zone.json"), encoding="utf-8"))


def ground_cm(x, y):
    return float(ndi.map_coordinates(Z, [[y / 100 / ZM["res"] + ZM["oy"]], [x / 100 / ZM["res"] + ZM["ox"]]], order=1)[0]) * 100


def c(v):
    return int(round(v))


views = []
dj, cl, bq = M["depart_joueur"], r["clairiere"], r["barque"]
views.append(("plage", "tp %d %d" % (c(dj[0] * 100), c(dj[1] * 100)), "%d %d 900" % (c(cl[0] * 100), c(cl[1] * 100))))
views.append(("plage_barque", "tp %d %d" % (c((bq[0] - 35) * 100), c((bq[1] + 5) * 100)), "%d %d 0" % (c(bq[0] * 100), c(bq[1] * 100))))
lc = P["lieux"]["canot_caisses"]
views.append(("lisiere", "tp %d %d" % (c(lc[0]), c(lc[1])), "%d %d 1500" % (c(cl[0] * 100), c(cl[1] * 100))))
for name, path, frac in (("sous_bois", "ouest", 0.5), ("sentier_est", "est", 0.33)):
    s = P["sentiers"][path]
    i = int(len(s) * frac)
    a, b = s[i], s[i + 6]
    views.append((name, "tp %d %d" % (c(a[0]), c(a[1])), "%d %d %d" % (c(b[0]), c(b[1]), c(b[2] + 170))))
views.append(("clairiere", "tp %d %d" % (c((cl[0] + 25) * 100), c((cl[1] + 20) * 100)), "%d %d 600" % (c(cl[0] * 100), c(cl[1] * 100))))
foot, top = E["cascade_pied_cm"], E["cascade_haut_cm"]
dx, dy = foot[0] - top[0], foot[1] - top[1]
L = math.hypot(dx, dy)
views.append(("cascade", "tp %d %d" % (c(foot[0] + dx / L * 7500), c(foot[1] + dy / L * 7500)), "%d %d %d" % (c(top[0]), c(top[1]), c(top[2] - 2500))))
po = E["porche"]
fx, fy = math.cos(math.radians(po["cap"])), math.sin(math.radians(po["cap"]))
views.append(("porche_g1", "tp %d %d" % (c(po["x_cm"] + fx * 2600), c(po["y_cm"] + fy * 2600)), "%d %d %d" % (c(po["x_cm"]), c(po["y_cm"]), c(po["z_cm"] + 350))))
a35 = math.radians(po["cap"] + 40)
views.append(("porche_cote", "tp %d %d" % (c(po["x_cm"] + math.cos(a35) * 1800), c(po["y_cm"] + math.sin(a35) * 1800)), "%d %d %d" % (c(po["x_cm"]), c(po["y_cm"]), c(po["z_cm"] + 350))))
g = P["geants"][1]
views.append(("arbre_geant", "tp %d %d" % (c(g[0] + 2500), c(g[1] + 1500)), "%d %d %d" % (c(g[0]), c(g[1]), c(g[2] + 1500))))
views.append(("aerien_depart", "FLY %d %d %d" % (c((cl[0] + 800) * 100), c((cl[1] + 1040) * 100), 44000), "%d %d 1000" % (c(cl[0] * 100), c((cl[1] - 60) * 100))))
# tp a trois nombres : pose au sol depuis la hauteur du joueur, qui rate un sol plus haut ; on donne la hauteur
out = []
for n, place, look in views:
    if place.startswith("tp "):
        _, x, y = place.split()
        place = "tp %s %s %d" % (x, y, c(max(ground_cm(float(x), float(y)), 0) + 200))
    out.append((n, place, look))
views = out
open(os.path.join(D, "depart_vues.txt"), "w").write("\n".join("|".join(v) for v in views))
print("\n".join("|".join(v) for v in views))
