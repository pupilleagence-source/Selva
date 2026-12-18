"""Bunker 1 (zone 2, plateau) : habillage modelise par script autour du gros oeuvre de gen_plateau_bunker1.py.
Le gros oeuvre (salles, escalier, tunnel, hangar, portes nommees, zones de passage) n'est pas touche : les passages et
le parcours de test en dependent. On ajoute ici :
- l'entree : facade de beton moussu a visiere, renfoncement de la porte, murs en aile qui descendent dans la butte,
  meurtrieres, grille d'aeration, porte d'acier a cadre, gonds, levier et plaque ; terre, rochers, mousse et lierre ;
  muret de sacs de sable ;
- l'interieur militaire : soubassements peints kaki, canalisations et chemins de cables au plafond, grilles des lampes,
  inscriptions au pochoir, lits superposes a cadre d'acier, casiers, rateliers vides, caisses de munitions, poste radio
  (appareils a cadrans, carte, chaise), groupe electrogene (moteur, radiateur, echappement, futs), stand de tir (tablettes,
  sacs de sable, cibles sur cadres), portes d'acier a cadres ;
- le hangar : fermes d'acier sous le plafond, etabli, futs et caisses.
Formes simples assemblees (pas de modele importe ni genere)."""
import math


def construire(F, B, veg, rng, c):
    SOL, HS, EP, Y0, X0, X1 = c["SOL"], c["HS"], c["EP"], c["Y0"], c["X0"], c["X1"]
    zp, bx, by, E = c["z_porte"], c["bx"], c["by"], c["ECHELLE"]
    D = "Bunker"

    def r(a, b):
        return float(rng.uniform(a, b))

    # ================================================================ entree
    DE = D + "/Entree"
    yf = by + 0.47                                            # face sud du blockhaus (la porte y est posee)
    # facade a visiere (devant le bloc, avec le renfoncement de la porte : 2,1 x 2,7 m)
    F.mur((bx - 4.4, yf + 0.3), (bx + 4.4, yf + 0.3), zp - 0.6, 4.6, 0.6, "beton", DE, ouvertures=[(4.4, 2.1, 0.0, 3.3)])
    F.boite(bx, yf + 0.9, zp + 4.0, 9.6, 2.0, 0.4, "beton", DE)                                     # visiere
    F.boite(bx, yf + 1.85, zp + 3.75, 9.6, 0.15, 0.3, "beton", DE, collision=False)                 # larmier
    F.boite(bx, by - 3.0, zp + 3.6, 8.0, 7.5, 0.5, "beton", DE)                                    # dalle sur le bloc
    for s in (-1, 1):                                                                               # jambages epais
        F.boite(bx + s * 1.2, yf + 0.55, zp - 0.1, 0.3, 0.5, 3.4, "beton", DE)
        # murs en aile : descendent vers le sud en gradins (soutenement de la butte)
        for k in range(5):
            hh = 4.2 - k * 0.75
            F.boite(bx + s * (4.1 + k * 0.55), yf + 0.6 + k * 0.9, zp - 0.8, 0.6, 1.0, hh, "beton", DE + "/Ailes",
                    yaw=s * 25.0)
        # meurtrieres et leur ebrasement
        F.boite(bx + s * 3.0, yf + 0.62, zp + 1.55, 0.9, 0.06, 0.16, "noir", DE, collision=False, ombre=False)
        F.boite(bx + s * 3.0, yf + 0.65, zp + 1.42, 1.2, 0.12, 0.08, "beton", DE, collision=False)
    F.boite(bx - 2.2, yf + 0.62, zp + 2.6, 0.7, 0.05, 0.45, "acier", DE, collision=False)            # grille d'aeration
    for k in range(5):
        F.boite(bx - 2.2, yf + 0.66, zp + 2.42 + k * 0.08, 0.66, 0.02, 0.025, "noir", DE, collision=False, ombre=False)
    # porte : cadre, gonds, barre et levier, plaque, rouille au bas
    for s in (-1, 1):
        F.boite(bx + s * 0.85, yf + 0.08, zp, 0.18, 0.18, 2.5, "acier", DE + "/Porte", collision=False)
    F.boite(bx, yf + 0.08, zp + 2.4, 1.9, 0.18, 0.18, "acier", DE + "/Porte", collision=False)
    for k in range(3):
        F.poteau(bx - 0.72, yf + 0.14, zp + 0.3 + k * 0.85, 0.09, 0.22, "acier", DE + "/Porte", collision=False, ombre=False)
    for zz in (0.55, 1.7):                                                                          # renforts
        F.boite(bx, yf + 0.12, zp + zz, 1.4, 0.04, 0.12, "acier", DE + "/Porte", collision=False, ombre=False)
    F.boite(bx + 0.5, yf + 0.16, zp + 1.05, 0.06, 0.06, 0.35, "noir", DE + "/Porte", collision=False, ombre=False)  # levier
    F.boite(bx, yf + 0.13, zp + 0.08, 1.45, 0.03, 0.16, "metal_rouille", DE + "/Porte", collision=False, ombre=False)
    # sacs de sable : muret en U a gauche de l'entree
    for k in range(14):
        rang, i = divmod(k, 5)
        F.bloc("cube", (bx - 3.2 + i * 0.62 + rang * 0.3, yf + 3.2, zp + 0.14 + rang * 0.26), (0.6, 0.35, 0.28), "sac_sable",
               DE + "/Sacs", yaw=r(-6, 6), collision=rang == 0)
    # terre et vegetation : la butte reprend le bloc
    for k in range(9):
        a = math.radians(rng.uniform(-200, 20))
        veg("rocher_mousse", bx + math.cos(a) * r(4.5, 6.5), by - 3.0 + math.sin(a) * r(4.0, 5.5), zp - 0.8, r(1.8, 3.2), r(-10, 10),
            r(-10, 10))
    for k in range(40):                                                                             # mousse et plantes sur le toit
        y = by - 3.0 + r(-3.6, 4.8)
        veg("couvre_sol" if rng.random() < 0.6 else "herbe", bx + r(-4.2, 4.2), y, zp + (4.1 if y < yf else 4.4), r(0.9, 1.8))
    for k in range(4):
        veg("fougere", bx + r(-3.5, 3.5), by - 3.0 + r(-3, 2), zp + 4.1, r(0.7, 1.2))
    for k in range(7):                                                                              # lierre qui pend de la visiere
        x = bx + r(-4.5, 4.5)
        if abs(x - bx) < 1.4:
            continue
        veg("liane", x, yf + 1.75, zp - 0.4, r(3.0, 4.6))
    for k in range(12):                                                                             # pied de facade
        x = bx + r(-6.0, 6.0)
        if abs(x - bx) < 1.6:
            continue
        veg(["fougere", "sous_bois", "couvre_sol"][int(rng.integers(3))], x, yf + r(1.0, 2.6), F.sol(x, yf + 1.5), r(0.6, 1.4))

    # ================================================================ interieur
    DI = D + "/Interieur"
    pieces = {   # (x0, y0, x1, y1) donnees, portes (cote, t, largeur, haut), murs, nom au pochoir
        "sas": ((-50, Y0 - 8, -40, Y0), [("s", 5, 2.2, 2.4), ("n", 5, 1.6, 2.3)], "nseo", "SAS"),
        "radio": ((X0, Y0 - 8, -50, Y0), [("n", 8.5, 1.2, 2.2)], "nseo", "TRANSMISSIONS"),
        "armurerie": ((-40, Y0 - 8, X1, Y0), [("n", 9, 1.2, 2.2)], "nseo", "ARMURERIE"),
        "couloir": ((X0, Y0 - 12, X1, Y0 - 8), c["portes_couloir"], "ns", None),
        "dortoir": ((X0, Y0 - 30, -47, Y0 - 12), [("s", 10, 1.2, 2.2)], "nseo", "DORTOIR"),
        "groupe": ((-47, Y0 - 30, -35, Y0 - 12), [("s", 6, 1.6, 2.4)], "nseo", "GROUPE"),
        "stand": ((-35, Y0 - 62, -26, Y0 - 12), [("s", 4.5, 1.4, 2.3)], "nseo", "STAND DE TIR"),
    }
    ins = EP / 2 + 0.03
    for nom, ((x0, y0, x1, y1), portes, murs, pochoir) in pieces.items():
        def ouv(cote):
            return [(t, w, 0.0, hh) for cc, t, w, hh in portes if cc == cote]   # t en metres monde, comme salle()
        # soubassement peint kaki (1,4 m) et filet, sur les faces interieures
        for cote, a, b in (("n", B(x0, y0), B(x1, y0)), ("s", B(x0, y1), B(x1, y1)), ("o", B(x0, y0), B(x0, y1)), ("e", B(x1, y0), B(x1, y1))):
            if cote not in murs:
                continue
            dx, dy = {"n": (0, ins), "s": (0, -ins), "o": (ins, 0), "e": (-ins, 0)}[cote]
            a2, b2 = (a[0] + dx, a[1] + dy), (b[0] + dx, b[1] + dy)
            F.mur(a2, b2, SOL, 1.4, 0.02, "peinture_kaki", DI + "/Peinture", ouvertures=ouv(cote), collision=False, ombre=False)
            F.mur((a2[0] + dx * 0.2, a2[1] + dy * 0.2), (b2[0] + dx * 0.2, b2[1] + dy * 0.2), SOL + 1.4, 0.06, 0.02, "noir",
                  DI + "/Peinture", ouvertures=ouv(cote), collision=False, ombre=False)
        if pochoir:                                                                                  # nom au pochoir, au-dessus de la porte
            cc, t, w, hh = portes[0]
            px, py = B(x0 + t if cc in "ns" else (x0 if cc == "o" else x1), y0 if cc == "n" else (y1 if cc == "s" else y0 + t))
            for sgn in (-1, 1):
                F.texte((px, py + sgn * (ins + 0.02), SOL + hh + 0.35), pochoir, 0.28, -90 if sgn < 0 else 90, DI + "/Pochoirs",
                        couleur=(220, 200, 150))
    # canalisations et chemins de cables au plafond du couloir et du tunnel
    for (xa, xb) in ((X0 + 0.5, X1 - 0.3),):
        for k, (dy, dia, mat) in enumerate(((0.6, 0.22, "metal_vert"), (0.95, 0.14, "acier"), (1.25, 0.1, "metal_rouille"))):
            a, b = B(xa, Y0 - 12 + dy), B(xb, Y0 - 12 + dy)
            F.segment((a[0], a[1], SOL + HS - 0.3), (b[0], b[1], SOL + HS - 0.3), 0, dia, mat, DI + "/Canalisations", collision=False)
        a, b = B(xa, Y0 - 8.4), B(xb, Y0 - 8.4)
        F.segment((a[0], a[1], SOL + HS - 0.35), (b[0], b[1], SOL + HS - 0.35), 0, 0.06, "acier", DI + "/Cables", forme="poutre",
                  epais=0.35, collision=False)
        for x in range(int(xa) + 2, int(xb), 3):                                                     # colliers
            gx, gy = B(x, Y0 - 11.0)
            F.boite(gx, gy, SOL + HS - 0.45, 0.06, 1.0, 0.04, "acier", DI + "/Canalisations", collision=False, ombre=False)
    TX0, TX1, nseg = c["TX0"], c["TX1"], c["nseg"]
    for k in range(nseg):
        xa = TX0 + (TX1 - TX0) * k / nseg
        xb = TX0 + (TX1 - TX0) * (k + 1) / nseg
        za = SOL + 1.5 * k / nseg
        for (dy, dia, mat) in ((0.7, 0.22, "metal_vert"), (1.05, 0.12, "metal_rouille")):
            a, b = B(xa, Y0 - 12 + dy), B(xb, Y0 - 12 + dy)
            F.segment((a[0], a[1], za + HS - 0.3), (b[0], b[1], za + HS - 0.3), 0, dia, mat, DI + "/Tunnel", collision=False)
        a, b = B(xa, Y0 - 8.4), B(xb, Y0 - 8.4)                                                       # caniveau
        F.segment((a[0], a[1], za + 0.01), (b[0], b[1], za + 0.01), 0, 0.02, "noir", DI + "/Tunnel", forme="poutre", epais=0.3,
                  collision=False, ombre=False)
    # grilles des lampes (sous chaque lampe existante)
    for (xd, yd, zz) in c["lampes"]:
        gx, gy = B(xd, yd)
        for s in (-1, 1):
            F.boite(gx + s * 0.18, gy, zz - 0.35, 0.02, 0.36, 0.25, "acier", DI + "/Lampes", collision=False, ombre=False)
            F.boite(gx, gy + s * 0.18, zz - 0.35, 0.36, 0.02, 0.25, "acier", DI + "/Lampes", collision=False, ombre=False)

    # --- dortoir : lits superposes a cadre d'acier, matelas, casiers
    M = DI + "/Dortoir"
    for k in range(8):
        x, y = B(-65 + (k % 4) * 4.6, Y0 - 15 - (k // 4) * 12)
        for (ox, oy) in ((-0.98, -0.43), (0.98, -0.43), (0.98, 0.43), (-0.98, 0.43)):
            F.poteau(x + ox, y + oy, SOL, 0.05, 1.95, "metal_vert", M, collision=False, ombre=False)
        for zz in (0.35, 1.45):
            F.boite(x, y, zz + SOL, 2.0, 0.9, 0.05, "metal_vert", M)
            if rng.random() < 0.8:
                F.boite(x + r(-0.05, 0.05), y + r(-0.05, 0.05), SOL + zz + 0.05, 1.9, 0.82, 0.14, "matelas", M + "/Matelas",
                        yaw=r(-4, 4), collision=False)
        for k2 in range(4):                                                                         # echelle
            F.boite(x + 0.98, y + 0.5, SOL + 0.4 + k2 * 0.3, 0.04, 0.04, 0.04, "metal_vert", M, collision=False, ombre=False)
        if rng.random() < 0.5:                                                                      # couverture tombee
            F.bloc("cube", (x + r(-0.5, 0.5), y + 0.8, SOL + 0.03), (1.4, 0.9, 0.05), "toile_kaki", M, yaw=r(-30, 30), collision=False)
    for k in range(8):
        gx, gy = B(-66.4, Y0 - 28 + k * 0.62)
        F.boite(gx, gy, SOL, 0.5, 0.58, 1.9, "metal_vert", M + "/Casiers", yaw=0)
        F.boite(gx + 0.26, gy, SOL + 1.6, 0.02, 0.3, 0.06, "noir", M + "/Casiers", collision=False, ombre=False)
    gx, gy = B(-57, Y0 - 21)
    F.boite(gx, gy, SOL, 2.2, 0.9, 0.76, "bois", M + "/Table")
    F.boite(gx, gy, SOL + 0.76, 2.3, 1.0, 0.04, "bois", M + "/Table")
    for s in (-1, 1):
        F.boite(gx + s * 0.6, gy + 0.9, SOL, 0.4, 0.4, 0.45, "metal_vert", M + "/Table", collision=False)

    # --- armurerie : rateliers vides, caisses de munitions, etabli
    M = DI + "/Armurerie"
    for k in range(5):
        gx, gy = B(-38 + k * 3.2, Y0 - 0.9)
        F.boite(gx, gy, SOL, 2.4, 0.5, 0.12, "bois", M + "/Rateliers")
        F.boite(gx, gy - 0.05, SOL + 1.2, 2.4, 0.4, 0.08, "bois", M + "/Rateliers")
        for j in range(9):
            F.boite(gx - 1.1 + j * 0.275, gy - 0.1, SOL + 1.12, 0.03, 0.1, 0.18, "noir", M + "/Rateliers", collision=False, ombre=False)
        for s in (-1, 1):
            F.boite(gx + s * 1.17, gy, SOL, 0.06, 0.5, 1.9, "bois", M + "/Rateliers")
    for k in range(10):
        gx, gy = B(r(-38, -24), r(Y0 - 7, Y0 - 3))
        h = 0.0
        for j in range(int(rng.integers(1, 4))):
            F.boite(gx + r(-0.05, 0.05), gy + r(-0.05, 0.05), SOL + h, 0.75, 0.4, 0.32, "metal_vert" if rng.random() < 0.6 else "caisse",
                    M + "/Caisses", yaw=r(-8, 8))
            h += 0.32
    gx, gy = B(-24.0, Y0 - 5.0)
    F.boite(gx, gy, SOL, 0.8, 2.6, 0.9, "metal_vert", M + "/Etabli")
    F.boite(gx, gy, SOL + 0.9, 0.85, 2.7, 0.05, "bois", M + "/Etabli")
    F.boite(gx + 0.2, gy - 0.7, SOL + 0.95, 0.2, 0.3, 0.2, "acier", M + "/Etabli", collision=False)           # etau

    # --- transmissions : table, postes a cadrans, carte, chaise
    M = DI + "/Radio"
    gx, gy = B(-62, Y0 - 1.2)
    F.boite(gx, gy, SOL, 5.0, 0.9, 0.06, "metal_vert", M, collision=False)
    F.boite(gx, gy, SOL + 0.76, 5.1, 0.95, 0.05, "metal_vert", M)
    for s in (-1, 1):
        F.boite(gx + s * 2.45, gy, SOL, 0.06, 0.85, 0.76, "metal_vert", M)
    for k in range(3):
        ax = gx - 1.6 + k * 1.6
        hh = r(0.35, 0.55)
        F.boite(ax, gy + 0.15, SOL + 0.81, 1.1, 0.5, hh, "metal_vert", M + "/Postes")
        F.boite(ax, gy - 0.11, SOL + 0.81 + hh * 0.3, 0.9, 0.02, hh * 0.55, "noir", M + "/Postes", collision=False, ombre=False)
        for j in range(4):
            F.bloc("cylindre", (ax - 0.3 + j * 0.2, gy - 0.13, SOL + 0.81 + hh * 0.55), (0.06, 0.06, 0.03), "tableau", M + "/Postes",
                   pitch=90, yaw=90, collision=False, ombre=False)
        F.boite(ax + 0.3, gy - 0.12, SOL + 0.81 + hh * 0.75, 0.18, 0.02, 0.1, "ecran", M + "/Postes", collision=False, ombre=False)
    F.boite(gx + 0.8, gy - 0.2, SOL + 0.81, 0.25, 0.2, 0.08, "noir", M + "/Postes", collision=False)          # casque
    gx2, gy2 = B(-58.5, Y0 - 7.7)
    F.boite(gx2, gy2, SOL + 1.2, 2.6, 0.02, 1.6, "papier", M + "/Carte", collision=False)                   # carte murale
    F.texte((gx2, gy2 + 0.03, SOL + 2.95), "SECTEUR 4", 0.2, -90, M + "/Carte", couleur=(40, 40, 30))
    gx, gy = B(-61, Y0 - 2.4)
    F.boite(gx, gy, SOL + 0.45, 0.45, 0.45, 0.05, "noir", M + "/Chaise", collision=False)
    F.boite(gx, gy - 0.22, SOL + 0.5, 0.45, 0.04, 0.5, "noir", M + "/Chaise", collision=False)
    F.poteau(gx, gy, SOL, 0.05, 0.45, "acier", M + "/Chaise", collision=False)

    # --- groupe electrogene : moteur, radiateur, echappement, tableau electrique, futs
    M = DI + "/Groupe"
    gx, gy = B(-41, Y0 - 21)
    F.boite(gx, gy, SOL, 3.4, 5.4, 0.25, "acier", M)                                               # chassis
    F.boite(gx, gy + 0.6, SOL + 0.25, 1.6, 2.8, 1.4, "metal_vert", M)                              # bloc moteur
    F.bloc("cylindre", (gx, gy - 1.7, SOL + 1.05), (1.4, 1.4, 1.4), "metal_vert", M, pitch=90, yaw=90)  # alternateur
    F.boite(gx, gy + 2.3, SOL + 0.25, 1.9, 0.4, 1.8, "noir", M)                                    # radiateur
    F.poteau(gx + 0.4, gy + 0.6, SOL + 1.65, 0.25, HS - 1.65, "metal_rouille", M, collision=False)    # echappement
    for k in range(4):
        F.poteau(gx - 0.4 + k * 0.27, gy + 0.2, SOL + 1.65, 0.12, 0.25, "acier", M, collision=False, ombre=False)
    gx, gy = B(-46.3, Y0 - 16)
    F.boite(gx, gy, SOL + 0.8, 0.25, 1.2, 1.6, "metal_vert", M + "/Tableau")
    for k in range(3):
        F.boite(gx + 0.14, gy - 0.4 + k * 0.4, SOL + 1.9, 0.03, 0.18, 0.18, "tableau", M + "/Tableau", collision=False, ombre=False)
    for k in range(6):
        gx, gy = B(r(-46, -36), r(Y0 - 29, Y0 - 26))
        if rng.random() < 0.25:
            F.bloc("cylindre", (gx, gy, SOL + 0.3), (0.6, 0.6, 0.9), "metal_rouille", M + "/Futs", pitch=90, yaw=r(0, 360))
        else:
            F.poteau(gx, gy, SOL, 0.6, 0.9, ["metal_rouille", "metal_vert"][int(rng.integers(2))], M + "/Futs")

    # --- stand de tir : tablettes, sacs de sable, cibles sur cadres (le pare-balles existe deja)
    M = DI + "/Stand"
    for k in range(3):
        gx, gy = B(-30.5 + (k - 1) * 2.6, Y0 - 16)
        F.boite(gx, gy, SOL + 0.95, 1.6, 0.6, 0.05, "bois", M)
        for s in (-1, 1):
            F.boite(gx + s * 0.75, gy, SOL, 0.06, 0.55, 0.95, "bois", M)
        F.boite(gx, gy + 0.6, SOL, 2.2, 0.35, 0.3, "sac_sable", M + "/Sacs")
        F.boite(gx, gy + 0.6, SOL + 0.3, 2.0, 0.35, 0.28, "sac_sable", M + "/Sacs")
    for k in range(3):
        gx, gy = B(-30.5 + (k - 1) * 2.2, Y0 - 55)
        F.boite(gx, gy + 0.05, SOL, 0.05, 0.05, 1.9, "bois", M + "/Cibles", collision=False)
        F.boite(gx, gy + 0.05, SOL + 1.9, 0.75, 0.05, 0.05, "bois", M + "/Cibles", collision=False)
        F.boite(gx, gy - 0.05, SOL + 1.1, 0.3, 0.02, 0.3, "noir", M + "/Cibles", collision=False, ombre=False)      # visuel
    for k in range(40):                                                                               # douilles au sol
        gx, gy = B(r(-33, -28), r(Y0 - 17.5, Y0 - 15))
        F.bloc("cylindre", (gx, gy, SOL + 0.006), (0.012, 0.012, 0.05), "laiton", M + "/Douilles", pitch=90, yaw=r(0, 360),
               collision=False, ombre=False)

    # --- papiers, debris, flaque d'eau d'infiltration
    for k in range(50):
        gx, gy = B(r(X0 + 1, X1 - 1), r(Y0 - 29, Y0 - 1))
        F.bloc("cube", (gx, gy, SOL + 0.004), (0.21, 0.297, 0.004), "papier", DI + "/Papiers", yaw=r(0, 360), collision=False, ombre=False)
    for (xd, yd, rr) in ((-45, Y0 - 3, 1.6), (-60, Y0 - 10, 1.2), (-30.5, Y0 - 25, 1.4)):
        gx, gy = B(xd, yd)
        F.bloc("cylindre", (gx, gy, SOL + 0.005), (rr * 2, rr * 1.4, 0.01),
               "flaque", DI + "/Flaques", yaw=r(0, 180), collision=False, ombre=False)

    # ================================================================ hangar
    M = D + "/Hangar"
    HX0, HX1, HY0, HY1, ZH = c["HX0"], c["HX1"], c["HY0"], c["HY1"], c["ZH"]
    for k in range(9):                                                                               # fermes d'acier
        xd = HX0 + 2.5 + k * 5.0
        a, b = B(xd, HY0 + 0.3), B(xd, HY1 - 0.3)
        F.segment((a[0], a[1], ZH + 6.6), (b[0], b[1], ZH + 6.6), 0, 0.5, "metal_vert", M + "/Fermes", forme="poutre", epais=0.18,
                  collision=False)
        mid = B(xd, (HY0 + HY1) / 2)
        for s in (-1, 1):
            q = B(xd, (HY0 + HY1) / 2 + s * 6.0)
            F.segment((mid[0], mid[1], ZH + 6.35), (q[0], q[1], ZH + 5.6), 0, 0.12, "metal_vert", M + "/Fermes", forme="poutre",
                      epais=0.12, collision=False)
    gx, gy = B(HX0 + 3.0, HY0 + 1.2)
    F.boite(gx, gy, ZH, 4.0, 0.9, 0.9, "metal_vert", M + "/Etabli")
    F.boite(gx, gy, ZH + 0.9, 4.1, 1.0, 0.05, "bois", M + "/Etabli")
    for k in range(8):
        gx, gy = B(r(HX0 + 2, HX0 + 14), r(HY1 - 4, HY1 - 1))
        if rng.random() < 0.5:
            F.poteau(gx, gy, ZH, 0.6, 0.9, "metal_rouille", M + "/Futs")
        else:
            F.boite(gx, gy, ZH, 1.0, 0.7, 0.6, "caisse", M + "/Caisses", yaw=r(0, 90))
