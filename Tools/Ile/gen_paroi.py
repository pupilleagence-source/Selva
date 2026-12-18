"""Paroi de gres d'un seul tenant pour la zone de depart : une peau de roche continue qui suit toutes les falaises,
sculptee en couches de gres arrondies (bancs durs en saillie, bancs tendres en retrait), en grandes masses separees
par des ravines verticales, avec des surplombs la ou un banc dur couvre un banc tendre. Plus aucun bloc pose.

Lit depart_zone.npz / .json et depart_eau.json (points falaise_gres, cascade, porche) ; ecrit depart_paroi.json
(morceaux de maillage : sommets en cm, triangles dans le sens d'Unreal, UV en m, couleurs, normales) que
build_depart.py transforme en maillages Nanite avec la matiere M_Depart_Paroi.

Couleurs des sommets : R = teinte du banc (0 ocre rouge, 1 ocre pale), G = creux (0 fond de fente, 1 saillie),
B = durete du banc x 0,5 sur roche seche, 0,5 + 0,5 x mouille pres de la chute, A = hauteur au-dessus du pied (0 au sol,
1 a 3,8 m). Ecrit aussi depart_chute.json : rideau d'eau de la chute (deux filets puis voiles sur les gradins), brumes.
Ecrit aussi les eboulis du pied (liste "eboulis" : x, y, z du terrain en cm, cap, taille en m, classe 0 gros bloc,
1 pierre, 2 caillou, 3 gravier, 4 branche, inclinaisons), poses par build_depart.py au lancer de rayon.
Usage : python -I Tools/Ile/gen_paroi.py [apercu.png]"""
import json
import math
import os
import sys

import numpy as np
from scipy import ndimage as ndi
from skimage import measure

D = os.path.dirname(os.path.abspath(__file__))
z_ = np.load(os.path.join(D, "depart_zone.npz"))
M = json.load(open(os.path.join(D, "depart_zone.json"), encoding="utf-8"))
E = json.load(open(os.path.join(D, "depart_eau.json"), encoding="utf-8"))
H = z_["H"].astype(np.float32)
RES, OX, OY = M["res"], M["ox"], M["oy"]

DU, DZ = 0.5, 0.4           # pas du maillage : le long de la paroi et en hauteur (m)
MASS_AMP = 11.0             # saillie des grandes masses (m)
LEAN, LEAN_MAX = 0.24, 16.0 # redressement de la paroi : avance du haut par m de hauteur, plafond (m)
SOFT = 0.3                  # bancs plus tendres que ca : sillons creuses
CHUNK = 140                 # colonnes par morceau (~70 m)
SEED = 20261208


def hgt(x, y):
    if np.ndim(x) == 0:
        return ndi.map_coordinates(H, [[float(y) / RES + OY], [float(x) / RES + OX]], order=1, mode="nearest")[0]
    return ndi.map_coordinates(H, [np.asarray(y) / RES + OY, np.asarray(x) / RES + OX], order=1, mode="nearest")


def sstep(e0, e1, x):
    t = np.clip((np.asarray(x, np.float64) - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def noise1(u, wl, seed):
    """bruit lisse dans [-1, 1] le long de u (m), longueur d'onde wl"""
    r = np.random.default_rng(seed).uniform(-1.0, 1.0, int(np.max(u) / wl) + 6)
    return ndi.map_coordinates(r, [np.asarray(u) / wl + 2.0], order=3, mode="nearest")


def noise2(u, v, wu, wv, seed):
    r = np.random.default_rng(seed).uniform(-1.0, 1.0, (int(np.max(v) / wv) + 6, int(np.max(u) / wu) + 6))
    return ndi.map_coordinates(r, [np.asarray(v) / wv + 2.0, np.asarray(u) / wu + 2.0], order=3, mode="nearest")


# ------------------------------------------------------------------ bancs de gres (horizontaux, legerement pendants)
rng = np.random.default_rng(SEED)
STRATA = []                 # (z0, epaisseur, durete, teinte)
zc = -30.0
while zc < 260.0:
    r = rng.random()
    if r < 0.25:
        T = rng.uniform(1.0, 2.2)          # banc mince, tendre : sillon
        h = rng.uniform(0.0, 0.35)
    elif r < 0.75:
        T = rng.uniform(2.8, 6.0)
        h = rng.uniform(0.25, 1.0)
    else:
        T = rng.uniform(6.5, 10.5)         # gros banc massif
        h = rng.uniform(0.55, 1.0)
    STRATA.append((zc, T, h, float(rng.beta(0.6, 0.6))))
    zc += T
SZ0 = np.array([s[0] for s in STRATA])
ST_T = np.array([s[1] for s in STRATA])
ST_H = np.array([s[2] for s in STRATA])
ST_C = np.array([s[3] for s in STRATA])
DIP, DIP_A = 0.010, math.radians(30.0)      # pendage : 1 cm par m vers le nord-est


def strata_at(x, y, z):
    ze = z + DIP * (x * math.cos(DIP_A) + y * math.sin(DIP_A))
    k = np.clip(np.searchsorted(SZ0, ze, side="right") - 1, 0, len(STRATA) - 1)
    q = np.clip((ze - SZ0[k]) / ST_T[k], 0.0, 1.0)
    return k, q


# ------------------------------------------------------------------ lignes de paroi (mi-hauteur des pentes fortes)
gy, gx = np.gradient(H, RES)
slope = np.degrees(np.arctan(np.hypot(gx, gy)))
ZMAX = ndi.maximum_filter(H, size=31)
ZMIN = ndi.minimum_filter(H, size=31)
rel = ZMAX - ZMIN
tfield = (H - ZMIN) / np.maximum(rel, 1.0)
G = np.array(E["falaise_gres"], np.float64)
zone = np.zeros(H.shape, bool)
gr = np.clip((G[:, 1] / 100.0 / RES + OY).round().astype(int), 0, H.shape[0] - 1)
gc = np.clip((G[:, 0] / 100.0 / RES + OX).round().astype(int), 0, H.shape[1] - 1)
zone[gr, gc] = True
zone = ndi.distance_transform_edt(~zone) * RES < 32.0
mask = ndi.binary_dilation(slope > 45.0, iterations=4) & (rel > 12.0) & zone
contours = measure.find_contours(tfield, 0.5, mask=mask)

PO = E["porche"]
P_XY = np.array([PO["x_cm"], PO["y_cm"]]) / 100.0
P_Z = PO["z_cm"] / 100.0
CT = np.array(E["cascade_haut_cm"][:2]) / 100.0
CF = np.array(E["cascade_pied_cm"][:2]) / 100.0


def dist_seg(p, a, b):
    ab = b - a
    t = np.clip(((p - a) @ ab) / max(ab @ ab, 1e-6), 0.0, 1.0)
    return np.linalg.norm(p - (a + t[..., None] * ab), axis=-1)


def resample(pts, step):
    seg = np.hypot(*np.diff(pts, axis=0).T)
    s = np.concatenate([[0.0], np.cumsum(seg)])
    t = np.arange(0.0, s[-1], step)
    return np.stack([np.interp(t, s, pts[:, 0]), np.interp(t, s, pts[:, 1])], 1)


# ------------------------------------------------------------------ eboulis au pied (lecons de la video de Hugo : trois
# echelles, gros blocs tombes, pierres moyennes, cailloux et graviers autour, cones sous les ravines et les grandes fentes)
CLS = z_["classes"]
WET = np.isin(CLS, [M["codes"][k] for k in ("fleuve", "claire", "bassin", "ruisseau", "inondee")])
WET = ndi.binary_dilation(WET, iterations=2)
EB_DENS = {0: 0.035, 1: 0.42, 2: 1.9, 3: 0.32, 4: 0.30}              # par m de paroi de 30 m (apron)
EB_SIZE = {0: (2.5, 6.0), 1: (0.8, 2.2), 2: (0.2, 0.6), 3: (1.0, 2.4), 4: (0.8, 1.4)}
EB_REACH = {0: (1.5, 13.0, 0.9), 1: (0.5, 9.0, 1.2), 2: (0.1, 5.0, 1.6), 3: (0.0, 6.0, 1.3), 4: (1.0, 10.0, 1.0)}   # debut, portee, exposant
EB_CONE = {0: 1.6, 1: 16.0, 2: 70.0, 3: 6.0, 4: 3.0}                # par cone de force 1
IM = json.load(open(os.path.join(D, "ile_meta.json"), encoding="utf-8"))
FLEUVE = float(IM.get("niveau_fleuve_m", 0.0))
BAS_XY = np.array(IM["reperes"]["bassin"][:2])
BAS_Z = float(IM["bassin_cascade_niveau_m"])
eboulis = []
eb_grid = {}


def eb_dry(x, y, gr_, gc_):
    """ni dans l'eau ni sous son niveau : fleuve, mer, ruisseau, bassin de la cascade"""
    if not (0 <= gr_ < H.shape[0] and 0 <= gc_ < H.shape[1]) or WET[gr_, gc_]:
        return False
    z = H[gr_, gc_]
    if z < FLEUVE + 0.8:
        return False
    return not (math.hypot(x - BAS_XY[0], y - BAS_XY[1]) < 45.0 and z < BAS_Z + 0.05)


def eb_free(x, y, r):
    """pas de recouvrement des gros blocs et des pierres moyennes (grille de 4 m)"""
    gx_, gy_ = int(x // 4), int(y // 4)
    for i in range(gx_ - 2, gx_ + 3):
        for j in range(gy_ - 2, gy_ + 3):
            for (ox_, oy_, or_) in eb_grid.get((i, j), ()):
                if math.hypot(x - ox_, y - oy_) < 0.7 * (r + or_):
                    return False
    return True


def scree(C, N, u, s_skin, zbot, hw, mass, jts, rr, closed):
    nu = len(u)
    L = u[-1]
    sup = np.clip((hw - 6.0) / 30.0, 0.0, 1.6)
    foot = C + N * s_skin[:, None]
    ok = (dist_seg(foot, CT, CF) > 12.0) & (np.linalg.norm(foot - P_XY, axis=-1) > 16.0)
    if not closed:
        ok &= (u > 6.0) & (u < L - 6.0)
    sup = np.where(ok, sup, 0.0)
    # sources : tablier tout du long + cones sous les ravines (minima de masse) et sous une grande fente sur deux
    src = []                                                     # (u centre, force, est un cone)
    for cls, dens in EB_DENS.items():
        n = rr.poisson(dens * float(np.sum(sup)) * DU)
        for uu in rr.choice(u, n, p=sup / max(np.sum(sup), 1e-9)) if n else []:
            src.append((cls, uu + rr.uniform(-DU, DU), 1.0, False))
    # une ravine = un passage continu ou la masse tombe sous 0,35 : un cone en son milieu
    lab, nr = ndi.label(mass < 0.35)
    rav = [int(np.mean(np.nonzero(lab == i)[0])) for i in range(1, nr + 1)]
    cones = [(u[i], 1.0 * sup[i]) for i in rav] + [(uj, 0.6 * sup[min(nu - 1, int(uj / DU))]) for uj in jts if uj < L and rr.random() < 0.5]
    for uc, st in cones:
        if st <= 0.05:
            continue
        for cls, k in EB_CONE.items():
            for _ in range(rr.poisson(k * st)):
                src.append((cls, uc, st, True))
    for cls, uc, st, cone in src:
        lo_, hi_, ex_ = EB_REACH[cls]
        j0 = min(nu - 1, max(0, int(round(uc / DU))))
        R = float(np.clip(0.35 * hw[j0], 6.0, 18.0))
        if cone:
            s = R * rr.random() ** (ex_ * 0.8)
            uu = uc + rr.normal(0.0, (2.5 + 0.8 * s) / 2.2)
        else:
            s = lo_ + (hi_ - lo_) * rr.random() ** ex_ * min(1.0, 0.6 + 0.4 * sup[j0])
            uu = uc
        j = int(round(uu / DU)) % nu if closed else int(round(uu / DU))
        if j < 0 or j >= nu or sup[j] <= 0.0:
            continue
        a_, b_ = EB_SIZE[cls]
        size = a_ + (b_ - a_) * rr.random() ** 1.8
        rad = 0.5 * size
        p = C[j] + N[j] * (s_skin[j] + s + (rad * 0.8 if cls < 2 else 0.0))
        gr_ = int(round(p[1] / RES + OY))
        gc_ = int(round(p[0] / RES + OX))
        if not eb_dry(p[0], p[1], gr_, gc_) or slope[gr_, gc_] > 40.0 or dist_seg(p[None, :], CT, CF)[0] < 10.0:
            continue
        if cls < 2:
            if not eb_free(p[0], p[1], rad):
                continue
            eb_grid.setdefault((int(p[0] // 4), int(p[1] // 4)), []).append((p[0], p[1], rad))
        tilt = 14.0 if cls == 0 else 22.0
        eboulis.append([round(p[0] * 100.0, 1), round(p[1] * 100.0, 1), round(float(hgt(p[0], p[1])) * 100.0, 1),
                        round(rr.uniform(0.0, 360.0), 1), round(size, 2), cls, round(rr.uniform(-tilt, tilt), 1), round(rr.uniform(-tilt, tilt), 1)])
        if cls == 0:
            # cailloux et graviers serres autour du bloc (il s'est brise en tombant)
            for _ in range(rr.integers(4, 9)):
                ang = rr.uniform(0.0, 2.0 * math.pi)
                dd = rad * rr.uniform(0.9, 1.8)
                q = p + dd * np.array([math.cos(ang), math.sin(ang)])
                gr_ = int(round(q[1] / RES + OY))
                gc_ = int(round(q[0] / RES + OX))
                if not eb_dry(q[0], q[1], gr_, gc_):
                    continue
                c2 = 2 if rr.random() < 0.75 else 3
                a_, b_ = EB_SIZE[c2]
                eboulis.append([round(q[0] * 100.0, 1), round(q[1] * 100.0, 1), round(float(hgt(q[0], q[1])) * 100.0, 1),
                                round(rr.uniform(0.0, 360.0), 1), round(a_ + (b_ - a_) * rr.random() ** 1.5, 2), c2,
                                round(rr.uniform(-20, 20), 1), round(rr.uniform(-20, 20), 1)])


S_GRID = np.arange(-45.0, 45.01, 0.5)
Z_BENCH = BAS_Z + 22.5      # corniche du cirque et premier gradin de la chute (m)
FALL_FWD = 5.4              # paroi derriere la chute par rapport au terrain (m) : -1 avant, en retrait dans une niche
FALL = False
chute = None
racines = {"vertices": [], "triangles": [], "uvs": [], "colors": [], "normals": []}
N_ROOTS = [0]
# points d'accroche des lierres du Rain Forest Pack (build_depart.py) : [x, y, z du haut (cm), cap de la normale (deg),
# longueur libre (m), 0, sorte] ; sorte 0 lierre pendu devant les saillies, 1 plante plaquee (monstera, philodendron)
# la ou la paroi est droite, 2 fougere pendue au rebord
lierres = []


# plantes des corniches du cirque (9 dec., photo de reference : la corniche a mi-hauteur et les gradins sont couverts de
# fougeres et de buissons, des fougeres pendent au nez des replats) : [x, y, z (cm), cap de la normale (deg), sorte, profondeur
# du replat (m)] ; sorte 0 plante posee sur le replat, 1 plante pendue au nez du replat
corniche = []


def shelf_plants(C, N, Z, S, w_cq, duf, has_fall, sd):
    rr = np.random.default_rng(sd + 19000)
    nu = len(C)
    du = float(np.median(np.linalg.norm(np.diff(C, axis=0), axis=1)))
    for jj in range(nu):
        if w_cq[jj] < 0.3:
            continue
        zc, sc = Z[::-1, jj], S[::-1, jj]                 # du haut vers le bas
        yaw = math.degrees(math.atan2(N[jj, 1], N[jj, 0]))
        i = 2
        while i < len(zc) - 3:
            # replat : la peau avance de plus de 1,2 m en moins de 1,3 m de haut
            k = i
            while k < len(zc) - 1 and zc[i] - zc[k] < 1.3:
                k += 1
            dep = float(sc[k] - sc[i])
            if dep < 1.2 or zc[k] < BAS_Z + 0.8:
                i += 1
                continue
            z_sh = float(zc[i]) - 0.15                                # dessus du replat (m)
            wet_axis = has_fall and abs(duf[jj]) < 5.5 and z_sh < float(zc[0]) - 6.0
            if not wet_axis:
                n_p = rr.poisson((1.5 if z_sh < Z_BENCH - 1.0 else 0.75) * du * min(dep, 6.0))   # bas du cirque : gradins tres verts (photo)
                for _ in range(n_p):
                    f = rr.uniform(0.12, 0.92)
                    s_at = float(sc[i]) + f * dep
                    # hauteur de la peau a cette distance (entre i et k)
                    seg_s, seg_z = sc[i:k + 1], zc[i:k + 1]
                    z_at = float(np.interp(s_at, seg_s, seg_z)) if np.all(np.diff(seg_s) >= 0) else z_sh
                    off = rr.uniform(-0.5, 0.5) * du
                    x = C[jj, 0] + N[jj, 0] * s_at - N[jj, 1] * off
                    y = C[jj, 1] + N[jj, 1] * s_at + N[jj, 0] * off
                    corniche.append([round(float(x) * 100, 1), round(float(y) * 100, 1), round(z_at * 100, 1), round(yaw, 1), 0, round(dep, 2)])
                if rr.random() < 0.16 * du / 0.5:
                    s_at = float(sc[k]) + 0.1
                    x = C[jj, 0] + N[jj, 0] * s_at
                    y = C[jj, 1] + N[jj, 1] * s_at
                    corniche.append([round(float(x) * 100, 1), round(float(y) * 100, 1), round(float(zc[k]) * 100 + 20, 1), round(yaw, 1), 1, round(dep, 2)])
            i = k + 1


def ivy_anchors(C, N, Z, S, ztop, zbot, jj, rr):
    z0 = ztop[jj] - rr.uniform(0.2, 0.8)
    room = z0 - zbot[jj] - 1.0
    if room < 3.0:
        return
    yaw = math.degrees(math.atan2(N[jj, 1], N[jj, 0]))
    tg = np.array([-N[jj, 1], N[jj, 0]])
    for _ in range(int(rr.integers(1, 4))):
        L = min(rr.uniform(4.0, 9.5), room)
        zs = np.arange(z0, z0 - L, -0.4)
        sw = np.interp(zs[::-1], Z[:, jj], S[:, jj])[::-1]
        off = rr.uniform(-1.2, 1.2)
        sw_p = sw[zs > z0 - 4.5]                        # une plante plaquee fait 4 a 5 m
        kind = 1 if float(sw_p.max() - sw_p.min()) < 0.8 and rr.random() < 0.45 else 0
        if kind == 1:
            sw = sw_p
            L = min(L, 4.5)
        s_at = float(sw.max()) + (0.08 if kind == 1 else 0.3)
        x = C[jj, 0] + N[jj, 0] * s_at + tg[0] * off
        y = C[jj, 1] + N[jj, 1] * s_at + tg[1] * off
        lierres.append([round(float(x) * 100, 1), round(float(y) * 100, 1), round(float(z0) * 100, 1), round(yaw, 1), round(float(L), 2), 0.0, kind])
    if rr.random() < 0.5:
        s_at = float(np.interp(z0, Z[:, jj], S[:, jj])) + 0.2
        x = C[jj, 0] + N[jj, 0] * s_at
        y = C[jj, 1] + N[jj, 1] * s_at
        lierres.append([round(float(x) * 100, 1), round(float(y) * 100, 1), round(float(z0) * 100 + 30, 1), round(yaw, 1), 1.5, 0.0, 2])


def hanging_roots(C, N, Z, S, ztop, zbot, dct, sd):
    """Racines et lianes pendues au rebord du cirque (concept art) : faisceaux de brins qui tombent de 3 a 24 m en
    epousant les saillies de la paroi (jamais dedans), un peu ondulants ; rien devant la chute elle-meme."""
    rr = np.random.default_rng(sd + 18000)
    nu = len(C)
    j = int(rr.integers(0, 6))
    V_, T_, UV_, C_, N_ = racines["vertices"], racines["triangles"], racines["uvs"], racines["colors"], racines["normals"]
    r_ivy = np.random.default_rng(sd + 19000)          # tirage a part : les racines restent les memes
    while j < nu:
        step = int(rr.uniform(1.2, 4.5) / DU)
        if not (9.0 < dct[j] < 70.0) or ztop[j] - zbot[j] < 15.0 or rr.random() < 0.25:
            j += step
            continue
        tg = np.array([-N[j, 1], N[j, 0]])
        ivy_anchors(C, N, Z, S, ztop, zbot, j, r_ivy)
        for _ in range(int(rr.integers(2, 7))):
            jj = min(nu - 1, max(0, j + int(rr.integers(-2, 3))))
            z0 = ztop[jj] - rr.uniform(0.6, 1.6)
            L = min(3.0 + rr.exponential(7.0), 24.0, z0 - zbot[jj] - 1.0)
            if L < 2.5:
                continue
            rad = rr.uniform(0.015, 0.05) if rr.random() < 0.8 else rr.uniform(0.06, 0.1)
            zs = np.arange(z0, z0 - L, -0.5)
            sw = np.interp(zs[::-1], Z[:, jj], S[:, jj])[::-1]
            s0 = float(sw[0]) + 0.25
            s_r = np.maximum(s0, np.maximum.accumulate(sw + 0.18 + rad))        # passe devant chaque saillie, sans y rentrer
            side = 0.25 * np.sin(zs * rr.uniform(0.2, 0.5) + rr.uniform(0, 6.3)) * np.clip((z0 - zs) / 4.0, 0, 1) + rr.uniform(-0.4, 0.4)
            px = C[jj, 0] + N[jj, 0] * s_r + tg[0] * side
            py = C[jj, 1] + N[jj, 1] * s_r + tg[1] * side
            base_i = len(V_)
            nr = len(zs)
            for i in range(nr):
                r_i = rad * (1.0 - 0.6 * i / max(nr - 1, 1))
                for k in range(6):
                    a_ = 2 * math.pi * k / 6
                    ox, oy = math.cos(a_) * N[jj, 0] + math.sin(a_) * tg[0], math.cos(a_) * N[jj, 1] + math.sin(a_) * tg[1]
                    V_.append([round((px[i] + ox * r_i) * 100, 1), round((py[i] + oy * r_i) * 100, 1), round(zs[i] * 100, 1)])
                    N_.append([round(ox, 3), round(oy, 3), 0.0])
                    UV_.append([k / 6.0, round((z0 - zs[i]) / 1.5, 3)])
                    C_.append([1.0, 1.0, 1.0, 1.0])
            for i in range(nr - 1):
                for k in range(6):
                    a0, a1 = base_i + i * 6 + k, base_i + i * 6 + (k + 1) % 6
                    b0, b1 = a0 + 6, a1 + 6
                    T_ += [a0, b0, a1, a1, b0, b1]
            N_ROOTS[0] += 1
        j += step


G_ = 9.81


def water_curtain(C, N, u, Z, S, s_ref, ztop, zbot, duf, j_f, sd):
    """Eau de la chute : deux filets en chute libre depuis la levre, puis voiles qui s'elargissent sur les gradins
    jusqu'au bassin. Un rideau de colonnes (pas de la paroi) x rangs (0,5 m), pose devant la peau S(z) de la paroi."""
    cols = np.where(np.abs(duf) <= 13.0)[0]
    zt_f = float(ztop[j_f])
    z_e = zt_f - 3.5                                    # nez de la levre
    zs = np.arange(zt_f - 0.3, BAS_Z - 0.4, -0.5)
    nr, nc = len(zs), len(cols)
    Sz = np.stack([np.interp(zs[::-1], Z[:, j], S[:, j])[::-1] for j in cols], 1)          # (nr, nc) peau a chaque rang
    s_e = np.array([np.interp(z_e, Z[:, j], S[:, j]) for j in cols])
    # 9 dec. (Hugo : « la cascade suit trop la forme de la falaise, c'est cense etre un gros flux d'eau rapide, avec du
    # debit ; on a l'impression qu'elle est plate ») : un jet puissant qui quitte la levre avec de la vitesse, passe
    # devant tous les gradins et tombe d'un trait dans le bassin. Vitesse au bord = ce qu'il faut pour degager la roche
    # d'au moins 1,2 m sur l'axe, entre 2,5 et 6 m/s
    dfu = duf[cols]
    axe0 = np.abs(dfu - 0.2) < 6.0
    t_ = np.sqrt(2.0 * np.maximum(z_e - zs, 0.0) / G_)
    bas_ = zs < z_e - 2.0
    besoin = (Sz[bas_][:, axe0] + 1.2 - s_e[None, axe0] - 0.35) / t_[bas_][:, None]
    V0 = float(np.clip(besoin.max(), 2.5, 6.0))
    print("chute : jet a %.1f m/s au bord (il en fallait %.1f pour passer devant les gradins), entree dans le bassin a %.1f m de la levre"
          % (V0, float(besoin.max()), V0 * float(t_[-1])))
    # photo de reference : une colonne principale, un filet fin sur sa gauche (+s est a gauche vu du bassin)
    STREAMS = ((0.2, 7.2, 0.085, 1.0), (6.6, 1.3, 0.02, 0.8))      # centre (m), largeur a la levre (m), elargissement par metre de chute, couverture
    s_fall = s_e[None, :] + 0.35 + V0 * np.sqrt(2.0 * np.maximum(z_e - zs[:, None], 0.0) / G_)
    on_rock = Sz + 0.3 >= s_fall
    s_w = np.where(zs[:, None] >= z_e, Sz + 0.22, np.maximum(s_fall, Sz + 0.3))
    # epaisseur : le jet est bombe (le milieu tombe 1,6 m devant ses bords), et il ondule un peu d'avant en arriere
    drop_ = np.maximum(z_e - zs, 0.0)[:, None]
    wj = 7.2 + 0.085 * drop_
    bombe = np.sqrt(np.clip(1.0 - (np.abs(dfu[None, :] - 0.2) / (0.5 * wj + 0.6)) ** 2, 0.0, 1.0))
    s_w = s_w + sstep(0.0, 5.0, drop_) * (2.3 * bombe + 0.25 * np.sin(0.9 * dfu[None, :] + 0.35 * zs[:, None]))
    # rang d'impact : premiere fois, sous le nez de la levre, ou la roche rattrape la chute (au droit des filets)
    hit = np.full(nc, nr - 1)
    for c in range(nc):
        idx = np.where(on_rock[:, c] & (zs < z_e - 2.0))[0]
        if len(idx) and V0 >= 5.99:                     # le jet ne touche la roche que s'il n'a pas pu la degager
            hit[c] = idx[0]
    jc = [int(np.argmin(np.abs(dfu - st[0]))) for st in STREAMS]
    z_hit = float(zs[hit[jc[0]]])
    rr = np.random.default_rng(sd + 16000)
    fing = 0.5 + 0.5 * noise1(dfu - dfu.min() + 3.0, 1.7, sd + 16100)
    A = np.zeros((nr, nc))
    R = np.zeros((nr, nc))
    # paliers sous la corniche (photo de reference) : a chaque marche de la roche l'eau s'etale en une ligne d'ecume, puis
    # retombe en voiles separes, plus larges d'un palier a l'autre et jamais aux memes endroits
    axe = np.abs(dfu - 0.2) < 3.0
    Sc = np.median(Sz[:, axe], axis=1)
    marche = np.concatenate([[False], np.diff(Sc) > 0.35]) & (zs < z_hit)
    palier = np.cumsum(marche & ~np.concatenate([[False], marche[:-1]]))
    print("chute : %d paliers sous la corniche" % int(palier[-1]))
    # la colonne n'est pas un rectangle : elle derive un peu et sa largeur respire en tombant (rien a la levre)
    fz_ = sstep(0.0, 6.0, z_e - zs)
    derive = 0.5 * fz_ * noise1(zs - zs.min() + 5.0, 9.0, sd + 16300)
    souffle = 1.0 + 0.2 * fz_ * noise1(zs - zs.min() + 5.0, 5.0, sd + 16301)
    bord = 0.45 * noise1(zs - zs.min() + 5.0, 2.2, sd + 16302)
    # meches : les bords de la colonne se defont en filets verticaux inegaux (photo : contour effiloche, jamais une regle)
    meche = sstep(0.2, 0.8, 0.5 + 0.5 * noise1(dfu - dfu.min() + 3.0, 0.55, sd + 16400))
    for i, zz in enumerate(zs):
        ax = 0.2 + float(derive[i])
        if zz >= z_hit:
            a_ = np.zeros(nc)
            for k_s, (st, w0, wk, am) in enumerate(STREAMS):
                ws = (w0 + wk * max(z_e - zz, 0.0)) * float(souffle[i])
                st = st + float(derive[i])
                if k_s:
                    am = am * sstep(z_hit, z_hit + 6.0, zz)          # le filet fin se defait avant la corniche (pas de bout carre)
                cl = 1.0 - sstep(0.18 * ws, 0.5 * ws + 0.55, np.abs(dfu - st))      # cloche douce
                if not k_s:
                    plein = 1.0 - sstep(0.10 * ws, 0.34 * ws, np.abs(dfu - st))
                    cl = cl * (plein + (1.0 - plein) * (0.25 + 0.75 * meche))
                    cl = np.minimum(cl, 1.0)
                a_ = np.maximum(a_, am * cl)
            A[i] = a_
            # les filets longs passent aux voiles sur les 6 derniers metres avant la corniche (pas de ligne nette a l'impact)
            R[i] = 1.0 - sstep(2.0, 5.2, np.abs(dfu - ax)) * (1.0 - sstep(z_hit, z_hit + 6.0, zz))
        else:
            # sous la corniche : la colonne continue, dense au milieu, et s'ouvre en voiles sur les gradins
            kp = int(palier[i])
            # (essai 13 : coeur etroit et voiles a trous francs = des trous rectangulaires, « tete de mort ».) Le coeur reste
            # plein sur 6 m, seuls les bords s'effilochent en voiles fins, un peu plus larges a chaque palier
            # (essai 14 : largeur par palier = un escalier de rectangles.) La largeur grandit en continu et ondule
            hw = min(5.4 + (z_hit - zz) * 0.16 + float(bord[i]), 8.2)        # 8 m : les voiles restent dans la trouee laissee par les falaises du bas
            fk = sstep(0.25, 0.75, 0.5 + 0.5 * noise1(dfu - dfu.min() + 3.0 + 7.3 * kp, 0.8, sd + 16200 + kp))
            # (essai eau5 : vu du pied, les paliers symetriques dessinaient une pyramide a marches nettes.) Chaque palier se
            # decale d'un cote ou de l'autre, ses voiles lateraux sont des meches separees et son bord s'etire sur 3 m
            # (essai eau6 : decalage par palier = des blocs rectangulaires decales.) Le decalage ondule en continu avec la hauteur
            dec = (0.9 * math.sin(0.42 * zz + 0.7) + 0.35 * math.sin(1.3 * zz + 2.0)) * sstep(0.0, 4.0, z_hit - zz)
            voile = (1.0 - sstep(hw - 3.0, hw + 0.4, np.abs(dfu - ax - dec))) * (0.08 + 0.92 * fk)
            coeur = 1.0 - sstep(2.0, 5.0, np.abs(dfu - ax - 0.4 * dec))
            A[i] = np.maximum(voile, coeur)
            if marche[i]:
                A[i] = np.maximum(A[i], 0.7 * (1.0 - sstep(hw - 3.0, hw + 0.4, np.abs(dfu - ax - dec))) * (0.4 + 0.6 * fk))          # ecume sur la marche
            R[i] = sstep(z_hit - 5.0, z_hit, zz) * coeur          # la colonne garde ses filets longs sur quelques metres
    A[:2] *= np.array([0.0, 0.6])[:, None]                 # sort du ruisseau du plateau
    A[-1] *= 0.5
    PX = C[cols, 0][None, :] + N[cols, 0][None, :] * s_w
    PY = C[cols, 1][None, :] + N[cols, 1][None, :] * s_w
    PZ = np.broadcast_to(zs[:, None], (nr, nc))
    Pw = np.stack([PX, PY, PZ], -1)
    vl = np.concatenate([np.zeros((1, nc)), np.cumsum(np.linalg.norm(np.diff(Pw, axis=0), axis=-1), axis=0)], 0)
    UVw = np.stack([np.broadcast_to(dfu[None, :], (nr, nc)), vl], -1)
    Pu = np.gradient(Pw, axis=1)
    Pv = np.gradient(Pw, axis=0)
    nrm = np.cross(Pu, Pv)
    nrm /= np.linalg.norm(nrm, axis=-1, keepdims=True) + 1e-9
    if float(np.mean(nrm[..., 0] * N[cols, 0][None, :] + nrm[..., 1] * N[cols, 1][None, :])) < 0:
        nrm = -nrm
    tri = []
    for i in range(nr - 1):
        for c in range(nc - 1):
            if max(A[i, c], A[i, c + 1], A[i + 1, c], A[i + 1, c + 1]) <= 0.01:
                continue
            a_, b_, c_, e_ = i * nc + c, i * nc + c + 1, (i + 1) * nc + c, (i + 1) * nc + c + 1
            tri += [a_, e_, b_, a_, c_, e_]
    # G = levre vitreuse (references de Hugo du 9 dec. : nappe lisse et bleutee qui bascule, puis filets blancs)
    vitre = np.broadcast_to((1.0 - sstep(1.5, 8.0, z_e - zs))[:, None], A.shape) * (zs[:, None] < z_e + 1.0)
    col = np.stack([R, vitre, np.ones_like(A), A], -1)
    # brume : a l'impact des filets sur les gradins et a l'entree de l'eau dans le bassin
    def at(i, c):
        return [round(float(PX[i, c]) * 100, 1), round(float(PY[i, c]) * 100, 1), round(float(zs[i]) * 100, 1)]
    c0 = int(np.argmin(np.abs(dfu)))
    brume = [at(int(np.argmin(np.abs(zs - z_hit))), c0) + [9.0], at(nr - 1, c0) + [14.0]]
    lip_pt = [float(C[j_f, 0] + N[j_f, 0] * float(np.interp(z_e, Z[:, j_f], S[:, j_f]))), float(C[j_f, 1] + N[j_f, 1] * float(np.interp(z_e, Z[:, j_f], S[:, j_f])))]
    # le repere du cirque (d, s) garde son origine au pied de la roche (toutes les poses en dependent) ; « pied » est
    # l'endroit ou le jet entre dans le bassin
    s_b = float(Sz[-1, c0]) + 0.3
    base_pt = [float(C[cols[c0], 0] + N[cols[c0], 0] * s_b), float(C[cols[c0], 1] + N[cols[c0], 1] * s_b)]
    pied_pt = [float(PX[-1, c0]), float(PY[-1, c0])]
    print("chute : levre a %.1f m, impact des filets a %.1f m, voiles jusqu'au bassin (%.1f m), avancee des gradins %.1f m"
          % (z_e, z_hit, BAS_Z, float(np.max(S[:, j_f]) - s_ref[j_f])))
    return {"rideau": {"vertices": np.round(Pw.reshape(-1, 3) * 100.0, 1).tolist(), "triangles": tri,
                       "uvs": np.round(UVw.reshape(-1, 2), 3).tolist(), "colors": np.round(col.reshape(-1, 4), 3).tolist(),
                       "normals": np.round(nrm.reshape(-1, 3), 4).tolist()},
            "brume": brume, "levre_cm": [lip_pt[0] * 100, lip_pt[1] * 100, z_e * 100], "base_cm": [base_pt[0] * 100, base_pt[1] * 100, BAS_Z * 100],
            "pied_cm": [pied_pt[0] * 100, pied_pt[1] * 100, BAS_Z * 100], "impact_m": z_hit, "normale": [float(N[j_f, 0]), float(N[j_f, 1])]}


TAN_END = math.tan(math.radians(30.0))
TAN_TOP = math.tan(math.radians(20.0))      # le haut va jusqu'au bord du plateau (l'epaule arrondie est couverte)
morceaux, stats = [], []
seg_id = 0
preview = []
for c in contours:
    xy = np.stack([(c[:, 1] - OX) * RES, (c[:, 0] - OY) * RES], 1)
    if len(xy) < 10:
        continue
    closed = np.linalg.norm(xy[0] - xy[-1]) < 3.0
    C = resample(xy, DU)
    if len(C) * DU < 40.0:
        continue
    C = ndi.gaussian_filter1d(C, 6.0 / DU, axis=0, mode="wrap" if closed else "nearest")
    T_ = np.gradient(C, axis=0)
    T_ /= np.linalg.norm(T_, axis=1, keepdims=True) + 1e-9
    N = np.stack([T_[:, 1], -T_[:, 0]], 1)
    # la normale va vers le bas de la pente (exterieur de la falaise)
    down = hgt(C[:, 0] + N[:, 0] * 4, C[:, 1] + N[:, 1] * 4) - hgt(C[:, 0] - N[:, 0] * 4, C[:, 1] - N[:, 1] * 4)
    sg = np.sign(ndi.uniform_filter1d(-np.sign(down), int(20 / DU) | 1, mode="nearest"))
    sg[sg == 0] = 1.0
    N *= sg[:, None]
    nu = len(C)
    # profils perpendiculaires : haut et pied de la paroi, position de la paroi a chaque altitude
    PX = C[:, 0, None] + N[:, 0, None] * S_GRID[None, :]
    PY = C[:, 1, None] + N[:, 1, None] * S_GRID[None, :]
    HS = hgt(PX, PY).reshape(nu, -1)
    dHds = -np.gradient(HS, 0.5, axis=1)          # positif quand ca descend vers l'exterieur
    i0 = len(S_GRID) // 2
    i_top = np.zeros(nu, int)
    i_bot = np.zeros(nu, int)
    for j in range(nu):
        a = i0
        while a > 2 and (dHds[j, a] > TAN_TOP or dHds[j, a - 1] > TAN_TOP):
            a -= 1
        b = i0
        while b < len(S_GRID) - 3 and (dHds[j, b] > TAN_END or dHds[j, b + 1] > TAN_END):
            b += 1
        i_top[j], i_bot[j] = a, b
    ztop = ndi.gaussian_filter1d(ndi.median_filter(HS[np.arange(nu), i_top], 9, mode="nearest"), 3.0, mode="nearest")
    zbot = ndi.gaussian_filter1d(ndi.median_filter(HS[np.arange(nu), i_bot], 9, mode="nearest"), 3.0, mode="nearest")
    if np.max(ztop - zbot) < 10.0:
        continue
    # chute du cirque (concept art de Hugo, 8 dec.) : bande de paroi autour de la colonne la plus proche de la levre
    dct = np.hypot(C[:, 0] - CT[0], C[:, 1] - CT[1])
    j_f = int(np.argmin(dct))
    wL = np.zeros(nu)                                  # gradins et retrait (+-12 m, fondu a 20 m)
    wO = np.zeros(nu)                                  # levre en surplomb (+-6 m, fondu a 11 m)
    duf = np.zeros(nu)
    if dct[j_f] < 25.0 and not FALL:
        duf = np.arange(nu) * DU - j_f * DU
        if closed:
            duf = (duf + nu * DU / 2) % (nu * DU) - nu * DU / 2
        wL = 1.0 - sstep(12.0, 20.0, np.abs(duf))
        wO = 1.0 - sstep(6.0, 11.0, np.abs(duf))
    zlo, zhi = zbot - 2.5, ztop - 0.2
    zlo = np.where(wL > 0.0, np.minimum(zlo, BAS_Z - 3.2), zlo)        # les gradins descendent sous l'eau du bassin
    nv = int(math.ceil(np.max(zhi - zlo) / DZ)) + 1
    vq = np.linspace(0.0, 1.0, nv)
    Z = zlo[None, :] + vq[:, None] * (zhi - zlo)[None, :]           # (nv, nu)
    # position de la paroi du terrain a chaque altitude (profil rendu monotone entre le haut et le pied)
    SB = np.zeros((nv, nu))
    for j in range(nu):
        a, b = i_top[j], i_bot[j]
        hs = np.minimum.accumulate(HS[j, a:b + 1])
        ss = S_GRID[a:b + 1]
        SB[:, j] = np.interp(Z[:, j], hs[::-1], ss[::-1], left=ss[-1], right=ss[0])
    u = np.arange(nu) * DU
    U = np.broadcast_to(u[None, :], (nv, nu))
    BX = C[None, :, 0] + N[None, :, 0] * SB
    BY = C[None, :, 1] + N[None, :, 1] * SB
    sd = SEED + 97 * seg_id
    # grandes masses separees par des ravines
    g = 0.55 * noise1(u, 46.0, sd + 1) + 0.3 * noise1(u, 19.0, sd + 2) + 0.15 * noise1(u, 8.0, sd + 3)
    mass = sstep(-0.45, 0.35, g)                       # 0 fond de ravine, 1 masse pleine
    bulge_amp = 1.0 + 0.35 * noise1(u, 33.0, sd + 4)
    hn = np.clip((Z - zbot[None, :]) / np.maximum(ztop - zbot, 1.0)[None, :], 0.0, 1.0)
    # grandes masses (jusqu'a ~12 m en avant) qui montent en contreforts depuis le pied
    # cirque de la cascade (photo de reference de Hugo, 9 dec.) : un amphitheatre d'un seul tenant, pas de grosses masses
    # bombees ; la paroi y est une suite de bancs a plat, coupee a mi-hauteur par une corniche
    w_cq = 1.0 - sstep(60.0, 90.0, dct)
    B = MASS_AMP * (1.0 - 0.8 * w_cq[None, :]) * bulge_amp[None, :] * mass[None, :] * np.sin(np.pi * np.clip(hn * 1.03, 0.0, 1.0)) ** 0.4
    # bancs, decoupes en dalles par des diaclases verticales : chaque dalle a son retrait et ses pentes (faces planes)
    k, q = strata_at(BX, BY, Z)
    hk = ST_H[k]
    blk = np.zeros_like(Z)
    rim = np.zeros_like(Z)
    for kk in np.unique(k):
        sel = k == kk
        r_ = np.random.default_rng(sd + 5000 + int(kk))
        T = ST_T[kk]
        if ST_H[kk] < SOFT:
            # banc tendre : sillon creuse en gorge sous le banc du dessus
            depth = r_.uniform(1.0, 2.4) * (1.0 - ST_H[kk] / SOFT * 0.5)
            wob = 0.75 + 0.25 * noise1(U[sel], 9.0, sd + 6000 + int(kk))
            blk[sel] = -depth * wob * np.sin(np.pi * q[sel]) ** 0.6
            continue
        # largeur des dalles : plus large dans les gros bancs ; diaclases en zigzag (pas des briques)
        wmin, wmax = 4.0 + 0.7 * T, 10.0 + 2.2 * T
        cuts = np.cumsum(r_.uniform(wmin, wmax, int(u[-1] / wmin) + 4)) - r_.uniform(0.0, wmax)
        uu = U[sel] + 1.1 * noise2(U[sel], Z[sel], 7.0, 2.2, sd + 6500 + int(kk)) + 0.35 * noise2(U[sel], Z[sel], 1.6, 0.8, sd + 6600 + int(kk))
        jb = np.searchsorted(cuts, uu)
        c0 = np.where(jb > 0, cuts[np.maximum(jb - 1, 0)], cuts[0] - wmax)
        c1 = cuts[np.minimum(jb, len(cuts) - 1)]
        w = np.maximum(c1 - c0, 0.5)
        lu = np.clip((uu - c0) / w, 0.0, 1.0)              # 0..1 dans la dalle
        nb = len(cuts) + 1
        # retrait des dalles : surtout une ondulation lente du banc, un peu de hasard par dalle (beaucoup de joints fermes)
        amp = 0.8 + 2.6 * ST_H[kk]
        slow = 0.5 + 0.5 * noise1(np.clip(cuts, 0.0, None), 30.0, sd + 6700 + int(kk))
        off = amp * (0.65 * np.concatenate([[slow[0]], slow]) + 0.35 * r_.uniform(0.0, 1.0, nb) ** 1.6)
        tu = r_.normal(0.0, 0.07, nb)
        tz = r_.normal(0.0, 0.14, nb)
        qz = (q[sel] - 0.5) * T
        face = off[jb] + tu[jb] * (lu - 0.5) * w + tz[jb] * qz
        face += 0.35 * noise2(U[sel], Z[sel], 3.5, 2.5, sd + 6800 + int(kk))      # faces bosselees, pas planes
        # aretes usees : arrondi irregulier, plus profond par endroits
        eu = np.minimum(lu, 1.0 - lu) * w
        ez = np.minimum(q[sel], 1.0 - q[sel]) * T
        wear = 0.5 + 0.5 * noise2(U[sel], Z[sel], 2.4, 1.3, sd + 7000 + int(kk))
        ed = np.minimum(eu / (0.6 + 1.2 * wear), ez / (0.35 + 0.6 * wear))
        blk[sel] = face - (0.2 + 0.8 * wear) * (1.0 - sstep(0.0, 1.0, ed))
        rim[sel] = 1.0 - sstep(0.0, 1.0, ed)
    # grandes diaclases qui traversent plusieurs bancs : fentes verticales
    r_ = np.random.default_rng(sd + 9000)
    jts = np.cumsum(r_.uniform(9.0, 30.0, int(u[-1] / 9.0) + 3))
    vz = Z - zlo.min()
    uz = U + 1.4 * noise2(U, vz, 11.0, 4.0, sd + 9050)
    crack = np.zeros_like(Z)
    for uj in jts:
        dj = np.abs(uz - uj)
        crack = np.maximum(crack, (1.0 - sstep(0.0, r_.uniform(0.6, 1.4), dj)) * r_.uniform(0.8, 2.4))
    crack_z = sstep(-0.6, 0.2, noise2(U, vz, 40.0, 14.0, sd + 9100))  # la fente s'interrompt par endroits
    # erosion : cannelures verticales creusees par le ruissellement, du haut vers le bas, qui recoupent les bancs
    # (casse l'aspect de murs empiles) ; plus marquees dans les ravines
    r_ = np.random.default_rng(sd + 9500)
    flute = np.zeros_like(Z)
    ufl = U + 0.7 * noise2(U, vz, 5.0, 6.0, sd + 9550) + 0.25 * noise2(U, vz, 1.5, 2.0, sd + 9560)
    uf = r_.uniform(0.0, 4.0)
    while uf < u[-1] + 2.0:
        w, dep, reach = r_.uniform(0.6, 1.5), r_.uniform(0.35, 1.0), r_.uniform(0.25, 0.95)
        j0, j1 = max(0, int((uf - 4.0) / DU)), min(nu, int((uf + 4.0) / DU) + 1)
        if j1 > j0:
            prof = 1.0 - sstep(0.0, w, np.abs(ufl[:, j0:j1] - uf))
            ext = sstep(1.0 - reach, 1.0 - reach + 0.18, hn[:, j0:j1])
            flute[:, j0:j1] = np.maximum(flute[:, j0:j1], dep * prof * ext)
        uf += r_.uniform(2.5, 7.0)
    flute *= (0.6 + 0.8 * (1.0 - mass[None, :]))
    rough = 0.5 * noise2(U, vz, 9.0, 7.0, sd + 9) + 0.15 * noise2(U, vz, 2.2, 1.6, sd + 5) + 0.06 * noise2(U, vz, 0.9, 0.7, sd + 6)
    # paroi plus droite que la pente du terrain : le haut avance, le pied reste au pied du terrain
    lean = np.clip(LEAN * (Z - zbot[None, :]), 0.0, LEAN_MAX)
    # dans le cirque de la cascade (terrain deja presque vertical), pas plus d'avance que le retrait du terrain + 1 m
    SB_foot = np.array([np.interp(zbot[j], Z[:, j], SB[:, j]) for j in range(nu)])
    lean = lean * (1.0 - w_cq[None, :]) + np.minimum(lean, np.maximum(SB_foot[None, :] - SB, 0.0) + 1.0) * w_cq[None, :]
    # corniche du cirque : la moitie basse de la paroi avance de 4 a 7 m (replat ou pousse la vegetation, comme sur la photo),
    # puis deux marches plus basses ; niveau de la corniche = premier gradin de la chute
    lv_dip = DIP * (C[:, 0] * math.cos(DIP_A) + C[:, 1] * math.sin(DIP_A) - CT[0] * math.cos(DIP_A) - CT[1] * math.sin(DIP_A))
    bench = np.zeros_like(Z)
    lvb = Z_BENCH + 0.7 * noise1(u, 11.0, sd + 14000) + lv_dip
    for k_b, (dz_b, a_b) in enumerate(((0.0, 5.2), (-6.5, 1.6), (-13.5, 1.9))):
        lv_k = lvb + dz_b + (0.8 * noise1(u, 8.0, sd + 14100 + k_b) if k_b else 0.0)
        a_k = a_b * (0.75 + 0.5 * (0.5 + 0.5 * noise1(u, 14.0, sd + 14200 + k_b)))
        bench += a_k[None, :] * sstep(lv_k[None, :] + 0.2, lv_k[None, :] - 0.6, Z)
    bench *= w_cq[None, :]
    Dd = 1.2 + 3.0 * mass[None, :] * (1.0 - 0.6 * w_cq[None, :]) + B + lean + blk + rough - crack * crack_z - flute * (1.0 - 0.5 * w_cq[None, :]) + bench
    Dd = np.maximum(Dd, 0.3)
    if wL.max() > 0.0:
        # profil dessine en distance a la ligne (s) : levre en surplomb de 4,5 m en haut, paroi en retrait derriere la chute
        # libre, gradins sombres en bas qui avancent jusqu'a ~17 m ou l'eau s'etale en voiles (comme le concept art)
        FALL = True
        zb_f, zt_f = float(zbot[j_f]), float(ztop[j_f])
        LT = Z_BENCH - zb_f
        zmid = 0.5 * (zbot + ztop)
        s_ref = np.array([np.interp(zmid[j], Z[:, j], SB[:, j]) for j in range(nu)])
        rr_f = np.random.default_rng(sd + 15000)
        levels = [Z_BENCH]
        while levels[-1] > BAS_Z - 2.0:
            levels.append(levels[-1] - rr_f.uniform(2.2, 4.6))
        levels = np.array(levels)
        S_BOT = 13.2          # 9 dec. : le fond de la niche est revenu dans l'arc de la paroi (plus de fente de 10 m), le pied reste ou il etait
        R_ = S_BOT * np.sqrt(np.clip((zb_f + LT - levels[1:]) / LT, 0.0, 1.3))       # nez de chaque marche
        dR = np.diff(np.concatenate([[-1.0], R_]))                                   # saut a chaque niveau (depuis le retrait)
        narrow = np.clip(1.0 - 0.45 * (np.abs(duf) / 16.0) ** 2, 0.3, 1.0)           # marches plus courtes sur les cotes
        ledge = np.zeros_like(Z)
        for k_, (lv, dr) in enumerate(zip(levels[:-1], dR)):
            lv_j = lv + 0.45 * noise1(u, 7.0, sd + 15100 + k_) + DIP * (C[:, 0] * math.cos(DIP_A) + C[:, 1] * math.sin(DIP_A) - C[j_f, 0] * math.cos(DIP_A) - C[j_f, 1] * math.sin(DIP_A))
            dr_j = dr * narrow * (0.8 + 0.4 * (0.5 + 0.5 * noise1(u, 5.0, sd + 15200 + k_))) if k_ > 0 else dr * np.ones(nu)
            ledge += dr_j[None, :] * sstep(lv_j[None, :] + 0.15, lv_j[None, :] - 0.55, Z)
        oh = 3.2 * wO * (0.85 + 0.3 * (0.5 + 0.5 * noise1(u, 4.0, sd + 15300)))
        k_l = sstep(ztop[None, :] - 9.0, ztop[None, :] - 3.5, Z)
        s_d = s_ref[None, :] + FALL_FWD + (oh[None, :] + 1.0) * k_l + ledge
        Dd_f = s_d - SB + 0.35 * blk + 0.5 * rough
        # jamais derriere le terrain : sinon le Landscape passe devant et se lit comme un pan plat et pale derriere
        # la chute (essai 5 du Rain Forest Pack)
        sel = (wL[None, :] > 0.5) & (Z > BAS_Z)
        print("chute : peau derriere le terrain sur %.0f %% du cirque (jusqu'a %.1f m), ramenee devant"
              % (100.0 * np.mean(Dd_f[sel] < 0.35), -float(np.min(Dd_f[sel]))))
        Dd_f = np.maximum(Dd_f, 0.35 + 0.25 * rough)
        # 9 dec. : au-dessus de la corniche, la niche ne recule jamais de plus de 2,5 m (bords) a 5,5 m (axe de la chute)
        # par rapport a la paroi voisine : plus de fente rectangulaire, la chute sort d'un creux de la meme roche
        up_f = sstep(Z_BENCH + 0.5, Z_BENCH + 3.5, Z)
        core_f = 1.0 - sstep(4.0, 10.0, np.abs(duf))
        Dd_f = np.maximum(Dd_f, (Dd - 2.5 - 3.0 * core_f[None, :]) * up_f)
        Dd = Dd * (1.0 - wL[None, :]) + Dd_f * wL[None, :]
    # fondus : haut, pied, bouts, parois basses, cascade, bouche du porche
    f = sstep(ztop[None, :] - 0.2, ztop[None, :] - 1.8, Z) * sstep(zbot[None, :] - 1.0, zbot[None, :] + 2.0, Z)
    f = f * sstep(0.0, 12.0, np.minimum(u, u[-1] - u))[None, :] if not closed else f
    f = f * sstep(6.0, 14.0, ztop - zbot)[None, :]
    pxy = np.stack([BX, BY], -1)
    f = f * (1.0 - wL[None, :]) + sstep(ztop[None, :] - 0.2, ztop[None, :] - 1.8, Z) * wL[None, :]   # chute : seul le haut se replie
    dp = np.linalg.norm(pxy - P_XY, axis=-1)
    f = f * (1.0 - (1.0 - sstep(9.0, 18.0, dp)) * (1.0 - sstep(P_Z + 12.0, P_Z + 18.0, Z)))
    d = -0.45 + f * (0.45 + Dd)
    d = ndi.gaussian_filter(d, 0.6, mode="nearest") * (1.0 - w_cq[None, :]) + ndi.gaussian_filter(d, 0.4, mode="nearest") * w_cq[None, :]   # adoucit l'escalier du maillage (aretes plus vives dans le cirque)
    # avancee de la peau au ras du sol : les eboulis partent de la (sous un surplomb aussi), jamais dans la roche
    s_skin = np.where(Z < zbot[None, :] + 2.5, SB + d, -1e9).max(axis=0)
    s_skin = ndi.maximum_filter1d(s_skin, int(3.0 / DU) | 1, mode="wrap" if closed else "nearest")
    scree(C, N, u, s_skin, zbot, ztop - zbot, mass, jts, np.random.default_rng(sd + 12000), closed)
    SX = BX + N[None, :, 0] * d
    SY = BY + N[None, :, 1] * d
    P = np.stack([SX, SY, Z], -1)                                        # (nv, nu, 3) en m
    if wL.max() > 0.0:
        chute = water_curtain(C, N, u, Z, SB + d, s_ref, ztop, zbot, duf, j_f, sd)
    hanging_roots(C, N, Z, SB + d, ztop, zbot, dct, sd)
    shelf_plants(C, N, Z, SB + d, w_cq, duf, wL.max() > 0.0, sd)
    # couleurs : teinte du banc melangee a une variation large ; creux (0 fond de fente, 1 saillie) ; durete
    tone = np.clip(0.65 * ST_C[k] + 0.35 * (0.5 + 0.5 * noise1(u, 120.0, sd + 8))[None, :], 0.0, 1.0)
    cav = d - ndi.gaussian_filter(d, (2.5 / DZ, 2.5 / DU), mode="nearest")
    cav = np.clip(0.62 + cav / 1.6 - 0.15 * rim, 0.0, 1.0)
    footA = sstep(0.0, 3.5, Z - zbot[None, :] - 0.3)                    # A : 0 au pied (terre), 1 a 3,8 m au-dessus
    footA = np.maximum(footA, wL[None, :])                               # pas de terre sur les gradins de la chute
    # roche mouillee (embruns de la chute, coulures sombres du cirque) : B garde la durete sous 0,5 et passe a
    # 0,5 + 0,5 x mouille au-dessus (la matiere decode : durete = sat(2B), mouille = sat(2B - 1))
    dsg = dist_seg(np.stack([SX, SY], -1), CT, CF)
    wet = 1.0 - sstep(11.0, 21.0, dsg)
    stk = sstep(0.62, 0.85, 0.5 + 0.5 * noise2(U, vz, 2.8, 26.0, sd + 17000)) * (1.0 - sstep(30.0, 55.0, dsg)) * 0.75
    wet = np.maximum(wet, stk * sstep(0.05, 0.3, hn))
    # bas du cirque (sous la corniche) : roche sombre et mouillee par les embruns, par plaques
    low = sstep(lvb[None, :] + 1.0, lvb[None, :] - 3.0, Z) * w_cq[None, :]
    wet = np.maximum(wet, low * (0.45 + 0.4 * (0.5 + 0.5 * noise2(U, vz, 9.0, 5.0, sd + 17100))))
    w2 = sstep(0.0, 0.12, wet)
    hkw = 0.5 * hk * (1.0 - w2) + (0.5 + 0.5 * wet) * w2
    col = np.stack([tone, cav, hkw, footA], -1)
    # normales
    Pu = np.gradient(P, axis=1)
    Pv = np.gradient(P, axis=0)
    nrm = np.cross(Pu, Pv)
    nrm /= np.linalg.norm(nrm, axis=-1, keepdims=True) + 1e-9
    outward = float(np.mean(nrm[..., 0] * N[None, :, 0] + nrm[..., 1] * N[None, :, 1]))
    if outward < 0:
        nrm = -nrm
    # UV : longueur le long de la paroi, longueur de surface en hauteur (m)
    vlen = np.concatenate([np.zeros((1, nu)), np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=-1), axis=0)], 0)
    UVa = np.stack([U, -(vlen + zlo[None, :])], -1)
    # decoupe en morceaux
    for c0 in range(0, nu - 1, CHUNK):
        c1 = min(nu, c0 + CHUNK + 1)
        if closed and c1 == nu:
            idx = list(range(c0, nu)) + [0]
        else:
            idx = list(range(c0, c1))
        ncol = len(idx)
        Pc = P[:, idx].reshape(-1, 3) * 100.0
        tri = []
        for jv in range(nv - 1):
            for ic in range(ncol - 1):
                a_ = jv * ncol + ic
                b_ = a_ + 1
                c_ = a_ + ncol
                e_ = c_ + 1
                if outward >= 0:
                    tri += [a_, e_, b_, a_, c_, e_]
                else:
                    tri += [a_, b_, e_, a_, e_, c_]
        morceaux.append({"v": np.round(Pc).astype(int).tolist(), "t": tri,
                         "uv": np.round(UVa[:, idx].reshape(-1, 2), 3).tolist(),
                         "c": np.round(col[:, idx].reshape(-1, 4), 2).tolist(),
                         "n": np.round(nrm[:, idx].reshape(-1, 3), 3).tolist()})
    stats.append((seg_id, nu * DU, float(np.min(ztop - zbot)), float(np.max(ztop - zbot)), nv, closed))
    preview.append((C, N, ztop, zbot, d))
    seg_id += 1

def pool_boulders():
    """Gros rochers moussus au bord du bassin et de la baie (concept art) : sur la ligne d'eau, a moitie dans l'eau,
    tous les 4 a 9 m, plus quelques-uns dans l'eau au pied des gradins. [x, y, z (cm), cap, taille (m), dans l'eau]"""
    rr = np.random.default_rng(SEED + 19000)
    out_ = []
    base = np.array(chute["base_cm"][:2]) / 100.0
    nrm = np.array(chute["normale"])
    near = ndi.distance_transform_edt(~np.isin(CLS, [M["codes"]["bassin"]])) * RES
    shore = (np.abs(H - BAS_Z) < 0.7) & (near < 6.0)
    jj_, ii_ = np.where(shore)
    xs, ys = (ii_ - OX) * RES, (jj_ - OY) * RES
    keep = np.hypot(xs - base[0], ys - base[1]) < 95.0
    xs, ys = xs[keep], ys[keep]
    order = rr.permutation(len(xs))
    taken = []
    for k in order:
        x, y = float(xs[k]), float(ys[k])
        if dist_seg(np.array([[x, y]]), CT, CF)[0] < 9.0:
            continue
        sz = rr.uniform(1.6, 4.8) if rr.random() < 0.7 else rr.uniform(4.8, 7.0)
        if any(math.hypot(x - a_, y - b_) < 0.55 * (sz + c_) + 2.5 for a_, b_, c_ in taken):
            continue
        taken.append((x, y, sz))
        out_.append([round(x * 100, 1), round(y * 100, 1), round(float(hgt(x, y)) * 100, 1), round(rr.uniform(0, 360), 1), round(sz, 2), 0])
    tg = np.array([-nrm[1], nrm[0]])
    for k in range(7):
        q = base + nrm * rr.uniform(4.0, 16.0) + tg * rr.choice((-1.0, 1.0)) * rr.uniform(5.0, 15.0)
        out_.append([round(q[0] * 100, 1), round(q[1] * 100, 1), round(float(hgt(q[0], q[1])) * 100, 1), round(rr.uniform(0, 360), 1), round(rr.uniform(2.0, 4.5), 2), 1])
    return out_


out = {"morceaux": morceaux, "bancs": [list(s) for s in STRATA], "eboulis": eboulis}
if chute is not None:
    chute["racines"] = racines
    chute["lierres"] = lierres
    chute["corniche"] = corniche
    print("cirque : %d plantes sur les replats, %d pendues a leur nez" % (sum(1 for q in corniche if q[4] == 0), sum(1 for q in corniche if q[4] == 1)))
    chute["rochers_bassin"] = pool_boulders()
    print("cirque : %d lierres (%d pendus, %d plaques, %d fougeres)" % (len(lierres), sum(1 for q in lierres if q[6] == 0),
                                                                        sum(1 for q in lierres if q[6] == 1), sum(1 for q in lierres if q[6] == 2)))
    json.dump(chute, open(os.path.join(D, "depart_chute.json"), "w"), separators=(",", ":"))
    print("cirque : %d racines pendues (%d sommets), %d rochers moussus au bord du bassin" % (N_ROOTS[0], len(racines["vertices"]), len(chute["rochers_bassin"])))
    print("chute : %d sommets, %d triangles, %d brumes" % (len(chute["rideau"]["vertices"]), len(chute["rideau"]["triangles"]) // 3, len(chute["brume"])))
else:
    print("chute : aucune paroi pres de la levre (%s)" % CT)
json.dump(out, open(os.path.join(D, "depart_paroi.json"), "w"), separators=(",", ":"))
nvtx = sum(len(m_["v"]) for m_ in morceaux)
ntri = sum(len(m_["t"]) for m_ in morceaux) // 3
print("paroi : %d lignes, %d morceaux, %d sommets, %d triangles" % (len(stats), len(morceaux), nvtx, ntri))
print("eboulis : %s" % ", ".join("%s %d" % (nm, sum(1 for e in eboulis if e[5] == c)) for c, nm in enumerate(("gros blocs", "pierres", "cailloux", "graviers", "branches"))))
for s in stats:
    print("  ligne %d : %.0f m, hauteur %.0f a %.0f m, %d rangs%s" % (s[0], s[1], s[2], s[3], s[4], ", fermee" if s[5] else ""))

if len(sys.argv) > 1:
    from PIL import Image, ImageDraw
    allc = np.concatenate([p[0] for p in preview])
    x0, y0 = allc.min(0) - 40
    x1, y1 = allc.max(0) + 40
    sc = 1400.0 / max(x1 - x0, y1 - y0)
    img = Image.new("RGB", (int((x1 - x0) * sc) + 1, int((y1 - y0) * sc) + 1), (30, 30, 30))
    dr = ImageDraw.Draw(img)
    for C, N, zt, zb, d in preview:
        for j in range(0, len(C), 4):
            p = (C[j] - [x0, y0]) * sc
            dmax = float(np.max(d[:, j]))
            q = p + N[j] * sc * (3 + dmax * 3)
            v = int(min(255, 60 + (zt[j] - zb[j]) * 2.5))
            dr.line([tuple(p), tuple(q)], fill=(v, int(v * 0.6), 40))
        dr.line([tuple((p_ - [x0, y0]) * sc) for p_ in C], fill=(0, 255, 0), width=1)
    for e in eboulis:
        p = (np.array(e[:2]) / 100.0 - [x0, y0]) * sc
        r = max(1.0, e[4] * sc * 0.5)
        dr.ellipse([p[0] - r, p[1] - r, p[0] + r, p[1] + r], fill=((255, 60, 60), (255, 200, 60), (200, 200, 200), (120, 120, 120), (120, 80, 40))[e[5]])
    for pt, col_ in ((P_XY, (255, 0, 255)), (CT, (0, 160, 255)), (CF, (0, 220, 255))):
        p = (pt - [x0, y0]) * sc
        dr.ellipse([p[0] - 5, p[1] - 5, p[0] + 5, p[1] + 5], outline=col_, width=2)
    img.save(sys.argv[1])
