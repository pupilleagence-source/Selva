"""Eau de la zone de depart : ruban de la cascade (du ruisseau du plateau jusqu'au bassin) et ruban du ruisseau
(du bassin a l'embouchure). Lit depart_zone.npz / .json, depart_points.json et ile_meta.json ; ecrit depart_eau.json
(sommets en cm, triangles, UV, couleurs, normales) que build_depart.py transforme en maillages.
Usage : python -I Tools/Ile/gen_eau.py"""
import json
import math
import os

import numpy as np
from scipy import ndimage as ndi

D = os.path.dirname(os.path.abspath(__file__))
z = np.load(os.path.join(D, "depart_zone.npz"))
M = json.load(open(os.path.join(D, "depart_zone.json"), encoding="utf-8"))
P = json.load(open(os.path.join(D, "depart_points.json"), encoding="utf-8"))
META = json.load(open(os.path.join(D, "ile_meta.json"), encoding="utf-8"))
H = z["H"].astype(np.float32)
RES, OX, OY = M["res"], M["ox"], M["oy"]
POOL = META["bassin_cascade_niveau_m"]
BASSIN = np.array(META["reperes"]["bassin"][:2])


def hgt(x, y):
    x = np.atleast_1d(np.asarray(x, np.float64))
    y = np.atleast_1d(np.asarray(y, np.float64))
    return ndi.map_coordinates(H, [y / RES + OY, x / RES + OX], order=1, mode="nearest")


def smooth_line(pts, step, passes=3):
    """Ligne reechantillonnee tous les 'step' m puis lissee (moyenne glissante)."""
    pts = np.asarray(pts, np.float64)
    seg = np.hypot(*np.diff(pts[:, :2], axis=0).T)
    s = np.concatenate([[0], np.cumsum(seg)])
    t = np.arange(0, s[-1] + 1e-6, step)
    out = np.stack([np.interp(t, s, pts[:, k]) for k in range(pts.shape[1])], 1)
    for _ in range(passes):
        out[1:-1, :2] = (out[:-2, :2] + 2 * out[1:-1, :2] + out[2:, :2]) / 4
    return out


def ribbon(center, half_w, zfun, alpha, uvx, along_scale):
    """center (n,2) m ; half_w (n,) m ; zfun(x, y, i) -> z m ; renvoie le dictionnaire du maillage."""
    n = len(center)
    d = np.gradient(center, axis=0)
    d /= np.linalg.norm(d, axis=1, keepdims=True) + 1e-9
    side = np.stack([-d[:, 1], d[:, 0]], 1)
    V, UV, C, N = [], [], [], []
    along = 0.0
    prev = None
    for i in range(n):
        zc = zfun(center[i, 0], center[i, 1], i)
        c3 = np.array([center[i, 0], center[i, 1], zc])
        if prev is not None:
            along += float(np.linalg.norm(c3 - prev))
        prev = c3
        for sgn in (-1.0, 1.0):
            p = center[i] + side[i] * sgn * half_w[i]
            V.append([p[0] * 100, p[1] * 100, zc * 100])
            UV.append([uvx(i, sgn), along / along_scale])
            C.append([1.0, 1.0, 1.0, float(alpha[i])])
    V = np.array(V)
    # normales : perpendiculaires au ruban (vers le haut)
    for i in range(n):
        a = V[min(2 * i + 2, 2 * n - 2)] - V[max(2 * i - 2, 0)]
        b = V[2 * i + 1] - V[2 * i]
        nn = np.cross(b, a)
        if nn[2] < 0:
            nn = -nn
        nn /= np.linalg.norm(nn) + 1e-9
        N += [nn.tolist(), nn.tolist()]
    T = []
    for i in range(n - 1):
        a, b, c, e = 2 * i, 2 * i + 1, 2 * i + 2, 2 * i + 3
        # sens tel que la face regarde vers le haut (normale +Z en repere main gauche d'Unreal)
        T += [a, c, b, b, c, e]
    return {"vertices": np.round(V, 1).tolist(), "triangles": T, "uvs": np.round(UV, 4).tolist(),
            "colors": np.round(C, 3).tolist(), "normals": np.round(N, 4).tolist()}


rs = np.array(P["ruisseau"], np.float64)
rs[:, :3] /= 100.0
_gy, _gx = np.gradient(H, RES)
_slope = np.degrees(np.arctan(np.hypot(_gx, _gy)))
_sl = ndi.map_coordinates(ndi.maximum_filter(_slope, 3), [rs[:, 1] / RES + OY, rs[:, 0] / RES + OX], order=0, mode="nearest")
up = rs[(rs[:, 2] > POOL + 3) & (_sl < 30.0)]      # ruisseau du plateau (pas un point tombe sur la paroi de la baie)
low = rs[rs[:, 2] <= POOL + 3]          # ruisseau du bas
_ax = (up[np.argmin(up[:, 2]), :2] - BASSIN)
low = low[((low[:, :2] - BASSIN) @ _ax) / (np.linalg.norm(_ax) + 1e-9) < 15.0]    # rien dans la baie du cirque
up = up[np.argsort(-up[:, 2])]

# ------------------------------------------------------------------ cascade : plateau -> bord -> bassin
lip = up[-1, :2]
fall = [up[k, :2] for k in range(len(up))]
dirv = BASSIN - lip
L = np.linalg.norm(dirv)
# les points du ruisseau sont espaces de ~20 m : on avance du dernier jusqu'au bord de la levre (pente > 35 degres)
_st = dirv / L
for _k in range(80):
    _q = lip + _st * 0.5
    if float(ndi.map_coordinates(_slope, [[_q[1] / RES + OY], [_q[0] / RES + OX]], order=1)[0]) > 35.0:
        break
    lip = _q
fall.append(lip.copy())
dirv = BASSIN - lip
L = np.linalg.norm(dirv)
# depuis la baie du cirque (8 dec.), la chute tombe dans le bassin au pied de la paroi : le pied est a ~16 m de la levre
# (gradins de gen_paroi.py compris). Le ruban ne couvre plus que le ruisseau du plateau jusqu'a la levre ; l'eau de la
# chute elle-meme (filets, voiles) vient de gen_paroi.py (depart_chute.json), qui connait la forme de la paroi.
REACH = 16.0
foot_xy = lip + dirv / L * REACH
fall = smooth_line(np.array(fall), 1.0, passes=2)
n = len(fall)
half = np.full(n, 3.2)
s_lip = np.argmin(np.hypot(*(fall - lip).T))
half[s_lip:] = np.linspace(3.4, 6.5, n - s_lip)            # s'elargit en tombant
across = np.stack([-(np.gradient(fall, axis=0))[:, 1], np.gradient(fall, axis=0)[:, 0]], 1)
across /= np.linalg.norm(across, axis=1, keepdims=True) + 1e-9
fwd = np.gradient(fall, axis=0)
fwd /= np.linalg.norm(fwd, axis=1, keepdims=True) + 1e-9


def zfall(x, y, i):
    """Le ruban passe au-dessus du point le plus haut de la paroi sur toute sa largeur (et un peu en amont)."""
    best = -1e9
    for lat in (-1, -0.5, 0, 0.5, 1):
        for ahead in (0.0, 0.8, 1.6):
            q = np.array([x, y]) + across[i] * lat * half[i] + fwd[i] * ahead
            best = max(best, float(hgt(q[0], q[1])[0]))
    zz = best + (0.25 if i < s_lip else 0.45)
    return max(zz, POOL + 0.06)


alpha = np.ones(n)
alpha[:4] = np.linspace(0, 1, 4)                      # sort du sol du plateau
cas = ribbon(fall, half, zfall, alpha, lambda i, s: 0.5 + 0.5 * s, 400.0)

# ------------------------------------------------------------------ ruisseau : bassin -> embouchure
low = low[np.argsort(np.hypot(low[:, 0] - BASSIN[0], low[:, 1] - BASSIN[1]))]
# on part du bord du bassin, en suivant l'ordre le long du cours
o = [0]
rest = list(range(1, len(low)))
while rest:
    last = low[o[-1], :2]
    k = min(rest, key=lambda j: np.hypot(*(low[j, :2] - last)))
    o.append(k)
    rest.remove(k)
low = low[o]
line = smooth_line(low[:, [0, 1, 3]], 2.0, passes=4)
w = np.clip(ndi.uniform_filter1d(line[:, 2], 7), 3.0, 9.0)
c2 = line[:, :2]
zs = hgt(c2[:, 0], c2[:, 1])
# niveau de l'eau : lit + 35 cm, jamais en montee vers l'aval, raccord au fleuve (0 m)
lvl = zs + 0.35
for i in range(1, len(lvl)):
    lvl[i] = min(lvl[i], lvl[i - 1])
lvl = np.maximum(lvl, 0.02)
lvl[0] = min(lvl[0], POOL - 0.02)
foam = np.clip(1 - np.arange(len(c2)) / 10.0, 0, 1)
al = np.ones(len(c2))
al[-4:] = np.linspace(1, 0.3, 4)
riv = ribbon(c2, w * 0.5 + 0.6, lambda x, y, i: float(lvl[i]), al, lambda i, s: float(foam[i]), 400.0)

# ------------------------------------------------------------------ bassin : grille de 1 m sur les cellules sous le niveau de l'eau, a 34 m du centre
# au plus, ou a 30 m de l'axe centre -> levre (le bassin remonte dans la baie du cirque)
# (la mousse, UV0.x, n'est qu'au pied de la chute ; le trop-plein vers le ruisseau finit en bord droit)
foot_w = foot_xy
_mid = 0.5 * (BASSIN + lip)
_half = 0.5 * np.abs(BASSIN - lip) + 40.0
gx0, gy0 = _mid - _half.max()
NG = int(2 * _half.max()) + 1
gxx, gyy = np.meshgrid(gx0 + np.arange(NG), gy0 + np.arange(NG))
hh = hgt(gxx.ravel(), gyy.ravel()).reshape(NG, NG)
def _dseg(x, y, a, b):
    ab = b - a
    t = np.clip(((x - a[0]) * ab[0] + (y - a[1]) * ab[1]) / (ab @ ab), 0.0, 1.0)
    return np.hypot(x - a[0] - t * ab[0], y - a[1] - t * ab[1])


inside = (hh < POOL + 0.25) & ((np.hypot(gxx - BASSIN[0], gyy - BASSIN[1]) < 34.0) | (_dseg(gxx, gyy, BASSIN, lip) < 30.0))
vid = -np.ones((NG, NG), int)
BV, BUV, BC, BN, BT = [], [], [], [], []
for j in range(NG - 1):
    for i in range(NG - 1):
        if inside[j, i] or inside[j, i + 1] or inside[j + 1, i] or inside[j + 1, i + 1]:
            for (jj, ii) in ((j, i), (j, i + 1), (j + 1, i), (j + 1, i + 1)):
                if vid[jj, ii] < 0:
                    vid[jj, ii] = len(BV)
                    x, y = gxx[jj, ii], gyy[jj, ii]
                    BV.append([x * 100, y * 100, POOL * 100])
                    d = math.hypot(x - foot_w[0], y - foot_w[1])
                    BUV.append([float(np.clip(1 - (d - 3) / 9, 0, 1)), 0.0])
                    BC.append([1.0, 1.0, 1.0, 1.0])
                    BN.append([0.0, 0.0, 1.0])
            a, b, c_, e = vid[j, i], vid[j, i + 1], vid[j + 1, i], vid[j + 1, i + 1]
            BT += [int(a), int(b), int(c_), int(b), int(e), int(c_)]
bas = {"vertices": BV, "triangles": BT, "uvs": BUV, "colors": BC, "normals": BN}
print("bassin : %d sommets, %d triangles" % (len(BV), len(BT) // 3))

# ------------------------------------------------------------------ porche de G1 : pied de la paroi la plus proche du repere
gy, gx = np.gradient(H, RES)
slope = np.degrees(np.arctan(np.hypot(gx, gy)))
P0 = np.array(META["reperes"]["porche_g1"][:2])
best = None
for r in np.arange(1.0, 14.0, 0.5):
    for a in np.radians(np.arange(0, 360, 5)):
        q = P0 + r * np.array([math.cos(a), math.sin(a)])
        if float(ndi.map_coordinates(slope, [[q[1] / RES + OY], [q[0] / RES + OX]], order=1)[0]) > 62:
            best = q
            break
    if best is not None:
        break
# normale de la paroi : moyenne des pentes fortes dans un rayon de 8 m autour du point trouve
nx_, ny_ = 0.0, 0.0
for dx in np.arange(-8, 8.1, 1.0):
    for dy in np.arange(-8, 8.1, 1.0):
        q = best + [dx, dy]
        i, j = q[0] / RES + OX, q[1] / RES + OY
        if float(ndi.map_coordinates(slope, [[j], [i]], order=1)[0]) > 55:
            nx_ -= float(ndi.map_coordinates(gx, [[j], [i]], order=1)[0])
            ny_ -= float(ndi.map_coordinates(gy, [[j], [i]], order=1)[0])
nn = np.array([nx_, ny_]) / (math.hypot(nx_, ny_) + 1e-9)       # vers l'exterieur (descente)
# pied : on recule vers l'exterieur tant que la pente reste forte
foot_p = best.copy()
for _ in range(40):
    if float(ndi.map_coordinates(slope, [[foot_p[1] / RES + OY], [foot_p[0] / RES + OX]], order=1)[0]) < 35:
        break
    foot_p = foot_p + nn * 0.25
porche = {"x_cm": float(foot_p[0] * 100), "y_cm": float(foot_p[1] * 100), "z_cm": float(hgt(*foot_p)[0] * 100),
          "cap": float(math.degrees(math.atan2(nn[1], nn[0])))}
print("porche : pied (%.1f, %.1f, %.1f m), regarde vers %.0f deg" % (foot_p[0], foot_p[1], porche["z_cm"] / 100, porche["cap"]))

# ------------------------------------------------------------------ lianes pendues au rebord des falaises de la zone (haut de paroi, pente < 30 juste au-dessus)
x0, y0, x1, y1 = [v / 100 for v in P["emprise_cm"]]
rng = np.random.default_rng(7)
lianes = []
i0, i1 = int(x0 / RES + OX), int(x1 / RES + OX)
j0, j1 = int(y0 / RES + OY), int(y1 / RES + OY)
for j in range(j0 + 2, j1 - 2):
    for i in range(i0 + 2, i1 - 2):
        if slope[j, i] < 60:
            continue
        ux_, uy_ = -gx[j, i], -gy[j, i]          # vers l'exterieur (descente)
        n_ = math.hypot(ux_, uy_)
        ux_, uy_ = ux_ / n_, uy_ / n_
        ib, jb = int(round(i - ux_ * 1.5)), int(round(j - uy_ * 1.5))   # cellule juste en amont
        if slope[jb, ib] > 35 or rng.random() > 0.55:
            continue
        x, y = (i - OX) * RES + rng.uniform(-0.8, 0.8), (j - OY) * RES + rng.uniform(-0.8, 0.8)
        lianes.append([round(float(x * 100 + ux_ * 80), 1), round(float(y * 100 + uy_ * 80), 1), round(float(H[jb, ib]) * 100, 1), round(float(rng.uniform(0, 360)), 1), round(float(rng.uniform(7, 18)), 2)])
print("lianes de falaise : %d" % len(lianes))

# ------------------------------------------------------------------ eboulis au pied des falaises : gros blocs a moitie enterres, un tous les ~9 m,
# la ou le sol redevient doux juste en aval d'une paroi (casse la jonction lisse paroi / sol, rien de colle sur la paroi elle-meme)
eboulis = []
taken = set()
for j in range(j0 + 3, j1 - 3):
    for i in range(i0 + 3, i1 - 3):
        if not (8 < slope[j, i] < 32):
            continue
        ux_, uy_ = gx[j, i], gy[j, i]            # vers l'amont (montee)
        n_ = math.hypot(ux_, uy_)
        if n_ < 1e-6:
            continue
        ux_, uy_ = ux_ / n_, uy_ / n_
        iu, ju = int(round(i + ux_ * 3)), int(round(j + uy_ * 3))
        if slope[ju, iu] < 58:
            continue
        key = (i // 9, j // 9)
        if key in taken or rng.random() > 0.7:
            continue
        taken.add(key)
        x, y = (i - OX) * RES + rng.uniform(-1.5, 1.5), (j - OY) * RES + rng.uniform(-1.5, 1.5)
        eboulis.append([round(float(x * 100), 1), round(float(y * 100), 1), round(float(hgt(x, y)[0]) * 100, 1),
                        round(float(rng.uniform(0, 360)), 1), round(float(rng.uniform(2.2, 5.5)), 2)])
print("eboulis : %d" % len(eboulis))

# ------------------------------------------------------------------ habillage des parois : pieces de falaise Megascans posees sur la paroi
# Candidats = sommets de pente forte ; tirage espace (11 m en 3D) pour des pieces qui se chevauchent un peu sans s'empiler.
# Chaque piece : position sur la surface, normale horizontale vers l'exterieur, pente locale.
cand = []
for j in range(j0 + 3, j1 - 3):
    for i in range(i0 + 3, i1 - 3):
        if slope[j, i] < 52:
            continue
        cand.append((i, j))
rng.shuffle(cand)
acc = []
pieces = []
for i, j in cand:
    x, y, zz = (i - OX) * RES, (j - OY) * RES, float(H[j, i])
    p3 = np.array([x, y, zz])
    if acc and np.min(np.linalg.norm(np.array(acc) - p3, axis=1)) < 11.0:
        continue
    nx_, ny_ = -gx[j, i], -gy[j, i]          # vers l'exterieur (descente)
    n_ = math.hypot(nx_, ny_)
    if n_ < 1e-6:
        continue
    acc.append(p3)
    pieces.append([round(float(x) * 100, 1), round(float(y) * 100, 1), round(zz * 100, 1), round(float(nx_ / n_), 4), round(float(ny_ / n_), 4), round(float(slope[j, i]), 1),
                   round(float(rng.uniform(0.9, 1.5)), 3), round(float(rng.uniform(-12, 12)), 1)])
print("pieces de falaise : %d" % len(pieces))

# ------------------------------------------------------------------ paroi en gres : grandes falaises Megascans (20 a 55 m) qui couvrent toute la paroi
# Tirage espace de 21 m en 3D sur les pentes de plus de 50 degres. Pour chaque point : sommet local du plateau (ztop)
# et pied local (zbot) dans un rayon de 22 m, pour que les pieces ne depassent pas au-dessus du plateau.
ZMAX = ndi.maximum_filter(H, size=23)
ZMIN = ndi.minimum_filter(H, size=23)
cand = []
for j in range(j0 + 3, j1 - 3):
    for i in range(i0 + 3, i1 - 3):
        if slope[j, i] >= 50:
            cand.append((i, j))
rng.shuffle(cand)
acc = []
gres = []
for i, j in cand:
    x, y, zz = (i - OX) * RES, (j - OY) * RES, float(H[j, i])
    p3 = np.array([x, y, zz])
    if acc and np.min(np.linalg.norm(np.array(acc) - p3, axis=1)) < 21.0:
        continue
    nx_, ny_ = -gx[j, i], -gy[j, i]
    n_ = math.hypot(nx_, ny_)
    if n_ < 1e-6:
        continue
    acc.append(p3)
    gres.append([round(float(x) * 100, 1), round(float(y) * 100, 1), round(zz * 100, 1), round(float(nx_ / n_), 4), round(float(ny_ / n_), 4),
                 round(float(slope[j, i]), 1), round(float(ZMAX[j, i]) * 100, 1), round(float(ZMIN[j, i]) * 100, 1),
                 round(float(rng.random()), 4), round(float(rng.uniform(1.0, 1.35)), 3), round(float(rng.uniform(-10, 10)), 1), int(rng.random() < 0.5)])
print("falaises de gres : %d" % len(gres))

json.dump({"lianes_falaise": lianes, "eboulis": eboulis, "falaise_pieces": pieces, "falaise_gres": gres, "porche": porche, "bassin": bas, "cascade": cas, "ruisseau": riv,
           "cascade_pied_cm": [float(foot_xy[0] * 100), float(foot_xy[1] * 100), float(POOL * 100)],
           "cascade_haut_cm": [float(lip[0] * 100), float(lip[1] * 100), float(hgt(lip[0], lip[1])[0] * 100)]},
          open(os.path.join(D, "depart_eau.json"), "w", encoding="utf-8"))
print("cascade %d sommets, chute de %.1f m sur %.0f m ; ruisseau %d sommets, %.0f m"
      % (len(cas["vertices"]), up[0, 2] - POOL, L, len(riv["vertices"]), np.sum(np.hypot(*np.diff(c2, axis=0).T))))
