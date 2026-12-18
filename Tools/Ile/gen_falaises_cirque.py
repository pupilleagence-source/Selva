"""Assemblage des falaises scannees (Megascans gratuits, gres lite) sur le haut du cirque de la cascade (9 dec.).
Trois assises superposees qui se chevauchent le long de l'arc, strates a plat (aucune piece penchee), chaque piece avancee
juste assez pour couvrir la paroi continue de gen_paroi.py, ses bords enfouis dans la roche ou derriere ses voisines.
Lit depart_paroi.json, depart_chute.json et la forme des scans (Tools/Ile/scans/*.npz, ecrits par dump_falaises.py).
Ecrit depart_falaises.json (poses pour cirque_depart.py) et, avec un nom d'image en argument, une elevation deroulee."""
import json
import math
import os
import sys

import numpy as np
import scipy.ndimage as ndi

D = os.path.dirname(os.path.abspath(__file__))
SCANS = os.path.join(D, "scans")
CH = json.load(open(os.path.join(D, "depart_chute.json"), encoding="utf-8"))
N = np.array(CH["normale"])
T = np.array([-N[1], N[0]])
BASE = np.array(CH["base_cm"][:2]) / 100.0
O = np.array([28.0, 0.0])                      # centre de l'arc du cirque, en (d, s) : 28 m devant le pied de la chute
DTH, DZ = 0.75, 0.5                            # pas de la carte deroulee (degres, m)
TH = np.arange(-100.0, 100.01, DTH)
ZS = np.arange(8.0, 76.01, DZ)


def polar(dd, ss):
    v0, v1 = dd - O[0], ss - O[1]
    return np.hypot(v0, v1), np.degrees(np.arctan2(v1, -v0))


def wall_map():
    P = json.load(open(os.path.join(D, "depart_paroi.json")))
    R = np.full((len(ZS), len(TH)), np.inf)
    for k in P["morceaux"]:
        v = np.array(k["v"]).reshape(-1, 3) / 100.0
        if np.hypot(v[:, 0] - BASE[0], v[:, 1] - BASE[1]).min() > 130.0:
            continue
        t = np.array(k["t"]).reshape(-1, 3)
        dd, ss = (v[:, :2] - BASE) @ N, (v[:, :2] - BASE) @ T
        r, th = polar(dd, ss)
        # triangles echantillonnes (sommets + milieux) : la carte n'a pas de trous
        for w in ((1, 0, 0), (0, 1, 0), (0, 0, 1), (.5, .5, 0), (0, .5, .5), (.5, 0, .5), (1 / 3, 1 / 3, 1 / 3)):
            rr = w[0] * r[t[:, 0]] + w[1] * r[t[:, 1]] + w[2] * r[t[:, 2]]
            tt = w[0] * th[t[:, 0]] + w[1] * th[t[:, 1]] + w[2] * th[t[:, 2]]
            zz = w[0] * v[t[:, 0], 2] + w[1] * v[t[:, 1], 2] + w[2] * v[t[:, 2], 2]
            it = np.round((tt - TH[0]) / DTH).astype(int)
            iz = np.round((zz - ZS[0]) / DZ).astype(int)
            ok = (it >= 0) & (it < len(TH)) & (iz >= 0) & (iz < len(ZS)) & (np.abs(th[t].max(1) - th[t].min(1)) < 20.0)
            np.minimum.at(R, (iz[ok], it[ok]), rr[ok])
    hole = ~np.isfinite(R)
    Rf = np.where(hole, -np.inf, R)
    fill = -ndi.maximum_filter(np.where(hole, -np.inf, -R), 3)          # bouche les trous isoles avec le voisin le plus avance
    R = np.where(hole, fill, R)
    return R


class Scan:
    def __init__(self, nom, quart=0):
        z = np.load(os.path.join(SCANS, nom + ".npz"))
        v = z["v"].astype(np.float64) / 100.0
        t = z["t"]
        a = math.radians(90.0 * quart)
        ca, sa = round(math.cos(a)), round(math.sin(a))
        v = np.stack([v[:, 0] * ca - v[:, 1] * sa, v[:, 0] * sa + v[:, 1] * ca, v[:, 2]], 1)
        self.nom, self.quart, self.v, self.t = nom, quart, v, t
        self.zmin, self.zmax = v[:, 2].min(), v[:, 2].max()
        self.xmin, self.xmax = v[:, 0].min(), v[:, 0].max()
        # points de la face tournee vers +Y : echantillons des triangles dont la normale regarde +Y
        A, B, C_ = v[t[:, 0]], v[t[:, 1]], v[t[:, 2]]
        n = np.cross(B - A, C_ - A)
        if z["flip"]:
            n = -n
        face = n[:, 1] > 0.15 * np.linalg.norm(n, axis=1)
        A, B, C_ = A[face], B[face], C_[face]
        area = 0.5 * np.linalg.norm(np.cross(B - A, C_ - A), axis=1)
        rng = np.random.default_rng(7)
        k = np.maximum(1, np.round(area / 0.12).astype(int))            # un point par 0,12 m2
        idx = np.repeat(np.arange(len(A)), k)
        u, w = rng.random(len(idx)), rng.random(len(idx))
        m = u + w > 1.0
        u[m], w[m] = 1.0 - u[m], 1.0 - w[m]
        self.pts = A[idx] + u[:, None] * (B[idx] - A[idx]) + w[:, None] * (C_[idx] - A[idx])
        # ne garde que la face avant : par case (x, z) de 0,5 m, les points a moins de 1,5 m du plus avance
        ix = np.floor((self.pts[:, 0] - self.xmin) / 0.5).astype(int)
        iz = np.floor((self.pts[:, 2] - self.zmin) / 0.5).astype(int)
        key = ix * 4096 + iz
        fr = {}
        for kk, y in zip(key, self.pts[:, 1]):
            if y > fr.get(kk, -1e9):
                fr[kk] = y
        ymax = np.array([fr[kk] for kk in key])
        self.pts = self.pts[self.pts[:, 1] > ymax - 1.5]


def frame(th_deg):
    a = math.radians(th_deg)
    u = np.array([-math.cos(a), math.sin(a)])
    Y = -u
    X = np.array([Y[1], -Y[0]])
    return u, X, Y


def place(scan, R, th_c, z_bas, ech, miroir, marge, part=0.25):
    """Avance la piece le long du rayon jusqu'a ce que (1 - part) de sa face soit devant la paroi d'au moins marge (m).
    Renvoie (pose, points de la face en (r, theta, z))."""
    u, X, Y = frame(th_c)
    p = scan.pts
    x = p[:, 0] * ech * (-1.0 if miroir else 1.0)
    y = p[:, 1] * ech
    z = z_bas + (p[:, 2] - scan.zmin) * ech
    r0 = 46.0
    for _ in range(3):
        c = O + r0 * u
        dd = c[0] + x * X[0] + y * Y[0]
        ss = c[1] + x * X[1] + y * Y[1]
        r, th = polar(dd, ss)
        it = np.clip(np.round((th - TH[0]) / DTH).astype(int), 0, len(TH) - 1)
        iz = np.clip(np.round((z - ZS[0]) / DZ).astype(int), 0, len(ZS) - 1)
        cl = R[iz, it] - r
        cl = cl[np.isfinite(cl)]
        r0 -= marge - float(np.quantile(cl, part))
    c = O + r0 * u
    dd = c[0] + x * X[0] + y * Y[0]
    ss = c[1] + x * X[1] + y * Y[1]
    r, th = polar(dd, ss)
    it = np.clip(np.round((th - TH[0]) / DTH).astype(int), 0, len(TH) - 1)
    iz = np.clip(np.round((z - ZS[0]) / DZ).astype(int), 0, len(ZS) - 1)
    cl = R[iz, it] - r
    w = BASE + N * c[0] + T * c[1]
    Xw = N * X[0] + T * X[1]
    yaw = math.degrees(math.atan2(Xw[1], Xw[0])) + 90.0 * scan.quart
    pose = {"nom": scan.nom, "x": round(float(w[0]) * 100, 1), "y": round(float(w[1]) * 100, 1), "z": round(float(z_bas - scan.zmin * ech) * 100, 1),
            "cap": round(yaw, 2), "ech": [round(-ech if miroir else ech, 3), round(ech, 3), round(ech, 3)], "quart": scan.quart,
            "theta": th_c, "r": round(r0, 2), "devant": round(float(np.mean(cl[np.isfinite(cl)] > 0.0)), 2)}
    if scan.quart % 2 == 1 and miroir:           # le miroir se fait sur l'axe qui porte la largeur vue
        pose["ech"] = [round(ech, 3), round(-ech, 3), round(ech, 3)]
    return pose, (r, th, z)


# ---------------------------------------------------------------------- plan d'assemblage
A_, B_, C_, D_, Q_, M_, K_, L_ = ("Desert_Western_Cliff_Layered_XL_05_vcepaakga", "Desert_Western_Cliff_Layered_XL_13_umqkchpga",
                                  "Desert_Western_Cliff_Layered_Large_01_vcbkeavga", "Desert_Western_Cliff_Layered_XL_01_veoneio",
                                  "Quarry_Cliff_uchoab3fa", "Massive_Layered_Rock_Cliff_ukjhcamga", "Desert_Western_Cliff_Layered_XL_14_vjrmfb1ab",
                                  "Desert_Western_Cliff_Layered_XL_11_venuafk")
# (scan, quart de tour, theta du centre (deg, + a gauche vu du bassin), z du bas, echelle, miroir, marge devant la paroi)
# Les assises ne sont pas des rangs de briques : bases et hauteurs decalees d'une piece a l'autre, echelles variees, chaque
# piece chevauche ses voisines et l'assise du dessous ; le meme bloc n'est jamais montre deux fois sous la meme face.
PLAN = (
    # assise 1 : bancs minces en surplomb, poses sur la corniche (enfouis de 1 m)
    (A_, 0, -74.0, 30.9, 1.15, False, 2.0), (D_, 0, -50.0, 31.0, 1.50, True, 2.0), (B_, 0, -27.0, 30.7, 1.25, False, 1.6),
    (A_, 0, -3.0, 30.3, 0.95, True, 0.5), (D_, 0, 20.0, 31.0, 2.00, False, 1.6), (B_, 0, 46.0, 30.8, 0.95, True, 2.0), (C_, 0, 72.0, 31.2, 1.60, False, 2.0),
    # assise 2 : gros blocs massifs (faces differentes du meme bloc) alternes avec des bancs lites empiles par deux :
    # le haut du cirque se lit comme des strates, pas comme un tas de rochers ronds
    (C_, 0, -80.0, 37.8, 1.55, True, 1.2), (B_, 0, -76.0, 45.5, 1.20, False, 1.0), (K_, 2, -50.0, 36.8, 1.25, True, 1.2),
    (A_, 0, -27.0, 38.0, 1.25, False, 1.0), (C_, 0, -25.0, 46.0, 1.30, False, 0.8), (K_, 3, -10.0, 37.5, 1.00, True, 0.4),
    (K_, 0, 4.0, 39.8, 0.85, True, 0.3), (K_, 3, 23.0, 38.2, 1.00, False, 1.0), (B_, 0, 46.0, 37.6, 1.30, True, 1.2), (A_, 0, 49.0, 46.5, 1.20, True, 1.0), (C_, 0, 67.0, 37.5, 1.50, False, 1.2), (B_, 0, 64.0, 45.6, 1.25, False, 1.0),
    (D_, 0, 87.0, 40.0, 2.20, True, 1.2),
    # assise 3 : bancs du sommet (rien dans l'axe de la chute : la levre reste libre)
    (A_, 0, -67.0, 52.5, 1.30, True, 0.5), (B_, 0, -40.0, 54.5, 1.15, True, 0.5), (D_, 0, -21.0, 53.0, 1.30, False, 0.5),
    (D_, 0, 21.0, 54.0, 1.35, True, 0.5), (A_, 0, 38.0, 53.8, 1.15, False, 0.5), (C_, 0, 63.0, 52.4, 1.50, True, 0.5),
    (C_, 0, -86.0, 58.0, 1.20, True, 0.5), (D_, 0, 86.0, 60.0, 1.60, False, 0.5),
    # bas du cirque (sous la corniche, de l'eau a 31 m) : la meme roche litee, teinte sombre et mouillee (8e valeur = 1),
    # en deux assises (pas la carriere grise Quarry_Cliff : ses bouts plats se lisaient comme des blocs poses) ; rien dans l'axe de la chute, ou l'eau ruisselle sur les gradins
    (A_, 0, -38.0, 11.2, 1.25, False, 1.3, 1), (D_, 0, -61.0, 11.5, 2.05, True, 1.3, 1), (B_, 0, -84.0, 11.0, 1.15, True, 1.3, 1),
    (D_, 0, 38.0, 11.5, 2.00, True, 1.3, 1), (B_, 0, 62.0, 11.0, 1.15, False, 1.3, 1), (D_, 0, 84.0, 11.6, 2.00, False, 1.3, 1),
    (B_, 0, -37.0, 21.3, 1.15, True, 1.1, 1), (C_, 0, -62.0, 21.2, 1.70, True, 1.1, 1), (A_, 0, -83.0, 20.8, 1.30, True, 1.1, 1),
    (A_, 0, 40.0, 21.0, 1.30, True, 1.1, 1), (C_, 0, 64.0, 21.4, 1.70, False, 1.1, 1), (B_, 0, 85.0, 21.2, 1.15, True, 1.1, 1),
)


def fond_roche(R, Rs):
    """Roche de fond (retour de Hugo du 9 dec. : « au fond il ne doit pas y avoir de roche flottante »). Entre deux pieces, au
    fond des joints et sous les surplombs, on voyait la paroi continue 2 a 5 m derriere, dans le noir : les pieces semblaient
    posees dans le vide. Une peau de roche relie les pieces entre elles : elle suit leur face 0,9 m en retrait et ponte les
    joints de moins de 4,5 m de haut et 4 m de large (ouverture morphologique du rayon). Les vrais creux restent des creux."""
    Rc = np.minimum(R, np.where(np.isfinite(Rs), Rs, np.inf))
    big = float(np.nanmax(Rc[np.isfinite(Rc)])) + 5.0
    Rc = np.where(np.isfinite(Rc), Rc, big)
    ouv = ndi.maximum_filter(ndi.minimum_filter(Rc, size=(9, 7)), size=(9, 7))
    ouv = ndi.gaussian_filter(ouv, (0.8, 0.8))
    F = np.maximum(ouv, ndi.maximum_filter(np.where(np.isfinite(Rs), Rs, -np.inf), size=(1, 1))) + 0.9
    F = np.minimum(F, np.where(np.isfinite(R), R, big) + 0.9)
    Rw = np.where(np.isfinite(R), R, big)
    utile = F < Rw - 0.3                                   # la peau n'existe que la ou elle passe devant la paroi
    utile &= (np.abs(TH)[None, :] > 6.5) & (np.abs(TH)[None, :] < 96.0)      # rien dans l'axe de la chute
    a = np.radians(TH)[None, :]
    cd, cs = O[0] - F * np.cos(a), O[1] + F * np.sin(a)
    X = BASE[0] + N[0] * cd + T[0] * cs
    Y = BASE[1] + N[1] * cd + T[1] * cs
    Z = np.broadcast_to(ZS[:, None], F.shape)
    P = np.stack([X, Y, Z], -1)
    nrm = np.cross(np.gradient(P, axis=1), np.gradient(P, axis=0))
    nrm /= np.linalg.norm(nrm, axis=-1, keepdims=True) + 1e-9
    ctr = BASE + N * O[0] + T * O[1]
    if float(np.mean(nrm[..., 0] * (ctr[0] - X) + nrm[..., 1] * (ctr[1] - Y))) < 0:
        nrm = -nrm
    arc = np.radians(TH)[None, :] * 40.0
    out = []
    for bas in (0, 1):
        idx = -np.ones(F.shape, int)
        V_, UV_, N_, T_ = [], [], [], []
        for i in range(F.shape[0] - 1):
            if (ZS[i] < 31.0) != bool(bas):
                continue
            for j in range(F.shape[1] - 1):
                if not (utile[i, j] or utile[i + 1, j] or utile[i, j + 1] or utile[i + 1, j + 1]):
                    continue
                q = []
                for ii, jj in ((i, j), (i, j + 1), (i + 1, j), (i + 1, j + 1)):
                    if idx[ii, jj] < 0:
                        idx[ii, jj] = len(V_)
                        V_.append([round(float(X[ii, jj]) * 100, 1), round(float(Y[ii, jj]) * 100, 1), round(float(ZS[ii]) * 100, 1)])
                        UV_.append([round(float(arc[0, jj]) / 14.0, 4), round(-float(ZS[ii]) / 14.0, 4)])
                        N_.append([round(float(c), 3) for c in nrm[ii, jj]])
                    q.append(int(idx[ii, jj]))
                T_ += [q[0], q[2], q[1], q[1], q[2], q[3]]
        idx[:] = -1
        out.append({"bas": bas, "vertices": V_, "triangles": T_, "uvs": UV_, "normals": N_})
    pont = utile & ~(np.isfinite(Rs) & (Rs < Rw))
    print("roche de fond : %d + %d sommets, %.0f m2 de joints pontes, retrait %.1f m derriere les faces (la paroi nue etait en moyenne %.1f m plus loin)"
          % (len(out[0]["vertices"]), len(out[1]["vertices"]), pont.sum() * DZ * math.radians(DTH) * 40.0,
             0.9, float((Rw - F)[pont].mean()) if pont.any() else 0.0))
    return out


def main():
    R = wall_map()
    scans, poses, Rs = {}, [], np.full_like(R, np.inf)
    owner = np.full(R.shape, -1)
    for i, p_ in enumerate(PLAN):
        nom, quart, th_c, z_bas, ech, miroir, marge = p_[:7]
        if (nom, quart) not in scans:
            scans[(nom, quart)] = Scan(nom, quart)
        pose, (r, th, z) = place(scans[(nom, quart)], R, th_c, z_bas, ech, miroir, marge)
        pose["teinte"] = p_[7] if len(p_) > 7 else 0
        poses.append(pose)
        it = np.round((th - TH[0]) / DTH).astype(int)
        iz = np.round((z - ZS[0]) / DZ).astype(int)
        ok = (it >= 0) & (it < len(TH)) & (iz >= 0) & (iz < len(ZS))
        np.minimum.at(Rs, (iz[ok], it[ok]), r[ok])
        better = np.zeros(R.shape, bool)
        tmp = np.full_like(R, np.inf)
        np.minimum.at(tmp, (iz[ok], it[ok]), r[ok])
        better = tmp <= Rs
        owner[better & np.isfinite(tmp)] = i
        print("%2d %-10s q%d theta %6.1f z %5.1f ech %.2f r %.1f devant %.0f %%" % (i, nom.split("_")[-1], quart, th_c, z_bas, ech, pose["r"], 100 * pose["devant"]))
    # plantes des corniches : celles que les falaises recouvrent sont retirees
    cor = CH.get("corniche") or []
    garde = []
    for q in cor:
        dd, ss = (np.array(q[:2]) / 100.0 - BASE) @ N, (np.array(q[:2]) / 100.0 - BASE) @ T
        r, th = polar(dd, ss)
        it = int(np.clip(round((th - TH[0]) / DTH), 0, len(TH) - 1))
        iz0 = int(np.clip(round((q[2] / 100.0 - ZS[0]) / DZ), 0, len(ZS) - 1))
        front = Rs[iz0:iz0 + 5, max(it - 1, 0):it + 2].min()
        if not (front < r + 0.6):
            garde.append(q)
    # plantes des replats laisses libres devant les falaises (corniche), sur les ressauts entre les assises et au rebord
    rng = np.random.default_rng(20261209)
    extra = []

    def monde(r_, th_, z_, kind, dep):
        a = math.radians(th_)
        u = np.array([-math.cos(a), math.sin(a)])
        c = O + r_ * u
        w = BASE + N * c[0] + T * c[1]
        out = N * (-u[0]) + T * (-u[1])
        extra.append([round(float(w[0]) * 100, 1), round(float(w[1]) * 100, 1), round(float(z_) * 100, 1), round(math.degrees(math.atan2(out[1], out[0])), 1), kind, round(float(dep), 2)])
    Rv = np.where(np.isfinite(Rs) & (Rs < R), Rs, np.inf)                  # face visible des falaises
    i30, i34 = int((30.0 - ZS[0]) / DZ), int((34.0 - ZS[0]) / DZ)
    for it, th_ in enumerate(TH):
        if abs(th_) > 88.0:
            continue
        col = R[:, it]
        arc = math.radians(DTH) * 42.0
        # corniche : le saut de la paroi continue entre 30 et 34 m
        jump = col[i30 + 1:i34 + 1] - col[i30:i34]
        if np.isfinite(jump).all() and jump.max() > 1.0:
            zi = i30 + int(np.argmax(jump))
            z_s = ZS[zi] + 0.3
            r_nose = float(col[max(zi - 2, 0)])
            r_f = float(min(Rv[zi + 1:zi + 8, it].min(), col[zi + 3]))
            libre = r_f - r_nose
            dans_chute = abs(th_) < 9.0
            if libre > 0.8 and not dans_chute:
                for _ in range(rng.poisson(1.3 * arc * min(libre, 3.5))):
                    monde(rng.uniform(r_nose + 0.35, r_f - 0.15), th_ + rng.uniform(-0.5, 0.5) * DTH, z_s, 0, libre)
                if rng.random() < 0.30:
                    monde(r_nose - 0.1, th_, z_s + 0.1, 1, libre)
        # ressauts entre les assises et rebord du haut
        cv = Rv[:, it]
        fin = np.isfinite(cv)
        if not fin.any():
            continue
        idx = np.where(fin)[0]
        top = idx[-1]
        if ZS[top] > 50.0 and abs(th_) > 7.0:
            # rebord : buissons, palmiers nains et petits arbres en retrait du bord, sur le dessus des bancs (photo : la foret deborde)
            for _ in range(rng.poisson(1.7)):
                back = rng.uniform(0.3, 4.5)
                wall_up = R[min(top + 3, len(ZS) - 1), it]
                if not np.isfinite(wall_up) or wall_up > float(cv[top]) + back + 0.5:
                    monde(float(cv[top]) + back, th_ + rng.uniform(-0.5, 0.5) * DTH, ZS[top] + 0.05, 0, 9.0)      # 9 = rebord : buissons et petits arbres
        if ZS[top] > 50.0 and abs(th_) > 7.0 and rng.random() < 0.9:
            monde(float(cv[top]) - 0.15, th_, ZS[top] + 0.2, 1, 9.0)       # lierre ou fougere pendus au rebord
        for zi in idx[:-1]:
            if ZS[zi] < 12.0 or not fin[zi + 1] or (ZS[zi] < 33.0 and abs(th_) < 16.0):
                continue
            saut = float(cv[zi + 1] - cv[zi])
            bas = ZS[zi] < 31.0                         # paroi basse : sombre et humide, a moitie couverte de fougeres sur la photo
            if saut > 0.7 and abs(th_) > 6.0:
                if rng.random() < ((0.85 if bas else 0.55) if saut > 1.3 else (0.6 if bas else 0.35)):
                    monde(float(cv[zi]) + rng.uniform(0.3, min(saut, 2.0) - 0.2), th_, ZS[zi] + 0.35, 0, min(saut, 2.2))
                if rng.random() < (0.40 if bas else 0.20):
                    monde(float(cv[zi]) - 0.1, th_, ZS[zi] + 0.3, 1, 5.0)
        # plantes accrochees a meme la roche (epiphytes), surtout sur la paroi basse
        for z0, z1, p_ in ((13.5, 30.0, 0.55), (34.0, 56.0, 0.18), (44.0, 58.0, 0.30)):
            if abs(th_) > 16.0 and rng.random() < p_:
                zi = int((rng.uniform(z0, z1) - ZS[0]) / DZ)
                if 0 <= zi < len(ZS) and fin[zi]:
                    monde(float(cv[zi]) - 0.1, th_, ZS[zi], 1, 5.0)
    print("plantes ajoutees devant et sur les falaises : %d posees, %d pendues" % (sum(1 for q in extra if q[4] == 0), sum(1 for q in extra if q[4] == 1)))
    garde = garde + extra
    # lianes et racines pendues devant les falaises, du rebord jusqu'a la corniche (photo : elles rayent tout le haut du cirque)
    Rc = np.minimum(R, Rv)
    LV, LT, LUV, LN = [], [], [], []
    n_l, t_ = 0, -86.0
    while t_ < 86.0:
        t_ += rng.uniform(1.4, 5.0)
        if abs(t_) < 8.5 or rng.random() < 0.18:
            continue
        for _ in range(int(rng.integers(2, 7))):
            tt = t_ + rng.uniform(-1.3, 1.3)
            it = int(np.clip(round((tt - TH[0]) / DTH), 0, len(TH) - 1))
            col = Rc[:, it]
            idx = np.where(np.isfinite(col) & (col < 56.0) & (ZS > 45.0))[0]
            if not len(idx):
                continue
            z0 = float(ZS[idx[-1]]) - rng.uniform(0.2, 1.4)
            L = min(3.0 + rng.exponential(6.5), 23.0, z0 - 32.6)
            if L < 2.5:
                continue
            rad = rng.uniform(0.015, 0.05) if rng.random() < 0.8 else rng.uniform(0.06, 0.11)
            zs = np.arange(z0, z0 - L, -0.5)
            front = np.interp(zs[::-1], ZS, np.where(np.isfinite(col), col, 60.0))[::-1]
            r_s = np.minimum.accumulate(front - 0.18 - rad)                      # passe devant chaque saillie, sans y rentrer
            side = 0.25 * np.sin(zs * rng.uniform(0.2, 0.5) + rng.uniform(0, 6.3)) * np.clip((z0 - zs) / 4.0, 0, 1)
            ang = np.radians(tt) + side / np.maximum(r_s, 1.0)
            ud, us = -np.cos(ang), np.sin(ang)
            cd, cs = O[0] + r_s * ud, O[1] + r_s * us
            px, py = BASE[0] + N[0] * cd + T[0] * cs, BASE[1] + N[1] * cd + T[1] * cs
            a0_ = math.radians(tt)
            nd, ns = math.cos(a0_), -math.sin(a0_)                               # vers le centre du cirque
            nw = N * nd + T * ns
            tw = np.array([-nw[1], nw[0]])
            b = len(LV)
            nr = len(zs)
            for i in range(nr):
                r_i = rad * (1.0 - 0.6 * i / max(nr - 1, 1))
                for k in range(6):
                    a_ = 2 * math.pi * k / 6
                    ox, oy = math.cos(a_) * nw[0] + math.sin(a_) * tw[0], math.cos(a_) * nw[1] + math.sin(a_) * tw[1]
                    LV.append([round((px[i] + ox * r_i) * 100, 1), round((py[i] + oy * r_i) * 100, 1), round(float(zs[i]) * 100, 1)])
                    LN.append([round(ox, 3), round(oy, 3), 0.0])
                    LUV.append([round(k / 6.0, 3), round(float(z0 - zs[i]) / 1.5, 3)])
            for i in range(nr - 1):
                for k in range(6):
                    a0, a1 = b + i * 6 + k, b + i * 6 + (k + 1) % 6
                    LT += [a0, a0 + 6, a1, a1, a0 + 6, a1 + 6]
            n_l += 1
    print("lianes pendues devant les falaises : %d brins, %d sommets" % (n_l, len(LV)))
    fond = fond_roche(R, Rs)
    json.dump({"poses": poses, "corniche": garde, "centre": O.tolist(), "lianes": {"vertices": LV, "triangles": LT, "uvs": LUV, "normals": LN}, "fond": fond}, open(os.path.join(D, "depart_falaises.json"), "w"), separators=(",", ":"))
    vis = np.isfinite(Rs) & (Rs < R)
    zone = (np.abs(TH)[None, :] < 78.0) & (ZS[:, None] > 33.0) & (ZS[:, None] < 61.0)
    print("falaises : %d pieces, haut du cirque couvert a %.0f %%, plantes de corniche gardees %d / %d" % (len(poses), 100.0 * vis[zone].mean(), len(garde), len(cor)))
    if len(sys.argv) > 1:
        from PIL import Image
        Rm = np.where(vis, Rs, R)
        Rm = np.where(np.isfinite(Rm), Rm, np.nanmax(Rm[np.isfinite(Rm)]))
        gz, gt = np.gradient(-Rm, DZ, DTH * 0.73)
        sh = np.clip(0.62 + 0.35 * gz - 0.25 * gt, 0.0, 1.0)
        rgb = np.stack([sh, sh, sh], -1) * np.array([0.62, 0.66, 0.62])
        rgb[vis] = np.stack([sh, sh, sh], -1)[vis] * np.array([1.0, 0.66, 0.42])
        # contour des pieces
        edge = (owner != np.roll(owner, 1, 0)) | (owner != np.roll(owner, 1, 1))
        rgb[edge & vis] *= 0.55
        img = (rgb[::-1, ::-1] * 255).astype(np.uint8)                 # z en haut ; theta positif (gauche vu du bassin) a gauche
        Image.fromarray(img).resize((img.shape[1] * 5, img.shape[0] * 5), Image.NEAREST).save(sys.argv[1])


if __name__ == "__main__":
    main()
