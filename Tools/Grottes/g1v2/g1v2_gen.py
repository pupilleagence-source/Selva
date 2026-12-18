# Selva - generateur de la grotte G1 Â« de la berge Â», plan version 2.
#
# Lit le plan (memes points que g1.py, en metres : +X est, +Y nord, porche en (0,0), falaise au sud)
# et sculpte la roche : champ de distance sur une grille de voxels (galeries = rubans le long des
# lignes lissees, salles = taches irregulieres a sol plat et voute, puits, cheminees, siphon),
# bruit pour les parois, puis marching cubes. Sorties dans le dossier donne en argument :
#   g1_roche_<i>_<j>.obj  morceaux de 60 m (coordonnees Unreal en cm, X est, Y = -nord, Z haut)
#   g1_eau_*.obj          surfaces d'eau
#   g1v2_data.json        acteurs a poser (parcours, zones, lampes, reperes, regles)
#   g1v2_dessus.png       vue de dessus du resultat comparee aux lignes du plan
# Relancer : python g1v2_gen.py <dossier>   puis build_g1v2.py dans l'editeur (commandlet).
import json
import math
import os
import sys
import time

import numpy as np
from scipy import ndimage
from scipy.spatial import cKDTree
from skimage import measure

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "out")
os.makedirs(OUT, exist_ok=True)
VS = float(os.environ.get("G1_VOXEL", "0.4"))   # taille du voxel (m)
X0, X1, Y0, Y1, Z0, Z1 = -88.0, 152.0, -34.0, 162.0, -17.0, 46.0
SEED = 7
t0 = time.time()


def log(*a):
    print("[%5.1fs]" % (time.time() - t0), *a, flush=True)


# =====================================================================================
# PLAN (copie de g1.py, version 2 validee)
# =====================================================================================
entry = [(0, -1), (0, 20), (4, 40), (-10, 58), (-14, 75), (-25, 90)]
boyG = [(-25, 90), (-38, 99), (-53, 100)]
toCamp = [(-25, 90), (-20, 105), (-6, 117)]
camp = (5, 125); L1 = (40, 148); code = (93, 50); L2 = (72, 38)
campL1 = [(15, 133), (26, 142), (36, 147)]
stream = [(44, 150), (62, 153), (84, 139), (96, 112), (97, 84), (95, 60)]
siph = [(96, 112), (110, 118), (123, 117), (131, 117)]
codeL2 = [(86, 45), (76, 39)]
R = [(66, 36), (50, 28), (32, 38), (22, 52), (42, 62), (44, 80), (24, 88), (6, 78), (-10, 58), (-32, 56), (-52, 44), (-40, 24), (-50, 8), (-51, -3)]
B1 = [(22, 52), (28, 70), (24, 88)]
B2 = [(-32, 56), (-29, 38), (-40, 24)]
mine = [(50, 28), (36, 19), (20, 23), (10, 31)]
cliff = [(X0 - 2, 0), (-66, -2), (-58, -9), (-46, -9), (-40, -1), (-20, 1), (-5, -1), (5, -1), (30, 2), (70, -1), (110, 2), (X1 + 2, 0)]
WATER_FLOOD = -10.9          # niveau de l'eau du siphon et de la salle noyee
WELL_AT = (-10.0, 58.0)      # croisement de la remontee au-dessus de la galerie d'entree


# =====================================================================================
# Outils de lignes
# =====================================================================================
def catmull(pts, step=0.25):
    """Ligne lissee (Catmull-Rom centripete) passant par les points, echantillonnee tous les ~step m."""
    P = [np.array(p, float) for p in pts]
    P = [2 * P[0] - P[1]] + P + [2 * P[-1] - P[-2]]
    out = []
    for i in range(1, len(P) - 2):
        p0, p1, p2, p3 = P[i - 1], P[i], P[i + 1], P[i + 2]

        def tj(ti, a, b):
            return ti + max(np.linalg.norm(b - a), 1e-6) ** 0.5
        t0_ = 0.0; t1 = tj(t0_, p0, p1); t2 = tj(t1, p1, p2); t3 = tj(t2, p2, p3)
        n = max(int(np.linalg.norm(p2 - p1) / step), 2)
        for t in np.linspace(t1, t2, n, endpoint=False):
            a1 = (t1 - t) / (t1 - t0_) * p0 + (t - t0_) / (t1 - t0_) * p1
            a2 = (t2 - t) / (t2 - t1) * p1 + (t - t1) / (t2 - t1) * p2
            a3 = (t3 - t) / (t3 - t2) * p2 + (t - t2) / (t3 - t2) * p3
            b1 = (t2 - t) / (t2 - t0_) * a1 + (t - t0_) / (t2 - t0_) * a2
            b2 = (t3 - t) / (t3 - t1) * a2 + (t - t1) / (t3 - t1) * a3
            out.append((t2 - t) / (t2 - t1) * b1 + (t - t1) / (t2 - t1) * b2)
    out.append(P[-2])
    return np.array(out)


def arclen(xy):
    d = np.r_[0.0, np.cumsum(np.hypot(*np.diff(xy, axis=0).T))]
    return d


def plen(pts):
    return sum(math.hypot(pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1]) for i in range(len(pts) - 1))


class Path(object):
    def __init__(self, name, pts, zfun, w, h, amp, tag=None):
        self.name = name
        self.xy = catmull(pts)
        self.s = arclen(self.xy)
        self.L = self.s[-1]
        self.z = np.array([zfun(si, self.L) for si in self.s])
        self.r = np.full(len(self.s), w / 2.0)
        self.h = h
        self.amp = amp
        self.tag = tag

    def at(self, p):
        i = int(np.argmin(np.hypot(self.xy[:, 0] - p[0], self.xy[:, 1] - p[1])))
        return i

    def zat(self, p):
        return float(self.z[self.at(p)])


def lin(z0, z1, flat0=0.0):
    def f(s, L):
        if s <= flat0:
            return z0
        return z0 + (z1 - z0) * (s - flat0) / max(L - flat0, 1e-6)
    return f


def lin_ends(z0, z1, flat=3.5):
    """Pente entre deux paliers : le boyau arrive a plat dans la galerie qu'il rejoint."""
    def f(s, L):
        u = np.clip((s - flat) / max(L - 2 * flat, 1e-6), 0.0, 1.0)
        return z0 + (z1 - z0) * u
    return f


def const(z):
    return lambda s, L: z


# =====================================================================================
# Galeries, avec les altitudes de la coupe du plan
# =====================================================================================
P = {}
P["entree"] = Path("entree", entry, lin(0.0, -8.0, flat0=21.0), 4.0, 3.8, 0.45)
P["vers_campement"] = Path("vers_campement", toCamp, lin(-8.0, -9.0), 3.6, 3.4, 0.45)
P["boyau_atelier"] = Path("boyau_atelier", boyG, const(-8.0), 1.6, 1.35, 0.12)
P["campement_lianes1"] = Path("campement_lianes1", campL1, lin(-9.0, -10.0), 3.6, 3.4, 0.45)
P["ruisseau"] = Path("ruisseau", [L1] + stream + [code], lin(-10.0, -12.0), 4.0, 3.8, 0.45)
P["code_lianes2"] = Path("code_lianes2", [code] + codeL2 + [L2], const(-12.0), 3.6, 3.4, 0.45)
P["remontee"] = Path("remontee", [L2] + R, lin(-12.0, 26.0), 3.6, 3.4, 0.45)
# la remontee finit a plat sur la terrasse : la pente s'arrete au dernier coude (-50, 8) comme dans la coupe
rem = P["remontee"]
i_end = rem.at((-50, 8))
s_end = rem.s[i_end]
FLAT0 = 13.0   # a plat tant qu'on est dans la salle des lianes 2 (sinon marche au bord de la salle)
rem.z = np.clip(-12.0 + 38.0 * (rem.s - FLAT0) / (s_end - FLAT0), -12.0, 26.0)
# elargie autour du puits pour garder une corniche de chaque cote du trou
i_w = rem.at(WELL_AT)
dw = np.abs(rem.s - rem.s[i_w])
rem.r = np.maximum(rem.r, 1.8 + 2.7 * np.clip(1.0 - (dw - 3.0) / 6.0, 0.0, 1.0))
z_siph0 = P["ruisseau"].zat((96, 112))


def siph_z(s, L):
    a = 0.5 * L
    if s < a:
        return z_siph0 + (-14.0 - z_siph0) * s / a
    return -14.0 + (-11.6 + 14.0) * (s - a) / (L - a)


P["siphon"] = Path("siphon", siph, siph_z, 3.0, 2.4, 0.15)
P["boyau_1"] = Path("boyau_1", B1, lin_ends(rem.zat(B1[0]), rem.zat(B1[-1])), 1.6, 1.35, 0.12)
P["boyau_2"] = Path("boyau_2", B2, lin_ends(rem.zat(B2[0]), rem.zat(B2[-1])), 1.6, 1.35, 0.12)
P["galerie_laterale"] = Path("galerie_laterale", mine, const(rem.zat(mine[0])), 3.0, 2.8, 0.35)
P["gueule_porche"] = Path("gueule_porche", [(0, -7), (0, 5)], const(0.0), 9.0, 6.0, 0.6)

# salles : (centre, rayon, rx, ry, sol, hauteur au bord, hauteur au centre, graine)
ROOMS = {
    "porche": ((0, 10), 8.5, 1.0, 1.15, 0.0, 4.0, 7.0, 1),
    "atelier": ((-59, 101), 6.5, 1.0, 1.0, -8.0, 3.0, 4.5, 2),
    "campement": (camp, 13.5, 1.1, 0.95, -9.0, 4.5, 8.5, 3),
    "lianes_1": (L1, 7.5, 1.0, 1.0, -10.0, 5.0, 10.0, 5),
    "code": (code, 11.5, 1.0, 1.0, -12.0, 4.0, 7.0, 6),
    "lianes_2": (L2, 7.5, 1.0, 1.0, -12.0, 5.0, 9.0, 7),
    "salle_noyee": ((131, 117), 8.5, 1.0, 1.0, -11.6, 2.8, 4.2, 8),
    "terrasse": ((-52, -7.5), 6.0, 1.3, 0.8, 26.0, 3.5, 5.5, 9),
}
ROOM_AMP = 0.7

# puits : decale sur le cote de la remontee qui est au-dessus de la galerie d'entree
tx, ty = np.gradient(rem.xy[:, 0])[i_w], np.gradient(rem.xy[:, 1])[i_w]
nrm = np.array([-ty, tx]) / math.hypot(tx, ty)
ent = P["entree"]
best = None
for sd in (1, -1):
    c = rem.xy[i_w] + sd * 2.6 * nrm
    d = np.min(np.hypot(ent.xy[:, 0] - c[0], ent.xy[:, 1] - c[1]))
    if best is None or d < best[0]:
        best = (d, c)
WELL = (float(best[1][0]), float(best[1][1]))
WELL_LO = ent.zat(WELL) + 2.5
WELL_HI = rem.zat(WELL) + 0.4
CYL = [("puits", WELL, 1.25, WELL_LO, WELL_HI, 0.25),
       ("cheminee_lianes_1", L1, 1.8, -10.0 + 7.0, Z1 + 2, 0.6),
       ("cheminee_lianes_2", L2, 1.5, -12.0 + 6.0, Z1 + 2, 0.6)]

# =====================================================================================
# Grille, bruit
# =====================================================================================
xs = np.arange(X0, X1 + 1e-6, VS).astype(np.float32)
ys = np.arange(Y0, Y1 + 1e-6, VS).astype(np.float32)
zs = np.arange(Z0, Z1 + 1e-6, VS).astype(np.float32)
NX, NY, NZ = len(xs), len(ys), len(zs)
log("grille", NX, NY, NZ, "=", NX * NY * NZ / 1e6, "M voxels")
rng = np.random.default_rng(SEED)


def octave(sx, sz):
    g = rng.standard_normal((int(NX * VS / sx) + 4, int(NY * VS / sx) + 4, int(NZ * VS / sz) + 4)).astype(np.float32)
    z = ndimage.zoom(g, (sx / VS, sx / VS, sz / VS), order=3, output=np.float32, prefilter=False)
    return z[:NX, :NY, :NZ]


NOISE = 0.6 * octave(2.6, 4.5) + 0.3 * octave(1.1, 1.6) + 0.1 * octave(0.5, 0.5)
NOISE /= NOISE.std() * 2.2
log("bruit ok")

F = np.full((NX, NY, NZ), 30.0, np.float32)     # distance (>0 roche, <0 vide)
AMP = np.zeros((NX, NY, NZ), np.float32)        # amplitude du bruit de la forme gagnante
KSM = 0.6


def idx(lo, hi, arr, a0):
    i0 = max(int(math.floor((lo - a0) / VS)), 0)
    i1 = min(int(math.ceil((hi - a0) / VS)) + 1, len(arr))
    return i0, i1


def merge(sl, d, ampw):
    cur = F[sl]
    h = np.clip(0.5 + 0.5 * (cur - d) / KSM, 0.0, 1.0)
    new = cur * (1 - h) + d * h - KSM * h * (1 - h)
    win = d < cur
    AMP[sl] = np.where(win, ampw, AMP[sl])
    F[sl] = new


def floor_weight(v):
    return 0.12 + 0.88 * np.clip((v - 0.15) / 1.0, 0.0, 1.0)


def add_path(p):
    m = p.r.max() + 1.5
    i0, i1 = idx(p.xy[:, 0].min() - m, p.xy[:, 0].max() + m, xs, X0)
    j0, j1 = idx(p.xy[:, 1].min() - m, p.xy[:, 1].max() + m, ys, Y0)
    k0, k1 = idx(p.z.min() - 1.5, p.z.max() + p.h + 1.5, zs, Z0)
    gx, gy = np.meshgrid(xs[i0:i1], ys[j0:j1], indexing="ij")
    tree = cKDTree(p.xy)
    dd, ii = tree.query(np.c_[gx.ravel(), gy.ravel()])
    dxy = dd.reshape(gx.shape)[:, :, None].astype(np.float32)
    # altitude du sol : celle du point le plus proche de la ligne, lissee (sinon, dans les coudes en pente,
    # le point le plus proche saute d'un bras du coude a l'autre et fait une marche)
    zf2 = ndimage.gaussian_filter(p.z[ii].reshape(gx.shape).astype(np.float32), 1.6 / VS, mode="nearest")
    zf = zf2[:, :, None]
    r = p.r[ii].reshape(gx.shape)[:, :, None].astype(np.float32)
    v = zs[None, None, k0:k1] - zf
    hs = p.h - np.minimum(r * 0.8, p.h * 0.55)
    arch = np.sqrt(dxy ** 2 + ((v - hs) * r / (p.h - hs)) ** 2) - r
    side = np.where(v > hs, arch, dxy - r)
    d = np.maximum(side, -v)
    sl = (slice(i0, i1), slice(j0, j1), slice(k0, k1))
    merge(sl, d, p.amp * floor_weight(v))


def room_shape(c, rad, rx, ry, seed):
    ph = np.random.default_rng(100 + seed).uniform(0, 2 * math.pi, 3)

    def rr(th):
        return rad * (1 + 0.13 * np.sin(3 * th + ph[0]) + 0.08 * np.sin(5 * th + ph[1]) + 0.06 * np.sin(2 * th + ph[2]))
    return rr


def add_room(name):
    c, rad, rx, ry, zf, he, hc, seed = ROOMS[name]
    rr = room_shape(c, rad, rx, ry, seed)
    m = rad * 1.3 * max(rx, ry) + 1.5
    i0, i1 = idx(c[0] - m, c[0] + m, xs, X0)
    j0, j1 = idx(c[1] - m, c[1] + m, ys, Y0)
    k0, k1 = idx(zf - 1.5, zf + hc + 2.0, zs, Z0)
    gx, gy = np.meshgrid(xs[i0:i1], ys[j0:j1], indexing="ij")
    ux, uy = (gx - c[0]) / rx, (gy - c[1]) / ry
    rho = np.hypot(ux, uy)
    th = np.arctan2(uy, ux)
    edge = rr(th)
    dxy = ((rho - edge) * min(rx, ry))[:, :, None]
    q = np.clip(rho / edge, 0.0, 1.0)[:, :, None]
    zc = zf + he + (hc - he) * (1.0 - q ** 2)
    zz = zs[None, None, k0:k1]
    d = np.maximum(np.maximum(dxy, zf - zz), zz - zc).astype(np.float32)
    sl = (slice(i0, i1), slice(j0, j1), slice(k0, k1))
    merge(sl, d, ROOM_AMP * floor_weight(zz - zf))


def add_cyl(name, c, r, zlo, zhi, amp):
    i0, i1 = idx(c[0] - r - 2, c[0] + r + 2, xs, X0)
    j0, j1 = idx(c[1] - r - 2, c[1] + r + 2, ys, Y0)
    k0, k1 = idx(zlo - 1, zhi + 1, zs, Z0)
    gx, gy = np.meshgrid(xs[i0:i1], ys[j0:j1], indexing="ij")
    dxy = (np.hypot(gx - c[0], gy - c[1]) - r)[:, :, None]
    zz = zs[None, None, k0:k1]
    d = np.maximum(np.maximum(dxy, zlo - zz), zz - zhi).astype(np.float32)
    sl = (slice(i0, i1), slice(j0, j1), slice(k0, k1))
    merge(sl, d, np.full(d.shape, amp, np.float32))


# exterieur : air au sud de la falaise, au-dessus du sol de la berge
cl = catmull(cliff, 0.5)
order = np.argsort(cl[:, 0])
cliffY = np.interp(xs, cl[order, 0], cl[order, 1]).astype(np.float32)
groundZ = (-0.25 + 0.02 * np.minimum(ys, 0.0)).astype(np.float32)
d_out = np.maximum(ys[None, :, None] - cliffY[:, None, None], groundZ[None, :, None] - zs[None, None, :])
above = zs[None, None, :] - groundZ[None, :, None]
F[:] = np.minimum(F, d_out)
AMP[:] = np.where(above < 1.2, 0.2, 1.0)
del d_out, above
log("exterieur ok")

for name, p in P.items():
    add_path(p)
for name in ROOMS:
    add_room(name)
for c_ in CYL:
    add_cyl(*c_)
log("formes ok")

F += AMP * NOISE
del AMP
# --- concretions : stalactites (plafonds des salles et des galeries) et stalagmites (bords des salles) ---
crng = np.random.default_rng(SEED + 11)


def col_floor_ceiling(x, y, zhint):
    """Sol et plafond reels dans la colonne (x, y) autour de zhint (m)."""
    i = int(round((x - X0) / VS)); j = int(round((y - Y0) / VS))
    if not (0 < i < NX - 1 and 0 < j < NY - 1):
        return None
    col = F[i, j, :]
    k = int(round((zhint - Z0) / VS))
    if not (0 < k < NZ - 1) or col[k] >= 0:
        return None
    k0 = k
    while k0 > 0 and col[k0 - 1] < 0:
        k0 -= 1
    k1 = k
    while k1 < NZ - 1 and col[k1 + 1] < 0:
        k1 += 1
    return Z0 + k0 * VS, Z0 + (k1 + 1) * VS


def add_cone(x, y, z_base, z_tip, rb):
    """Cone de roche vertical : base en z_base (dans la roche), pointe en z_tip."""
    lo, hi = min(z_base, z_tip), max(z_base, z_tip)
    i0, i1 = idx(x - rb - 0.5, x + rb + 0.5, xs, X0)
    j0, j1 = idx(y - rb - 0.5, y + rb + 0.5, ys, Y0)
    k0, k1 = idx(lo - 0.5, hi + 0.5, zs, Z0)
    gx, gy = np.meshgrid(xs[i0:i1], ys[j0:j1], indexing="ij")
    dxy = np.hypot(gx - x, gy - y)[:, :, None]
    zz = zs[None, None, k0:k1]
    L = abs(z_base - z_tip)
    t = np.clip((zz - z_tip) / (z_base - z_tip), 0.0, 1.0)      # 0 a la pointe, 1 a la base
    d = np.maximum(dxy - rb * t ** 0.8, np.where(z_base > z_tip, z_tip - zz, zz - z_tip))
    sl = (slice(i0, i1), slice(j0, j1), slice(k0, k1))
    F[sl] = np.maximum(F[sl], -d.astype(np.float32))


_pxy = np.vstack([p.xy for p in P.values()])
_pr = np.concatenate([p.r for p in P.values()])
_ptree = cKDTree(_pxy)


def near_path(x, y, margin):
    """Vrai si (x, y) est dans le couloir de marche d'une galerie (+ marge)."""
    for i in _ptree.query_ball_point((x, y), 6.5):
        if math.hypot(_pxy[i][0] - x, _pxy[i][1] - y) < _pr[i] + margin:
            return True
    return False


CONCRETIONS = {"stalactites": 0, "stalagmites": 0}
for name, (c, rad, rx, ry, zf, he, hc, seed) in ROOMS.items():
    if name in ("porche", "terrasse"):
        n_up, n_dn = 6, 0
    else:
        n_up, n_dn = int(rad * 3.2), int(rad * 0.9)
    rr = room_shape(c, rad, rx, ry, seed)
    for _ in range(n_up):
        th = crng.uniform(0, 2 * math.pi); q = crng.uniform(0.15, 0.85)
        x = c[0] + math.cos(th) * float(rr(th)) * q * rx; y = c[1] + math.sin(th) * float(rr(th)) * q * ry
        fc = col_floor_ceiling(x, y, zf + 1.2)
        if not fc:
            continue
        free = fc[1] - fc[0]
        L = min(crng.uniform(0.5, 2.6), free - 2.3)
        if L < 0.3:
            continue
        add_cone(x, y, fc[1] + 0.4, fc[1] - L, crng.uniform(0.15, 0.45))
        CONCRETIONS["stalactites"] += 1
    for _ in range(n_dn):
        th = crng.uniform(0, 2 * math.pi); q = crng.uniform(0.72, 0.92)
        x = c[0] + math.cos(th) * float(rr(th)) * q * rx; y = c[1] + math.sin(th) * float(rr(th)) * q * ry
        if near_path(x, y, 0.8) or math.dist((x, y), WELL) < 4.0:
            continue
        fc = col_floor_ceiling(x, y, zf + 1.2)
        if not fc:
            continue
        add_cone(x, y, fc[0] - 0.3, fc[0] + crng.uniform(0.4, 1.6), crng.uniform(0.2, 0.5))
        CONCRETIONS["stalagmites"] += 1
for p in P.values():
    if p.h < 2.5 or p.name in ("gueule_porche", "siphon"):
        continue
    for s_ in np.arange(4.0, p.L - 4.0, 2.2):
        if crng.random() > 0.55:
            continue
        k = int(np.searchsorted(p.s, s_))
        t_ = np.gradient(p.xy, axis=0)[k]; t_ = t_ / np.linalg.norm(t_)
        nrm_ = np.array([-t_[1], t_[0]])
        off = crng.uniform(-0.75, 0.75) * p.r[k]
        x, y = p.xy[k] + nrm_ * off
        fc = col_floor_ceiling(x, y, p.z[k] + 1.0)
        if not fc:
            continue
        free = fc[1] - fc[0]
        L = min(crng.uniform(0.25, 1.1), free - 2.4)
        if L < 0.2:
            continue
        add_cone(x, y, fc[1] + 0.3, fc[1] - L, crng.uniform(0.08, 0.25))
        CONCRETIONS["stalactites"] += 1
log("concretions : %s" % CONCRETIONS)

# bord du domaine : pas de surface sur les faces, sauf le haut des cheminees (ouvertes au ciel)
F[0, :, :] = np.maximum(F[0, :, :], 0.5)
F[-1, :, :] = np.maximum(F[-1, :, :], 0.5)
F[:, -1, :] = np.maximum(F[:, -1, :], 0.5)
F[:, :, 0] = np.maximum(F[:, :, 0], 0.5)

# =====================================================================================
# Controle : tout le vide de la grotte est d'un seul tenant et touche l'exterieur
# =====================================================================================
air = F < 0
lab, nlab = ndimage.label(air)
sizes = np.bincount(lab.ravel())
sizes[0] = 0
main_lab = int(np.argmax(sizes))
lost = int(sizes.sum() - sizes[main_lab])
log("vides : %d morceaux, %d voxels hors du morceau principal (%.1f m3)" % (nlab, lost, lost * VS ** 3))
del lab

# =====================================================================================
# Maillage
# =====================================================================================
verts, faces, normals, _ = measure.marching_cubes(F, level=0.0, spacing=(VS, VS, VS), allow_degenerate=False)
verts += np.array([X0, Y0, Z0], np.float32)
log("maillage : %d sommets, %d triangles" % (len(verts), len(faces)))

TILE = 60.0


def write_obj(path, V, N, Fc, uv=True):
    # OBJ en cm, repere direct (X est, Y nord, Z haut) : l'import d'Unreal retourne Y (nord = -Y dans Unreal).
    # Sens des triangles : la normale geometrique doit suivre la normale donnee (vers le vide).
    e = np.cross(V[Fc[:, 1]] - V[Fc[:, 0]], V[Fc[:, 2]] - V[Fc[:, 0]])
    if (e * N[Fc].mean(axis=1)).sum() < 0:
        Fc = Fc[:, ::-1]
    with open(path, "w") as f:
        f.write("# Selva G1 v2 - genere par g1v2_gen.py\n")
        f.write("".join("v %.1f %.1f %.1f\n" % (v[0] * 100.0, v[1] * 100.0, v[2] * 100.0) for v in V))
        if uv:
            f.write("".join("vt %.4f %.4f\n" % (v[0] / 4.0, v[1] / 4.0 + v[2] / 4.0) for v in V))
        f.write("".join("vn %.4f %.4f %.4f\n" % tuple(n) for n in N))
        Fi = Fc + 1
        if uv:
            f.write("".join("f %d/%d/%d %d/%d/%d %d/%d/%d\n" % (a, a, a, b, b, b, c, c, c) for a, b, c in Fi))
        else:
            f.write("".join("f %d//%d %d//%d %d//%d\n" % (a, a, b, b, c, c) for a, b, c in Fi))


for fn in os.listdir(OUT):
    if fn.endswith(".obj"):
        os.remove(os.path.join(OUT, fn))
cent = verts[faces].mean(axis=1)
ti = np.floor((cent[:, 0] - X0) / TILE).astype(int)
tj = np.floor((cent[:, 1] - Y0) / TILE).astype(int)
chunks = []
for a in range(ti.max() + 1):
    for b in range(tj.max() + 1):
        sel = (ti == a) & (tj == b)
        if sel.sum() == 0:
            continue
        fc = faces[sel]
        used, inv = np.unique(fc.ravel(), return_inverse=True)
        name = "G1_Roche_%d_%d" % (a, b)
        write_obj(os.path.join(OUT, name + ".obj"), verts[used], normals[used], inv.reshape(-1, 3))
        chunks.append(dict(name=name, tris=int(sel.sum())))
log("morceaux :", [(c["name"], c["tris"]) for c in chunks])


# eau : ruban du ruisseau (aux chevilles) et nappe du siphon et de la salle noyee
def ribbon(p, s0, s1, width, dz):
    sel = (p.s >= s0) & (p.s <= s1)
    xy, z = p.xy[sel][::4], p.z[sel][::4]
    t = np.gradient(xy, axis=0)
    t /= np.linalg.norm(t, axis=1)[:, None]
    n = np.c_[-t[:, 1], t[:, 0]]
    V, Fc = [], []
    for k in range(len(xy)):
        for sd in (-1, 1):
            q = xy[k] + sd * n[k] * width / 2.0
            V.append((q[0], q[1], z[k] + dz))
        if k:
            a = 2 * (k - 1)
            Fc += [(a, a + 1, a + 3), (a, a + 3, a + 2)]
    V = np.array(V); Fc = np.array(Fc)
    # sens : normales vers le haut
    e1 = V[Fc[:, 1]] - V[Fc[:, 0]]; e2 = V[Fc[:, 2]] - V[Fc[:, 0]]
    if np.cross(e1, e2)[:, 2].mean() < 0:
        Fc = Fc[:, ::-1]
    return V, Fc


st = P["ruisseau"]
s_a = st.s[st.at(stream[0])]
s_b = st.s[st.at((96, 70))]
Vw, Fw = ribbon(st, s_a, s_b, 3.6, 0.22)
write_obj(os.path.join(OUT, "G1_Eau_ruisseau.obj"), Vw, np.tile([0, 0, 1.0], (len(Vw), 1)), Fw)
xa, xb, ya, yb = 99.0, 141.0, 106.0, 128.0
Vf = np.array([(xa, ya, WATER_FLOOD), (xb, ya, WATER_FLOOD), (xb, yb, WATER_FLOOD), (xa, yb, WATER_FLOOD)])
write_obj(os.path.join(OUT, "G1_Eau_siphon.obj"), Vf, np.tile([0, 0, 1.0], (4, 1)), np.array([(0, 1, 2), (0, 2, 3)]))

# =====================================================================================
# Acteurs
# =====================================================================================
def ue(p, z):
    return [round(p[0] * 100.0, 1), round(-p[1] * 100.0, 1), round(z * 100.0, 1)]


def ue_yaw(dx, dy):
    return round(-math.degrees(math.atan2(dy, dx)), 2)


actors = []


def floor_at(x, y, zhint):
    """Sol reel (premier voxel vide au-dessus de la roche) pres de zhint."""
    i = int(round((x - X0) / VS)); j = int(round((y - Y0) / VS))
    k = int(round((zhint - Z0) / VS))
    col = F[i, j, :]
    for kk in range(max(k - 6, 1), min(k + 8, NZ)):
        if col[kk] < 0 and col[kk - 1] >= 0:
            fa, fb = col[kk - 1], col[kk]
            return Z0 + (kk - 1 + fa / (fa - fb)) * VS
    return zhint


def path_points(p, step, s0=None, s1=None):
    s0 = p.s[0] if s0 is None else s0
    s1 = p.L if s1 is None else s1
    out = []
    for s in np.arange(s0, s1 + 1e-6, step):
        k = int(np.searchsorted(p.s, s))
        k = min(k, len(p.s) - 1)
        out.append((float(p.xy[k, 0]), float(p.xy[k, 1]), float(p.z[k])))
    return out


main = []   # (x, y, z, label)


def walk(pts, label=None):
    for i, q in enumerate(pts):
        main.append([q[0], q[1], q[2], label if (i == 0 and label) else ""])


walk([(0, -9, 0.0)], "Dehors, devant le porche")
walk(path_points(P["gueule_porche"], 3.0)[1:])
walk(path_points(ent, 3.0, 8.0), "Seuil du porche")
walk(path_points(P["vers_campement"], 3.0)[1:], "Fourche (boyau de l'atelier a gauche)")
walk([(camp[0], camp[1], -9.0)], "Salle du campement")
walk(path_points(P["campement_lianes1"], 3.0))
st_pts = path_points(st, 3.0)
walk(st_pts[:1], "Salle des lianes 1")
walk(st_pts[1:], "Galerie du ruisseau")
walk([(code[0], code[1], -12.0)], "Salle du code")
walk(path_points(P["code_lianes2"], 3.0)[1:])
rp = path_points(rem, 3.0)
walk(rp[:1], "Salle des lianes 2")
walk(rp[1:], "La remontee")
walk([(-52, -7.0, 26.0)], "Sortie haute (terrasse)")
for q in main:
    q[2] = floor_at(q[0], q[1], q[2] + 0.3)


def clearance(x, y, zf):
    i = int(round((x - X0) / VS)); j = int(round((y - Y0) / VS))
    k = int(math.floor((zf - Z0) / VS)) + 1
    n = 0
    while k + n < NZ and F[i, j, k + n] < 0:
        n += 1
    return n * VS


def check_walk(pts, min_clear):
    """Profil du sol le long du chemin : marches trop hautes et plafonds trop bas."""
    bad = []
    prev = None
    for a, b in zip(pts[:-1], pts[1:]):
        n = max(int(math.dist(a[:2], b[:2]) / 0.3), 1)
        for t in range(n):
            u = t / n
            x, y = a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u
            zh = a[2] + (b[2] - a[2]) * u
            zf = floor_at(x, y, zh + 0.3)
            c = clearance(x, y, zf)
            if prev is not None and abs(zf - prev) > 0.3:
                bad.append(("marche", round(x, 1), round(y, 1), round(zf - prev, 2)))
            if c < min_clear:
                bad.append(("plafond", round(x, 1), round(y, 1), round(c, 2)))
            prev = zf
    return bad


iw = int(round((WELL[0] - X0) / VS)); jw = int(round((WELL[1] - Y0) / VS))
colw = F[iw, jw, :] < 0
zair = [round(float(Z0 + k * VS), 1) for k in range(1, NZ) if colw[k] != colw[k - 1]]
log("puits : colonne au centre, changements roche/vide aux altitudes %s" % zair)
issues = check_walk(main, 2.0)
log("controle du chemin principal : %d defauts %s" % (len(issues), issues[:40]))
for i, q in enumerate(main):
    actors.append(dict(kind="wp", order="%04d" % (i * 10), label=q[3], loc=ue(q, q[2] + 0.2)))


def side(tag, pts):
    for i, q in enumerate(pts):
        z = floor_at(q[0], q[1], q[2] + 0.3)
        actors.append(dict(kind="wp", tag=tag, order="%04d" % (i * 10), label="", loc=ue(q, z + 0.2)))


side("BoyauAtelier", path_points(P["boyau_atelier"], 2.0) + [(-59, 101, -8.0)])
side("Boyau1", path_points(P["boyau_1"], 2.0))
side("Boyau2", path_points(P["boyau_2"], 2.0))
side("GalerieLaterale", path_points(P["galerie_laterale"], 2.0))
side("Siphon", path_points(P["siphon"], 2.0))
for nm, mc in (("siphon", 1.9), ("boyau_atelier", 1.0), ("boyau_1", 1.0), ("boyau_2", 1.0), ("galerie_laterale", 2.0)):
    pts_ = [(q[0], q[1], floor_at(q[0], q[1], q[2] + 0.3)) for q in path_points(P[nm], 1.0)]
    iss = check_walk(pts_, mc)
    log("controle %s : %d defauts %s" % (nm, len(iss), iss[:12]))

# lampes de chantier (blocage seulement, G1_CHANTIER=1), une tous les 10 m
for p in (P.values() if os.environ.get("G1_CHANTIER") == "1" else []):
    if p.name == "gueule_porche":
        continue
    small = p.h < 2.5
    for q in path_points(p, 7.0 if small else 10.0)[1:]:
        actors.append(dict(kind="light", loc=ue(q, q[2] + p.h - 0.6), k=0.35 if small else 1.0, radius=900.0 if small else 1500.0))
CHANTIER = os.environ.get("G1_CHANTIER") == "1"
for name, (c, rad, rx, ry, zf, he, hc, seed) in (ROOMS.items() if CHANTIER else []):
    if name in ("porche", "terrasse"):
        continue
    actors.append(dict(kind="light", loc=ue(c, zf + he), k=2.5, radius=rad * 250.0))

NOMS = {"porche": "PORCHE\nancien camp", "atelier": "ATELIER DU GREFFÃ‰", "campement": "SALLE DU CAMPEMENT", "lianes_1": "SALLE DES LIANES 1\npoint de passage",
        "code": "SALLE DU CODE", "lianes_2": "SALLE DES LIANES 2\npoint de passage", "salle_noyee": "SALLE NOYÃ‰E\ncaisse Ã©tanche", "terrasse": "SORTIE HAUTE"}
for name, (c, rad, rx, ry, zf, he, hc, seed) in (ROOMS.items() if CHANTIER else []):
    actors.append(dict(kind="label", text=NOMS[name], loc=ue(c, zf + 2.6), yaw=90.0, size=60.0))
if CHANTIER:
    actors.append(dict(kind="label", text="PUITS (vide de %.0f m)" % (WELL_HI - WELL_LO + 2.5), loc=ue(WELL, rem.zat(WELL) + 2.2), yaw=0.0, size=40.0))

# points de passage (salles des lianes) et seuils
actors.append(dict(kind="checkpoint", name="G1_PointDePassage_1", loc=ue(L1, -10.0 + 1.0), yaw=ue_yaw(1, 0)))
actors.append(dict(kind="checkpoint", name="G1_PointDePassage_2", loc=ue(L2, -12.0 + 1.0), yaw=ue_yaw(-1, 0)))
actors.append(dict(kind="threshold", name="G1_Seuil_porche", loc=ue((0, 17), 0.0 + 2.0), yaw=ue_yaw(0, 1), scale=[1.0, 4.4 / 4.0, 4.0 / 4.0]))
actors.append(dict(kind="threshold", name="G1_Seuil_sortie_haute", loc=ue((-50.5, 9), 26.0 + 2.0), yaw=ue_yaw(0, 1), scale=[1.0, 4.4 / 4.0, 4.0 / 4.0]))

# zones de grotte (cases de 6 m) : tout le vide a l'interieur de la falaise, sauf le porche et la terrasse avant leurs seuils
air_in = (F < 0)
yy = ys[None, :, None]
xx = xs[:, None, None]
inside = (yy > cliffY[:, None, None] + 1.5) & ~((yy < 17.0) & (np.abs(xx) < 12.0)) & ~((yy < 9.0) & (xx > -64.0) & (xx < -38.0))
air_in &= inside
CELL = int(round(6.0 / VS))
nz_idx = np.arange(NZ)
zones = 0
for a in range(0, NX, CELL):
    for b in range(0, NY, CELL):
        blk = air_in[a:a + CELL, b:b + CELL, :]
        colz = blk.any(axis=(0, 1))
        if not colz.any():
            continue
        ks = nz_idx[colz]
        za, zb = Z0 + ks.min() * VS - 0.5, Z0 + ks.max() * VS + 0.5
        cx = X0 + (a + CELL / 2.0) * VS; cy = Y0 + (b + CELL / 2.0) * VS
        actors.append(dict(kind="zone", name="G1_ZoneGrotte_%03d_%03d" % (a // CELL, b // CELL), loc=ue((cx, cy), (za + zb) / 2.0), yaw=0.0,
                           scale=[CELL * VS * 100.0 / 2.0 / 1000.0, CELL * VS * 100.0 / 2.0 / 1000.0, (zb - za) * 100.0 / 2.0 / 400.0]))
        zones += 1
del air_in, inside

# =====================================================================================
# Habillage : lianes, rochers, lumiere du jour (cheminees, fentes), brume locale
# Pivots des maillages Megascans : en bas (liane debout de 2,32 m ; rochers poses au sol).
# =====================================================================================
drng = np.random.default_rng(SEED + 23)
DECOR = {"liane": 0, "rocher": 0, "eboulis": 0, "jour": 0, "brume": 0}
LIANE_H = 2.32


def liane(x, y, zhint, top=None, maxlen=6.5):
    fc = col_floor_ceiling(x, y, zhint)
    if not fc:
        return
    ztop = min(fc[1] + 0.3, top) if top is not None else fc[1] + 0.3
    L = min(drng.uniform(2.2, maxlen), ztop - fc[0] - 1.9)     # le bas reste au-dessus de la tete
    if L < 1.2:
        return
    actors.append(dict(kind="prop", mesh="liane", loc=ue((x, y), ztop - L), yaw=float(drng.uniform(0, 360)),
                       scale=[0.6, 0.6, L / LIANE_H], folder="G1/Decor/Lianes"))
    DECOR["liane"] += 1


# sous les cheminees des salles des lianes : un rideau qui tombe du puits de jour
for (c, zf, r) in ((L1, -10.0, 1.8), (L2, -12.0, 1.5)):
    for i in range(14):
        th = drng.uniform(0, 2 * math.pi); rr_ = r * drng.uniform(0.55, 1.05)
        liane(c[0] + math.cos(th) * rr_, c[1] + math.sin(th) * rr_, zf + 1.5, top=zf + 11.0, maxlen=8.5)
    for i in range(10):
        th = drng.uniform(0, 2 * math.pi); rr_ = drng.uniform(r + 1.0, 6.0)
        liane(c[0] + math.cos(th) * rr_, c[1] + math.sin(th) * rr_, zf + 1.5)
# ruisseau vers le pendu (88, 133), debut de la galerie d'entree, campement
for (c, zh, n, sp) in (((88, 133), -10.5, 9, 3.0), ((0, 24), -0.5, 6, 2.5), ((0, 34), -2.5, 4, 2.0), (camp, -8.0, 8, 9.0)):
    for i in range(n):
        liane(c[0] + drng.uniform(-sp, sp), c[1] + drng.uniform(-sp, sp), zh, maxlen=4.0)

ROCKS = ["granite", "bloc_l", "dalle", "corniche", "amas"]


def pose_rocher(x, y, zhint, s, folder, mesh=None):
    fc = col_floor_ceiling(x, y, zhint)
    if not fc:
        return False
    actors.append(dict(kind="prop", mesh=mesh or ROCKS[int(drng.integers(len(ROCKS)))], loc=ue((x, y), fc[0] - 0.15 * s),
                       yaw=float(drng.uniform(0, 360)), scale=[s, s * float(drng.uniform(0.8, 1.2)), s * float(drng.uniform(0.7, 1.1))], folder=folder))
    return True


# rochers contre les parois des salles, hors du couloir de marche
for name, (c, rad, rx, ry, zf, he, hc, seed) in ROOMS.items():
    rr = room_shape(c, rad, rx, ry, seed)
    n = int(rad * (0.6 if name in ("porche", "terrasse") else 1.0))
    for _ in range(n * 3):
        if n <= 0:
            break
        th = drng.uniform(0, 2 * math.pi); q = drng.uniform(0.78, 0.97)
        x = c[0] + math.cos(th) * float(rr(th)) * q * rx; y = c[1] + math.sin(th) * float(rr(th)) * q * ry
        if near_path(x, y, 1.0) or math.dist((x, y), WELL) < 4.0:
            continue
        if pose_rocher(x, y, zf + 1.2, float(drng.uniform(0.5, 1.1)), "G1/Decor/Rochers"):
            DECOR["rocher"] += 1
            n -= 1
# eboulis le long des galeries, au pied des parois
for p in P.values():
    if p.name in ("gueule_porche", "siphon") or p.h < 2.5:
        continue
    for s_ in np.arange(3.0, p.L - 3.0, 4.5):
        if drng.random() > 0.5:
            continue
        k = int(np.searchsorted(p.s, s_))
        t_ = np.gradient(p.xy, axis=0)[k]; t_ = t_ / np.linalg.norm(t_)
        sd = 1 if drng.random() < 0.5 else -1
        x, y = p.xy[k] + np.array([-t_[1], t_[0]]) * sd * p.r[k] * 0.9
        if math.dist((x, y), WELL) < 3.5:
            continue
        if pose_rocher(float(x), float(y), p.z[k] + 1.0, float(drng.uniform(0.25, 0.55)), "G1/Decor/Eboulis", mesh=["amas", "granite", "dalle"][int(drng.integers(3))]):
            DECOR["eboulis"] += 1

# lumiere du jour : tombe des cheminees et des fentes ; reglee par le cycle jour-nuit (etiquette G1_Jour)
for (c, zf, nm) in ((L1, -10.0, "lianes_1"), (L2, -12.0, "lianes_2")):
    actors.append(dict(kind="spot", name="G1_Jour_cheminee_" + nm, loc=ue(c, zf + 14.0), pitch=-90.0, yaw=0.0,
                       lumens=900.0, color=[0.80, 0.88, 1.0], inner=12.0, outer=30.0, radius=2200.0, shadows=True, tag="G1_Jour"))
    actors.append(dict(kind="fog", name="G1_Brume_" + nm, loc=ue(c, zf + 3.0), scale=[5.0, 5.0, 4.0], density=0.05))
    DECOR["jour"] += 1; DECOR["brume"] += 1
mend = P["galerie_laterale"].xy[-1]
fc = col_floor_ceiling(float(mend[0]), float(mend[1]), P["galerie_laterale"].z[-1] + 1.0)
if fc:
    actors.append(dict(kind="spot", name="G1_Jour_fentes_galerie", loc=ue(mend, fc[1] - 0.2), pitch=-75.0, yaw=0.0,
                       lumens=250.0, color=[0.85, 0.92, 1.0], inner=6.0, outer=22.0, radius=1200.0, shadows=True, tag="G1_Jour"))
    DECOR["jour"] += 1
actors.append(dict(kind="fog", name="G1_Brume_ruisseau", loc=ue((96, 100), -10.5), scale=[14.0, 14.0, 2.0], density=0.025))
DECOR["brume"] += 1
log("habillage : %s" % DECOR)

# =====================================================================================
# Jeu : eau du siphon (apnee), embuscades, Pendu provisoire, code peint, butin, barricades
# =====================================================================================
_pz = np.concatenate([p.z for p in P.values()])


def zhint(x, y):
    return float(_pz[_ptree.query((x, y))[1]]) + 1.0


def floor_z(x, y):
    fc = col_floor_ceiling(x, y, zhint(x, y))
    return fc[0] if fc else zhint(x, y) - 1.0


GAME = {}
# eau du siphon et de la salle noyee : la surface est a WATER_FLOOD, le fond du siphon a -14
actors.append(dict(kind="cavewater", name="G1_Eau_siphon_apnee", loc=ue((120.0, 117.0), (-15.5 + WATER_FLOOD) / 2.0),
                   half=[2150.0, 1150.0, (WATER_FLOOD + 15.5) * 50.0], breath=8.0))


def ambush(name, trig, half, pts, alert, double, title):
    z = floor_z(*trig)
    loc = ue(trig, z + half[2] / 100.0)
    actors.append(dict(kind="ambush", name=name, loc=loc, half=half, alert=alert, double=double, title=title,
                       points=[[round(q - l, 1) for q, l in zip(ue(p, floor_z(*p) + 1.0), loc)] for p in pts]))
    GAME[name] = len(pts)


ambush("G1_Greffe_atelier", (-27.0, 93.0), [500.0, 500.0, 300.0], [(-61, 102)], False, False, "GreffÃ© de l'atelier")
ambush("G1_Greffes_campement", (-17.0, 108.0), [450.0, 450.0, 300.0], [(1, 129), (9, 121), (10, 131)], False, True, "GreffÃ©s du campement")
ambush("G1_Embuscade_ruisseau", code, [900.0, 900.0, 350.0], [(96, 76), (98.5, 80), (95.5, 84)], True, False, "embuscade du ruisseau")
ambush("G1_Pendu_provisoire", (95.0, 121.0), [400.0, 400.0, 300.0], [(88, 133)], True, False, "Pendu (provisoire : un GreffÃ© tombe)")
# silhouette pendue (repere visuel du Pendu, en attendant son type)
zc = col_floor_ceiling(88.0, 133.0, zhint(88.0, 133.0))
if zc:
    actors.append(dict(kind="prop", mesh="liane", loc=ue((88.0, 133.0), zc[1] - 2.0), yaw=0.0, scale=[0.6, 0.6, 2.2 / LIANE_H], folder="G1/Jeu/Pendu"))
    actors.append(dict(kind="prop", mesh="cylindre", loc=ue((88.0, 133.0), zc[1] - 3.7), yaw=0.0, scale=[0.32, 0.32, 1.7], folder="G1/Jeu/Pendu"))

# code peint au fond de la salle du code (mur sud, face au nord) : on cherche la paroi
zc0 = -12.0 + 1.7
yw = None
for yy_ in np.arange(code[1] - 3.0, code[1] - 20.0, -0.1):
    i = int(round((code[0] - X0) / VS)); j = int(round((yy_ - Y0) / VS)); k = int(round((zc0 - Z0) / VS))
    if F[i, j, k] > 0:
        yw = float(yy_)
        break
if yw is not None:
    actors.append(dict(kind="code", name="G1_Code_peint", loc=ue((code[0], yw + 0.45), zc0), face=[0.0, -1.0, 0.0], width=300.0, text="22171515"))
    GAME["code_mur_y"] = round(yw, 2)

# butin C : piles, bandages, nourriture (et la caisse etanche de la salle noyee) ; butin A : code du bunker 1
LOOT_C = [(-5, 9), (-8, 66), (-57, 97), (-2, 117), (14, 133), (74, 148), (43, 66), (101, 54), (133, 117), (30, 20)]
ITEMS_C = [("Battery", 1), ("Bandage", 1), ("CookedFish", 1), ("Meds", 1), ("WaterBottle", 1)]
# Contenants (vrais modeles, voir PROPS de build_g1v2.py) : caisse de munitions en bois (Fab, Old Ammo Box
# Photoscan, x2,2 : 70 x 64 x 50 cm), sac militaire (Fab, ILBE), bidon et trousse (Poly Haven).
# "dessus" : hauteur du dessus (m) ou poser les objets ; None : objets poses au sol a cote.
CONTENANTS = {
    "coffre": dict(scale=[2.2, 2.2, 2.2], dessus=0.52),
    "sac": dict(scale=[1.0, 1.0, 1.0], dessus=None),
    "bidon": dict(scale=[1.0, 1.0, 1.0], dessus=None),
}
KINDS_C = ["coffre", "sac", "coffre", "bidon", "coffre", "sac", "coffre", "bidon", "coffre", "coffre"]


def contenant(p, z, kind, yaw, items, folder="G1/Jeu/Butin"):
    c = CONTENANTS[kind]
    actors.append(dict(kind="prop", mesh=kind, loc=ue(p, z), yaw=yaw, scale=c["scale"], folder=folder))
    if kind == "bidon":   # trousse posee contre le bidon
        actors.append(dict(kind="prop", mesh="trousse", loc=ue((p[0] + 0.45, p[1] + 0.1), z), yaw=yaw + 75.0, scale=[1.0, 1.0, 1.0], folder=folder))
    n = len(items)
    for m, (it, cnt) in enumerate(items):
        if c["dessus"] is not None:   # sur le couvercle, en ligne
            off = (m - (n - 1) / 2.0) * 0.17
            q, zz = (p[0] + off * math.cos(math.radians(-yaw)), p[1] + off * math.sin(math.radians(-yaw))), z + c["dessus"]   # lacet UE -> plan
        else:                         # au sol devant le contenant
            a = math.radians(-yaw - 90.0 + (m - (n - 1) / 2.0) * 35.0)
            q, zz = (p[0] + 0.6 * math.cos(a), p[1] + 0.6 * math.sin(a)), z + 0.05
        actors.append(dict(kind="pickup", item=it, count=cnt, loc=ue(q, zz), yaw=float(drng.uniform(0, 360))))


for n, p in enumerate(LOOT_C):
    contenant(p, floor_z(*p), KINDS_C[n], float(drng.uniform(0, 360)),
              [ITEMS_C[(n + m * 2) % len(ITEMS_C)] for m in range(2)])
# butin A (salle du code) : frontale, croquis du bunker 1, piles, soins
pA = (92, 45)
contenant(pA, floor_z(*pA), "coffre", 20.0, [("Headlamp", 1), ("BunkerSketch", 1), ("Battery", 2), ("Meds", 1)])
GAME["caisses"] = len(LOOT_C) + 1

# barricades : debut de la galerie d'entree (4 m) et sortie haute
for nm, p, d in (("G1_Barricade_porche", (0.0, 21.5), (0, 1)), ("G1_Barricade_sortie_haute", (-51.0, -1.0), (0, -1))):
    actors.append(dict(kind="barricade", name=nm, loc=ue(p, floor_z(*p)), yaw=ue_yaw(*d), width=400.0, height=360.0))
log("jeu : %s" % GAME)

actors.append(dict(kind="start", loc=ue((0, -12), 1.0), yaw=ue_yaw(0, 1)))
# passages vers l'ile (L_Ile) : le porche (G1, au pied de la falaise) et la sortie haute (G1_Haut, sur la terrasse a 26 m :
# la falaise passe en y = -10 a cet endroit, la zone du portail s'arrete 20 cm avant le vide).
# Sur l'ile, le portail G1 est dans la bouche du porche (build_depart.py) et G1_Haut sur le plateau (Tools/Ile/portail_g1_haut.py).
actors.append(dict(kind="portal", name="G1_Passage_ile", loc=ue((0, -20), 1.35), yaw=ue_yaw(0, -1), target="/Game/Maps/L_Ile", portal="G1"))
TERRASSE_BORD = (-52.0, -8.6)
log("sortie haute : sol a %.2f m au bord de la terrasse" % floor_z(*TERRASSE_BORD))
actors.append(dict(kind="portal", name="G1_Passage_ile_haut", loc=ue(TERRASSE_BORD, floor_z(*TERRASSE_BORD) + 1.35), yaw=ue_yaw(0, -1),
                   target="/Game/Maps/L_Ile", portal="G1_Haut"))
actors.append(dict(kind="nav", loc=ue(((X0 + X1) / 2, (Y0 + Y1) / 2), (Z0 + Z1) / 2), scale=[(X1 - X0) / 2.0, (Y1 - Y0) / 2.0, (Z1 - Z0) / 2.0]))
for c in chunks:
    actors.append(dict(kind="rock", name=c["name"]))
actors.append(dict(kind="water", name="G1_Eau_ruisseau"))
actors.append(dict(kind="water", name="G1_Eau_siphon"))

stats = dict(voxel=VS, triangles=int(len(faces)), morceaux=len(chunks), zones=zones, vides_isoles_m3=round(lost * VS ** 3, 1),
             longueurs_m={k: round(float(p.L), 1) for k, p in P.items()},
             boucle_principale_m=round(float(sum(math.dist(main[i][:3], main[i + 1][:3]) for i in range(len(main) - 1))), 1),
             puits=dict(centre=WELL, bas=round(WELL_LO, 2), haut=round(WELL_HI, 2), sol_entree=round(ent.zat(WELL), 2), sol_remontee=round(rem.zat(WELL), 2)),
             siphon_sol_min=-14.0, eau_siphon=WATER_FLOOD)
json.dump(dict(actors=actors, stats=stats), open(os.path.join(OUT, "g1v2_data.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1, default=float)
log("stats", json.dumps(stats, ensure_ascii=False, default=float))

# =====================================================================================
# Vue de dessus : altitude du sol le plus haut de la grotte, et lignes du plan par-dessus
# =====================================================================================
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.colors import LightSource

air = F < 0
inside2 = (ys[None, :] > cliffY[:, None] + 0.5)
kk = np.where(air, nz_idx[None, None, :], -1).max(axis=2)
# sol de la couche la plus haute : on descend depuis le plafond le plus haut jusqu'a la roche
rk = np.where(~air & (nz_idx[None, None, :] < kk[:, :, None]), nz_idx[None, None, :], -1).max(axis=2)
top = (Z0 + (rk + 1) * VS).astype(np.float32)
top[kk < 0] = np.nan
top[~inside2] = np.nan
fig, ax = plt.subplots(figsize=(13, 11.6), dpi=110)
ax.set_facecolor("#3b342f")
im = ax.imshow(top.T, origin="lower", extent=(X0, X1, Y0, Y1), cmap="viridis", vmin=-14, vmax=27)
plt.colorbar(im, ax=ax, fraction=0.03, label="altitude du sol (m, par rapport au porche)")
for p in P.values():
    raw = {"entree": entry, "vers_campement": toCamp, "boyau_atelier": boyG, "campement_lianes1": campL1, "ruisseau": stream, "code_lianes2": codeL2,
           "remontee": R, "siphon": siph, "boyau_1": B1, "boyau_2": B2, "galerie_laterale": mine}.get(p.name)
    if raw:
        ax.plot([q[0] for q in raw], [q[1] for q in raw], "o--", color="#ff4040", lw=1.2, ms=3)
ax.plot(cl[:, 0], cl[:, 1], color="#c8e0a0", lw=2)
for name, (c, rad, *_r) in ROOMS.items():
    ax.text(c[0], c[1], name, color="white", ha="center", fontsize=9, weight="bold")
ax.plot(*WELL, "wo", ms=9, mfc="none", mew=2)
ax.set_xlim(-80, 152); ax.set_ylim(-24, 172)
ax.set_title("G1 v2 - grotte generee vue de dessus (couleur = altitude du sol le plus haut), pointilles rouges = lignes du plan v2")
ax.grid(color="white", alpha=0.15)
fig.tight_layout()
fig.savefig(os.path.join(OUT, "g1v2_dessus.png"))
log("vue de dessus ok")

# planche : plan v2 (a gauche) et grotte generee (a droite), meme cadrage
try:
    from PIL import Image
    ref = os.path.join(HERE, "..", "..", "..", "..", "..", "..", "Desktop", "The Forest Custom", "g1-ref", "grotte-g1-plan-v2.png")
    ref = os.environ.get("G1_PLAN_PNG", ref)
    if os.path.exists(ref):
        plan = Image.open(ref).convert("RGB").crop((10, 110, 10 + 1856, 110 + 1568))
        gen = Image.open(os.path.join(OUT, "g1v2_dessus.png")).convert("RGB")
        h = 1100
        plan = plan.resize((int(plan.width * h / plan.height), h))
        gen = gen.resize((int(gen.width * h / gen.height), h))
        board = Image.new("RGB", (plan.width + gen.width + 20, h), "white")
        board.paste(plan, (0, 0)); board.paste(gen, (plan.width + 20, 0))
        board.save(os.path.join(OUT, "g1v2_plan_vs_grotte.png"))
        log("planche plan / grotte ok")
except Exception as e:
    log("planche : %s" % e)

# =====================================================================================
# Texture du code peint (peinture blanche passee, coulures), importee par build_g1v2.py
# =====================================================================================
try:
    from PIL import Image, ImageDraw, ImageFilter, ImageFont
    W_, H_ = 2048, 512
    img = Image.new("L", (W_, H_), 0)
    d_ = ImageDraw.Draw(img)
    font = None
    for fp in ("C:/Windows/Fonts/impact.ttf", "C:/Windows/Fonts/arialbd.ttf"):
        if os.path.exists(fp):
            font = ImageFont.truetype(fp, 330)
            break
    prng = np.random.default_rng(7)
    x_ = 90
    for ch in "22171515":
        ox, oy = prng.integers(-12, 12), prng.integers(-18, 18)
        d_.text((x_ + ox, 70 + oy), ch, fill=255, font=font)
        bb = d_.textbbox((x_, 70), ch, font=font)
        # coulures sous le chiffre
        for _ in range(int(prng.integers(1, 3))):
            cx_ = int(prng.integers(bb[0] + 10, bb[2] - 10)); L_ = int(prng.integers(30, 110))
            d_.line([(cx_, bb[3] - 20), (cx_, bb[3] + L_)], fill=230, width=int(prng.integers(6, 12)))
        x_ += (bb[2] - bb[0]) + 40
    alpha = np.asarray(img.filter(ImageFilter.GaussianBlur(1.5)), dtype=np.float32) / 255.0
    grain = np.asarray(Image.fromarray((prng.random((H_ // 4, W_ // 4)) * 255).astype(np.uint8)).resize((W_, H_), Image.BILINEAR), dtype=np.float32) / 255.0
    alpha = np.clip(alpha * (0.55 + 0.6 * grain), 0, 1)          # peinture inegale, usee
    rgb = np.stack([np.full((H_, W_), v, np.uint8) for v in (225, 218, 200)], axis=2)
    # le decal plaque la texture tournee d'un quart de tour : on la tourne d'avance
    im_ = Image.fromarray(np.dstack([rgb, (alpha * 255).astype(np.uint8)]), "RGBA")
    bb_ = im_.getbbox()
    im_ = im_.crop(bb_)
    pad = Image.new("RGBA", (W_, H_), (225, 218, 200, 0))
    im_ = im_.resize((min(W_ - 60, im_.width), min(H_ - 40, im_.height)))
    pad.paste(im_, ((W_ - im_.width) // 2, (H_ - im_.height) // 2))
    pad.rotate(float(os.environ.get("G1_CODE_ROT", "0")), expand=True).save(os.path.join(OUT, "T_G1_Code.png"))
    log("texture du code ok")
except Exception as e:
    log("texture du code : %s" % e)

# Croquis du bunker 1 (objet BunkerSketch) : feuille dessinee, importee par build_g1v2.py
try:
    sys.path.insert(0, HERE)
    import croquis_bunker
    croquis_bunker.main(OUT)
except Exception as e:
    log("croquis : %s" % e)
