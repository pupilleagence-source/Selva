"""Mission en ruine (zone 3) : details des batiments, appeles par gen_mission.py.

- ouvertures() : appuis, linteaux de briques, volets de bois arraches, portes tombees, pour chaque baie d'un mur ;
- toit() : charpente (faitage, chevrons, pannes) et toles ondulees en lanieres de 0,9 m : en place, pendues a la
  sabliere vers l'interieur, ou tombees au sol ;
- clocher() : chaines d'angle en briques, corniches, abat-sons, cloche en plusieurs pieces, toit en pyramide de tole
  creve d'un cote, croix de fer penchee ;
- facade() : fronton a gradins, corniche, vantaux de la grande porte ;
- ecailles() : passe finale sur les murs chaules de la mission (enduit tombe par plaques, brique nue au pied des murs
  ou monte l'humidite, chaperon de briques sur l'enceinte).
Toutes les positions en metres du monde. Seulement des blocs et un maillage : rien d'importe.
"""
import math

import numpy as np

BOIS = "bois"


def _perp(u):
    return np.array([-u[1], u[0]])


# ---------------------------------------------------------------- baies (fenetres et portes)
def ouvertures(F, rng, p, q, z0, ep, ouv, dos, mat_mur="blanc_sale"):
    """ouv = [(abscisse depuis p, largeur, bas, haut)] comme pour F.mur ; p, q en monde (x, y)."""
    p, q = np.asarray(p, float), np.asarray(q, float)
    L = float(np.linalg.norm(q - p))
    u = (q - p) / max(L, 1e-6)
    n = _perp(u)
    yaw = math.degrees(math.atan2(u[1], u[0]))
    for t, lw, lo, hi in ouv:
        c = p + u * t
        # linteau de briques (un peu en saillie des deux cotes) ; il manque parfois, l'enduit au-dessus est alors fendu
        if rng.random() < 0.85:
            F.bloc("cube", (c[0], c[1], z0 + hi + 0.13), (lw + 0.5, ep + 0.05, 0.26), "brique", dos + "/Baies", yaw=yaw, collision=False)
        if lo > 0.05:
            # fenetre : appui de beton en saillie, encadrement de bois, volets (ouverts, arraches ou au sol)
            F.bloc("cube", (c[0] + n[0] * 0.04, c[1] + n[1] * 0.04, z0 + lo - 0.04), (lw + 0.3, ep + 0.16, 0.08), "beton",
                   dos + "/Baies", yaw=yaw, collision=False)
            if rng.random() < 0.6:
                for s in (-1, 1):
                    m_ = c + u * s * (lw / 2 - 0.04)
                    F.bloc("cube", (m_[0], m_[1], z0 + (lo + hi) / 2), (0.08, 0.12, hi - lo), BOIS, dos + "/Baies", yaw=yaw, collision=False)
                F.bloc("cube", (c[0], c[1], z0 + (lo + hi) / 2), (lw - 0.1, 0.05, 0.05), BOIS, dos + "/Baies", yaw=yaw, collision=False)
            side = rng.choice([-1, 1])                                     # face ou pendent les volets
            for s in (-1, 1):
                r = rng.random()
                hv = hi - lo - 0.1
                if r < 0.45:                                               # volet ouvert contre le mur ou de biais
                    a = math.radians(rng.uniform(100, 170))
                    hinge = c + u * s * lw / 2 + n * side * (ep / 2 + 0.03)
                    d = u * s * math.cos(math.pi - a) + n * side * math.sin(math.pi - a)
                    m_ = hinge + d * lw / 4
                    F.bloc("cube", (m_[0], m_[1], z0 + lo + 0.05 + hv / 2), (lw / 2 - 0.04, 0.04, hv), BOIS, dos + "/Volets",
                           yaw=math.degrees(math.atan2(d[1], d[0])), collision=False)
                elif r < 0.6:                                              # volet pendu a un gond, de travers
                    hinge = c + u * s * lw / 2 + n * side * (ep / 2 + 0.05)
                    m_ = hinge - u * s * lw / 4
                    F.bloc("cube", (m_[0], m_[1], z0 + lo + hv / 2 - 0.3), (lw / 2 - 0.04, 0.04, hv), BOIS, dos + "/Volets", yaw=yaw,
                           pitch=s * rng.uniform(12, 28), collision=False)
                elif r < 0.8:                                              # volet tombe au pied du mur
                    m_ = c + u * s * lw / 4 + n * side * (ep / 2 + rng.uniform(0.4, 1.2))
                    F.bloc("cube", (m_[0], m_[1], z0 + 0.05), (lw / 2, hv, 0.04), BOIS, dos + "/Volets",
                           yaw=yaw + rng.uniform(-30, 30), roll=rng.uniform(-8, 8), collision=False)
        else:
            # porte : piedroits de briques en saillie, seuil, vantail entrouvert ou tombe a plat a l'interieur
            for s in (-1, 1):
                m_ = c + u * s * (lw / 2 + 0.12)
                F.bloc("cube", (m_[0], m_[1], z0 + hi / 2), (0.24, ep + 0.08, hi), "brique", dos + "/Baies", yaw=yaw, collision=False)
            F.bloc("cube", (c[0], c[1], z0 + 0.03), (lw, ep + 0.1, 0.08), "beton", dos + "/Baies", yaw=yaw, collision=False)
            r = rng.random()
            side = rng.choice([-1, 1])
            if r < 0.4 and lw < 3.0:
                a = math.radians(rng.uniform(75, 115))
                hinge = c - u * lw / 2 + n * side * (ep / 2)
                d = u * math.cos(a) + n * side * math.sin(a)
                m_ = hinge + d * lw / 2
                F.bloc("cube", (m_[0], m_[1], z0 + (hi - 0.1) / 2 + 0.05), (lw - 0.05, 0.06, hi - 0.1), BOIS, dos + "/Portes",
                       yaw=math.degrees(math.atan2(d[1], d[0])), collision=False)
            elif r < 0.75:
                m_ = c + n * side * (ep / 2 + hi / 2 + 0.1)
                F.bloc("cube", (m_[0], m_[1], z0 + 0.06), (lw - 0.05, hi - 0.1, 0.06), BOIS, dos + "/Portes",
                       yaw=yaw + rng.uniform(-12, 12), roll=rng.uniform(-4, 4), collision=False)


# ---------------------------------------------------------------- toit de tole en ruine
def toit(F, rng, xa, xb, ya, yb, zt, zsol, part, dos, axe="x", pente=18.0, debord=0.35):
    """Toit a deux pans sur le rectangle monde [xa, xb] x [ya, yb] ; faitage le long de axe ; zt = haut des murs.
    part = part des toles encore en place (0..1). Les toles tombees restent dans la piece (zsol)."""
    xa, xb, ya, yb = min(xa, xb), max(xa, xb), min(ya, yb), max(ya, yb)
    if axe == "x":
        s0, s1, r0, r1 = xa, xb, ya, yb

        def P(s, r, z):
            return (s, r, z)
        yaw_s = 0.0
    else:
        s0, s1, r0, r1 = ya, yb, xa, xb

        def P(s, r, z):
            return (r, s, z)
        yaw_s = 90.0
    tg = math.tan(math.radians(pente))
    rc, half = (r0 + r1) / 2, (r1 - r0) / 2
    zr = zt + half * tg
    dc, dt = dos + "/Charpente", dos + "/Toit"
    # faitage (casse en deux s'il ne reste presque rien)
    if rng.random() < part + 0.45:
        sm = s1 if part > 0.3 else s0 + (s1 - s0) * rng.uniform(0.4, 0.7)
        F.segment(P(s0 - 0.2, rc, zr), P(sm, rc, zr), 0, 0.22, BOIS, dc, forme="cube", epais=0.16, collision=False)
        if sm < s1:
            F.segment(P(sm, rc, zr), P(sm + rng.uniform(1.5, 3.0), rc + rng.uniform(-0.5, 0.5), zsol + 0.15), 0, 0.22, BOIS, dc,
                      forme="cube", epais=0.16, collision=False)
    # chevrons tous les 1,2 m : entiers, casses et pendants, ou absents
    for s in np.arange(s0 + 0.3, s1, 1.2):
        for side in (-1, 1):
            re = rc + side * (half + debord)
            u = rng.random()
            if u < part + 0.35:
                F.segment(P(s, re, zt - debord * tg), P(s, rc, zr), 0, 0.15, BOIS, dc, forme="cube", epais=0.08, collision=False)
            elif u < 0.85:
                Lc = rng.uniform(1.2, max(1.3, half * 0.9))
                a = math.radians(rng.uniform(40, 75))
                e = P(s, rc + side * (half - Lc * math.cos(a)), max(zsol + 0.1, zt - Lc * math.sin(a)))
                F.segment(P(s, rc + side * half, zt), e, 0, 0.15, BOIS, dc, forme="cube", epais=0.08, collision=False)
    # pannes (deux par pan), parfois tronquees
    for side in (-1, 1):
        for f in (0.35, 0.7):
            if rng.random() < part + 0.4:
                a_, b_ = sorted(rng.uniform(s0, s1, 2)) if rng.random() > part else (s0, s1)
                if b_ - a_ < 1.0:
                    continue
                r = rc + side * half * (1 - f)
                F.segment(P(a_, r, zt + half * f * tg + 0.12), P(b_, r, zt + half * f * tg + 0.12), 0, 0.1, BOIS, dc, forme="cube",
                          epais=0.12, collision=False)
    # toles en lanieres de 0,9 m (ondes dessinees par la matiere « tole »)
    for s in np.arange(s0 - debord + 0.45, s1 + debord, 0.86):
        for side in (-1, 1):
            re = rc + side * (half + debord)
            u = rng.random()
            dz = rng.uniform(0.0, 0.06)
            if u < part:
                if rng.random() < 0.15:                                  # tole rongee : il n'en reste que le haut
                    rm = rc + side * half * rng.uniform(0.3, 0.6)
                    F.segment(P(s, rm, zr - (rm - rc) * side * tg + 0.12 + dz), P(s, rc, zr + 0.12 + dz), 0, 0.025, "tole", dt,
                              forme="cube", epais=0.9, collision=False)
                else:
                    F.segment(P(s, re, zt - debord * tg + 0.12 + dz), P(s, rc, zr + 0.12 + dz), 0, 0.025, "tole", dt, forme="cube",
                              epais=0.9, collision=False)
            elif u < part + (1 - part) * 0.3:                            # pendue a la sabliere, vers l'interieur
                Ls = rng.uniform(1.4, max(1.5, half * 1.1))
                a = math.radians(rng.uniform(45, 82))
                e = P(s, rc + side * (half - Ls * math.cos(a)), max(zsol + 0.1, zt + 0.1 - Ls * math.sin(a)))
                F.segment(P(s, rc + side * (half + 0.1), zt + 0.12), e, 0, 0.025, "tole", dt, forme="cube", epais=0.9, collision=False)
            elif u < part + (1 - part) * 0.7:                            # tombee dans la piece
                c = P(s + rng.uniform(-0.5, 0.5), rc + side * half * rng.uniform(0.1, 0.85), zsol + 0.08 + rng.uniform(0, 0.2))
                F.bloc("cube", c, (half * rng.uniform(0.6, 1.0), 0.9, 0.025), "tole", dt, yaw=yaw_s + 90 + rng.uniform(-35, 35),
                       pitch=rng.uniform(-12, 12), roll=rng.uniform(-10, 10), collision=False)


# ---------------------------------------------------------------- facade de l'eglise
def facade(F, rng, p, q, z0, haut, ep, porte_l, porte_h, dos):
    """Fronton a gradins au-dessus du mur de facade (p -> q), corniche, vantaux de la grande porte."""
    p, q = np.asarray(p, float), np.asarray(q, float)
    L = float(np.linalg.norm(q - p))
    u = (q - p) / L
    n = _perp(u)
    yaw = math.degrees(math.atan2(u[1], u[0]))
    c = (p + q) / 2
    F.bloc("cube", (c[0], c[1], z0 + haut + 0.12), (L + 0.5, ep + 0.35, 0.24), "blanc_sale", dos, yaw=yaw)     # corniche
    marches = 5
    for k in range(marches):                                                # fronton a gradins
        lk = L * (1 - (k + 1) / (marches + 1.5))
        F.bloc("cube", (c[0], c[1], z0 + haut + 0.24 + 0.6 * k + 0.3), (lk, ep, 0.6), "blanc_sale", dos, yaw=yaw)
        for s in (-1, 1):                                                   # couvertine de briques de chaque gradin
            m_ = c + u * s * lk / 2
            F.bloc("cube", (m_[0], m_[1], z0 + haut + 0.24 + 0.6 * (k + 1) + 0.05), (0.5, ep + 0.1, 0.1), "brique", dos, yaw=yaw,
                   collision=False)
    zt = z0 + haut + 0.24 + 0.6 * marches
    F.bloc("cube", (c[0], c[1], zt + 0.6), (1.2, ep, 1.2), "blanc_sale", dos, yaw=yaw)                         # socle de la croix
    for s in (-1, 1):                                                       # pilastres de la facade
        for f in (0.12, 0.88):
            m_ = p + u * L * f + n * s * (ep / 2 + 0.1)
            F.bloc("cube", (m_[0], m_[1], z0 + haut / 2), (0.7, 0.2, haut), "blanc_sale", dos, yaw=yaw, collision=False)
    # grande porte : un vantail encore pendu, l'autre tombe dans la nef
    for s in (-1, 1):
        if s < 0:
            hinge = c - u * porte_l / 2 + n * (ep / 2)
            a = math.radians(rng.uniform(60, 80))
            d = u * math.cos(a) + n * math.sin(a)
            m_ = hinge + d * porte_l / 4
            F.bloc("cube", (m_[0], m_[1], z0 + porte_h / 2), (porte_l / 2 - 0.05, 0.1, porte_h - 0.1), BOIS, dos + "/Portes",
                   yaw=math.degrees(math.atan2(d[1], d[0])), collision=False)
        else:
            m_ = c + u * porte_l / 4 - n * (ep / 2 + porte_h / 2)
            F.bloc("cube", (m_[0], m_[1], z0 + 0.1), (porte_l / 2 - 0.05, porte_h - 0.1, 0.1), BOIS, dos + "/Portes",
                   yaw=yaw + rng.uniform(-8, 8), roll=rng.uniform(-3, 3), collision=False)


# ---------------------------------------------------------------- clocher
def clocher(F, rng, T3, tb, HT, HB, TILT, DT, veg, SC):
    """Details du clocher penche. T3(dx, dy, dz) -> monde ; tb(dx, dy, dz, sx, sy, sz, mat, sous, **kw) boite penchee."""
    # chaines d'angle : briques alternees en saillie sur toute la hauteur pleine
    for k in (-1, 1):
        for j in (-1, 1):
            for i, z in enumerate(np.arange(0.4, HT, 0.55)):
                lx, ly = (0.9, 0.55) if i % 2 else (0.55, 0.9)
                tb(k * (5.0 - lx / 2 + 0.06), j * (5.0 - ly / 2 + 0.06), z, lx, ly, 0.28, "brique", "/Chaines", collision=False)
    # soubassement, cordons et corniches (blanc sale en saillie)
    for (dx, dy, sx, sy) in ((0, -5.05, 10.4, 0.2), (0, 5.05, 10.4, 0.2), (-5.05, 0, 0.2, 10.4), (5.05, 0, 0.2, 10.4)):
        if dx < 0:                                                      # soubassement coupe par la porte ouest (y -1 a 1)
            for yy in (-3.1, 3.1):
                tb(dx, yy, 0.45, sx, 4.2, 0.9, "blanc_sale", "/Corniches", collision=False)
        elif dy > 0:                                                    # et par la porte sud (x -2,6 a -1)
            tb(-3.85, dy, 0.45, 2.5, sy, 0.9, "blanc_sale", "/Corniches", collision=False)
            tb(2.0, dy, 0.45, 6.2, sy, 0.9, "blanc_sale", "/Corniches", collision=False)
        else:
            tb(dx, dy, 0.45, sx, sy, 0.9, "blanc_sale", "/Corniches", collision=False)
    for z in (7.0, 14.0):
        for (dx, dy, sx, sy) in ((0, -5.05, 10.3, 0.2), (0, 5.05, 10.3, 0.2), (-5.05, 0, 0.2, 10.3), (5.05, 0, 0.2, 10.3)):
            tb(dx, dy, z, sx, sy, 0.2, "blanc_sale", "/Corniches", collision=False)
    for (dx, dy, sx, sy) in ((0, -5.1, 10.6, 0.4), (0, 5.1, 10.6, 0.4), (-5.1, 0, 0.4, 10.6), (5.1, 0, 0.4, 10.6)):
        tb(dx, dy, HT - 0.1, sx, sy, 0.3, "blanc_sale", "/Corniches", collision=False)
        tb(dx, dy, HB + 0.45, sx, sy, 0.35, "blanc_sale", "/Corniches", collision=False)
    # meurtrieres eclairant l'escalier (fausses : plaques sombres dans le mur)
    for z in (5.0, 11.0, 17.0):
        for (dx, dy, sx, sy) in ((0, -5.02, 0.35, 0.06), (5.02, 0, 0.06, 0.35)):
            tb(dx, dy, z, sx, sy, 1.2, "noir", "/Baies", collision=False)
    # abat-sons : lames de bois inclinees dans deux des quatre baies (les autres arrachees)
    for (dx, dy, sx, sy) in ((0, -4.75, 6.8, 0.06), (4.75, 0, 0.06, 6.8)):
        for z in np.arange(HT + 1.3, HB - 1.0, 0.45):
            if rng.random() < 0.7:
                tb(dx, dy, z, sx, sy, 0.3, BOIS, "/Beffroi", collision=False, roll=25 if sx > 1 else 0)
    # cloche : couronne, robe en cone, faussure, bord epais, battant (bronze verdi) ; joug de bois sur la poutre
    ztop = HB - 1.4
    tb(-1.5, 0.0, ztop + 0.05, 0.5, 1.2, 0.35, BOIS, "/Beffroi", collision=False)
    F.bloc("cylindre", T3(-1.5, 0.0, ztop - 0.25), (0.35 * SC, 0.35 * SC, 0.3), "metal_vert", DT + "/Cloche", pitch=TILT, collision=False)
    F.bloc("sphere", T3(-1.5, 0.0, ztop - 0.55), (0.9 * SC, 0.9 * SC, 0.6), "metal_vert", DT + "/Cloche", pitch=TILT, collision=False)
    F.bloc("cylindre", T3(-1.5, 0.0, ztop - 1.05), (0.95 * SC, 0.95 * SC, 0.8), "metal_vert", DT + "/Cloche", pitch=TILT, collision=False)
    F.bloc("cone", T3(-1.5, 0.0, ztop - 1.45), (1.55 * SC, 1.55 * SC, 0.9), "metal_vert", DT + "/Cloche", pitch=TILT, collision=False)
    F.bloc("cylindre", T3(-1.5, 0.0, ztop - 1.85), (1.6 * SC, 1.6 * SC, 0.12), "metal_vert", DT + "/Cloche", pitch=TILT, collision=False)
    F.bloc("cylindre", T3(-1.5, 0.0, ztop - 1.3), (0.06 * SC, 0.06 * SC, 1.0), "metal_rouille", DT + "/Cloche", pitch=TILT, collision=False)
    F.bloc("sphere", T3(-1.5, 0.0, ztop - 1.85), (0.22 * SC, 0.22 * SC, 0.22), "metal_rouille", DT + "/Cloche", pitch=TILT, collision=False)
    # corde de la cloche, cassee, qui pend dans la tremie
    F.bloc("cylindre", T3(-1.5, 0.3, HT + 0.2), (0.04, 0.04, 2.6), "toile_kaki", DT + "/Cloche", pitch=TILT, collision=False)
    # toit en pyramide de tole, creve sur le pan ouest (on y voit la charpente) ; remplace le cone provisoire
    zb, zs = HB + 0.65, HB + 4.6
    coins = [(-5.4, -5.4), (5.4, -5.4), (5.4, 5.4), (-5.4, 5.4)]
    sommet = np.array(T3(0, 0, zs))
    verts, tris, nrm = [], [], []
    for i in range(4):
        a, b = coins[i], coins[(i + 1) % 4]
        A, B = np.array(T3(a[0], a[1], zb)), np.array(T3(b[0], b[1], zb))
        fn = np.cross(B - A, sommet - A)
        fn = fn / np.linalg.norm(fn)
        if fn[2] < 0:
            fn = -fn
        cx_ = (a[0] + b[0]) / 2
        if cx_ < -1:                                                     # pan ouest : on enleve un triangle du haut (trou)
            M_ = (A + B) / 2
            Q = M_ + (sommet - M_) * 0.35
            base = len(verts)
            verts += [A.tolist(), B.tolist(), Q.tolist(), (A + (sommet - A) * 0.7).tolist(), (B + (sommet - B) * 0.45).tolist()]
            nrm += [fn.tolist()] * 5
            tris += [base, base + 1, base + 2, base, base + 2, base + 3, base + 1, base + 4, base + 2]
            for t_ in (0.3, 0.55):                                       # chevrons vus par le trou
                F.segment(tuple(A + (B - A) * t_), tuple(sommet), 0, 0.14, BOIS, DT + "/Toit", forme="cube", epais=0.1, collision=False)
        else:
            base = len(verts)
            verts += [A.tolist(), B.tolist(), sommet.tolist()]
            nrm += [fn.tolist()] * 3
            tris += [base, base + 1, base + 2]
    F.maillage("SM_Mission_ToitClocher", "tole", verts, tris, normales=nrm, ombre=True, dossier=DT + "/Toit")
    # croix de fer penchee au sommet
    F.bloc("cylindre", T3(0, 0, zs + 0.9), (0.08, 0.08, 1.8), "metal_rouille", DT + "/Toit", pitch=TILT + 11, collision=False)
    F.bloc("cylindre", T3(0.17, 0, zs + 1.3), (0.07, 0.07, 0.9), "metal_rouille", DT + "/Toit", pitch=TILT + 11, roll=90, collision=False)
    # vegetation : lianes sur deux faces, un figuier etrangleur accroche au beffroi
    for k in range(10):
        f = rng.uniform(-4.5, 4.5)
        x, y, z = T3(5.3, f, 0.0) if k % 2 else T3(f, -5.3, 0.0)
        veg("liane", x, y, z - 0.2, rng.uniform(6, 12))
    x, y, z = T3(-4.0, -4.0, HT + 0.2)
    veg("sous_bois", x, y, z, 2.2)
    x, y, z = T3(3.5, -3.5, HB + 0.5)
    veg("fougere", x, y, z, 1.2)


# ---------------------------------------------------------------- passe finale : enduit tombe, briques nues, chaperons
def ecailles(F, rng, prefixe, enceinte):
    """Sur chaque bloc droit de matiere blanc_sale dont le dossier commence par prefixe : plaques de brique nue (enduit
    tombe) sur les deux faces, plinthe de brique nue la ou monte l'humidite ; chaperon de briques sur l'enceinte."""
    neuf = []
    for b in F.d["blocs"]:
        if b["mat"] != "blanc_sale" or not b["dossier"].startswith(prefixe) or b["forme"] != "cube":
            continue
        pitch, yaw, roll = b["rot"]
        if abs(pitch) > 0.1 or abs(roll) > 0.1:
            continue
        L, ep, h = b["taille"]
        if h < 0.8 or L < 0.6 or ep > 1.2 or ep > L:
            continue
        c = np.array(b["pos"], float)
        u = np.array([math.cos(math.radians(yaw)), math.sin(math.radians(yaw))])
        n = _perp(u)
        zb = c[2] - h / 2
        dos = b["dossier"] + "/Enduit"
        for s in (-1, 1):
            off = n * s * (ep / 2 + 0.012)
            # plinthe d'humidite : brique nue par troncons au pied du mur
            if rng.random() < 0.6:
                l0 = rng.uniform(0.4, 1.0) * L
                t0 = rng.uniform(-L / 2, L / 2 - l0) if L - l0 > 0.01 else -L / 2
                hp = min(h * 0.6, rng.uniform(0.3, 1.1))
                m_ = c[:2] + u * (t0 + l0 / 2) + off
                neuf.append(("cube", (m_[0], m_[1], zb + 0.3 + hp / 2), (l0, 0.02, hp), dos, yaw))
            # plaques d'enduit tombe
            for _ in range(int(rng.poisson(L * h / 9.0))):
                pw, ph = rng.uniform(0.4, min(2.2, L * 0.8)), rng.uniform(0.3, min(1.6, h * 0.6))
                t = rng.uniform(-L / 2 + pw / 2, L / 2 - pw / 2)
                z = rng.uniform(zb + ph / 2 + 0.2, zb + h - ph / 2 - 0.05)
                for k in range(int(rng.integers(2, 6))):
                    # morceaux decales d'un multiple de cours (8 cm) et de demi-briques (14,5 cm) : bord en escalier
                    sw, sh = pw * rng.uniform(0.35, 0.8), round(ph * rng.uniform(0.3, 0.7) / 0.08) * 0.08 + 0.08
                    sh = min(sh, h - 0.1)
                    tt = t + round((pw - sw) * (rng.random() - 0.5) / 0.145) * 0.145
                    zz = z + round((ph - sh) * (rng.random() - 0.5) / 0.08) * 0.08
                    tt = min(max(tt, -L / 2 + sw / 2), L / 2 - sw / 2)
                    zz = min(max(zz, zb + sh / 2 + 0.05), zb + h - sh / 2 - 0.03)
                    m_ = c[:2] + u * tt + off * (1 + 0.05 * k)
                    neuf.append(("cube", (m_[0], m_[1], zz), (sw, 0.02, sh), dos, yaw))
        if b["dossier"].startswith(enceinte) and h < 4.0:
            # chaperon de briques sur le haut du troncon, casse par endroits
            for k in range(max(1, int(L // 2.0))):
                if rng.random() < 0.8:
                    lk = L / max(1, int(L // 2.0))
                    m_ = c[:2] + u * (-L / 2 + lk * (k + 0.5))
                    neuf.append(("cube", (m_[0], m_[1], c[2] + h / 2 + 0.06), (lk - 0.02, ep + 0.1, 0.12), b["dossier"] + "/Chaperon", yaw))
    for forme, pos, taille, dos, yaw in neuf:
        F.bloc(forme, pos, taille, "brique", dos, yaw=yaw, collision=dos.endswith("/Chaperon"), ombre=dos.endswith("/Chaperon"))
    return len(neuf)
