"""Apercu de controle : relief (ombre) de la region des zones suivantes, avec les traces du plan par-dessus.
Usage : python -I apercu_zones.py [heightmap.r16] [sortie.png]"""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import zones_commun as zc  # noqa: E402

meta = zc.charge_meta()
G = zc.Grille(meta)
src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(zc.D, "zones_heightmap.r16")
if not os.path.exists(src):
    src = os.path.join(zc.ILE, "ile_heightmap.r16")
out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(zc.D, "apercu_zones.png")
H = G.lit_r16(src)
Z = zc.charge_zones()

# cadre : donnees x -2800..1000, y -1400..1100 -> monde
w0 = zc.d2w([-2800, -1400])
w1 = zc.d2w([1000, 1100])
(sj, si), wx, wy = G.fenetre(w0[0], w0[1], w1[0], w1[1])
h = H[sj, si]
gy, gx = np.gradient(h, G.res)
light = np.clip(0.55 + (-gx * 0.7 - gy * 0.7) / np.sqrt(1 + gx ** 2 + gy ** 2) * 0.9, 0, 1)
hn = np.clip(h / 100.0, 0, 1)
col = np.stack([0.30 + 0.55 * hn, 0.42 + 0.40 * hn, 0.22 + 0.45 * hn], -1)
img = col * light[..., None]
wat = h <= 0.0
img[wat] = [0.16, 0.30, 0.36]
im = Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8))
dr = ImageDraw.Draw(im)
I0, J0 = si.start, sj.start


def px(p):
    q = G.w2i(zc.d2w(p))
    return [(float(a - I0), float(b - J0)) for a, b in np.atleast_2d(q)]


COUL = {"foret_inondee_varzea": (60, 200, 190), "eau_a_la_taille": (40, 120, 255), "chenal_noir_nage": (10, 10, 80),
        "ilot_sec": (230, 200, 90), "ilot_station_remanso6": (255, 120, 0), "berge_echouage_sable": (240, 230, 170),
        "butte_bunker1": (200, 60, 60), "eperon_rocheux": (120, 120, 120), "butte_mission_+8m": (230, 230, 230)}
LIGNES = {"falaise": (255, 255, 255), "falaise_depart_84m": (255, 255, 255), "sentier_principal": (255, 60, 60), "sentier": (255, 150, 150),
          "riviere_largeur_34m": (40, 120, 255), "ruisseau_vers_cascade": (40, 160, 255), "escarpement_bras_mort": (255, 255, 255),
          "piste_militaire": (200, 150, 80)}
for zn, zd in Z.items():
    if not isinstance(zd, dict):
        continue
    for k, v in zd.items():
        if k in COUL:
            for poly in v:
                dr.polygon(px(poly), outline=COUL[k])
        elif k in LIGNES:
            for ln in v:
                dr.line(px(ln), fill=LIGNES[k], width=2)
        elif k == "courbe_niveau":
            for c in v:
                dr.line(px(c["trace"] + c["trace"][:1]) if c["label"] == "+65 m" else px(c["trace"]), fill=(255, 220, 0), width=1)
# reperes du depart (monde)
for k, (x, y, z) in meta["reperes"].items():
    q = G.w2i([x, y])
    dr.ellipse([q[0] - I0 - 4, q[1] - J0 - 4, q[0] - I0 + 4, q[1] - J0 + 4], fill=(255, 0, 255))
im.save(out)
# hauteurs aux points clefs
for nom, p in [("station", [-810, 220]), ("fromager", [-700, 80]), ("bunker", [-45, -955]), ("eperon", [300, -1000]),
               ("mission", [-1300, -460]), ("riviere mission", [-1667, -541]), ("sortie G1", [-300, -205]), ("chenal", [-930, 380])]:
    q = G.w2i(zc.d2w(p))
    print("%-16s monde %s  sol %.1f m" % (nom, np.round(zc.d2w(p), 1), H[int(round(q[1])), int(round(q[0]))]))
print(out, im.size)
