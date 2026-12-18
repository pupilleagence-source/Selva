"""Masque des zones suivantes pour le sol de l'ile (Tools/Zones/zones_sol_masque.png), lu par sol_zones.py.

Le sol de la zone de depart (M_IleSol) met du sable sous 2-3,5 m d'altitude et du sable mouille sous 0,9 m : c'est juste
pour la plage, mais la varzea est au niveau du fleuve (0 m) et la mission descend a 4 m. Le masque vaut 1 la ou les zones
suivantes ont de la vegetation (fiches des 3 zones), elargi de 20 m et adouci ; dans M_IleSol_Zones, il remonte
l'altitude lue par le materiau, ce qui garde la terre et la litiere de la foret au lieu du sable.
Repere : tout le terrain de l'ile (ile_meta.json), 4 m par pixel, x vers la droite, y vers le bas.
  python -I Tools/Zones/masque_sol_zones.py
"""
import json
import os

import numpy as np
from PIL import Image, ImageFilter

D = os.path.dirname(os.path.abspath(__file__))
META = json.load(open(os.path.join(D, "..", "Ile", "ile_meta.json"), encoding="utf-8"))
PAS = 4.0
# emprise des masques de la zone de depart (depart_points.json["emprise_cm"], celle de T_DepartMasques)
EMPRISE_DEPART_CM = (133600.0, 11800.0, 300800.0, 174400.0)
x0, y0 = META["position_cm"][0] / 100.0, META["position_cm"][1] / 100.0
W, H = int(META["taille_m"][0] / PAS), int(META["taille_m"][1] / PAS)
g = np.zeros((H, W), np.uint8)
n = 0
for z in ("foret_inondee", "plateau_bunker1", "mission"):
    f = json.load(open(os.path.join(D, "fiche_%s.json" % z), encoding="utf-8"))
    pts = [(r[0], r[1]) for v in f["vegetation"].values() for r in v]
    pts += [tuple(p[:2]) for p in f.get("reperes", {}).values() if isinstance(p, list) and len(p) >= 2]
    for x, y in pts:
        i, j = int((x - x0) / PAS), int((y - y0) / PAS)
        if 0 <= i < W and 0 <= j < H:
            g[j, i] = 255
            n += 1
im = Image.fromarray(g).filter(ImageFilter.MaxFilter(11)).filter(ImageFilter.MaxFilter(11)).filter(ImageFilter.GaussianBlur(4))
# dans l'emprise de la zone de depart, rien la ou ses propres masques dessinent quelque chose (sentier, clairiere,
# sous-bois, sable sec : depart_masques.png) : son sol y reste exactement le sien. Ailleurs dans l'emprise (la varzea
# deborde dedans), le sable mouille du bord de mer est remplace par la litiere comme dans le reste des zones.
a = np.asarray(im).astype(np.float32)
ex0, ey0, ex1, ey1 = [v / 100.0 for v in EMPRISE_DEPART_CM]
src = next((c for c in (os.path.join(D, "..", "Ile", "depart_masques.png"),
                        os.path.join(D, "..", "..", "..", "Selva-zone", "Tools", "Ile", "depart_masques.png")) if os.path.exists(c)), None)
i0, i1 = max(int((ex0 - x0) / PAS), 0), min(int((ex1 - x0) / PAS), W - 1)
j0, j1 = max(int((ey0 - y0) / PAS), 0), min(int((ey1 - y0) / PAS), H - 1)
if src:
    dm = np.asarray(Image.open(src).convert("RGBA"))
    dh, dw = dm.shape[:2]
    jj, ii = np.mgrid[j0:j1 + 1, i0:i1 + 1]
    u = ((x0 + (ii + 0.5) * PAS) - ex0) / (ex1 - ex0)
    v = ((y0 + (jj + 0.5) * PAS) - ey0) / (ey1 - ey0)
    pu, pv = np.clip((u * dw).astype(int), 0, dw - 1), np.clip((v * dh).astype(int), 0, dh - 1)
    actif = dm[pv, pu].max(axis=-1) > 20
    actif = np.asarray(Image.fromarray((actif * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(5))) > 0
    a[j0:j1 + 1, i0:i1 + 1][actif] = 0.0
    print("emprise de la zone de depart : masques lus dans %s" % os.path.normpath(src))
else:
    a[j0:j1 + 1, i0:i1 + 1] = 0.0
    print("depart_masques.png introuvable : emprise de la zone de depart laissee a son sol")
im = Image.fromarray(a.astype(np.uint8))
im.convert("RGB").save(os.path.join(D, "zones_sol_masque.png"))
print("masque du sol des zones : %d points, %dx%d px, %.0f ha a 1" % (n, W, H, (np.asarray(im) > 127).sum() * PAS * PAS / 1e4))
