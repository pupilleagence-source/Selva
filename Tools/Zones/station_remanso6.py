"""Station de recherche Remanso 6 (zone 1, varzea) : batiment modelise par script, pieces de construction assemblees
(plus de gros blocs). Appele par gen_foret_inondee.py : construire(...) ecrit dans la fiche et renvoie le plancher.

Contenu : deux ailes en beton sur pilotis (labos au nord, dortoirs a l'ouest), facades enduites avec appuis, cadres et
meneaux, vitres intactes, brisees (eclats) ou absentes ; corniche, toit-terrasse encombre (climatiseurs, citerne, gaines)
et envahi de plantes ; deux arbres qui percent le toit ; trois labos meubles (paillasses carrelees sur caissons, etageres
a reactifs, sorbonnes, fioles et bechers avec liquides, flacons bruns, ordinateurs a tube, chaises renversees, papiers,
tubes fluorescents pendus ou tombes, armoires) ; dortoirs (lits a cadre metallique, matelas, casiers) ; serre a deux pans
a ossature d'acier vert, vitres cassees, culture qui a tout envahi ; hangar en tole, mat en treillis, panneaux solaires.
Matieres : materiaux_bati.py (grain, crasse, mousse). Vegetation : Rain Forest Pack (familles de zones_vegetation.py).
Les pieces restent des formes simples assemblees : ce n'est pas un modele importe."""
import math

import numpy as np

DS = "Station"


def construire(F, veg, rng, cx, cy, zi, EAU, Z, wpt):
    PIL = 2.4                                   # hauteur des pilotis
    ZF = zi + PIL                               # plancher fini
    HE = 4.2                                    # hauteur sous toit
    TZ = ZF + HE                                # dessus des murs = dessous de la dalle de toit

    def L(x, y):
        return (cx + x, cy + y)

    def r(a, b):
        return float(rng.uniform(a, b))

    # ------------------------------------------------------------ ouvertures habillees (fenetres et portes)
    def habille(a, b, z0, ep, ouvertures, dos):
        a, b = np.asarray(a, float), np.asarray(b, float)
        Lm = float(np.linalg.norm(b - a))
        u = (b - a) / Lm
        n = np.array([-u[1], u[0]])
        yaw = math.degrees(math.atan2(u[1], u[0]))

        def P(t, d=0.0):
            q = a + u * t + n * d
            return float(q[0]), float(q[1])

        for (t, w, lo, hi) in ouvertures:
            h = hi - lo
            if lo > 0.05:                                               # fenetre
                x, y = P(t)
                F.bloc("cube", (x, y, z0 + lo - 0.05), (w + 0.3, ep + 0.18, 0.1), "beton", dos + "/Appuis", yaw=yaw)
                for s in (-1, 1):                                       # montants
                    x, y = P(t + s * (w / 2 - 0.04))
                    F.bloc("cube", (x, y, z0 + lo + h / 2), (0.08, 0.12, h), "metal_vert", dos + "/Cadres", yaw=yaw,
                           collision=False, ombre=False)
                x, y = P(t)
                F.bloc("cube", (x, y, z0 + hi - 0.04), (w, 0.12, 0.08), "metal_vert", dos + "/Cadres", yaw=yaw, collision=False, ombre=False)
                F.bloc("cube", (x, y, z0 + lo + h / 2), (0.06, 0.1, h), "metal_vert", dos + "/Cadres", yaw=yaw, collision=False, ombre=False)
                F.bloc("cube", (x, y, z0 + lo + h * 0.66), (w, 0.1, 0.06), "metal_vert", dos + "/Cadres", yaw=yaw,
                       collision=False, ombre=False)
                etat = rng.random()
                for s in (-1, 1):                                       # deux battants
                    xs, ys = P(t + s * w / 4)
                    if etat < 0.12:                                     # vitre intacte (sale)
                        F.bloc("cube", (xs, ys, z0 + lo + h / 2), (w / 2 - 0.1, 0.02, h - 0.1), "verre", dos + "/Vitres", yaw=yaw,
                               collision=False, ombre=False)
                    elif etat < 0.6:                                    # eclats restes pris dans le cadre
                        for k in range(int(rng.integers(1, 4))):
                            ew, eh = r(0.15, w / 2 - 0.15), r(0.2, 0.9)
                            haut = rng.random() < 0.4
                            ze = z0 + (hi - 0.08 - eh / 2 if haut else lo + 0.08 + eh / 2)
                            xe, ye = P(t + s * w / 4 + r(-0.25, 0.25) * (w / 2 - ew))
                            F.bloc("cube", (xe, ye, ze), (ew, 0.02, eh), "verre", dos + "/Vitres", yaw=yaw, pitch=r(-28, 28),
                                   collision=False, ombre=False)
            else:                                                       # porte
                for s in (-1, 1):
                    x, y = P(t + s * (w / 2 - 0.05))
                    F.bloc("cube", (x, y, z0 + hi / 2), (0.1, ep + 0.04, hi), "metal_vert", dos + "/Cadres", yaw=yaw, collision=False)
                x, y = P(t)
                F.bloc("cube", (x, y, z0 + hi - 0.05), (w, ep + 0.04, 0.1), "metal_vert", dos + "/Cadres", yaw=yaw, collision=False)
                if rng.random() < 0.6:                                  # battant entrouvert (ou arrache, pose contre le mur)
                    hx, hy = P(t - w / 2 + 0.05, ep / 2 + 0.03)
                    ang = math.radians(yaw + r(25, 95))
                    F.bloc("cube", (hx + math.cos(ang) * (w - 0.1) / 2, hy + math.sin(ang) * (w - 0.1) / 2, z0 + (hi - 0.08) / 2),
                           (w - 0.1, 0.05, hi - 0.08), "metal_vert", dos + "/Portes", yaw=math.degrees(ang), collision=False)

    def mur(a, b, z0, haut, ep, mat, dos, ouv=()):
        F.mur(a, b, z0, haut, ep, mat, dos + "/Murs", ouvertures=ouv)
        habille(a, b, z0, ep, ouv, dos)

    FEN = 2.2
    DOOR = (1.6, 0.0, 2.5)

    def fen(Lm, pas, porte=None):
        o = [(t, FEN, 1.0, 3.1) for t in np.arange(pas / 2, Lm - 1, pas)]
        if porte is not None:
            o = [w for w in o if abs(w[0] - porte) > 2.5] + [(porte, DOOR[0], DOOR[1], DOOR[2])]
        return o

    # ------------------------------------------------------------ structure : pilotis, longrines, dalles, toit
    LAB = (-45.0, -26.0, 25.0, -4.0)
    DOR = (-45.0, -4.0, -23.0, 36.0)
    for (x0, y0, x1, y1) in (LAB, DOR):
        xs = np.arange(x0 + 1, x1, 6.0)
        ys = np.arange(y0 + 1, y1, 6.0)
        for px in xs:
            for py in ys:
                gx, gy = L(px, py)
                zs = F.sol(gx, gy)
                F.boite(gx, gy, zs - 1.0, 0.55, 0.55, ZF - 0.55 - zs + 1.0, "beton", DS + "/Pilotis")
                F.boite(gx, gy, zs - 0.3, 1.1, 1.1, 0.35, "beton", DS + "/Pilotis")              # semelle
        for py in ys:                                                   # longrines sous la dalle
            gx, gy = L((x0 + x1) / 2, py)
            F.boite(gx, gy, ZF - 0.95, x1 - x0, 0.45, 0.6, "beton", DS + "/Longrines")
        for px in xs:
            gx, gy = L(px, (y0 + y1) / 2)
            F.boite(gx, gy, ZF - 0.95, 0.45, y1 - y0, 0.6, "beton", DS + "/Longrines")
        gx, gy = L((x0 + x1) / 2, (y0 + y1) / 2)
        F.boite(gx, gy, ZF - 0.35, x1 - x0 + 0.4, y1 - y0 + 0.4, 0.3, "beton", DS + "/Dalles")
        F.boite(gx, gy, ZF - 0.05, x1 - x0 - 0.3, y1 - y0 - 0.3, 0.05, "carrelage", DS + "/Sols")
        # nez de dalle (bandeau) et corniche
        for (a0, b0, a1, b1) in ((x0, y0, x1, y0), (x0, y1, x1, y1), (x0, y0, x0, y1), (x1, y0, x1, y1)):
            ga, gb = L(a0, b0), L(a1, b1)
            F.segment((ga[0], ga[1], ZF - 0.45), (gb[0], gb[1], ZF - 0.45), 0, 0.5, "beton", DS + "/Bandeaux", forme="poutre", epais=0.5)
    # toit : dalle avec deux trous (arbres), acrotere tout autour
    # trous : l'arbre du labo central, et deux pans de toit effondres (labos ouest et est) qui eclairent l'interieur
    trous = [(-11.0, -15.0, 7.0), (-33.0, -16.0, 4.5), (13.0, -17.0, 5.0)]
    for (x0, y0, x1, y1, trou) in ((-45, -26, -20, -4, trous[1]), (-20, -26, -2, -4, trous[0]), (-2, -26, 25, -4, trous[2]),
                                   (-45, -4, -23, 36, None)):
        parts = [(x0, y0, x1, y1)]
        if trou is not None:
            tx, ty, tr = trou
            parts = [(x0, y0, tx - tr / 2, y1), (tx + tr / 2, y0, x1, y1), (tx - tr / 2, y0, tx + tr / 2, ty - tr / 2),
                     (tx - tr / 2, ty + tr / 2, tx + tr / 2, y1)]
            # bords dechiquetes du trou : dalle cassee qui pend, fers a beton
            for k in range(6):
                a = rng.uniform(0, 2 * math.pi)
                gx, gy = L(tx + math.cos(a) * tr / 2, ty + math.sin(a) * tr / 2)
                lg = r(0.6, 1.3)                                         # morceau encore accroche, qui penche vers le trou
                F.bloc("cube", (gx - math.cos(a) * lg * 0.4, gy - math.sin(a) * lg * 0.4, TZ - lg * 0.25), (lg, r(0.5, 1.1), 0.25), "beton",
                       DS + "/Toit", yaw=math.degrees(a), pitch=r(-30, -15), collision=False)
                F.segment((gx, gy, TZ + 0.1), (gx + math.cos(a) * -0.8, gy + math.sin(a) * -0.8, TZ - r(0.8, 1.6)), 0, 0.025,
                          "metal_rouille", DS + "/Toit", collision=False, ombre=False)
        for (a0, b0, a1, b1) in parts:
            gx, gy = L((a0 + a1) / 2, (b0 + b1) / 2)
            F.boite(gx, gy, TZ, a1 - a0, b1 - b0, 0.35, "beton", DS + "/Toit")
    for (x0, y0, x1, y1) in (LAB, DOR):
        for (a0, b0, a1, b1) in ((x0, y0, x1, y0), (x0, y1, x1, y1), (x0, y0, x0, y1), (x1, y0, x1, y1)):
            if (x0, y0, x1, y1) == DOR and b0 == b1 == -4.0:
                continue                                                 # jonction des deux ailes
            ga, gb = L(a0, b0), L(a1, b1)
            F.segment((ga[0], ga[1], TZ + 0.65), (gb[0], gb[1], TZ + 0.65), 0, 0.6, "beton", DS + "/Acrotere", forme="poutre", epais=0.25)
            F.segment((ga[0], ga[1], TZ + 0.98), (gb[0], gb[1], TZ + 0.98), 0, 0.06, "metal_rouille", DS + "/Acrotere", forme="poutre",
                      epais=0.32, collision=False, ombre=False)
    # toit encombre : climatiseurs, citerne sur pieds, gaines, antenne parabolique
    for (px, py) in ((-38, -20), (-30, -12), (8, -20), (16, -10), (-34, 20)):
        gx, gy = L(px, py)
        F.boite(gx, gy, TZ + 0.35, 1.3, 0.9, 0.95, "acier", DS + "/Toit/Clim", yaw=r(-5, 5))
        F.poteau(gx, gy, TZ + 1.3, 0.7, 0.06, "noir", DS + "/Toit/Clim", collision=False)
        F.segment((gx - 0.7, gy, TZ + 0.6), (gx - 3.5, gy + r(-1, 1), TZ + 0.55), 0, 0.22, "acier", DS + "/Toit/Gaines", collision=False)
    gx, gy = L(-36, 28)
    for (ox, oy) in ((-0.9, -0.9), (0.9, -0.9), (0.9, 0.9), (-0.9, 0.9)):
        F.poteau(gx + ox, gy + oy, TZ + 0.35, 0.1, 1.6, "metal_rouille", DS + "/Toit/Citerne")
    F.poteau(gx, gy, TZ + 1.95, 2.4, 2.2, "blanc_sale", DS + "/Toit/Citerne")
    gx, gy = L(18, -22)
    F.poteau(gx, gy, TZ + 0.35, 0.1, 1.4, "acier", DS + "/Toit/Antenne")
    F.bloc("cylindre", (gx, gy, TZ + 2.0), (1.8, 1.8, 0.12), "blanc_sale", DS + "/Toit/Antenne", pitch=40, yaw=200, collision=False)

    # ------------------------------------------------------------ facades exterieures
    ep = 0.3
    D = DS + "/Facades"
    mur(L(-45, -26), L(10, -26), ZF, HE, ep, "blanc_sale", D, fen(55, 5.0))
    mur(L(-45, -4), L(-23, -4), ZF, HE, ep, "blanc_sale", D, [(11, 1.6, 0, 2.5)])
    mur(L(-23, -4), L(25, -4), ZF, HE, ep, "blanc_sale", D, fen(48, 6.0, porte=30.0))
    mur(L(-45, -26), L(-45, -4), ZF, HE, ep, "blanc_sale", D, [(11, 1.6, 0, 2.5)])
    F.mur(L(25, -26), L(25, -4), ZF, HE * 0.45, ep, "blanc_sale", D + "/Murs")                    # pignon est a moitie tombe
    F.mur(L(10, -26), L(25, -26), ZF, HE * 0.3, ep, "blanc_sale", D + "/Murs")                    # facade nord-est tombee
    mur(L(-45, -4), L(-45, 36), ZF, HE, ep, "blanc_sale", D, fen(40, 5.0))
    mur(L(-23, -4), L(-23, 36), ZF, HE, ep, "blanc_sale", D, fen(40, 5.0, porte=34.0))
    mur(L(-45, 36), L(-23, 36), ZF, HE, ep, "blanc_sale", D, fen(22, 5.5))
    # pan de facade couche dans l'eau au nord-est, gravats et fers
    F.bloc("cube", (cx + 17, cy - 33, EAU + 0.2), (15, 0.35, 4.2), "blanc_sale", DS + "/Effondrement", yaw=8, roll=-78)
    F.bloc("cube", (cx + 22, cy - 30, EAU + 1.4), (6, 0.35, 4.2), "blanc_sale", DS + "/Effondrement", yaw=-20, roll=-50)
    for k in range(16):
        gx, gy = cx + 10 + r(0, 18), cy - 34 + r(0, 10)
        F.bloc("cube", (gx, gy, max(F.sol(gx, gy), EAU - 0.4) + 0.2), (r(0.4, 1.6), r(0.4, 1.2), r(0.25, 0.7)), "beton", DS + "/Effondrement",
               yaw=r(0, 180), pitch=r(-20, 20), roll=r(-20, 20))
    # escalier d'acces (ouest) avec garde-corps
    gx, gy = L(-46.5, -15)
    for k in range(8):
        F.boite(gx - k * 0.4, gy, zi - 0.2, 0.4, 2.0, (ZF - zi + 0.2) * (8 - k) / 8.0, "beton", DS + "/Acces")
    for s in (-1, 1):
        F.segment((gx + 0.2, gy + s * 1.0, ZF + 1.0), (gx - 3.0, gy + s * 1.0, zi + 1.0), 0, 0.05, "metal_rouille", DS + "/Acces",
                  collision=False, ombre=False)
        for k in range(3):
            F.poteau(gx - k * 1.5 + 0.1, gy + s * 1.0, zi + (ZF - zi) * (1 - k / 2.6) - 0.1, 0.05, 1.1, "metal_rouille", DS + "/Acces",
                     collision=False, ombre=False)
    # enseigne peinte
    F.texte((cx - 45.5, cy - 15, ZF + 3.3), "REMANSO 6", 0.9, 180, DS, couleur=(30, 40, 35))

    # ------------------------------------------------------------ cloisons
    D = DS + "/Interieur"
    mur(L(-45, -7), L(25, -7), ZF, HE, 0.15, "blanc_sale", D, [(9, 1.4, 0, 2.3), (33, 1.4, 0, 2.3), (56, 1.4, 0, 2.3)])
    for xs in (-22.0, 2.0):
        mur(L(xs, -26), L(xs, -7), ZF, HE, 0.15, "blanc_sale", D, [(14, 1.4, 0, 2.3)])
    for ys in (6.0, 16.0, 26.0):
        mur(L(-45, ys), L(-23, ys), ZF, HE, 0.15, "blanc_sale", D, [(19, 1.2, 0, 2.3)])
    # plinthes carrelees
    for (a, b) in ((L(-44.8, -25.8), L(24.8, -25.8)), (L(-44.8, -7.2), L(24.8, -7.2))):
        F.segment((a[0], a[1], ZF + 0.6), (b[0], b[1], ZF + 0.6), 0, 1.2, "carrelage", D + "/Faience", forme="poutre", epais=0.03,
                  collision=False, ombre=False)

    # ------------------------------------------------------------ mobilier des labos
    M = DS + "/Labo"
    LIQ = ("liquide_vert", "liquide_ambre", "liquide_rouge", "liquide_vert")

    def fiole(x, y, z):
        """erlenmeyer, becher, flacon brun ou eprouvettes, au hasard ; liquide colore dedans."""
        u = rng.random()
        if u < 0.35:
            h = r(0.14, 0.24)
            F.bloc("cone", (x, y, z + h / 2), (h * 0.7, h * 0.7, h), "verre", M + "/Verrerie", collision=False, ombre=False)
            F.poteau(x, y, z + h * 0.85, h * 0.18, h * 0.4, "verre", M + "/Verrerie", collision=False, ombre=False)
            if rng.random() < 0.7:
                F.bloc("cone", (x, y, z + h * 0.2), (h * 0.62, h * 0.62, h * 0.4), LIQ[int(rng.integers(4))], M + "/Liquides",
                       collision=False, ombre=False)
        elif u < 0.65:
            h = r(0.1, 0.2)
            F.poteau(x, y, z, h * 0.7, h, "verre", M + "/Verrerie", collision=False, ombre=False)
            if rng.random() < 0.6:
                F.poteau(x, y, z + 0.005, h * 0.64, h * r(0.2, 0.6), LIQ[int(rng.integers(4))], M + "/Liquides", collision=False, ombre=False)
        elif u < 0.85:
            h = r(0.16, 0.28)
            F.poteau(x, y, z, h * 0.38, h * 0.75, "flacon_brun", M + "/Flacons", collision=False, ombre=False)
            F.poteau(x, y, z + h * 0.75, h * 0.18, h * 0.25, "noir", M + "/Flacons", collision=False, ombre=False)
        else:                                                          # renverse
            h = r(0.14, 0.22)
            F.bloc("cylindre", (x, y, z + h * 0.3), (h * 0.6, h * 0.6, h), "verre", M + "/Verrerie", pitch=90, yaw=r(0, 360),
                   collision=False, ombre=False)
            F.bloc("cylindre", (x + r(-0.2, 0.2), y + r(-0.2, 0.2), z + 0.003), (r(0.3, 0.6), r(0.2, 0.4), 0.006),
                   LIQ[int(rng.integers(4))], M + "/Liquides", collision=False, ombre=False)

    def ordinateur(x, y, z, yaw):
        """ecran a tube beige, clavier, unite centrale a cote."""
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))

        def o(f, l):                                                    # f vers l'avant (vers l'utilisateur), l a gauche
            return x + c * f - s * l, y + s * f + c * l
        F.bloc("cube", (*o(0, 0), z + 0.21), (0.4, 0.42, 0.38), "plastique_beige", M + "/Informatique", yaw=yaw)
        F.bloc("cube", (*o(-0.3, 0), z + 0.19), (0.24, 0.3, 0.28), "plastique_beige", M + "/Informatique", yaw=yaw, collision=False)
        F.bloc("cube", (*o(0.205, 0), z + 0.22), (0.01, 0.33, 0.26), "ecran", M + "/Informatique", yaw=yaw, collision=False, ombre=False)
        F.bloc("cube", (*o(0.0, 0), z + 0.01), (0.25, 0.25, 0.02), "plastique_beige", M + "/Informatique", yaw=yaw, collision=False)
        F.bloc("cube", (*o(0.42, r(-0.05, 0.05)), z + 0.015), (0.17, 0.46, 0.03), "plastique_beige", M + "/Informatique",
               yaw=yaw + r(-12, 12), collision=False, ombre=False)
        F.bloc("cube", (*o(0.1, 0.55), z + 0.21), (0.42, 0.19, 0.42), "plastique_beige", M + "/Informatique", yaw=yaw)

    def chaise(x, y, z):
        yaw = r(0, 360)
        tombee = rng.random() < 0.4
        if tombee:                                                     # couchee sur le flanc
            F.bloc("cube", (x, y, z + 0.22), (0.45, 0.04, 0.45), "noir", M + "/Chaises", yaw=yaw, collision=False)
            F.bloc("cube", (x + 0.2, y, z + 0.4), (0.45, 0.42, 0.04), "noir", M + "/Chaises", yaw=yaw, roll=90, collision=False)
            return
        F.poteau(x, y, z, 0.05, 0.45, "acier", M + "/Chaises", collision=False)
        F.bloc("cylindre", (x, y, z + 0.03), (0.55, 0.55, 0.04), "acier", M + "/Chaises", collision=False)
        F.boite(x, y, z + 0.45, 0.45, 0.45, 0.06, "noir", M + "/Chaises", yaw=yaw, collision=False)
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        F.boite(x - c * 0.21, y - s * 0.21, z + 0.55, 0.05, 0.42, 0.45, "noir", M + "/Chaises", yaw=yaw, collision=False)

    def tube_neon(x, y, yaw, tombe):
        if tombe:
            F.bloc("cube", (x, y, ZF + 1.2), (1.25, 0.2, 0.08), "acier", M + "/Eclairage", yaw=yaw, pitch=r(35, 55), collision=False)
            F.segment((x, y, TZ), (x + r(-0.2, 0.2), y + r(-0.2, 0.2), ZF + 1.75), 0, 0.012, "noir", M + "/Eclairage", collision=False,
                      ombre=False)
        else:
            F.bloc("cube", (x, y, TZ - 0.7), (1.25, 0.2, 0.08), "acier", M + "/Eclairage", yaw=yaw, collision=False)
            F.bloc("cube", (x, y, TZ - 0.75), (1.2, 0.08, 0.03), "tableau", M + "/Eclairage", yaw=yaw, collision=False, ombre=False)
            c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
            for k in (-0.5, 0.5):
                F.poteau(x + c * k, y + s * k, TZ - 0.66, 0.012, 0.66, "noir", M + "/Eclairage", collision=False, ombre=False)

    papiers = []
    for ri, (x0, x1) in enumerate(((-45, -22), (-22, 2), (2, 25))):
        xm = (x0 + x1) / 2
        W_ = x1 - x0
        # paillasse murale sous les fenetres nord (caissons + plan carrele)
        a, b = L(x0 + 1.0, -25.45), L(x1 - 1.0, -25.45)
        F.boite((a[0] + b[0]) / 2, a[1], ZF, W_ - 2.0, 0.7, 0.86, "metal_vert", M + "/Paillasses")
        F.boite((a[0] + b[0]) / 2, a[1], ZF + 0.86, W_ - 2.0, 0.78, 0.05, "paillasse", M + "/Paillasses")
        for t in np.arange(x0 + 1.6, x1 - 1.4, 0.9):                   # portes des caissons (joints sombres)
            gx, gy = L(t, -25.08)
            F.boite(gx, gy, ZF + 0.08, 0.02, 0.02, 0.72, "noir", M + "/Paillasses", collision=False, ombre=False)
        # ilot central double, etagere a reactifs au milieu
        il = 10.0 if ri != 1 else 8.0
        gx, gy = L(xm, -19.0)
        F.boite(gx, gy, ZF, il, 1.4, 0.86, "metal_vert", M + "/Paillasses")
        F.boite(gx, gy, ZF + 0.86, il + 0.1, 1.5, 0.05, "paillasse", M + "/Paillasses")
        for k in (-1, 0, 1):
            F.poteau(gx + k * il * 0.45, gy, ZF + 0.91, 0.05, 1.1, "acier", M + "/Etageres", collision=False)
        for hz in (1.35, 1.75):
            F.boite(gx, gy, ZF + hz, il * 0.92, 0.35, 0.025, "acier", M + "/Etageres", collision=False)
            for k in range(int(rng.integers(4, 9))):
                fiole(gx + r(-il * 0.44, il * 0.44), gy + r(-0.1, 0.1), ZF + hz + 0.025)
        for k in range(int(rng.integers(8, 14))):
            fiole(gx + r(-il * 0.48, il * 0.48), gy + r(-0.65, 0.65), ZF + 0.91)
        for k in range(int(rng.integers(5, 10))):
            fiole(L(x0 + r(1.5, W_ - 1.5), -25.45)[0], L(0, -25.45 + r(-0.25, 0.25))[1], ZF + 0.91)
        # deux ordinateurs sur la paillasse murale, un sur l'ilot
        for k in range(2):
            px = x0 + 3.0 + k * (W_ - 6.0)
            ordinateur(*L(px, -25.35), ZF + 0.91, 90 + r(-10, 10))
        ordinateur(*L(xm + il * 0.3, -18.6), ZF + 0.91, 90 + r(-15, 15))
        # sorbonne (hotte) contre la cloison est
        gx, gy = L(x1 - 1.0, -12.0)
        F.boite(gx, gy, ZF, 0.9, 1.8, 0.9, "metal_vert", M + "/Sorbonne")
        F.boite(gx, gy, ZF + 0.9, 0.9, 1.8, 1.5, "blanc_sale", M + "/Sorbonne")
        F.boite(gx - 0.46, gy, ZF + 1.0, 0.02, 1.6, 0.8, "verre", M + "/Sorbonne", collision=False, ombre=False)
        F.poteau(gx, gy, ZF + 2.4, 0.35, TZ - ZF - 2.4, "acier", M + "/Sorbonne", collision=False)
        # armoire a dossiers (une renversee), tableau blanc sur la cloison du couloir
        gx, gy = L(x0 + 0.6, -10.0)
        if rng.random() < 0.5:
            F.boite(gx, gy, ZF, 0.6, 1.0, 1.9, "metal_vert", M + "/Armoires")
        else:
            F.bloc("cube", (gx + 0.9, gy, ZF + 0.3), (1.9, 1.0, 0.6), "metal_vert", M + "/Armoires", yaw=r(-20, 20))
        gx, gy = L(xm + 4.0, -7.12)
        F.boite(gx, gy, ZF + 0.9, 3.0, 0.04, 1.3, "tableau", M + "/Tableaux", collision=False)
        F.boite(gx, gy, ZF + 0.85, 3.1, 0.12, 0.05, "acier", M + "/Tableaux", collision=False)
        # chaises, papiers, neons
        for k in range(4):
            chaise(*L(xm + r(-W_ * 0.4, W_ * 0.4), r(-23.5, -11.0)), ZF)
        for k in range(30):
            papiers.append(L(x0 + r(0.6, W_ - 0.6), r(-25.0, -8.0)))
        for k in range(3):
            tube_neon(*L(x0 + W_ * (k + 0.5) / 3.0, -16.0), 0.0, rng.random() < 0.3)
    for (gx, gy) in papiers:
        F.bloc("cube", (gx, gy, ZF + 0.004), (0.21, 0.297, 0.004), "papier", M + "/Papiers", yaw=r(0, 360), collision=False, ombre=False)
    # couloir : casiers, extincteur, neons
    for k in range(6):
        gx, gy = L(-30 + k * 0.55, -4.45)
        F.boite(gx, gy, ZF, 0.5, 0.5, 1.85, "metal_vert", DS + "/Couloir")
    for k in range(5):
        tube_neon(*L(-40 + k * 14.0, -5.5), 0.0, rng.random() < 0.4)

    # ------------------------------------------------------------ dortoirs : lits a cadre metallique, matelas, casiers
    M = DS + "/Dortoirs"
    for ys in (1.0, 11.0, 21.0, 31.0):
        for xs in (-42.5, -38.5):
            gx, gy = L(xs, ys)
            yaw = r(-6, 6)
            for (ox, oy) in ((-0.45, -0.95), (0.45, -0.95), (0.45, 0.95), (-0.45, 0.95)):
                F.poteau(gx + ox, gy + oy, ZF, 0.04, 0.85 if oy < 0 else 0.6, "acier", M + "/Lits", collision=False, ombre=False)
            for ox in (-0.45, 0.45):
                F.segment((gx + ox, gy - 0.95, ZF + 0.4), (gx + ox, gy + 0.95, ZF + 0.4), 0, 0.04, "acier", M + "/Lits", collision=False)
            F.segment((gx - 0.45, gy - 0.95, ZF + 0.8), (gx + 0.45, gy - 0.95, ZF + 0.8), 0, 0.04, "acier", M + "/Lits", collision=False)
            F.boite(gx, gy - 0.95, ZF + 0.45, 0.9, 0.02, 0.32, "acier", M + "/Lits", collision=False)
            F.boite(gx, gy, ZF + 0.38, 0.92, 1.9, 0.04, "acier", M + "/Lits")
            if rng.random() < 0.75:                                    # matelas, parfois glisse a terre
                if rng.random() < 0.3:
                    F.bloc("cube", (gx + 0.7, gy + r(-0.3, 0.3), ZF + 0.25), (0.85, 1.85, 0.15), "matelas", M + "/Matelas", yaw=yaw,
                           roll=r(25, 45), collision=False)
                else:
                    F.boite(gx, gy, ZF + 0.42, 0.85, 1.85, 0.15, "matelas", M + "/Matelas", yaw=yaw, collision=False)
        for k in range(3):
            gx, gy = L(-23.5, ys - 2.5 + k * 0.55)
            F.boite(gx, gy, ZF, 0.5, 0.5, 1.85, "metal_vert", M + "/Casiers")
        for k in range(12):
            gx, gy = L(r(-44.5, -23.5), ys + r(-4.5, 4.5))
            F.bloc("cube", (gx, gy, ZF + 0.004), (0.21, 0.297, 0.004), "papier", M + "/Papiers", yaw=r(0, 360), collision=False, ombre=False)
        tube_neon(*L(-34.0, ys), 90.0, rng.random() < 0.3)

    # ------------------------------------------------------------ serre a deux pans (x -3..23, y -1..15), au sol de l'ilot
    M = DS + "/Serre"
    SZ = zi + 0.05
    X0, X1, Y0, Y1 = -3.0, 23.0, -1.0, 15.0
    YM = (Y0 + Y1) / 2
    HP, HF = 3.2, 5.4                                                  # hauteur a l'egout, au faitage
    gx, gy = L((X0 + X1) / 2, YM)
    F.boite(gx, gy, SZ - 0.25, X1 - X0 + 0.4, Y1 - Y0 + 0.4, 0.25, "beton", M)
    for (a0, b0, a1, b1) in ((X0, Y0, X1, Y0), (X0, Y1, X1, Y1), (X0, Y0, X0, Y1), (X1, Y0, X1, Y1)):  # muret
        ga, gb = L(a0, b0), L(a1, b1)
        F.segment((ga[0], ga[1], SZ + 0.25), (gb[0], gb[1], SZ + 0.25), 0, 0.5, "beton", M + "/Muret", forme="poutre", epais=0.25)
    xs = np.arange(X0, X1 + 0.01, 2.6)
    tree_g = (10.0, 7.0)

    def pres_arbre(x, y, d=3.2):
        return math.hypot(x - tree_g[0], y - tree_g[1]) < d

    for x in xs:
        for yb in (Y0, Y1):                                            # poteaux des longs pans
            gx, gy = L(x, yb)
            F.boite(gx, gy, SZ, 0.1, 0.1, HP, "metal_vert", M + "/Ossature", collision=False)
        a, b, c = L(x, Y0), L(x, YM), L(x, Y1)                         # fermes
        F.segment((a[0], a[1], SZ + HP), (b[0], b[1], SZ + HF), 0, 0.1, "metal_vert", M + "/Ossature", forme="poutre", epais=0.08,
                  collision=False)
        F.segment((c[0], c[1], SZ + HP), (b[0], b[1], SZ + HF), 0, 0.1, "metal_vert", M + "/Ossature", forme="poutre", epais=0.08,
                  collision=False)
    for (yy, zz) in ((Y0, HP), (Y1, HP), (YM, HF), (Y0 + (YM - Y0) / 2, (HP + HF) / 2), (Y1 - (Y1 - YM) / 2, (HP + HF) / 2), (Y0, 0.6),
                     (Y1, 0.6)):
        a, b = L(X0, yy), L(X1, yy)
        F.segment((a[0], a[1], SZ + zz), (b[0], b[1], SZ + zz), 0, 0.08, "metal_vert", M + "/Ossature", forme="poutre", epais=0.08,
                  collision=False)
    for xg in (X0, X1):                                                # pignons
        for yy in np.arange(Y0 + 2.0, Y1 - 0.1, 2.0):
            hh = HP + (HF - HP) * (1 - abs(yy - YM) / (YM - Y0))
            gx, gy = L(xg, yy)
            F.boite(gx, gy, SZ, 0.1, 0.1, hh, "metal_vert", M + "/Ossature", collision=False)
    # vitres des longs pans (0,6 -> egout) : intactes, en eclats ou absentes ; une porte a chaque pignon
    for k in range(len(xs) - 1):
        xm = (xs[k] + xs[k + 1]) / 2
        for yb in (Y0, Y1):
            u = rng.random()
            gx, gy = L(xm, yb)
            if u < 0.35:
                F.boite(gx, gy, SZ + 0.62, 2.5, 0.015, HP - 0.64, "verre", M + "/Vitres", collision=False, ombre=False)
            elif u < 0.7:
                for j in range(int(rng.integers(1, 3))):
                    eh = r(0.3, 1.2)
                    F.bloc("cube", (gx + r(-0.8, 0.8), gy, SZ + 0.62 + eh / 2), (r(0.4, 1.2), 0.015, eh), "verre", M + "/Vitres",
                           pitch=r(-25, 25), collision=False, ombre=False)
    for xg in (X0, X1):
        for yy in np.arange(Y0 + 1.0, Y1, 2.0):
            if abs(yy - YM) < 1.2:
                continue                                               # porte
            if rng.random() < 0.55:
                gx, gy = L(xg, yy)
                F.boite(gx, gy, SZ + 0.62, 0.015, 1.9, HP - 0.64, "verre", M + "/Vitres", collision=False, ombre=False)
    # vitres du toit, pan par pan (3 par travee), beaucoup manquent, rien autour de l'arbre
    for k in range(len(xs) - 1):
        xm = (xs[k] + xs[k + 1]) / 2
        for (ya, za, yb2, zb) in ((Y0, HP, YM, HF), (Y1, HP, YM, HF)):
            for j in range(3):
                t0, t1 = j / 3.0, (j + 1) / 3.0
                pa = (ya + (yb2 - ya) * t0, za + (zb - za) * t0)
                pb = (ya + (yb2 - ya) * t1, za + (zb - za) * t1)
                if pres_arbre(xm, (pa[0] + pb[0]) / 2, 4.0) or rng.random() < 0.38:
                    continue
                g0, g1 = L(xm, pa[0]), L(xm, pb[0])
                F.segment((g0[0], g0[1], SZ + pa[1] + 0.06), (g1[0], g1[1], SZ + pb[1] + 0.06), 0, 0.015, "verre", M + "/Vitres",
                          forme="poutre", epais=2.5, collision=False, ombre=False)
    # eclats de verre au sol
    for k in range(40):
        gx, gy = L(r(X0, X1), r(Y0, Y1))
        F.bloc("cube", (gx, gy, SZ + 0.01), (r(0.1, 0.5), r(0.1, 0.4), 0.01), "verre", M + "/Vitres", yaw=r(0, 360), collision=False,
               ombre=False)
    # tables de culture, bacs et pots ; la culture a tout envahi
    for k in range(5):
        tx = X0 + 2.5 + 5.0 * k
        if abs(tx - tree_g[0]) < 2.0:
            tx += 2.2
        gx, gy = L(tx, YM + 0.5)
        F.boite(gx, gy, SZ, 1.2, 9.0, 0.06, "bois", M + "/Tables", pitch=0)
        F.boite(gx, gy, SZ + 0.74, 1.3, 9.2, 0.06, "bois", M + "/Tables")
        for oy in (-4.2, 0.0, 4.2):
            for ox in (-0.55, 0.55):
                F.boite(gx + ox, gy + oy, SZ, 0.07, 0.07, 0.74, "bois", M + "/Tables", collision=False)
        F.boite(gx, gy, SZ + 0.8, 1.1, 8.8, 0.18, "terre_cuite", M + "/Bacs")
        for j in range(int(rng.integers(5, 9))):
            py = gy + r(-4.2, 4.2)
            veg(["sous_bois", "fougere", "palmier_bas"][int(rng.integers(3))], gx + r(-0.3, 0.3), py, SZ + 0.98, r(0.8, 2.2))
        for j in range(int(rng.integers(3, 7))):                       # pots tombes au sol
            px, py = gx + r(-1.6, 1.6), gy + r(-4.5, 4.5)
            F.bloc("cone", (px, py, SZ + 0.12), (0.3, 0.3, 0.3), "terre_cuite", M + "/Pots", pitch=180 if rng.random() < 0.5 else 90,
                   yaw=r(0, 360), collision=False, ombre=False)
    for k in range(26):                                                # sol envahi
        x, y = r(X0 + 0.5, X1 - 0.5), r(Y0 + 0.5, Y1 - 0.5)
        gx, gy = L(x, y)
        veg(["sous_bois", "fougere", "couvre_sol", "herbe"][int(rng.integers(4))], gx, gy, SZ, r(0.8, 2.0) if rng.random() < 0.6 else r(1.2, 2.0))
    for k in range(4):
        gx, gy = L(r(X0 + 1, X1 - 1), r(Y0 + 1, Y1 - 1))
        veg("bananier", gx, gy, SZ, r(3.5, 5.0))
    for x in xs[1:-1:2]:                                               # lierre qui pend des fermes
        for yb in (Y0 + 2.0, Y1 - 2.0):
            gx, gy = L(x, yb)
            veg("liane", gx, gy, SZ + 0.6, r(3.0, 4.2))

    # ------------------------------------------------------------ deux arbres qui percent le toit (labo central) et la serre
    gx, gy = L(-11, -15)
    veg("canopee", gx, gy, F.sol(gx, gy), 30.0, r(-2, 2), r(-2, 2))
    for k in range(5):
        a = 72.0 * k + r(-15, 15)
        veg("racine", gx + math.cos(math.radians(a)) * 1.2, gy + math.sin(math.radians(a)) * 1.2, ZF, r(0.7, 1.0), yaw=a)
    gx, gy = L(*tree_g)
    veg("arbre_moyen", gx, gy, SZ, 19.0, r(-2, 2), r(-2, 2))

    # ------------------------------------------------------------ envahissement : lierre sur les facades, racines, feuilles
    for (a0, b0, a1, b1, nx, ny) in ((-45, -26, 10, -26, 0, -1), (-45, -26, -45, 36, -1, 0), (-45, 36, -23, 36, 0, 1),
                                     (-23, 0, -23, 36, 1, 0), (-23, -4, 25, -4, 0, 1)):
        Lm = math.hypot(a1 - a0, b1 - b0)
        for t in np.arange(1.0, Lm, 2.4):
            if rng.random() < 0.25:
                continue
            x = a0 + (a1 - a0) * t / Lm + nx * 0.35
            y = b0 + (b1 - b0) * t / Lm + ny * 0.35
            gx, gy = L(x, y)
            veg("liane", gx, gy, F.sol(gx, gy), r(PIL + HE * 0.6, PIL + HE + 1.0))
    for k in range(40):                                                # au pied des pilotis
        gx, gy = L(r(-46, 26), r(-27, 37))
        if (gx - cx + 23) > 0 and (gy - cy) > -3:
            continue
        veg(["fougere", "sous_bois", "couvre_sol"][int(rng.integers(3))], gx, gy, F.sol(gx, gy), r(0.8, 1.8))
    for k in range(70):                                                # feuilles mortes et lierre au sol, a l'interieur
        u = rng.random()
        if u < 0.6:
            gx, gy = L(r(-44, 24), r(-25.5, -4.5))
        else:
            gx, gy = L(r(-44.5, -23.5), r(-3.5, 35.5))
        veg("debris" if rng.random() < 0.6 else "couvre_sol", gx, gy, ZF, r(0.8, 1.6))
    for k in range(7):                                                 # racines qui soulevent le carrelage
        gx, gy = L(r(-40, 20), r(-24, -9))
        veg("racine", gx, gy, ZF - 0.1, r(0.5, 0.8), yaw=r(0, 360))
    for (tx, ty, tr) in trous[1:]:                                    # dalle tombee sous les pans effondres
        for k in range(5):
            gx, gy = L(tx + r(-tr / 2, tr / 2), ty + r(-tr / 2, tr / 2))
            F.bloc("cube", (gx, gy, ZF + 0.2), (r(0.6, 1.6), r(0.5, 1.3), 0.25), "beton", DS + "/Effondrement", yaw=r(0, 180),
                   pitch=r(-25, 25), roll=r(-15, 15), collision=False)
        for k in range(6):
            a = rng.uniform(0, 2 * math.pi)
            gx, gy = L(tx + math.cos(a) * r(0.5, tr / 2), ty + math.sin(a) * r(0.5, tr / 2))
            veg("fougere" if rng.random() < 0.6 else "sous_bois", gx, gy, ZF, r(0.6, 1.3))
    for k in range(10):                                                # fougeres dans les labos sous le trou du toit
        a = rng.uniform(0, 2 * math.pi)
        gx, gy = L(-11 + math.cos(a) * r(2, 5), -15 + math.sin(a) * r(2, 5))
        veg("fougere", gx, gy, ZF, r(0.6, 1.2))
    for k in range(90):                                                # toit-terrasse : herbes, couvre-sol, palmiers nains
        if rng.random() < 0.7:
            x, y = r(-44, 24), r(-25, -5)
        else:
            x, y = r(-44, -24), r(-3, 35)
        if any(math.hypot(x - tx, y - ty) < tr / 2 + 1.0 for (tx, ty, tr) in trous):
            continue
        gx, gy = L(x, y)
        u = rng.random()
        fam = "couvre_sol" if u < 0.45 else "herbe" if u < 0.75 else "fougere" if u < 0.92 else "palmier_bas"
        veg(fam, gx, gy, TZ + 0.35, r(0.8, 1.8) if fam != "palmier_bas" else r(1.2, 2.4))

    # ------------------------------------------------------------ passerelles de bois vers l'eau (planches sur poutres)
    for a, b in Z["passerelle_ou_ponton_bois"]:
        pa, pb = wpt(a), wpt(b)
        F.segment((pa[0], pa[1], EAU + 0.82), (pb[0], pb[1], EAU + 0.82), 0, 0.06, "bois", DS + "/Passerelles", forme="poutre", epais=2.0)
        Lp = math.hypot(pb[0] - pa[0], pb[1] - pa[1])
        ux, uy = (pb[0] - pa[0]) / Lp, (pb[1] - pa[1]) / Lp
        for s in (-0.8, 0.8):
            F.segment((pa[0] - uy * s, pa[1] + ux * s, EAU + 0.7), (pb[0] - uy * s, pb[1] + ux * s, EAU + 0.7), 0, 0.18, "bois",
                      DS + "/Passerelles", forme="poutre", epais=0.12, collision=False)
        for t in np.linspace(0, 1, max(3, int(Lp / 2.5))):
            q = (pa[0] + (pb[0] - pa[0]) * t, pa[1] + (pb[1] - pa[1]) * t)
            for s in (-0.85, 0.85):
                F.poteau(q[0] - uy * s, q[1] + ux * s, -1.5, 0.18, 2.4, "bois", DS + "/Passerelles")

    # ------------------------------------------------------------ hangar du groupe electrogene (tole), groupe, futs
    hx, hy = cx + 45, cy + 18
    M = DS + "/Hangar"
    F.boite(hx, hy, zi - 0.1, 30, 16, 0.2, "beton", M)
    for (a, b, o) in (((hx - 15, hy - 8), (hx + 15, hy - 8), []), ((hx - 15, hy + 8), (hx + 15, hy + 8), [(8, 6, 0, 4.2)]),
                      ((hx - 15, hy - 8), (hx - 15, hy + 8), []), ((hx + 15, hy - 8), (hx + 15, hy + 8), [])):
        F.mur(a, b, zi, 5.0, 0.08, "tole", M + "/Bardage", ouvertures=o)
    for x in np.arange(hx - 15, hx + 15.1, 5.0):
        for yb in (hy - 8.1, hy + 8.1):
            F.boite(x, yb, zi, 0.15, 0.15, 5.0, "metal_rouille", M + "/Ossature")
    F.boite(hx, hy, zi + 5.0, 31, 17, 0.06, "tole", M + "/Toit", roll=4)
    F.boite(hx + 9, hy + 4, zi + 5.4, 5, 3, 0.06, "tole", M + "/Toit", roll=-30, yaw=12)          # plaque arrachee
    F.boite(hx + 3, hy - 1, zi + 0.1, 5, 2.2, 2.2, "metal_vert", M + "/Groupe")
    F.poteau(hx + 3, hy - 1, zi + 2.3, 0.3, 2.5, "metal_rouille", M + "/Groupe")
    for k in range(7):
        px, py = hx - 10 + r(-2, 4), hy - 4 + r(-2, 3)
        if rng.random() < 0.3:
            F.bloc("cylindre", (px, py, zi + 0.4), (0.6, 0.6, 0.9), "metal_rouille", M + "/Futs", pitch=90, yaw=r(0, 360))
        else:
            F.poteau(px, py, zi + 0.1, 0.6, 0.9, ["metal_rouille", "metal_vert"][int(rng.integers(2))], M + "/Futs")

    # ------------------------------------------------------------ mat d'antenne en treillis (35 m) avec feu rouge
    mx_, my_ = cx + 32, cy - 22
    zm = F.sol(mx_, my_)
    M = DS + "/Mat"
    for (ox, oy) in ((-0.7, -0.7), (0.7, -0.7), (0.7, 0.7), (-0.7, 0.7)):
        F.poteau(mx_ + ox, my_ + oy, zm, 0.12, 35.0, "metal_rouille", M)
    for k in range(12):
        z0 = zm + 1.5 + k * 2.8
        F.segment((mx_ - 0.7, my_ - 0.7, z0), (mx_ + 0.7, my_ + 0.7, z0 + 2.6), 0, 0.06, "metal_rouille", M, collision=False)
        F.segment((mx_ + 0.7, my_ - 0.7, z0), (mx_ - 0.7, my_ + 0.7, z0 + 2.6), 0, 0.06, "metal_rouille", M, collision=False)
    F.bloc("sphere", (mx_, my_, zm + 35.3), (0.5, 0.5, 0.5), "feu_rouge", M, collision=False, ombre=False)
    F.lumiere((mx_, my_, zm + 35.3), (1.0, 0.05, 0.02), 900.0, 2500.0, M)
    # ------------------------------------------------------------ panneaux solaires sur chassis
    for k in range(8):
        for rr in range(2):
            px, py = cx + 50 + k * 4.4, cy - 12 + rr * 5
            z0 = F.sol(px, py)
            for s in (-1.6, 1.6):
                F.poteau(px + s, py - 0.8, z0, 0.08, 1.0, "acier", DS + "/Solaire")
                F.poteau(px + s, py + 0.8, z0, 0.08, 1.7, "acier", DS + "/Solaire")
            F.bloc("cube", (px, py, z0 + 1.45), (4.0, 2.2, 0.06), "solaire", DS + "/Solaire", roll=-18 if rng.random() > 0.15 else -40)
    F.lumiere((cx - 10, cy - 15, ZF + 3.8), (0.75, 0.85, 1.0), 400.0, 1200.0, DS + "/Lumieres", ombre=True)
    return ZF
