"""Relief de l'ile de Selva tire de la carte v4 (plans/carte-ile-complete-v4.png) et du plan de depart
(plans/zone-depart-plan-v1.png). Sortie : heightmap 16 bits pour un Landscape Unreal, apercu, donnees JSON.
Usage : python -I gen_relief.py [dossier] [echelle]
echelle : facteur sur les longueurs de l'ile entiere (1 = carte v4 telle quelle, 3,1 km de long) ; les biomes grandissent
avec elle. La zone de depart (plage, clairiere, falaise, cascade) garde l'echelle de son plan detaille, mesure a pied."""
import json
import os
import sys

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

D = os.path.dirname(os.path.abspath(__file__))
# choix de Hugo le 5 dec. 2026 (apres essai de x2,5, « un peu trop ») : ile x2, zone de depart x2, falaise et cascade x2
ECH = 2.0                                    # echelle de l'ile entiere en longueur (biomes compris)
SD = 2.0                                     # echelle de la zone de depart en largeur et profondeur
HZ = 2.0                                     # echelle des hauteurs de la falaise du depart (42 m au plan) et de sa cascade (25 m)
for _a in sys.argv[1:]:
    if _a.startswith("depart="):
        SD = float(_a.split("=", 1)[1])
        continue
    if _a.startswith("hauteur="):
        HZ = float(_a.split("=", 1)[1])
        continue
    try:
        ECH = float(_a)
    except ValueError:
        D = _a
rng = np.random.default_rng(1977)

# ---------------------------------------------------------------- grille du Landscape (taille fixee plus bas, d'apres l'ile)
COMP = 254                                   # 254 quads par composant (2x2 sections de 127)
RES = 2.0                                    # metres entre deux sommets (ile x2,5 : 8,9 x 5,8 km, 13 millions de sommets)
ZSCALE = 150.0                               # echelle Z du Landscape (cm), plage +/- 384 m
MARGE = 350.0                                # metres de fleuve autour de l'ile

# ---------------------------------------------------------------- carte v4
MPP = 1000.0 / 612.0 * ECH                   # metres par pixel (barre d'echelle : 613 px = 1000 m), fois l'echelle
FX0, FX1, FY0, FY1 = 30, 2223, 120, 1595     # cadre de la carte
CX, CY = (FX0 + FX1) / 2.0, (FY0 + FY1) / 2.0


def v4_to_world(x, y):
    return (np.asarray(x) - CX) * MPP, (np.asarray(y) - CY) * MPP


def world_to_v4(wx, wy):
    return CX + np.asarray(wx) / MPP, CY + np.asarray(wy) / MPP


im = np.asarray(Image.open(os.path.join(D, "carte_v4.png")).convert("RGB")).astype(np.int32)
F = im[FY0:FY1 + 1, FX0:FX1 + 1]
FH, FW = F.shape[:2]

CLASSES = ["eau", "bord", "foret", "berge", "plage", "inondee", "marais", "militaire", "plantation", "mine",
           "tepui_plateau", "tepui_gris", "oasis", "bassin", "lagune", "lagune_prof", "lac_noir", "riviere", "tepui_falaise"]
C = {n: i for i, n in enumerate(CLASSES)}
OVER = 255
PAL = [
    ("eau", (154, 143, 106)), ("eau", (150, 138, 102)), ("eau", (156, 144, 108)),
    ("bord", (181, 171, 130)), ("bord", (170, 160, 120)), ("bord", (162, 150, 114)), ("bord", (168, 156, 120)),
    ("foret", (95, 140, 76)), ("foret", (78, 126, 66)), ("foret", (84, 126, 66)), ("foret", (90, 132, 72)), ("foret", (78, 120, 60)), ("foret", (84, 132, 66)),
    ("berge", (205, 185, 140)), ("berge", (204, 180, 138)),
    ("plage", (230, 214, 164)), ("plage", (228, 210, 162)),
    ("inondee", (76, 144, 136)), ("inondee", (90, 156, 150)),
    ("marais", (63, 81, 69)), ("marais", (60, 78, 66)), ("marais", (60, 72, 60)),
    ("militaire", (117, 103, 91)), ("militaire", (108, 96, 84)), ("militaire", (114, 102, 90)),
    ("plantation", (147, 168, 92)), ("plantation", (144, 168, 90)),
    ("mine", (183, 105, 63)), ("mine", (180, 102, 60)),
    ("tepui_plateau", (127, 154, 106)), ("tepui_plateau", (126, 150, 102)),
    ("tepui_gris", (156, 151, 138)), ("tepui_gris", (156, 150, 138)), ("tepui_gris", (154, 152, 136)),
    ("tepui_falaise", (59, 54, 47)), ("tepui_falaise", (60, 54, 48)),
    ("oasis", (143, 224, 168)), ("oasis", (138, 222, 168)),
    ("bassin", (73, 200, 224)),
    ("lagune", (111, 174, 154)), ("lagune", (108, 174, 150)),
    ("lagune_prof", (127, 184, 216)), ("lagune_prof", (126, 180, 216)),
    ("lac_noir", (31, 47, 63)), ("lac_noir", (30, 42, 60)),
    ("riviere", (60, 138, 204)),
]
pal_rgb = np.array([p[1] for p in PAL], np.int32)
pal_cls = np.array([C[p[0]] for p in PAL], np.int32)
cls = np.empty((FH, FW), np.uint8)
for r0 in range(0, FH, 150):
    blk = F[r0:r0 + 150]
    d2 = ((blk[:, :, None, :] - pal_rgb[None, None, :, :]) ** 2).sum(axis=3)
    c_ = pal_cls[d2.argmin(axis=2)].astype(np.uint8)
    c_[d2.min(axis=2) > 14 ** 2] = OVER       # couleurs de surcharge (textes, icones, sentiers, contours)
    cls[r0:r0 + 150] = c_

# barre d'echelle et legende sous la carte : c'est du fleuve
cls[1525 - FY0:, :] = C["eau"]
# tepui : bande de falaise + rebord gris + plateau, avec le trait noir du contour -> emprise
tep = np.isin(cls, [C["tepui_falaise"], C["tepui_gris"], C["tepui_plateau"]])
tep = ndi.binary_closing(tep | (F.sum(axis=2) < 75), iterations=3)
lab, n = ndi.label(tep)
sizes = ndi.sum(tep, lab, range(1, n + 1))
tepui = ndi.binary_fill_holes(lab == (1 + int(np.argmax(sizes))))
tepui = ndi.binary_opening(tepui, iterations=3)
# l'ouverture peut detacher des morceaux (contour noir du lac du barrage) : on ne garde que le massif principal
lab, n = ndi.label(tepui)
sizes = ndi.sum(tepui, lab, range(1, n + 1))
tepui = lab == (1 + int(np.argmax(sizes)))
ring = np.zeros_like(tepui)
print("tepui : emprise %.2f km2" % (tepui.sum() * MPP * MPP / 1e6))

# petites taches isolees = textes, icones, symboles d'arbres : on les retire (classe voisine ensuite)
MIN_PX = {"riviere": 300, "bassin": 800, "lac_noir": 800}
removed = 0
for name in CLASSES:
    if name == "foret":          # le fond de l'ile : ses petites taches ne genent pas
        continue
    m = cls == C[name]
    if not m.any():
        continue
    lab, n = ndi.label(m, structure=np.ones((3, 3)))
    sizes = np.bincount(lab.ravel())
    small = sizes < MIN_PX.get(name, 2500)
    small[0] = False
    kill = small[lab]
    removed += int(kill.sum())
    cls[kill] = OVER
print("taches retirees : %d px" % removed)
# les classes « plage » en traits fins sont des sentiers : on les retire
for name in ("plage", "berge", "tepui_gris", "bassin"):
    m = cls == C[name]
    keep = ndi.binary_opening(m, iterations=2)
    cls[m & ~keep] = OVER
cls[ring] = OVER
# surcharge : prendre la classe valide la plus proche
over = cls == OVER
idx = ndi.distance_transform_edt(over, return_distances=False, return_indices=True)
cls = cls[idx[0], idx[1]]
# filtre de majorite pour lisser
oh = np.stack([(cls == i).astype(np.float32) for i in range(len(CLASSES))])
oh = ndi.uniform_filter(oh, size=(1, 9, 9))
cls = oh.argmax(axis=0).astype(np.uint8)
cls[tepui & np.isin(cls, [C["eau"], C["bord"]])] = C["foret"]
# image de controle des classes
_pal = np.array([(40, 70, 90), (120, 110, 80), (60, 120, 50), (210, 190, 140), (240, 225, 170), (60, 150, 140), (40, 60, 50), (120, 100, 90),
                 (150, 180, 90), (190, 100, 60), (140, 170, 110), (170, 165, 150), (150, 230, 170), (70, 200, 230), (110, 180, 160),
                 (120, 180, 220), (20, 30, 50), (40, 120, 230), (90, 80, 70)], np.uint8)
Image.fromarray(_pal[cls]).save(os.path.join(D, "classes_v4.png"))

land = ~np.isin(cls, [C["eau"], C["bord"]])
land = ndi.binary_fill_holes(land)
lab, n = ndi.label(land)
sizes = ndi.sum(land, lab, range(1, n + 1))
land = lab == (1 + int(np.argmax(sizes)))
print("ile : %.2f km2 de terre (echelle %.2f)" % (land.sum() * MPP * MPP / 1e6, ECH))
# grille : l'ile plus la marge, centree sur le centre du cadre (origine du monde)
_ys, _xs = np.where(land)
_half_w = max(CX - FX0 - _xs.min(), _xs.max() - (CX - FX0)) * MPP + MARGE
_half_h = max(CY - FY0 - _ys.min(), _ys.max() - (CY - FY0)) * MPP + MARGE
NCX, NCY = int(np.ceil(2 * _half_w / (COMP * RES))), int(np.ceil(2 * _half_h / (COMP * RES)))
NX, NY = NCX * COMP + 1, NCY * COMP + 1
OX, OY = (NX - 1) / 2.0, (NY - 1) / 2.0      # indice du sommet a l'origine ; monde (m) = (indice - O) * RES
print("ile : %.0f x %.0f m ; grille %d x %d composants, %d x %d sommets" % ((_xs.max() - _xs.min()) * MPP, (_ys.max() - _ys.min()) * MPP, NCX, NCY, NX, NY))

# ---------------------------------------------------------------- outils


def fbm(shape, octaves, seed):
    r = np.random.default_rng(seed)
    out = np.zeros(shape, np.float32)
    for wl_px, amp in octaves:
        gs = (max(2, int(shape[0] / wl_px) + 3), max(2, int(shape[1] / wl_px) + 3))
        g = r.standard_normal(gs).astype(np.float32)
        z = ndi.zoom(g, (shape[0] / (gs[0] - 2), shape[1] / (gs[1] - 2)), order=3)[: shape[0], : shape[1]]
        out += amp * z
    return out


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def blurm(mask, sigma_m):
    return ndi.gaussian_filter(mask.astype(np.float32), sigma_m / MPP)


# ---------------------------------------------------------------- relief a l'echelle de la carte (1,63 m / px)
din = ndi.distance_transform_edt(land) * MPP            # distance a la cote, vers l'interieur
dout = ndi.distance_transform_edt(~land) * MPP          # distance a la cote, vers le fleuve
n_low = fbm((FH, FW), [(400 / MPP, 5.0), (130 / MPP, 2.0), (45 / MPP, 0.7)], 11)
n_flat = fbm((FH, FW), [(90 / MPP, 0.55), (30 / MPP, 0.3)], 12)

h = 1.0 + 15.0 * (1.0 - np.exp(-din / 230.0)) + n_low * smoothstep(0, 150, din)
h = np.where(land, h, -0.4 - 5.0 * (1.0 - np.exp(-dout / 45.0)))

# collines de la terre ferme (Hugo, 5 dec. : la carte manquait de relief) : jusqu'a ~60 m, loin des cotes et des rivieres ;
# les biomes aplanis plus bas (berges, plages, marais, foret inondee, lagunes) restent bas
_riv = cls == C["riviere"]
d_riv = ndi.distance_transform_edt(~_riv) * MPP
n_big = fbm((FH, FW), [(1500 / MPP, 1.0), (700 / MPP, 0.6), (300 / MPP, 0.35), (120 / MPP, 0.15)], 15)
n_big /= n_big.std()
hills = 60.0 * smoothstep(-0.3, 2.0, n_big) * smoothstep(80, 500, din) * smoothstep(40, 300, d_riv)
h = h + np.where(land, hills, 0.0)
print("collines : jusqu'a %.0f m" % hills.max())

# collines nommees (+90 m antenne, +80 m haute foret)
yy, xx = np.mgrid[0:FH, 0:FW].astype(np.float32)


def bump(cx, cy, top, sigma_m):
    """Colline dont le sommet atteint « top » metres au-dessus du fleuve."""
    gx, gy = cx - FX0, cy - FY0
    r2 = ((xx - gx) ** 2 + (yy - gy) ** 2) * MPP * MPP
    g = np.exp(-r2 / (2 * sigma_m ** 2))
    base = h[int(gy), int(gx)]
    return np.maximum(0.0, top - base) * g


h += bump(1253, 409, 90.0, 150.0 * ECH)    # zone militaire, grande antenne (6)
h += bump(1590, 805, 80.0, 260.0 * ECH)    # haute foret de terre ferme


def flatten(mask_name, target, sigma=14.0):
    global h
    w = blurm(cls == C[mask_name], sigma)
    h = h * (1 - w) + target * w


flatten("berge", 0.5 + np.minimum(din, 90) * 0.025)
flatten("plage", 0.4 + np.minimum(din, 60) * 0.03)
flatten("inondee", 0.45 + n_flat * 1.2, 18)
flatten("marais", 0.30 + n_flat * 1.1, 18)
flatten("lagune", -1.3 + n_flat * 0.3, 10)
flatten("lagune_prof", -3.5, 10)
flatten("mine", ndi.gaussian_filter(h, 40 / MPP) + fbm((FH, FW), [(60 / MPP, 3.0), (20 / MPP, 1.0)], 13), 10)
flatten("oasis", ndi.gaussian_filter(h, 80 / MPP) - 1.0, 16)
flatten("plantation", ndi.gaussian_filter(h, 30 / MPP), 16)

lakes = []
for name in ("lac_noir", "bassin"):
    m = ndi.binary_opening(cls == C[name], iterations=2)
    lab, n = ndi.label(m)
    for i in range(1, n + 1):
        mm = lab == i
        if mm.sum() * MPP * MPP < 400:
            continue
        rim = ndi.binary_dilation(mm, iterations=int(12 / MPP)) & ~mm
        level = float(np.percentile(h[rim], 15)) - 0.6
        w = blurm(mm, 6)
        depth = 2.0 + 5.0 * smoothstep(0, 40, ndi.distance_transform_edt(mm) * MPP)
        h = h * (1 - w) + (level - depth) * w
        ys, xs = np.where(mm)
        wx, wy = v4_to_world(xs.mean() + FX0, ys.mean() + FY0)
        lakes.append({"nom": name, "niveau_m": round(level, 2), "centre_m": [round(float(wx), 1), round(float(wy), 1)],
                      "taille_m": [round(float((xs.max() - xs.min() + 8) * MPP), 1), round(float((ys.max() - ys.min() + 8) * MPP), 1)]})
print("lacs", lakes)

# rivieres de la carte : simple trace creuse (l'eau viendra zone par zone)
riv = ndi.binary_opening(cls == C["riviere"], iterations=1) | (cls == C["riviere"])
riv_w = blurm(riv, 5.0)
h = h - 1.6 * np.clip(riv_w * 3, 0, 1) * land

# tepui : falaise de ~45 m de large, rebord, plateau a +300 m
tin = ndi.distance_transform_edt(tepui) * MPP
base_edge = ndi.gaussian_filter(h, 60 / MPP)
plateau = 300.0 + fbm((FH, FW), [(150 / MPP, 6.0), (40 / MPP, 1.5)], 14) - 8.0 * smoothstep(60, 0, tin)
t = np.clip(tin / 48.0, 0, 1)
prof = 0.10 * smoothstep(0.0, 0.25, t) + 0.90 * smoothstep(0.18, 0.80, t)
h = np.where(tepui, base_edge + (plateau - base_edge) * prof, h)
print("tepui : sommet %.0f m" % h[tepui].max())

# ---------------------------------------------------------------- passage a la grille du Landscape (RES m)
jj, ii = np.mgrid[0:NY, 0:NX].astype(np.float32)
wx, wy = (ii - OX) * RES, (jj - OY) * RES
mx, my = world_to_v4(wx, wy)
gx, gy = mx - FX0, my - FY0
inside = (gx >= 0) & (gx <= FW - 1) & (gy >= 0) & (gy <= FH - 1)
H = ndi.map_coordinates(h, [np.clip(gy, 0, FH - 1), np.clip(gx, 0, FW - 1)], order=3, mode="nearest").astype(np.float32)
H[~inside] = -5.4
del jj, ii

# ---------------------------------------------------------------- zone de depart (plan detaille)
K = 2750 / 2461.0                     # pixels originaux du plan par pixel affiche
PPM = 2.70                            # pixels affiches par metre du plan (barre 0-100 m) : le relief du plan se calcule ainsi
PPMW = PPM / SD                       # pixels affiches par metre du monde : le plan est etire de SD a la pose
pd = np.asarray(Image.open(os.path.join(D, "plan_depart.png")).convert("RGB")).astype(np.int32)


def pdc(u, v):
    """Couleur du plan de depart en coordonnees affichees."""
    return pd[int(v * K), int(u * K)]


U0, U1, V0, V1 = 27, 1796, 108, 1476
uu = np.arange(U0, U1 + 1)
vv = np.arange(V0, V1 + 1)
P = pd[(vv * K).astype(int)][:, (uu * K).astype(int)]       # plan reechantillonne en pixels affiches
DP = {"fleuve": (138, 138, 96), "claire": (108, 198, 192), "sable": (240, 222, 180), "palmiers": (168, 198, 120),
      "clairiere": (198, 216, 138), "inondee": (72, 144, 132), "falaise": (204, 198, 180), "falaise2": (192, 168, 150),
      "bassin": (78, 192, 222), "ruisseau": (60, 156, 222), "plateau": (90, 120, 78)}
greens = [(60, 108, 60), (42, 84, 48), (48, 90, 48), (54, 102, 54), (66, 114, 66), (54, 96, 54), (54, 90, 54), (60, 102, 60),
          (78, 138, 54), (48, 96, 54), (30, 72, 36), (90, 102, 66), (72, 96, 48), (59, 77, 45)]
names = list(DP.keys()) + ["foret"] * len(greens)
cols = np.array(list(DP.values()) + greens, np.int32)
dd = ((P[:, :, None, :] - cols[None, None]) ** 2).sum(axis=3)
pc = np.array(names)[dd.argmin(axis=2)]
pover = dd.min(axis=2) > 16 ** 2
codes = {n: i for i, n in enumerate(sorted(set(names)))}
pcode = np.vectorize(codes.get)(pc).astype(np.uint8)
pcode[pover] = 255
o = pcode == 255
idx = ndi.distance_transform_edt(o, return_distances=False, return_indices=True)
pcode = pcode[idx[0], idx[1]]
inv = {v: k for k, v in codes.items()}


def pm(name):
    return pcode == codes[name]


PH, PW = pcode.shape
# lignes de partage par colonne : eau / sable / palmiers / foret
water = ndi.binary_opening(pm("fleuve") | pm("claire"), iterations=2)
sand = ndi.binary_opening(pm("sable"), iterations=2)
palms = ndi.binary_opening(pm("palmiers"), iterations=2)
clear = ndi.binary_fill_holes(ndi.binary_opening(pm("clairiere"), iterations=3))
flood = ndi.binary_opening(pm("inondee"), iterations=3)
pool = ndi.binary_opening(pm("bassin"), iterations=2)
cliff = ndi.binary_closing(pm("falaise") | pm("falaise2"), iterations=2)
stream = pm("ruisseau") | ndi.binary_dilation(pm("ruisseau"), iterations=1)
# ligne de falaise : pour chaque colonne, ligne moyenne des pixels « falaise » au-dessus de y=600 (affiche)
cliff_v = np.full(PW, np.nan)
for c in range(PW):
    ys = np.where(cliff[: 600 - V0, c])[0]
    if len(ys):
        cliff_v[c] = ys.mean()
okc = ~np.isnan(cliff_v)
cliff_v = np.interp(np.arange(PW), np.where(okc)[0], cliff_v[okc])
cliff_v = ndi.uniform_filter1d(cliff_v, 15)
# v2 : la ligne du plan est une regle ; on lui donne des eperons et des rentrants (jusqu'a 20 m), nuls a moins de 70 m
# de l'axe de la cascade (le cirque est a part) et du porche de G1 (u = 697 du plan), pour ne rien deplacer la-bas
_rngv = np.random.default_rng(41)
_mea = ndi.gaussian_filter1d(_rngv.normal(0.0, 1.0, PW), 45.0 * PPMW) + 0.5 * ndi.gaussian_filter1d(_rngv.normal(0.0, 1.0, PW), 18.0 * PPMW)
_mea *= 20.0 * PPMW / (np.abs(_mea).max() + 1e-6)
for _uc in (1318.0 - U0, 697.0 - U0):
    _mea *= smoothstep(70.0 * PPMW, 160.0 * PPMW, np.abs(np.arange(PW) - _uc))
cliff_v = cliff_v + _mea
# cirque de la cascade (concept art valide par Hugo le 8 dec. 2026) : une baie creusee dans la falaise autour de la
# chute (parois sur trois cotes) et le bassin qui remonte dans la baie jusqu'au pied de la chute (avant : 20 m de sol
# plat entre le pied et l'eau, la chute courait sur le sol). L'entaille du ruisseau et le haut de la chute reculent avec.
pool_plan = pool.copy()
BAY_U = 1318.0 - U0                                  # axe de la chute (colonne du plan)
# 9 dec. (photo de reference de Hugo) : amphitheatre large et peu profond, la paroi tient toute la largeur de la vue
BAY_R = 48.0 * PPMW                                  # demi-largeur de la baie a son entree (48 m du monde ; 38 avant)
BAY_D = 28.0 * PPMW                                  # profondeur de la baie (28 m du monde ; 30 avant)
_du = (np.arange(PW) - BAY_U) / BAY_R
_wob = ndi.gaussian_filter1d(np.random.default_rng(808).normal(0.0, 1.0, PW), 6.0 * PPMW)
_wob *= 1.0 / (np.abs(_wob[int(BAY_U - BAY_R):int(BAY_U + BAY_R)]).max() + 1e-6)
bay = BAY_D * np.sqrt(np.clip(1.0 - _du ** 2, 0.0, 1.0)) * (1.0 + 0.08 * _wob)
bay = ndi.gaussian_filter1d(bay, 4.0 * PPMW)        # coins de l'entree arrondis
BAY_V0 = float(cliff_v[int(BAY_U)]) + 1.0 * PPM      # pied de l'ancienne falaise sur l'axe (entree de la baie)
cliff_v0 = cliff_v.copy()
cliff_v = cliff_v - bay
# largeur de la falaise dans le monde : 8 m au plan, un peu plus large si la zone ou la paroi grandissent (paroi raide) ;
# dans la baie, parois plus raides : presque verticales derriere la chute (la peau de gres y fait la levre en surplomb
# et les gradins), ~80 degres sur les cotes
CLIFF_W = 8.0 * max(1.0, SD / 1.5) * max(1.0, HZ * 0.75)
_wbay = smoothstep(0.0, 0.3 * BAY_D, bay)
_wfall = np.exp(-0.5 * ((np.arange(PW) - BAY_U) / (16.0 * PPMW)) ** 2) * _wbay
CW_d = CLIFF_W * (1.0 - 0.45 * _wbay - 0.27 * _wfall)
print("cirque de la cascade : baie de %.0f m de large, %.0f m de profondeur" % (2 * BAY_R / PPMW, bay.max() / PPMW))
# rivage : premiere ligne d'eau en partant du haut, sous y=1150 (affiche)
shore_v = np.full(PW, np.nan)
for c in range(PW):
    ys = np.where(water[1150 - V0:, c])[0]
    if len(ys):
        shore_v[c] = ys.min() + 1150 - V0
oks = ~np.isnan(shore_v)
shore_v = ndi.uniform_filter1d(np.interp(np.arange(PW), np.where(oks)[0], shore_v[oks]), 9)
print("plan de depart : falaise v=%.0f..%.0f, rivage v=%.0f..%.0f (px affiches, origine du cadre)" % (cliff_v.min() + V0, cliff_v.max() + V0, shore_v.min() + V0, shore_v.max() + V0))

# hauteurs du plan de depart (metres), grille en pixels affiches
pv, pu = np.mgrid[0:PH, 0:PW].astype(np.float32)
inland = (shore_v[None, :] - pv) / PPM                   # metres depuis le rivage vers l'interieur
above = (cliff_v[None, :] - pv) / PPM                    # metres au-dessus (au nord) de la ligne de falaise
n_d = fbm((PH, PW), [(110 * PPM, 1.6), (35 * PPM, 0.6), (10 * PPM, 0.15)], 21)
hd = np.where(inland < 0, -0.5 - 4.9 * (1 - np.exp(inland / 25.0)), 0.0)          # eau claire puis fleuve (-5,4 m comme au large)
hd = np.where(inland >= 0, 0.25 + 0.045 * np.minimum(inland, 45) + 0.03 * np.clip(inland - 45, 0, 60) + 0.040 * np.clip(inland - 105, 0, 400), hd)
hd = np.where(inland >= 30, hd + n_d * smoothstep(30, 90, inland), hd)
# Relief option B choisie par Hugo le 8 dec. 2026 (vallons 7 m, ravines 5 m, talus 18 m, falaise qui ondule, plateau +16 m).
# --- v2 (8 dec., soir) : la foret du depart etait une plaine (pente mediane 2 deg) alors que les demos du Rain Forest
# Pack sont des vallons (demo procedurale : 4 deg de mediane, 13 % au-dessus de 20 deg ; Showcase : 19 deg, 47 %).
# Vallons de 140 / 60 / 25 m (ecart-type ~5 m), ravines en V de 3 m vers le fleuve, talus de 12 m au pied de la falaise.
# Plage, bande des palmiers (< 40 m du rivage), abords du ruisseau et de la falaise restent comme avant.
d_stream_m = ndi.distance_transform_edt(~stream) / PPM
n_roll = fbm((PH, PW), [(140 * PPM, 7.0), (60 * PPM, 4.0), (25 * PPM, 1.8), (10 * PPM, 0.6)], 31)
n_gul = fbm((PH, PW), [(90 * PPM, 1.0), (40 * PPM, 0.5)], 32)
n_gul /= n_gul.std() + 1e-6
gullies = -5.0 * (1.0 - np.clip(np.abs(n_gul), 0, 1)) ** 2
hd0 = hd.copy()
# les vallons s'effacent sur la terre basse (< 6 m) et ne creusent jamais sous 1,2 m : pas de mares dans la foret
w_roll = smoothstep(40, 120, inland) * smoothstep(-15, -60, above) * smoothstep(8, 30, d_stream_m) * smoothstep(1.0, 6.0, hd0)
hd = hd + (n_roll + gullies) * w_roll
hd = np.where(inland >= 30, np.maximum(hd, np.minimum(hd0, 1.2)), hd)
# cirque : le bassin remonte dans la baie jusqu'au pied de la chute (berges de ~6 m le long des parois de cote) et
# rejoint le bassin du plan ; classes du plan remises d'accord (eau dans la baie, paroi sur son pourtour)
_ub = (pu - BAY_U) / BAY_R
_vb = (BAY_V0 - pv) / BAY_D                          # 0 a l'entree, 1 au fond de la baie
_ang = np.degrees(np.arctan2(np.abs(_ub), np.maximum(_vb, 0.0)))
_rho = np.hypot(_ub, np.maximum(_vb, 0.0))
_ptop = np.array([np.argmax(pool_plan[:, c]) if pool_plan[:, c].any() else PH for c in range(PW)], np.float32)
# 9 dec. (photo de reference de Hugo) : le bassin ne remplit plus la baie d'une paroi a l'autre (c'etait un couloir entre deux
# berges de 15 m). Un bras d'eau de ~25 m de large monte jusqu'au pied de la chute, entre des greves basses de rochers et de
# fougeres ; le talus du pied de falaise s'efface autour (cuvette ouverte), la paroi se voit du bassin sur toute sa largeur.
_sw = np.abs(pu - BAY_U) / PPMW                                   # distance a l'axe de la chute (m du monde)
_shn = ndi.gaussian_filter1d(np.random.default_rng(909).normal(0.0, 1.0, PH), 5.0 * PPMW)
_shn *= 2.0 / (np.abs(_shn).max() + 1e-6)
_hw = 12.5 - 3.5 * smoothstep(0.45, 1.0, _vb) + _shn[:, None]     # demi-largeur du bras : 12,5 m, 9 m au pied de la chute
pool_ext = (above < 0.4) & (_sw < _hw) & (pv < _ptop[None, :] + 6)
pool = pool | pool_ext
_bowl = pool | ((_vb >= 0.0) & (above < 0.0) & (bay > 0.5)[None, :])
d_bowl = ndi.distance_transform_edt(~_bowl) / PPMW                # m du monde depuis la cuvette (bassin et sol de la baie)
d_pool_w = ndi.distance_transform_edt(~pool) / PPMW
talus = 18.0 * smoothstep(-80, 0, above) ** 2 * smoothstep(40, 120, inland) * smoothstep(6.0, 50.0, d_bowl)
hd = hd + talus
_mv = (bay > 0.5)[None, :]
_abw = above * SD * 8.0 / CW_d[None, :]               # position dans le profil de la paroi (-1 pied, 7 haut)
pcode = np.where(_mv & (_abw >= -1.2) & (_abw <= 7.5) & ~pool_ext, codes["falaise"], pcode)
pcode = np.where(pool_ext, codes["bassin"], pcode).astype(np.uint8)
# l'ancien bout du ruisseau du plateau, qui tombe maintenant dans la baie : berges en foret (le ruisseau aval, au sud du
# bassin, ne bouge pas)
pcode = np.where(_mv & (pcode == codes["ruisseau"]) & (_abw < 7.5) & (pv < _ptop[None, :]), codes["foret"], pcode).astype(np.uint8)
# plateau a +42 m au plan (fois HZ) au nord de la ligne de falaise
PLAT = 42.0 * HZ
plateau_d = PLAT + fbm((PH, PW), [(80 * PPM, 1.2), (20 * PPM, 0.3)], 22)
_far = smoothstep(90.0 * PPMW, 220.0 * PPMW, np.abs(pu - (1318.0 - U0)))
plateau_d = plateau_d + 16.0 * fbm((PH, PW), [(400 * PPM, 1.0), (150 * PPM, 0.5), (60 * PPM, 0.2)], 23) * _far
cliff_prof = smoothstep(-1.0, 7.0, above * SD * 8.0 / CW_d[None, :])     # CW_d : largeur par colonne (baie de la cascade)
hd = hd * (1 - cliff_prof) + plateau_d * cliff_prof
# entaille du ruisseau dans le rebord du plateau : chute de la cascade ramenee vers 25 m au plan (fois HZ) ; 8 m a HZ = 1
cu_c, cv_c = 1318 - U0, 400 - V0 - float(bay[1318 - U0])
r2c = ((pu - cu_c) ** 2 + (pv - cv_c) ** 2) / PPM ** 2
hd = hd - (17.0 * HZ - 9.0) * 0.8 * np.exp(-r2c / (2 * 24.0 ** 2)) * cliff_prof      # baie : levre a ~62 m, vallon plus doux (< 20 deg)
# clairiere a plat a +6 m
clear &= inland > 5.0
wcl = ndi.gaussian_filter(clear.astype(np.float32), 25 * PPM)
clear_h = float(np.median(hd[clear])) if clear.any() else 6.0
print('clairiere a plat a %.1f m' % clear_h)
hd = hd * (1 - wcl) + clear_h * wcl
# foret inondee a l'ouest (seulement a terre : rien au large)
flood &= inland > 2.0
wfl = ndi.gaussian_filter(flood.astype(np.float32), 8 * PPM)
hd = hd * (1 - wfl) + (0.35 + n_d * 0.5) * wfl
# bassin de la cascade : surface 0,6 m sous le sol le plus bas de son pourtour, fond 3 m plus bas
rim_p = ndi.binary_dilation(pool_plan, iterations=int(6 * PPM)) & ~pool & (pv > cliff_v[None, :] + 3 * PPM)
pool_level = float(np.percentile(hd[rim_p], 10)) - 0.6
print("bassin de la cascade : surface %.1f m" % pool_level)
# greves de la cuvette : le sol monte doucement depuis l'eau (0,4 m au bord, +9 cm par metre), sans toucher a la paroi
_wsh = smoothstep(55.0, 25.0, d_pool_w) * (1.0 - smoothstep(0.0, 0.04, cliff_prof)) * (pv < _ptop[None, :] + 30 * PPMW)
hd = hd * (1 - _wsh) + np.minimum(hd, pool_level + 0.4 + 0.09 * d_pool_w) * _wsh
wpo = ndi.gaussian_filter(pool.astype(np.float32), 2.5 * PPM)
hd = hd * (1 - wpo) + (pool_level - 3.0) * wpo
# ilot du point de vue (photo de reference de Hugo, 9 dec.) : un banc de 16 x 12 m a l'entree du bras d'eau, face a la chute
# (62 m devant la paroi du fond), 0,45 m au-dessus de l'eau, relie a la greve par un gue (25 cm d'eau)
_iu, _iv = BAY_U + 1.0 * PPMW, float(cliff_v[int(BAY_U)]) + 62.0 * PPMW
_in = fbm((PH, PW), [(6.0 * PPMW, 1.0)], 77)
_ri = np.hypot((pu - _iu) / (8.0 * PPMW), (pv - _iv) / (6.0 * PPMW)) + 0.12 * _in / (np.abs(_in).max() + 1e-6)
w_i = smoothstep(1.3, 0.6, _ri)
hd = hd * (1 - w_i) + np.maximum(hd, pool_level + 0.75) * w_i
_fx = np.clip((pu - _iu) / (-36.0 * PPMW), 0.0, 1.0)                 # gue : de l'ilot vers la greve, 36 m
_fd = np.hypot(pu - (_iu - 36.0 * PPMW * _fx), pv - (_iv - 5.0 * PPMW * _fx)) / PPMW
w_f = smoothstep(5.5, 2.5, _fd)
hd = hd * (1 - w_f) + np.maximum(hd, pool_level - 0.15) * w_f
# ruisseau : du bassin (+13) au rivage (0), lit 0,7 m sous l'eau
sv, su = np.where(stream & (pv > cliff_v[None, :] + 40))
order = np.argsort(sv)
sv, su = sv[order], su[order]
prof_s = np.interp(sv, [sv.min(), sv.max()], [pool_level - 0.5, 0.0])
bed = np.full((PH, PW), np.nan, np.float32)
bed[sv, su] = prof_s - 0.7
ii2 = ndi.distance_transform_edt(np.isnan(bed), return_distances=True, return_indices=True)
dist_s, (bi, bj) = ii2
bed_near = bed[bi, bj]
ws = smoothstep(6.0 * PPM, 1.5 * PPM, dist_s)
hd = np.where(ws > 0, np.minimum(hd, hd * (1 - ws) + bed_near * ws), hd)
hd = np.where(cliff_prof > 0.02, hd, ndi.gaussian_filter(hd, 0.8 * PPM))

# placement du plan de depart dans le monde : embouchure du ruisseau -> embouchure de la riviere 13 de la carte v4,
# axe du rivage aligne sur la cote (sud-ouest -> nord-est)
mouth_d = np.array([1222.0, shore_v[1222 - U0] + V0])
mouth_w = np.array(v4_to_world(1917.0, 1188.0), dtype=np.float64)
TH = np.radians(-38.5)
R = np.array([[np.cos(TH), -np.sin(TH)], [np.sin(TH), np.cos(TH)]])


def d_to_w(u, v):
    p = (np.stack([np.asarray(u, np.float64), np.asarray(v, np.float64)], -1) - mouth_d) / PPMW
    return p @ R.T + mouth_w


Rinv = R.T
jj, ii = np.mgrid[0:NY, 0:NX].astype(np.float32)
wx, wy = (ii - OX) * RES, (jj - OY) * RES
q = np.stack([wx - mouth_w[0], wy - mouth_w[1]], -1) @ Rinv.T * PPMW + mouth_d
du, dv = q[..., 0], q[..., 1]
del jj, ii, q
cu, cv = du - U0, dv - V0
inside_d = (cu >= 0) & (cu <= PW - 1) & (cv >= 0) & (cv <= PH - 1)
Hd = ndi.map_coordinates(hd, [np.clip(cv, 0, PH - 1), np.clip(cu, 0, PW - 1)], order=1, mode="nearest").astype(np.float32)
# poids : 1 au coeur, 0 a 90 m des bords gauche, droit et haut, 0 a 40 m du bord cote fleuve (pas de marche sous l'eau)
mu = np.minimum(cu, PW - 1 - cu) / PPMW
mv = cv / PPMW
mb = (PH - 1 - cv) / PPMW
wd = smoothstep(0, 90, mu) * smoothstep(0, 90, mv) * smoothstep(0, 40, mb) * inside_d
# au-dela du haut du plan, le plateau continue et redescend doucement vers le relief de la carte (25 m a 1 km) : sans
# cela, a grande echelle, la berge d'echouage de la carte (2,75 m) creusait un fosse juste derriere la falaise.
# Sur les cotes, il s'arrete avec le plan (sinon une arete raide tombait sur la foret inondee).
north = (np.interp(cu, np.arange(PW), cliff_v) - cv) / PPMW           # metres au nord de la ligne de falaise
beyond = np.maximum(0.0, -cv / PPMW)                                  # metres au-dela du haut du plan
ext_h = PLAT - (PLAT - 25.0) * smoothstep(0, 1000, beyond)
w_ext = smoothstep(0, 20, north) * smoothstep(-40, 150, mu) * smoothstep(1300, 1000, beyond) * smoothstep(0.0, 3.0, H)   # a terre seulement
H = H + np.maximum(0.0, ext_h - H) * w_ext
del north, beyond, ext_h, w_ext
H = H * (1 - wd) + Hd * wd

# ---------------------------------------------------------------- reperes du depart (monde, metres)
P_ = {
    "barque": (970, 1270), "clairiere": (895, 815), "cascade_haut": (1318, 400), "bassin": (1320, 480), "porche_g1": (697, 430),
    "terrasse": (557, 418), "embouchure": (1222, float(mouth_d[1])), "pirogue": (1238, 1255), "pont_tronc": (1148, 862),
}
marks = {}
for k_, (u_, v_) in P_.items():
    w_ = d_to_w(u_, v_)
    i_, j_ = int(round(w_[0] / RES + OX)), int(round(w_[1] / RES + OY))
    marks[k_] = [round(float(w_[0]), 1), round(float(w_[1]), 1), round(float(H[j_, i_]), 2)]
print("reperes", json.dumps(marks))
# joueur au depart : 12 m a l'interieur depuis la barque, face a la foret (axe du plan vers le haut)
inl = R @ np.array([0.0, -1.0])
bx, by = marks["barque"][0] + inl[0] * 12.0, marks["barque"][1] + inl[1] * 12.0
depart = [round(float(bx), 1), round(float(by), 1), round(float(H[int(round(by / RES + OY)), int(round(bx / RES + OX))]), 2),
          round(float(np.degrees(np.arctan2(inl[1], inl[0]))), 1)]
print("joueur au depart (x, y, sol, cap)", depart)

# ---------------------------------------------------------------- strates des falaises
# Les parois lisses deviennent des bancs de roche : sur les pentes fortes, la hauteur est tiree vers un escalier
# de bancs de 7 m (corniches courtes, ressauts raides), plus un bruit de 8 m qui fait des contreforts et des creux.
# Le pied (sol doux) et le haut (plateau) ne bougent pas : seul le masque de pente agit.
gy_s, gx_s = np.gradient(H, RES)
slope_s = np.degrees(np.arctan(np.hypot(gx_s, gy_s)))
steep = ndi.gaussian_filter(np.clip((slope_s - 42.0) / 18.0, 0, 1), 1.2)
band = 7.0
f_ = H / band
fr_ = f_ - np.floor(f_)
stair = (np.floor(f_) + np.clip((fr_ - 0.55) / 0.45, 0, 1) ** 1.6) * band
bumps = ndi.gaussian_filter(rng.standard_normal(H.shape), 4.0)
bumps *= 1.0 / (bumps.std() + 1e-9)
H_new = H + steep * (0.6 * (stair - H) + 1.3 * bumps)
keep = (H < 1.5)                                   # rien sous la mer ni sur la greve
H = np.where(keep, H, H_new).astype(H.dtype)
print("strates : %.1f %% des sommets touches" % (100.0 * float((steep > 0.05).mean())))

# ---------------------------------------------------------------- terrasses des arbres geants (8 dec.)
# Les fromagers geants (pixels du plan v1, meme liste que gen_depart.GIANTS qui la relit dans depart_zone.json) ont des
# racines de 8 a 9 m de rayon : sur une pente de 20 deg le cote aval flottait a plus d un metre (enfonce_arbres plafonne
# a 2,2 m). Sol aplani a la hauteur du pied sur 10 m, fondu doux jusqu a 22 m.
GIANTS_PLAN = [(375, 617), (456, 885), (617, 563), (993, 510), (1073, 671), (1234, 966), (1422, 750), (1583, 563), (765, 970)]
R_FLAT, R_BLEND = 10.0, 22.0
for u, v in GIANTS_PLAN:
    gx, gy = ((np.array([u, v], np.float64) - mouth_d) / PPMW) @ R.T + mouth_w
    gi, gj = gx / RES + OX, gy / RES + OY
    i0, i1 = int(max(0, gi - R_BLEND / RES - 2)), int(min(H.shape[1], gi + R_BLEND / RES + 3))
    j0, j1 = int(max(0, gj - R_BLEND / RES - 2)), int(min(H.shape[0], gj + R_BLEND / RES + 3))
    jl, il = np.mgrid[j0:j1, i0:i1]
    d = np.hypot((il - gi) * RES, (jl - gj) * RES)
    h0 = float(ndi.map_coordinates(H, [[gj], [gi]], order=1, mode="nearest")[0])
    w = 1.0 - np.clip((d - R_FLAT) / (R_BLEND - R_FLAT), 0.0, 1.0)
    w = w * w * (3.0 - 2.0 * w)
    H[j0:j1, i0:i1] = (H[j0:j1, i0:i1] * (1.0 - w) + h0 * w).astype(H.dtype)
print("terrasses des geants : %d" % len(GIANTS_PLAN))

# ---------------------------------------------------------------- sorties
print("hauteurs : min %.1f m, max %.1f m" % (H.min(), H.max()))
# zone de depart pour l'habillage (gen_depart.py) : hauteurs et classes du plan sur la grille du monde
pcw = np.full(H.shape, 255, np.uint8)
pcw[inside_d] = pcode[np.clip(np.round(cv[inside_d]), 0, PH - 1).astype(int), np.clip(np.round(cu[inside_d]), 0, PW - 1).astype(int)]
np.savez_compressed(os.path.join(D, "depart_zone.npz"), H=H.astype(np.float32), classes=pcw, wd=wd.astype(np.float16))
json.dump({"codes": codes, "mouth_d": mouth_d.tolist(), "mouth_w": mouth_w.tolist(), "theta_deg": -38.5, "ppmw": PPMW,
           "u0": U0, "v0": V0, "ox": OX, "oy": OY, "res": RES, "nx": NX, "ny": NY, "cliff_v": cliff_v.tolist(),
           "plat": PLAT, "pool_level": pool_level, "geants_plan": GIANTS_PLAN}, open(os.path.join(D, "depart_zone.json"), "w", encoding="utf-8"))
h16 = np.clip(np.round(32768 + H * 100.0 * 128.0 / ZSCALE), 0, 65535).astype("<u2")
h16.tofile(os.path.join(D, "ile_heightmap.r16"))
meta = {"nx": NX, "ny": NY, "quads_par_section": 127, "sections_par_composant": 2, "composants": [NCX, NCY],
        "echelle_cm": [RES * 100.0, RES * 100.0, ZSCALE], "position_cm": [-OX * RES * 100.0, -OY * RES * 100.0, 0.0],
        "niveau_fleuve_m": 0.0, "lacs": lakes, "reperes": marks, "bassin_cascade_niveau_m": pool_level,
        "echelle_ile": ECH, "echelle_depart": SD, "pas_m": RES, "depart_joueur": depart,
        "taille_m": [round(float((NX - 1) * RES), 1), round(float((NY - 1) * RES), 1)]}
json.dump(meta, open(os.path.join(D, "ile_meta.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)

# ---------------------------------------------------------------- couleurs des biomes pour la matiere d'ebauche (4096 x 2048)
BIO = {"eau": (70, 62, 45), "bord": (196, 178, 135), "foret": (34, 66, 26), "berge": (196, 178, 135), "plage": (205, 188, 145),
       "inondee": (40, 74, 58), "marais": (34, 42, 26), "militaire": (96, 86, 72), "plantation": (98, 124, 52), "mine": (152, 88, 46),
       "tepui_plateau": (72, 98, 52), "tepui_gris": (122, 117, 106), "oasis": (84, 156, 84), "bassin": (70, 62, 45), "lagune": (70, 62, 45),
       "lagune_prof": (70, 62, 45), "lac_noir": (40, 36, 30), "riviere": (70, 62, 45), "tepui_falaise": (92, 87, 80)}
bio_lut = np.array([BIO[n] for n in CLASSES], np.float32)
TW, TH_ = 4096, 2048
ty, tx = np.mgrid[0:TH_, 0:TW].astype(np.float32)
gwx = (tx / (TW - 1) * (NX - 1) - OX) * RES
gwy = (ty / (TH_ - 1) * (NY - 1) - OY) * RES
vx, vy = world_to_v4(gwx, gwy)
ci = np.clip(np.round(vy - FY0), 0, FH - 1).astype(int), np.clip(np.round(vx - FX0), 0, FW - 1).astype(int)
cls_t = cls[ci]
bio = bio_lut[cls_t]
Ht = ndi.map_coordinates(H, [ty / (TH_ - 1) * (NY - 1), tx / (TW - 1) * (NX - 1)], order=1)
# bord de mer : sable jusqu'a 2,2 m sur les classes de terre ordinaires
sandy = (Ht < 2.2) & np.isin(cls_t, [C["foret"], C["bord"], C["berge"], C["plage"], C["eau"]])
bio[sandy] = BIO["plage"]
# zone de depart : classes du plan detaille
PB = {"fleuve": (70, 62, 45), "claire": (150, 138, 105), "sable": (205, 188, 145), "palmiers": (92, 118, 46), "clairiere": (96, 128, 58),
      "inondee": (40, 74, 58), "falaise": (92, 87, 80), "falaise2": (92, 87, 80), "bassin": (70, 62, 45), "ruisseau": (70, 62, 45),
      "plateau": (40, 72, 30), "foret": (30, 60, 24)}
qt = np.stack([gwx - mouth_w[0], gwy - mouth_w[1]], -1) @ Rinv.T * PPMW + mouth_d
cut, cvt = qt[..., 0] - U0, qt[..., 1] - V0
in_t = (cut >= 0) & (cut <= PW - 1) & (cvt >= 0) & (cvt <= PH - 1)
wdt = smoothstep(0, 60, np.minimum(cut, PW - 1 - cut) / PPMW) * smoothstep(0, 60, cvt / PPMW) * in_t
pc_t = pcode[np.clip(np.round(cvt), 0, PH - 1).astype(int), np.clip(np.round(cut), 0, PW - 1).astype(int)]
pb_lut = np.array([PB[inv[i]] for i in range(len(inv))], np.float32)
pbio = pb_lut[pc_t]
pbio[(Ht < 2.2) & (Ht > -3) & np.isin(pc_t, [codes["foret"], codes["palmiers"], codes["fleuve"], codes["claire"]])] = PB["sable"]
bio = bio * (1 - wdt[..., None]) + pbio * wdt[..., None]
bio = ndi.gaussian_filter(bio, (1.2, 1.2, 0))
Image.fromarray(np.clip(bio, 0, 255).astype(np.uint8)).save(os.path.join(D, "ile_biomes.png"))

# apercu : ombrage + eau, reduit
s = 3
Hs = H[::s, ::s]
gy_, gx_ = np.gradient(Hs, s * RES)
light = np.clip(0.55 + (-gx_ * 0.6 - gy_ * 0.6) / np.sqrt(1 + gx_ ** 2 + gy_ ** 2) * 0.9, 0, 1)
hn = np.clip(Hs / 320.0, 0, 1)
col = np.stack([0.30 + 0.55 * hn, 0.45 + 0.35 * hn, 0.22 + 0.45 * hn], -1)
sandm = (Hs > 0) & (Hs < 2.2)
col[sandm] = [0.80, 0.74, 0.55]
img = col * light[..., None]
wat = Hs <= 0
img[wat] = np.array([0.16, 0.36, 0.42]) * (1 + np.clip(Hs[wat] / 8, -0.6, 0))[:, None]
Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8)).save(os.path.join(D, "apercu_relief.png"))
# controle : cote de la carte v4 (rouge) sur le relief
jj3, ii3 = np.mgrid[0:NY:s, 0:NX:s].astype(np.float32)
mx3, my3 = world_to_v4((ii3 - OX) * RES, (jj3 - OY) * RES)
L3 = ndi.map_coordinates(land.astype(np.float32), [np.clip(my3 - FY0, 0, FH - 1), np.clip(mx3 - FX0, 0, FW - 1)], order=0) > 0.5
edge = L3 & ~ndi.binary_erosion(L3)
img2 = img.copy()
img2[edge] = [1.0, 0.1, 0.1]
Image.fromarray((np.clip(img2, 0, 1) * 255).astype(np.uint8)).save(os.path.join(D, "controle_cote.png"))
# zoom sur le depart
cxw, cyw = marks["clairiere"][0], marks["clairiere"][1]
i0, j0 = int((cxw - 450 * SD) / RES + OX), int((cyw - 380 * SD) / RES + OY)
Z = ndi.zoom(H[j0:j0 + int(760 * SD / RES), i0:i0 + int(900 * SD / RES)], RES / SD, order=1)     # 1 px = SD m
gy_, gx_ = np.gradient(Z, SD)
light = np.clip(0.55 + (-gx_ * 0.7 - gy_ * 0.7) / np.sqrt(1 + gx_ ** 2 + gy_ ** 2) * 0.9, 0, 1)
hn = np.clip(Z / 50.0, 0, 1)
col = np.stack([0.30 + 0.45 * hn, 0.45 + 0.30 * hn, 0.22 + 0.35 * hn], -1)
col[(Z > 0) & (Z < 2.2)] = [0.80, 0.74, 0.55]
img = col * light[..., None]
w2 = Z <= 0
img[w2] = np.array([0.16, 0.36, 0.42])
Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8)).save(os.path.join(D, "apercu_depart.png"))
print("ok")
