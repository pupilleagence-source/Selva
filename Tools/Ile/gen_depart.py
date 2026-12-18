"""Habillage de la zone de depart (plan zone-depart-plan-v1, concept arts valides le 5 dec. 2026).
Lit depart_zone.npz / depart_zone.json (ecrits par gen_relief.py) et ecrit :
  - depart_instances.json : vegetation, rochers, bois flotte... par « famille » (positions en cm, cap, taille voulue)
  - depart_masques.png    : masques du sol sur l'emprise de la zone (R sentier, G clairiere, B sous-bois, A sable)
  - depart_masques2.png   : R lit de l'eau, G berge (fondu 1-7 m) : l'herbe du terrain s'arrete a l'eau
  - depart_points.json    : reperes du plan (arbres geants, lieux a fouiller, sentiers, ruisseau) en cm
La pose dans Unreal est faite par build_depart.py. Hasard fixe (graine) : deux passages donnent la meme foret.
Usage : python -I Tools/Ile/gen_depart.py"""
import json
import math
import os

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

D = os.path.dirname(os.path.abspath(__file__))
z = np.load(os.path.join(D, "depart_zone.npz"))
M = json.load(open(os.path.join(D, "depart_zone.json"), encoding="utf-8"))
H = z["H"].astype(np.float32)
CL = z["classes"]
RES, OX, OY = M["res"], M["ox"], M["oy"]
C = M["codes"]
rng = np.random.default_rng(20261206)

TH = math.radians(M["theta_deg"])
R = np.array([[math.cos(TH), -math.sin(TH)], [math.sin(TH), math.cos(TH)]])
MOUTH_D = np.array(M["mouth_d"])
MOUTH_W = np.array(M["mouth_w"])
PPMW = M["ppmw"]


def d2w(u, v):
    """Coordonnees du plan (pixels affiches du plan v1) -> metres du monde."""
    p = (np.array([u, v], np.float64) - MOUTH_D) / PPMW
    return p @ R.T + MOUTH_W


def hgt(x, y):
    """Hauteur (m) du sol au point du monde (m), bilineaire."""
    return float(ndi.map_coordinates(H, [[y / RES + OY], [x / RES + OX]], order=1, mode="nearest")[0])


def cls_at(x, y):
    i = np.clip(np.round(x / RES + OX).astype(int), 0, H.shape[1] - 1)
    j = np.clip(np.round(y / RES + OY).astype(int), 0, H.shape[0] - 1)
    return CL[j, i]


# ------------------------------------------------------------------ emprise de travail
ys, xs = np.where(CL != 255)
X0, X1 = (xs.min() - OX) * RES - 10, (xs.max() - OX) * RES + 10
Y0, Y1 = (ys.min() - OY) * RES - 10, (ys.max() - OY) * RES + 10
print("emprise du depart (m) : x %.0f..%.0f, y %.0f..%.0f" % (X0, X1, Y0, Y1))

gy, gx = np.gradient(H, RES)
SLOPE = np.degrees(np.arctan(np.hypot(gx, gy)))

# ------------------------------------------------------------------ sentiers et reperes du plan (pixels affiches du plan)
PATHS = {
    "trainee": [(970, 1262), (962, 1200), (930, 1110), (898, 1040), (884, 990), (878, 945)],
    "camp_g1": [(845, 770), (812, 690), (775, 610), (735, 540), (705, 462)],
    "camp_cascade": [(1035, 790), (1095, 715), (1160, 630), (1215, 565), (1255, 532)],
    "falaise_est": [(722, 446), (850, 446), (1000, 450), (1130, 455), (1255, 462)],
    "g1_terrasse": [(665, 452), (600, 463), (470, 466), (385, 457), (362, 438), (420, 428), (557, 420)],
    "ouest": [(295, 857), (380, 838), (470, 830), (600, 830), (690, 838), (752, 846)],
    "est": [(1062, 858), (1140, 866), (1205, 880), (1290, 886), (1410, 873), (1530, 858)],
}
# geants : la liste vit dans gen_relief.py (terrasses aplanies sous chaque pied) et arrive par depart_zone.json
GIANTS = [tuple(p) for p in M["geants_plan"]] if "geants_plan" in M else [(375, 617), (456, 885), (617, 563), (993, 510), (1073, 671), (1234, 966), (1422, 750), (1583, 563), (765, 970)]
SPOTS = {"pirogue": (1238, 1255), "canot_caisses": (509, 1272), "arbre_geant": (765, 970), "rocher_plat": (1073, 603),
         "souche_creuse": (509, 738), "abri_pecheur": (1535, 1033), "tronc_couche": (1288, 885), "pont_tronc": (1148, 862)}
WAKE = [(388, 1240), (710, 1250), (1193, 1245), (1488, 1218)]


def poly_w(pts):
    return np.array([d2w(u, v) for u, v in pts])


paths_w = {k: poly_w(v) for k, v in PATHS.items()}


def densify(p, step=1.0):
    out = [p[0]]
    for a, b in zip(p[:-1], p[1:]):
        n = max(1, int(np.linalg.norm(b - a) / step))
        for t in np.linspace(0, 1, n + 1)[1:]:
            out.append(a + (b - a) * t)
    return np.array(out)


# distance aux sentiers sur une grille de 0,5 m couvrant l'emprise (pour les masques et les exclusions)
MS = 0.4
NXm, NYm = int((X1 - X0) / MS), int((Y1 - Y0) / MS)
path_mask = np.zeros((NYm, NXm), bool)
for k, p in paths_w.items():
    for q in densify(p, 0.3):
        i, j = int((q[0] - X0) / MS), int((q[1] - Y0) / MS)
        if 0 <= i < NXm and 0 <= j < NYm:
            path_mask[j, i] = True
dist_path = ndi.distance_transform_edt(~path_mask) * MS          # metres


def dpath(x, y):
    i = np.clip(((x - X0) / MS).astype(int), 0, NXm - 1)
    j = np.clip(((y - Y0) / MS).astype(int), 0, NYm - 1)
    return dist_path[j, i]


# distance a la lisiere (bord sable/palmiers -> foret), pour faire monter la densite vers l'interieur
forestish = np.isin(CL, [C["foret"], C["plateau"]])
dist_edge = ndi.distance_transform_edt(forestish) * RES          # metres a l'interieur de la foret
clear = CL == C["clairiere"]
dist_clear = ndi.distance_transform_edt(~clear) * RES
wet = np.isin(CL, [C["fleuve"], C["claire"], C["bassin"], C["ruisseau"], C["inondee"]])
dist_wet = ndi.distance_transform_edt(~wet) * RES
dist_sand = ndi.distance_transform_edt(CL != C["sable"]) * RES   # metres jusqu'a la plage (8 dec. : moins de vegetation vers le sable)


def grid(a, x, y):
    i = np.clip(np.round(x / RES + OX).astype(int), 0, H.shape[1] - 1)
    j = np.clip(np.round(y / RES + OY).astype(int), 0, H.shape[0] - 1)
    return a[j, i]


# ------------------------------------------------------------------ dispersion
INST = {}
giants_w = np.array([d2w(u, v) for u, v in GIANTS])


def scatter(kind, classes, per100, hmin, hmax, max_slope=35.0, path_clear=2.5, min_h=0.25, max_h=1000.0,
            edge_ramp=None, near_wet=None, tilt=0.0, jitter_spacing=None, avoid_clear=0.0, avoid_giants=0.0, weight=None):
    """per100 : nombre pour 100 m2. edge_ramp=(d0, d1) : densite de 0 a d0 m de la lisiere a 1 a d1 m."""
    area = (X1 - X0) * (Y1 - Y0)
    n = int(area / 100.0 * per100 * 1.6)
    x = rng.uniform(X0, X1, n)
    y = rng.uniform(Y0, Y1, n)
    c = cls_at(x, y)
    ok = np.isin(c, [C[k] for k in classes])
    h = ndi.map_coordinates(H, [y / RES + OY, x / RES + OX], order=1, mode="nearest")
    ok &= (h > min_h) & (h < max_h)
    ok &= grid(SLOPE, x, y) < max_slope
    if path_clear > 0:
        ok &= dpath(x, y) > path_clear
    if avoid_clear > 0:
        ok &= grid(dist_clear, x, y) > avoid_clear
    keep = rng.uniform(0, 1, n) < 1 / 1.6
    if edge_ramp:
        e = grid(dist_edge, x, y)
        keep &= rng.uniform(0, 1, n) < np.clip((e - edge_ramp[0]) / (edge_ramp[1] - edge_ramp[0]), 0.08, 1)
    if near_wet:
        keep &= grid(dist_wet, x, y) < near_wet
    if avoid_giants > 0:
        dg = np.min(np.hypot(x[:, None] - giants_w[None, :, 0], y[:, None] - giants_w[None, :, 1]), axis=1)
        ok &= dg > avoid_giants
    if weight is not None:
        keep &= rng.uniform(0, 1, n) < weight(x, y)
    sel = ok & keep
    x, y, h = x[sel], y[sel], h[sel]
    if jitter_spacing:
        # espacement minimal (troncs) : on retire les points trop proches d'un point deja garde
        order = rng.permutation(len(x))
        kept = []
        cell = {}
        s = jitter_spacing
        for k in order:
            key = (int(x[k] // s), int(y[k] // s))
            bad = False
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    for q in cell.get((key[0] + dx, key[1] + dy), ()):
                        if (x[k] - x[q]) ** 2 + (y[k] - y[q]) ** 2 < s * s:
                            bad = True
                            break
                    if bad:
                        break
                if bad:
                    break
            if not bad:
                kept.append(k)
                cell.setdefault(key, []).append(k)
        kept = np.array(kept, int)
        x, y, h = x[kept], y[kept], h[kept]
    sz = rng.uniform(hmin, hmax, len(x))
    yaw = rng.uniform(0, 360, len(x))
    tp = rng.normal(0, tilt, len(x)) if tilt else np.zeros(len(x))
    tr = rng.normal(0, tilt, len(x)) if tilt else np.zeros(len(x))
    rows = np.stack([x * 100, y * 100, h * 100, yaw, sz, tp, tr], 1)
    INST.setdefault(kind, [])
    INST[kind] += np.round(rows, 2).tolist()
    print("%-16s %6d" % (kind, len(x)))
    return x, y


F = ["foret", "plateau"]
# plage : sable seulement, peu de choses, rien dans l'eau
scatter("noix_coco", ["sable", "palmiers"], 0.25, 1, 1, max_slope=25, path_clear=1.5, min_h=0.5)
scatter("bois_flotte", ["sable"], 0.05, 0.7, 1.3, max_slope=25, path_clear=3, min_h=0.15, max_h=1.6)
scatter("rocher_plage", ["sable", "claire"], 0.02, 0.5, 1.6, max_slope=30, path_clear=3, min_h=-0.6, max_h=1.8)
scatter("herbe_plage", ["sable"], 0.3, 0.6, 1.1, max_slope=25, path_clear=1.5, min_h=1.2)   # 8 dec. : 0,6 -> 0,3, Hugo : trop d herbe sur le sable
# bande des palmiers : cocotiers penches vers la mer, palmiers bas, buissons
scatter("cocotier", ["palmiers", "sable"], 0.55, 9, 17, max_slope=30, path_clear=3, min_h=1.0,
        jitter_spacing=6.0, weight=lambda x, y: np.where(cls_at(x, y) == C["sable"], 0.25, 1.0))
scatter("palmier_bas", ["palmiers"] + F, 0.35, 2.5, 6.5, max_slope=30, path_clear=2.5, min_h=1.0,
        weight=lambda x, y: np.clip(1.2 - grid(dist_edge, x, y) / 120.0, 0.15, 1))
# 8 dec. (Hugo : tapis d herbe et de fougeres jusqu au sable) : buissons et herbe de la bande des palmiers s eclaircissent vers la plage
vers_plage = lambda x, y: np.clip((grid(dist_sand, x, y) - 6.0) / 20.0, 0.1, 1.0)
scatter("buisson_lisiere", ["palmiers"], 1.2, 0.8, 2.2, max_slope=35, path_clear=2.0, min_h=1.0, weight=vers_plage)
scatter("herbe", ["palmiers", "clairiere"], 2.5, 0.6, 1.2, max_slope=35, path_clear=0.8, min_h=1.0,
        weight=lambda x, y: np.where(cls_at(x, y) == C["clairiere"], 1.0, vers_plage(x, y)))
# foret : canopee (arbres geants a part), sous-bois en couches, sol
# La foret elle-meme (canopee, arbres moyens, palmiers, sous-bois, grandes feuilles, fougeres, couvre-sol, bananiers, rochers,
# debris) est poussee par les generateurs du Rain Forest Pack (pfs_depart.py), comme dans ses cartes de demo.
# Ici ne restent que la plage, la bande des palmiers, la clairiere, les berges et quelques arbres a abattre pres du camp.
# Le sol, lui, est habille a la main comme dans la demo faite main (Showcase : couvre-sol, lierre rampant, feuilles mortes,
# petites pierres et rochers moussus poses au pinceau, ~1,5 pour 100 m2) : les generateurs du pack ne posent pas ces couches.
scatter("couvre_sol", F + ["clairiere"], 1.5, 1.3, 2.2, max_slope=40, path_clear=0.5)
scatter("fougere", F, 2.0, 0.5, 1.3, max_slope=42, path_clear=0.7)
scatter("debris", F + ["clairiere"], 2.0, 0.8, 1.4, max_slope=35, path_clear=0.5)
scatter("rocher_mousse", F, 0.4, 0.6, 3.5, max_slope=45, path_clear=2.0)   # 8 dec. : 0,25 -> 0,4, Hugo en voyait moins que dans les demos
# pierres ramassables (ASelvaItemPickup « Stone », posees par pose_pierres.py) : surtout sur le bord nu des sentiers (0,3 a 1,8 m),
# puis a moins de 3 m, sur les berges, en clairiere et un peu sur le sable (essai 18 : sous le sous-bois du pack on ne les voyait pas)
scatter("pierre", F + ["palmiers", "clairiere", "sable"], 1.2, 1.0, 1.0, max_slope=30, path_clear=0.3,
        weight=lambda x, y: np.where(dpath(x, y) < 1.8, 1.0, np.where(dpath(x, y) < 3.0, 0.5,
                                     np.where(grid(dist_wet, x, y) < 6.0, 0.5, np.where(cls_at(x, y) == C["clairiere"], 0.5,
                                              np.where(cls_at(x, y) == C["sable"], 0.15, 0.0))))))
scatter("arbre_moyen", F, 0.5, 9, 16, max_slope=34, path_clear=3, jitter_spacing=6.0, avoid_clear=4,
        weight=lambda x, y: np.where(grid(dist_clear, x, y) < 130.0, 1.0, 0.0))   # arbres a abattre autour du camp
scatter("tronc_mort", F, 0.06, 0.8, 1.3, max_slope=25, path_clear=3, avoid_clear=2)
scatter("liane", F, 0.25, 5, 10, max_slope=35, path_clear=2.0, edge_ramp=(10, 60))
# clairiere : herbe haute sur les bords, souches
scatter("herbe_haute", ["clairiere"], 3.0, 0.8, 1.6, max_slope=30, path_clear=1.2,
        weight=lambda x, y: np.clip(1.4 - grid(dist_clear, x, y) * 0 - 0.4, 0.3, 1))
scatter("souche", ["clairiere"], 0.05, 0.8, 1.2, max_slope=25, path_clear=3)
# bord de l'eau et foret inondee
scatter("berge", F + ["palmiers"], 3.0, 0.8, 2.0, max_slope=40, path_clear=1.0, near_wet=6)
scatter("arbre_mort", ["inondee"], 0.04, 8, 14, max_slope=40, path_clear=0, min_h=-3)
# cailloux (ASelvaItemPickup « Pebble », 1 a 3 par tas, poses par pose_pierres.py) : sur et le long des sentiers, plage et berges,
# un peu partout ailleurs. Roches portees a deux mains (ASelvaRock, 25 a 60 cm : colonne taille en cm) : lits et berges de l'eau,
# bords des sentiers, foret. Ajoutes le 8 dec. apres la fusion de feat/pierres dans main ; en fin de liste pour ne pas deplacer le reste.
# essai 18 : surtout sur le sentier lui-meme (terre nue), le sable et les berges ; un tas tous les 8 m de sentier environ
scatter("caillou", F + ["palmiers", "clairiere", "sable"], 3.5, 1.0, 1.0, max_slope=38, path_clear=0.0, min_h=0.3,
        weight=lambda x, y: np.where(dpath(x, y) < 1.2, 1.0, np.where(dpath(x, y) < 4.0, 0.12, np.where(cls_at(x, y) == C["sable"], 0.1,
                                     np.where(grid(dist_wet, x, y) < 8.0, 0.1, np.where(cls_at(x, y) == C["clairiere"], 0.06, 0.012))))))
scatter("roche", F + ["palmiers", "clairiere"], 0.07, 25.0, 60.0, max_slope=38, path_clear=1.2, min_h=0.3, avoid_giants=3.0,
        weight=lambda x, y: np.where(grid(dist_wet, x, y) < 12.0, 1.0, np.where(dpath(x, y) < 6.0, 0.6, 0.3)))

# ------------------------------------------------------------------ arbres geants du plan et lieux
pts = {"geants": [], "lieux": {}, "reveils": [], "sentiers": {}, "ruisseau": []}
for u, v in GIANTS:
    x, y = d2w(u, v)
    pts["geants"].append([round(x * 100, 1), round(y * 100, 1), round(hgt(x, y) * 100, 1)])
for k, (u, v) in SPOTS.items():
    x, y = d2w(u, v)
    pts["lieux"][k] = [round(x * 100, 1), round(y * 100, 1), round(hgt(x, y) * 100, 1)]
for u, v in WAKE:
    x, y = d2w(u, v)
    pts["reveils"].append([round(x * 100, 1), round(y * 100, 1), round(hgt(x, y) * 100, 1)])
for k, p in paths_w.items():
    pts["sentiers"][k] = [[round(q[0] * 100, 1), round(q[1] * 100, 1), round(hgt(q[0], q[1]) * 100, 1)] for q in densify(p, 4.0)]
# ruisseau : cellules de la classe, ordonnees du bassin vers l'embouchure (le long de la pente)
rj, ri = np.where(CL == C["ruisseau"])
rx, ry = (ri - OX) * RES, (rj - OY) * RES
b = np.array(json.load(open(os.path.join(D, "ile_meta.json"), encoding="utf-8"))["reperes"]["bassin"][:2])
e = np.array(json.load(open(os.path.join(D, "ile_meta.json"), encoding="utf-8"))["reperes"]["embouchure"][:2])
ax = (e - b) / np.linalg.norm(e - b)
t = (rx - b[0]) * ax[0] + (ry - b[1]) * ax[1]
bins = np.arange(t.min(), t.max() + 6, 6.0)
for a0, a1 in zip(bins[:-1], bins[1:]):
    s = (t >= a0) & (t < a1)
    if s.sum() == 0:
        continue
    x, y = rx[s].mean(), ry[s].mean()
    pts["ruisseau"].append([round(x * 100, 1), round(y * 100, 1), round(hgt(x, y) * 100, 1), round(float(s.sum()) * RES * RES / 6.0, 2)])
pts["emprise_cm"] = [X0 * 100, Y0 * 100, X1 * 100, Y1 * 100]
json.dump(pts, open(os.path.join(D, "depart_points.json"), "w", encoding="utf-8"), indent=0)
json.dump(INST, open(os.path.join(D, "depart_instances.json"), "w", encoding="utf-8"))
print("total", sum(len(v) for v in INST.values()))

# ------------------------------------------------------------------ masques du sol (emprise, 0,4 m par pixel)
yy, xx = np.mgrid[0:NYm, 0:NXm].astype(np.float32)
wx, wy = X0 + (xx + 0.5) * MS, Y0 + (yy + 0.5) * MS
cm = CL[np.clip(np.round(wy / RES + OY).astype(int), 0, H.shape[0] - 1), np.clip(np.round(wx / RES + OX).astype(int), 0, H.shape[1] - 1)]
hm = ndi.map_coordinates(H, [wy / RES + OY, wx / RES + OX], order=1, mode="nearest")
noise = ndi.gaussian_filter(rng.normal(0, 1, (NYm, NXm)).astype(np.float32), 6) * 6
r_path = np.clip(1.0 - (dist_path - 0.6 + noise * 0.15) / 1.2, 0, 1)
g_clear = ndi.gaussian_filter(np.isin(cm, [C["clairiere"]]).astype(np.float32), 5)
b_forest = ndi.gaussian_filter(np.isin(cm, [C["foret"], C["plateau"], C["inondee"]]).astype(np.float32), 8)
b_forest = np.clip(b_forest + np.clip(noise * 0.08, -0.2, 0.2) * (b_forest > 0.05), 0, 1)
beach = ndi.gaussian_filter(np.isin(cm, [C["sable"], C["palmiers"]]).astype(np.float32), 4)
a_dry = np.clip((hm + 0.3) / 0.9, 0, 1) * (1 - b_forest) * beach   # sable : plage et bande des palmiers, des que le sol sort de l'eau
# (8 dec. : les bancs de sable bas, < 0,6 m, comptaient comme de la terre et se couvraient d'herbe du terrain ; l'humidite est traitee a part)
img = np.stack([r_path, g_clear, b_forest, a_dry], -1)
im = Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8), "RGBA")
im = im.resize((4096, 4096), Image.BILINEAR)
im.save(os.path.join(D, "depart_masques.png"))
# second masque (8 dec.) : R = lit de l'eau (fleuve, claire, bassin, ruisseau, foret inondee, +0,4 m), G = berge (fondu de 1 a 7 m
# de l'eau sur la terre). L'herbe du terrain poussait a travers la surface du ruisseau (l'humidite du materiau ne vaut qu'au niveau
# de la mer) : le materiau eteint l'herbe sur R et met les plantes de berge (GT_RiverDirt) sur G.
eau_m = np.isin(cm, [C["fleuve"], C["claire"], C["bassin"], C["ruisseau"], C["inondee"]]).astype(np.float32)
eau_m = (ndi.gaussian_filter(eau_m, 1.0) > 0.3).astype(np.float32)
r_eau = ndi.binary_dilation(eau_m > 0.5, iterations=1).astype(np.float32)
d_eau = ndi.distance_transform_edt(r_eau < 0.5) * MS
g_berge = np.clip(1.0 - (d_eau - 1.0) / 6.0, 0, 1) * (r_eau < 0.5)
# B = terre nue autour des pierres, cailloux et roches ramassables (essai 18) : l'herbe du terrain s'y eteint, sinon on ne les voit pas
b_nu = np.zeros((NYm, NXm), np.float32)
for fam_, r_nu in (("pierre", 0.45), ("caillou", 0.35), ("roche", 0.6)):
    rows_ = np.array(INST.get(fam_, []))
    if len(rows_):
        pts_ = np.zeros((NYm, NXm), bool)
        pts_[np.clip(((rows_[:, 1] / 100.0 - Y0) / MS).astype(int), 0, NYm - 1), np.clip(((rows_[:, 0] / 100.0 - X0) / MS).astype(int), 0, NXm - 1)] = True
        b_nu = np.maximum(b_nu, np.clip(1.0 - (ndi.distance_transform_edt(~pts_) * MS - r_nu) / 0.3, 0, 1))
print("masque 2 : terre nue autour des pierres %.2f %% de l emprise" % (100 * b_nu.mean()))
img2 = np.stack([r_eau, g_berge, b_nu, np.ones_like(r_eau)], -1)
im2 = Image.fromarray((np.clip(img2, 0, 1) * 255).astype(np.uint8), "RGBA").resize((4096, 4096), Image.BILINEAR)
im2.save(os.path.join(D, "depart_masques2.png"))
print("masque 2 : eau %.1f %%, berge %.1f %% de l emprise" % (100 * r_eau.mean(), 100 * (g_berge > 0.5).mean()))
print("masques %dx%d -> 4096 (%.2f m par pixel)" % (NXm, NYm, (X1 - X0) / 4096))
