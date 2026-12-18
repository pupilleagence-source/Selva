"""Grille de tri de la pousse procedurale (Rain Forest Pack) sur la zone de depart.
Ecrit depart_pfs_grid.bin (un octet de bits par cellule de 1 m, ligne par ligne, [y * nx + x]) et depart_pfs_grid.json (emprise).
Bits : 0 arbres de foret, 1 sous-bois et buissons (lisiere comprise), 2 sol (herbes, feuilles, petites pierres), 3 roseaux et bord d'eau,
       4 rochers, 5 plantes suspendues (falaises et parois), 6 arbres sur sol < 12 deg (fromagers), 7 arbres sur sol < 20 deg.
Le tri lui-meme est fait par pfs_depart.py (USelvaEditorTools::FilterFoliageByGrid) apres la simulation.
Usage : python -I Tools/Ile/gen_pfs_grid.py"""
import json
import math
import os

import numpy as np
from scipy import ndimage as ndi

D = os.path.dirname(os.path.abspath(__file__))
z = np.load(os.path.join(D, "depart_zone.npz"))
M = json.load(open(os.path.join(D, "depart_zone.json"), encoding="utf-8"))
PTS = json.load(open(os.path.join(D, "depart_points.json"), encoding="utf-8"))
EAU = json.load(open(os.path.join(D, "depart_eau.json"), encoding="utf-8"))
REP = json.load(open(os.path.join(D, "ile_meta.json"), encoding="utf-8"))["reperes"]
H = z["H"].astype(np.float32)
CL = z["classes"]
RES, OX, OY = M["res"], M["ox"], M["oy"]
C = M["codes"]

ys, xs = np.where(CL != 255)
X0, X1 = int((xs.min() - OX) * RES) - 10, int((xs.max() - OX) * RES) + 10
Y0, Y1 = int((ys.min() - OY) * RES) - 10, int((ys.max() - OY) * RES) + 10
CELL = 1.0
NX, NY = int((X1 - X0) / CELL), int((Y1 - Y0) / CELL)
# coordonnees des cellules (m, monde) et echantillonnage de la zone (2 m)
cx = X0 + (np.arange(NX) + 0.5) * CELL
cy = Y0 + (np.arange(NY) + 0.5) * CELL
GX, GY = np.meshgrid(cx, cy)
ci = np.clip(np.round(GX / RES + OX).astype(int), 0, CL.shape[1] - 1)
cj = np.clip(np.round(GY / RES + OY).astype(int), 0, CL.shape[0] - 1)
cls = CL[cj, ci]
h = ndi.map_coordinates(H, [GY / RES + OY, GX / RES + OX], order=1, mode="nearest")
gy_, gx_ = np.gradient(H, RES)
slope = np.degrees(np.arctan(np.hypot(gx_, gy_)))[cj, ci]


def isin(*names):
    return np.isin(cls, [C[n] for n in names])


def dist_to(mask):
    return ndi.distance_transform_edt(~mask) * CELL


# sentiers : polylignes (cm) rasterisees puis distance
path = np.zeros((NY, NX), bool)
for pts in PTS["sentiers"].values():
    P = np.array(pts)[:, :2] / 100.0
    for a, b in zip(P[:-1], P[1:]):
        n = max(2, int(np.hypot(*(b - a)) / (CELL * 0.5)) + 1)
        for t in np.linspace(0, 1, n):
            p = a + (b - a) * t
            i, j = int((p[0] - X0) / CELL), int((p[1] - Y0) / CELL)
            if 0 <= i < NX and 0 <= j < NY:
                path[j, i] = True
d_path = dist_to(path)
wet = isin("fleuve", "claire", "bassin", "ruisseau", "inondee")
d_wet = dist_to(wet)
d_sand = dist_to(isin("sable"))   # 8 dec. : la bande des palmiers s eclaircit vers la plage
forest = isin("foret", "plateau")
d_edge = ndi.distance_transform_edt(forest) * CELL   # profondeur dans la foret
# places degagees (m) : bouche de G1, barque, pied de la cascade, terrasse, pirogue, bassin (comme CLEAR de build_depart)
clear = [(EAU["porche"]["x_cm"] / 100, EAU["porche"]["y_cm"] / 100, 15.0), (REP["barque"][0], REP["barque"][1], 10.0),
         (EAU["cascade_pied_cm"][0] / 100, EAU["cascade_pied_cm"][1] / 100, 18.0), (REP["terrasse"][0], REP["terrasse"][1], 10.0),
         (REP["pirogue"][0], REP["pirogue"][1], 6.0), (REP["bassin"][0], REP["bassin"][1], 33.0)]


def d_clear(k):
    """Plus petite distance relative aux places degagees : < 1 = dedans (rayon x k)."""
    out = np.full((NY, NX), 9.0, np.float32)
    for x, y, r in clear:
        out = np.minimum(out, np.hypot(GX - x, GY - y) / (r * k))
    return out


giants = np.array(PTS["geants"])[:, :2] / 100.0
d_giant = np.full((NY, NX), 1e9, np.float32)
for gx, gy in giants:
    d_giant = np.minimum(d_giant, np.hypot(GX - gx, GY - gy))

bits = np.zeros((NY, NX), np.uint8)
# trouees de canopee (8 dec., essai 10) : la demo Showcase a des flaques de soleil au sol, les generateurs plantent une
# canopee fermee. ~30 % de la foret sans grands arbres, en taches de 30 a 80 m aux bords dechiquetes ; buissons et sol restent.


def blobs(sig_m, seed):
    f = ndi.gaussian_filter(np.random.default_rng(seed).normal(size=(NY, NX)).astype(np.float32), sig_m / CELL)
    return (f - f.mean()) / (f.std() + 1e-6)


trouee = (blobs(45, 7) + 0.5 * blobs(15, 8)) > 0.62
# cuvette du cirque de la cascade (9 dec., photo de reference de Hugo) : pas de grands arbres sur les greves devant la paroi
# (a moins de 46 m d'un point 14 m devant le pied de la chute), on voit l'amphitheatre du bassin ; sous-bois et sol restent
CHU = json.load(open(os.path.join(D, "depart_chute.json"), encoding="utf-8"))
_cb = np.array(CHU["base_cm"][:2]) / 100.0 + 14.0 * np.array(CHU["normale"])
# (suite du 9 dec.) seulement au fond de la cuvette : sur le plateau, la foret revient jusqu'au rebord et deborde au-dessus de
# la paroi, comme sur la photo (la levre de la chute est a ~60 m, le fond a ~10 m)
cuvette = (np.hypot(GX - _cb[0], GY - _cb[1]) < 46.0) & (h < CHU["levre_cm"][2] / 100.0 - 12.0)
tree = forest & (d_path > 4.0) & (d_clear(1.0) > 1) & (d_giant > 12) & (h > 0.5) & (d_edge > 2) & (slope < 34) & ~trouee & ~cuvette
print("trouees : %.0f %% de la foret" % (100 * (trouee & forest).sum() / max(1, forest.sum())))
field = isin("foret", "plateau", "palmiers") & (d_path > 1.8) & (d_clear(0.7) > 1) & (d_giant > 4) & (h > 0.4) & ~(isin("palmiers") & (d_sand < 20))
ground = isin("foret", "plateau", "palmiers", "clairiere") & (d_path > 0.6) & (d_clear(0.6) > 1) & (h > 0.3) & ~(isin("palmiers") & (d_sand < 15))
reed = (d_wet < 9) & isin("foret", "palmiers", "claire", "inondee", "clairiere", "sable") & (h > -0.5) & (d_path > 1.0) & (d_clear(0.6) > 1)
rock = isin("foret", "plateau", "palmiers", "clairiere") & (d_path > 1.0) & (d_clear(0.7) > 1) & (d_giant > 5) & (h > 0.4)  # 8 dec. : aussi en clairiere et pres des sentiers
hang = isin("foret", "plateau", "falaise", "falaise2") & (d_path > 1.0) & (d_clear(0.6) > 1)
# terre nue autour des pierres, cailloux et roches ramassables (essai 18, 8 dec.) : sous le sous-bois du pack on ne les voyait pas.
# Pas de sol (bit 2), roseaux ni rochers du pack a moins de r_sol, pas de buissons (bit 1) a moins de r_buis (gen_depart.py les pose).
INSTF = os.path.join(D, "depart_instances.json")
if os.path.exists(INSTF):
    I = json.load(open(INSTF, encoding="utf-8"))
    nu_sol, nu_buis = np.zeros((NY, NX), bool), np.zeros((NY, NX), bool)
    for fam, r_sol, r_buis in (("pierre", 1.0, 1.6), ("caillou", 0.8, 1.4), ("roche", 1.2, 1.8)):
        rows = np.array(I.get(fam, []))
        if not len(rows):
            continue
        pts = np.zeros((NY, NX), bool)
        pts[np.clip(((rows[:, 1] / 100.0 - Y0) / CELL).astype(int), 0, NY - 1), np.clip(((rows[:, 0] / 100.0 - X0) / CELL).astype(int), 0, NX - 1)] = True
        d = dist_to(pts)
        nu_sol |= d <= r_sol
        nu_buis |= d <= r_buis
    field &= ~nu_buis
    ground &= ~nu_sol
    reed &= ~nu_sol
    rock &= ~nu_buis
    print("terre nue autour des pierres : %d cellules sans sol, %d sans buissons" % (nu_sol.sum(), nu_buis.sum()))
# arbres a larges contreforts (8 dec., fromager du pack vu en l air par Hugo) : fromagers sur sol a moins de 12 deg, grands arbres de
# foret a moins de 20 deg ; au-dela, le cote aval flotte meme enfonce (enfonce_arbres plafonne a 2,2 m)
tree_flat = tree & (slope < 12)
tree_mid = tree & (slope < 20)
for b, m in enumerate((tree, field, ground, reed, rock, hang, tree_flat, tree_mid)):
    bits |= (m.astype(np.uint8) << b)
    print("bit %d : %.1f ha" % (b, m.sum() * CELL * CELL / 1e4))
bits.tofile(os.path.join(D, "depart_pfs_grid.bin"))
# pente du sol en degres (un octet par cellule, meme emprise) : sert a enfoncer les arbres a racines selon la pente (enfonce_arbres.py)
np.clip(np.round(slope), 0, 89).astype(np.uint8).tofile(os.path.join(D, "depart_slope.bin"))
# hauteur du sol en cm (int16 par cellule, meme emprise) : retire les arbres poses en l air par la simulation (pfs_depart.py)
np.clip(np.round(h * 100.0), -32000, 32000).astype("<i2").tofile(os.path.join(D, "depart_height.bin"))
json.dump({"nx": NX, "ny": NY, "ox_cm": X0 * 100.0, "oy_cm": Y0 * 100.0, "cell_cm": CELL * 100.0,
           "centre_cm": [(X0 + X1) * 50.0, (Y0 + Y1) * 50.0, float(h.max() + h.min()) * 50.0],
           "demi_cm": [(X1 - X0) * 50.0, (Y1 - Y0) * 50.0, float(h.max() - h.min()) * 50.0 + 2000.0]},
          open(os.path.join(D, "depart_pfs_grid.json"), "w"), indent=1)
print("grille %d x %d cellules de %g m, emprise x %d..%d y %d..%d" % (NX, NY, CELL, X0, X1, Y0, Y1))
