"""Zone 2 : plateau et bunker 1 (sous-niveau L_Ile_Plateau). Ecrit Tools/Zones/fiche_plateau_bunker1.json.

python -I Tools/Zones/gen_plateau_bunker1.py   (apres relief_zones.py ; puis build_zone.py plateau_bunker1)

Tout est PROVISOIRE (blocs) sauf la vegetation (packs installes). Donnees : zones-suivantes-3d.json, cle zone_bunker1,
repere des donnees (metres, origine = barque, +X est, +Y sud), converti par zc.d2w.
Le bunker est enterre dans la butte (+65 m) : la porte d'acier est dans un petit blockhaus sur la butte, un escalier
descend a l'interieur (sol a 59,5 m), sous la terre que relief_zones.py a remontee par-dessus ; un tunnel mene au hangar
a planeur, dont la bouche s'ouvre sur l'eperon (61 m) au-dessus du bras mort.
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import numpy as np  # noqa: E402

import zones_commun as zc  # noqa: E402
from zones_spec import Fiche  # noqa: E402

meta = zc.charge_meta()
G = zc.Grille(meta)
H = G.lit_r16(os.path.join(zc.D, "zones_heightmap.r16"))
Z = zc.charge_zones()["zone_bunker1"]
F = Fiche("L_Ile_Plateau", H, G)
rng = np.random.default_rng(2207)
W = zc.d2w


def wpt(p):
    w = W(np.asarray(p, float))
    return float(w[0]), float(w[1])


# ---------------------------------------------------------------- repere rigide du bunker (porte = origine)
PORTE_D = np.array(Z["porte_bunker"], float)
PORTE_W = np.array(wpt(PORTE_D))


def B(xd, yd):
    """Point du bunker donne dans le repere des donnees -> monde, sans la deformation locale (murs bien droits)."""
    return (float(PORTE_W[0] + (xd - PORTE_D[0]) * zc.ECHELLE), float(PORTE_W[1] + (yd - PORTE_D[1]) * zc.ECHELLE))


DB = "Bunker"
SOL = 59.5                     # sol de l'interieur
HS = 3.6                       # hauteur sous plafond
EP = 0.5                       # murs de beton
z_porte = F.sol(*B(-45, -955))


def dalle(x0, y0, x1, y1, z, ep, mat, dossier=DB):
    a, b = B(x0, y0), B(x1, y1)
    F.boite((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, z, abs(b[0] - a[0]), abs(b[1] - a[1]), ep, mat, dossier)


def salle(x0, y0, x1, y1, z0, h, portes=(), mat="beton_int", dossier=DB, plafond=True, sol=True, murs="nseo"):
    """Piece rectangulaire (donnees) : portes = [(cote 'n'|'s'|'e'|'o', centre depuis le coin ouest/nord, largeur, haut)] ;
    murs = cotes construits (un cote absent reste ouvert sur la piece voisine)."""
    def ouv(cote):
        return [(t, w, 0.0, hh) for c, t, w, hh in portes if c == cote]
    if sol:
        dalle(x0, y0, x1, y1, z0 - 0.3, 0.3, "beton_int", dossier)
    if plafond:
        dalle(x0, y0, x1, y1, z0 + h, 0.4, "beton_int", dossier)
    if "n" in murs:
        F.mur(B(x0, y0), B(x1, y0), z0, h, EP, mat, dossier + "/Murs", ouvertures=ouv("n"))   # y0 = cote nord (y plus petit)
    if "s" in murs:
        F.mur(B(x0, y1), B(x1, y1), z0, h, EP, mat, dossier + "/Murs", ouvertures=ouv("s"))
    if "o" in murs:
        F.mur(B(x0, y0), B(x0, y1), z0, h, EP, mat, dossier + "/Murs", ouvertures=ouv("o"))
    if "e" in murs:
        F.mur(B(x1, y0), B(x1, y1), z0, h, EP, mat, dossier + "/Murs", ouvertures=ouv("e"))


def passage(nom, xd, yd, z, yaw, vers, vers_yaw, texte=""):
    """Zone de passage (ASelvaPassage) au point (xd, yd) des donnees, sol z ; vers = (xd, yd, z) d'arrivee."""
    x, y = B(xd, yd)
    tx, ty = B(vers[0], vers[1])
    F.acteur("SelvaPassage", (x, y, z + 1.1), yaw, DB + "/Passages", nom,
             proprietes={"target_x": tx * 100.0, "target_y": ty * 100.0, "target_z": vers[2] * 100.0, "target_yaw": float(vers_yaw),
                         "half_width": 90.0, "half_depth": 45.0, "half_height": 110.0, "label_text": texte})


LAMPES = []


def lampe(xd, yd, z, intens=1800.0, coul=(255, 214, 160), rayon=1400.0):
    LAMPES.append((xd, yd, z))
    intens *= 0.4                     # 8 dec. : interieur trop clair, ambiance de bunker plus sombre
    x, y = B(xd, yd)
    F.poteau(x, y, z - 0.12, 0.35, 0.1, "tableau", DB + "/Lampes", collision=False)
    F.lumiere((x, y, z - 0.25), coul, intens, rayon, DB + "/Lampes")


# ---------------------------------------------------------------- blockhaus d'entree sur la butte, porte d'acier, clavier vert
bx, by = B(-45, -955)
F.boite(bx, by - 3.0 * zc.ECHELLE, z_porte - 1.0, 7.0, 7.0, 4.6, "beton", DB + "/Entree")      # bloc (au nord de la porte)
F.boite(bx, by + 0.6, z_porte - 0.2, 7.6, 0.8, 0.25, "beton", DB + "/Entree")                  # seuil
F.boite(bx, by + 0.52, z_porte, 1.5, 0.12, 2.3, "acier", DB + "/Entree", nom="Porte_Bunker1")    # porte d'acier propre
F.boite(bx + 1.25, by + 0.55, z_porte + 1.2, 0.22, 0.08, 0.3, "clavier", DB + "/Entree", collision=False)
F.lumiere((bx + 1.25, by + 0.75, z_porte + 1.35), (60, 255, 90), 3.0, 90.0, DB + "/Entree")   # lueur du clavier, discrete
F.texte((bx, by + 0.7, z_porte + 2.7), "B-1", 0.35, 90, DB + "/Entree", couleur=(230, 230, 230))
# escalier : de sous la porte au sas (59,5 m), droit vers le nord, dans un puits de beton enterre. Le haut des marches
# (sous la butte et le blockhaus) n'est pas construit : l'escalier commence a la marche K0, fermee par une porte d'acier.
marches = []
n_m = int(math.ceil((z_porte - SOL) / 0.19))
run = 0.28
K0 = 30


def y_m(k):
    return -956.5 - k * run / zc.ECHELLE


def z_m(k):                                                       # dessus de la marche k
    return z_porte - (k + 1) * (z_porte - SOL) / n_m


for k in range(K0, n_m):
    x, y = B(-45, y_m(k))
    marches.append((x, y, z_m(k) - 0.15, 0, 0, 0, 2.2, run + 0.02, 0.3))
F.instances("Bunker_Marches", "cube", marches, DB + "/Escalier", mat="beton")
y_bas = y_m(n_m)
y_haut = y_m(K0) + 0.5 * run / zc.ECHELLE
for sx in (-1.4, 1.4):
    a, b = B(-45 + sx, y_haut), B(-45 + sx, y_bas)
    F.mur(a, b, SOL - 0.3, z_m(K0) - SOL + 3.3, 0.4, "beton", DB + "/Escalier")
F.mur(B(-46.4, y_haut), B(-43.6, y_haut), z_m(K0) - 0.3, 3.3, 0.4, "beton", DB + "/Escalier")    # fond du haut, porte d'acier
F.boite(*B(-45, y_haut - 0.25), z_m(K0), 1.5, 0.1, 2.3, "acier", DB + "/Escalier", nom="Porte_Bunker1_Interieur")
F.lumiere((*B(-45, y_haut - 0.5), z_m(K0) + 1.4), (60, 255, 90), 3.0, 90.0, DB + "/Escalier")      # lueur verte discrete
for k in range(K0, n_m, 6):                                      # plafond du puits en gradins
    dalle(-46.4, y_m(k) - 6 * run, -43.6, y_m(k) + 0.5 * run, z_m(k) + 2.55, 0.3, "beton", DB + "/Escalier")
for k in range(K0 + 2, n_m, 10):
    lampe(-45, y_m(k), z_m(k) + 2.5, 600.0)
# passages : porte du blockhaus -> haut de l'escalier (regard vers le bas) ; haut de l'escalier -> devant la porte
passage("Passage_Bunker1_Entree", -45, -955 + 1.0 / zc.ECHELLE, z_porte, 90, (-45, y_m(K0 + 5), z_m(K0 + 5)), -90, "B-1")
passage("Passage_Bunker1_Sortie", -45, y_m(K0) - 0.1, z_m(K0), 90, (-45, -955 + 3.5 / zc.ECHELLE, F.sol(*B(-45, -955 + 3.5 / zc.ECHELLE))), 90)
# parcours de test du retour (commande « walkpath walk SortieB1 ») : de l'arrivee en haut de l'escalier jusqu'a la porte
for i, k in enumerate((K0 + 5, K0 + 2, K0)):
    F.acteur("TargetPoint", (*B(-45, y_m(k) if k > K0 else y_haut - 0.3), z_m(k) + 0.05), 0, DB + "/Parcours", "SortieB1_%02d" % i,
             proprietes={"tags": ["SortieB1", "%02d" % i]})
print("escalier : marches %d a %d (%.1f m -> %.1f m), bas a y=%.1f ; porte %.1f m" % (K0, n_m, z_m(K0), SOL, y_bas, z_porte))

# ---------------------------------------------------------------- interieur (45 x 30 m) : sas, couloir, dortoir, armurerie, radio,
# groupe electrogene, stand de tir ; puis tunnel et hangar a planeur
Y0 = min(y_bas, -969.0)                                           # bord sud de l'interieur (bas de l'escalier)
X0, X1 = -67.0, -22.0
salle(-50, Y0 - 8, -40, Y0, SOL, HS, portes=[("s", 5, 2.2, 2.4), ("n", 5, 1.6, 2.3)])                  # sas
F.boite(*B(-45, Y0 - 4), SOL, 0.2, 2.0, 2.4, "acier", DB + "/Sas", collision=False)                      # porte interieure ouverte
salle(X0, Y0 - 8, -50, Y0, SOL, HS, portes=[("n", 8.5, 1.2, 2.2)])                                       # radio
salle(-40, Y0 - 8, X1, Y0, SOL, HS, portes=[("n", 9, 1.2, 2.2)])                                         # armurerie
# couloir, ouvert sur le tunnel ; ses murs nord et sud doublent ceux des pieces : memes portes (abscisses en m monde
# depuis l'extremite ouest), sinon les portes des pieces donnent sur un mur plein (defaut du blockout corrige le 8 dec.)
PORTES_COULOIR = [("s", (-67 - X0) * zc.ECHELLE + 8.5, 1.2, 2.2), ("s", (-50 - X0) * zc.ECHELLE + 5, 1.6, 2.3),
                  ("s", (-40 - X0) * zc.ECHELLE + 9, 1.2, 2.2), ("n", (-67 - X0) * zc.ECHELLE + 10, 1.2, 2.2),
                  ("n", (-47 - X0) * zc.ECHELLE + 6, 1.6, 2.4), ("n", (-35 - X0) * zc.ECHELLE + 4.5, 1.4, 2.3)]
salle(X0, Y0 - 12, X1, Y0 - 8, SOL, HS, portes=PORTES_COULOIR, murs="nso")
salle(X0, Y0 - 30, -47, Y0 - 12, SOL, HS, portes=[("s", 10, 1.2, 2.2)])                                   # dortoir
salle(-47, Y0 - 30, -35, Y0 - 12, SOL, HS, portes=[("s", 6, 1.6, 2.4)])                                   # groupe electrogene
salle(-35, Y0 - 62, -26, Y0 - 12, SOL, HS, portes=[("s", 4.5, 1.4, 2.3)])                                 # stand de tir (50 m)
# mobilier : bunker1_details.py (lits, rateliers, radio, groupe, stand) ; le pare-balles du stand reste ici
F.boite(*B(-30.5, Y0 - 60), SOL, 7.0, 0.6, 1.8, "bois", DB + "/Mobilier")                                 # pare-balles
for xd in (-60, -45, -30):
    lampe(xd, Y0 - 10, SOL + HS)
for xd, yd in ((-57, Y0 - 4), (-31, Y0 - 4), (-57, Y0 - 21), (-41, Y0 - 25), (-30.5, Y0 - 25), (-30.5, Y0 - 45)):
    lampe(xd, yd, SOL + HS, 900.0)
# tunnel vers le hangar (pente douce de 59,5 a 61 m, marches de 15 cm) : murs nord et sud seulement, ferme a l'est par
# une porte d'acier ; le passage mene au fond du hangar, pose a l'air libre dans l'encoche de la butte (relief_zones.py).
TX0, TX1 = X1, 50.0
nseg = 10
for k in range(nseg):
    xa = TX0 + (TX1 - TX0) * k / nseg
    xb = TX0 + (TX1 - TX0) * (k + 1) / nseg
    za = SOL + 1.5 * k / nseg
    salle(xa, Y0 - 12, xb, Y0 - 8, za, HS, murs="ns" + ("e" if k == nseg - 1 else ""))
    if k % 3 == 1:
        lampe((xa + xb) / 2, Y0 - 10, za + HS, 700.0)
z_tb = SOL + 1.5 * (nseg - 1) / nseg                               # sol du dernier troncon
F.boite(*B(TX1 - 0.3, Y0 - 10), z_tb, 0.1, 1.5, 2.3, "acier", DB + "/Tunnel", nom="Porte_Tunnel_Est")
# hangar a planeur : 45 x 26 m, 7 m sous plafond, bouche a l'est sur l'eperon (61 m), porte d'acier au fond (ouest)
HX0, HX1 = 55.0, 100.0
HY0, HY1 = Y0 - 23.0, Y0 + 3.0
ZH = 61.0
salle(HX0, HY0, HX1, HY1, ZH, 7.0, portes=[("e", 13.0, 20.0, 6.4)])
F.boite(*B(HX0 + 0.3, Y0 - 10), ZH, 0.1, 1.5, 2.3, "acier", DB + "/Hangar", nom="Porte_Hangar_Fond")
for k in range(4):
    lampe(HX0 + 8 + k * 10, (HY0 + HY1) / 2, ZH + 7.0, 2500.0)
passage("Passage_Tunnel_Hangar", TX1 - 0.9, Y0 - 10, z_tb, 0, (HX0 + 4.0, Y0 - 10, ZH), 0)
passage("Passage_Hangar_Tunnel", HX0 + 0.9, Y0 - 10, ZH, 0, (TX1 - 4.0, Y0 - 10, z_tb), 180)
# planeur (provisoire) : fuselage, ailes, empennage
gx, gy = B(76, (HY0 + HY1) / 2)
F.segment((gx - 4.5, gy, ZH + 1.1), (gx + 3.5, gy, ZH + 1.1), 0, 0.8, "tableau", DB + "/Planeur")
F.boite(gx - 0.5, gy, ZH + 1.3, 1.4, 15.0, 0.12, "tableau", DB + "/Planeur")
F.boite(gx - 4.3, gy, ZH + 1.5, 0.8, 3.0, 0.08, "tableau", DB + "/Planeur")
F.boite(gx - 4.5, gy, ZH + 1.5, 0.8, 0.08, 1.3, "tableau", DB + "/Planeur")
F.texte((gx, gy, ZH + 3.2), "Planeur (provisoire)", 0.4, 180, "Reperes")   # lisible depuis la bouche est du hangar
# cheminees d'aeration sur la butte, mat radio
for p in Z["cheminees_aeration"]:
    x, y = wpt(p)
    z = F.sol(x, y)
    F.poteau(x, y, z - 0.5, 0.9, 2.6, "beton", DB + "/Cheminees")
    F.boite(x, y, z + 2.1, 1.3, 1.3, 0.12, "acier", DB + "/Cheminees")
mx_, my_ = wpt(Z["mat_radio"])
mz = F.sol(mx_, my_)
for k in range(4):
    F.poteau(mx_ + (0.6 if k % 2 else -0.6), my_ + (0.6 if k // 2 else -0.6), mz, 0.12, 26.0, "metal_rouille", DB + "/Mat")
for k in range(13):
    F.boite(mx_, my_, mz + k * 2.0, 1.4, 1.4, 0.08, "metal_rouille", DB + "/Mat", collision=False)
for a in (0, 120, 240):
    F.segment((mx_, my_, mz + 24), (mx_ + 14 * math.cos(math.radians(a)), my_ + 14 * math.sin(math.radians(a)), F.sol(mx_, my_)), 0, 0.03,
              "noir", DB + "/Mat", collision=False)

# ---------------------------------------------------------------- barbeles (ellipse autour de la porte), mirador, piste militaire
cxb, cyb = wpt([-45, -960])
post, fil = [], []
NB = 64
for k in range(NB):
    a = 2 * math.pi * k / NB
    xd, yd = -45 + 95 * math.cos(a), -960 + 80 * math.sin(a)
    x, y = wpt([xd, yd])
    if abs(math.degrees(a) - 90) < 4:                  # passage du sentier (au sud) : portail ouvert
        continue
    z = F.sol(x, y)
    post.append((x, y, z + 0.8, 0, 0, 0, 0.12, 0.12, 2.0))
    a2 = 2 * math.pi * (k + 1) / NB
    x2, y2 = wpt([-45 + 95 * math.cos(a2), -960 + 80 * math.sin(a2)])
    z2 = F.sol(x2, y2)
    for hh in (0.6, 1.1, 1.6):
        L = math.hypot(x2 - x, y2 - y)
        fil.append(((x + x2) / 2, (y + y2) / 2, (z + z2) / 2 + hh, -math.degrees(math.atan2(z2 - z, L)), math.degrees(math.atan2(y2 - y, x2 - x)), 0,
                    L, 0.03, 0.03))
F.instances("Barbeles_Poteaux", "cylindre", post, "Provisoire/Barbeles", cull=(0, 300), mat="metal_rouille")
F.instances("Barbeles_Fils", "cube", fil, "Provisoire/Barbeles", cull=(0, 150), ombre=False, collision=False, mat="noir")
mx2, my2 = wpt(Z["mirador"])
mz2 = F.sol(mx2, my2)
for dx in (-1.6, 1.6):
    for dy in (-1.6, 1.6):
        F.poteau(mx2 + dx, my2 + dy, mz2 - 0.5, 0.3, 9.5, "bois", "Provisoire/Mirador")
F.boite(mx2, my2, mz2 + 8.8, 4.4, 4.4, 0.2, "bois", "Provisoire/Mirador")
for k, (dx, dy, sx, sy) in enumerate(((0, 2.1, 4.4, 0.1), (0, -2.1, 4.4, 0.1), (2.1, 0, 0.1, 4.4), (-2.1, 0, 0.1, 4.4))):
    F.boite(mx2 + dx, my2 + dy, mz2 + 9.0, sx, sy, 1.0, "bois", "Provisoire/Mirador")
F.boite(mx2, my2, mz2 + 11.2, 5.0, 5.0, 0.15, "tole", "Provisoire/Mirador")
for k in range(4):
    F.poteau(mx2 + (2.0 if k % 2 else -2.0), my2 + (2.0 if k // 2 else -2.0), mz2 + 9.0, 0.15, 2.2, "bois", "Provisoire/Mirador")
F.segment((mx2 + 1.6, my2 - 3.5, mz2), (mx2 + 1.6, my2 - 1.6, mz2 + 8.8), 0, 0.12, "bois", "Provisoire/Mirador", forme="cube",
          epais=0.7)                                                                         # echelle (plan incline)
F.texte((mx2, my2, mz2 + 13), "Mirador (provisoire)", 0.6, 0, "Reperes")

for k, s in enumerate(Z["piste_militaire"] if isinstance(Z["piste_militaire"][0][0], list) else [Z["piste_militaire"]]):
    F.ruban("SM_Plateau_Piste_%d" % k, "sentier", W(zc.lisse_ligne(s, 8)), 4.0)
for k, s in enumerate(Z["sentier_principal"]):
    F.ruban("SM_Plateau_SentierPrincipal_%d" % k, "sentier", W(zc.lisse_ligne(s, 8)), 2.4)
for k, s in enumerate(Z["sentier"]):
    F.ruban("SM_Plateau_Sentier_%d" % k, "sentier", W(zc.lisse_ligne(s, 8)), 1.5)

# ---------------------------------------------------------------- camps, campements, grotte PG9, caisses, equipement, petits lieux
for nom, coul, liste in (("Camp des Brules", "rouge", Z["camp_brules"]), ("Campement abandonne", "bois", Z["campement_abandonne"])):
    for p in liste:
        x, y = wpt(p)
        z = F.sol(x, y)
        dos = "Provisoire/Camps"
        F.texte((x, y, z + 5), nom + " (provisoire)", 0.7, 0, "Reperes", couleur=(255, 120, 80))
        for k in range(5 if "Camp " in nom else 2):
            a = 2 * math.pi * k / 5 + 0.3
            F.bloc("cone", (x + math.cos(a) * 6, y + math.sin(a) * 6, z + 1.2), (3.2, 3.2, 2.6), coul, dos)
        F.poteau(x, y, z, 1.4, 0.3, "noir", dos)
        if "Camp " in nom:
            for k in range(6):
                a = 2 * math.pi * k / 6
                F.poteau(x + math.cos(a) * 11, y + math.sin(a) * 11, z - 0.5, 0.3, 3.5, "tronc", dos)
for g in Z["grotte"]:
    x, y = wpt(g["pos"])
    z = F.sol(x, y)
    F.boite(x, y, z - 1.5, 6, 5, 4.5, "noir", "Provisoire/Entrees")
    for k in range(6):
        F.bloc("sphere", (x + rng.uniform(-6, 6), y + rng.uniform(-5, 5), z + rng.uniform(0, 4)), (4, 4, 3.5), "roche", "Provisoire/Entrees")
    F.texte((x, y, z + 6), "Grotte %s (provisoire)" % g["nom"], 0.7, 0, "Reperes", couleur=(200, 200, 255))
caisses = []
for p in Z["caisse"]:
    x, y = wpt(p)
    caisses.append((x, y, F.sol(x, y) + 0.25, 0, float(rng.uniform(0, 360)), 0, 0.9, 0.6, 0.5))
F.instances("Caisses", "cube", caisses, "Provisoire/Caisses", cull=(0, 150), mat="caisse")
for e in Z["equipement_cle"]:
    x, y = wpt(e["pos"])
    z = F.sol(x, y)
    F.boite(x, y, z, 1.0, 0.6, 0.6, "orange", "Provisoire/Equipement")
    F.texte((x, y, z + 2.0), "Equipement %s (provisoire)" % e["code"], 0.4, 0, "Reperes", couleur=(255, 200, 80))
for pl in Z["petit_lieu"]:
    x, y = wpt(pl["pos"])
    F.texte((x, y, F.sol(x, y) + 4.0), "%s (provisoire)" % pl["lettre"], 0.5, 0, "Reperes", couleur=(150, 230, 255))

# ---------------------------------------------------------------- vegetation : grande foret seche du plateau (packs installes)
VEG = {}


def veg(fam, x, y, z, taille, tp=0.0, tr=0.0):
    VEG.setdefault(fam, []).append([round(float(x), 2), round(float(y), 2), round(float(z), 2), round(float(rng.uniform(0, 360)), 1),
                                    round(float(taille), 2), round(float(tp), 1), round(float(tr), 1)])


R2 = [(-560, 110), (-471, 27), (-393, -51), (-315, -129), (-238, -206), (-160, -284), (-82, -362), (-4, -440), (120, -470), (260, -440),
      (430, -480), (520, -620), (500, -900), (450, -1000), (380, -1080), (300, -1120), (330, -1170), (300, -1240), (270, -1290),
      (150, -1420), (-300, -1450), (-700, -1250), (-760, -600), (-700, -50)]
r2w = W(np.array(R2, float))
lo, hi = r2w.min(0), r2w.max(0)
pts = rng.uniform(lo, hi, size=(90000, 2))
pts = pts[zc.distance_polygone(pts[:, 0], pts[:, 1], r2w) < -10]
PISTES = Z["piste_militaire"] if isinstance(Z["piste_militaire"][0][0], list) else [Z["piste_militaire"]]
lignes = [W(zc.lisse_ligne(s, 6)) for s in Z["sentier_principal"] + Z["sentier"] + PISTES]
ok = np.ones(len(pts), bool)
for L_ in lignes:
    d_, _ = zc.distance_ligne(pts[:, 0], pts[:, 1], L_)
    ok &= d_ > 3.5
# pas d'arbre dans l'enceinte de barbeles (champ degage), sur l'eperon ni dans le bras mort
q = zc.w2d(pts)
ok &= ((q[:, 0] + 45) / 100.0) ** 2 + ((q[:, 1] + 960) / 85.0) ** 2 > 1.0
ep_w = W(np.array(Z["eperon_rocheux"][0], float))
ok &= zc.distance_polygone(pts[:, 0], pts[:, 1], ep_w) > 6
ok &= zc.distance_polygone(q[:, 0], q[:, 1], np.array([(53, -1000), (140, -1004), (140, -966), (53, -968)], float)) > 5   # encoche du hangar
pts = pts[ok]
hs = G.sol(H, pts)
pts, hs = pts[hs > 20], hs[hs > 20]
sel, cell = [], {}
for p, h in zip(pts, hs):
    key = (int(p[0] // 9), int(p[1] // 9))
    if any((c := cell.get((key[0] + dx, key[1] + dy))) is not None and (c[0] - p[0]) ** 2 + (c[1] - p[1]) ** 2 < 81
           for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
        continue
    cell[key] = p
    sel.append((p[0], p[1], h))
for x, y, z in sel:
    u = rng.random()
    if u < 0.55:
        veg("canopee", x, y, z, rng.uniform(22, 34), rng.uniform(-2, 2), rng.uniform(-2, 2))
    elif u < 0.85:
        veg("arbre_moyen", x, y, z, rng.uniform(12, 20), rng.uniform(-3, 3), rng.uniform(-3, 3))
    elif u < 0.93:
        veg("palmier_foret", x, y, z, rng.uniform(9, 14))
    else:
        veg("arbre_mort", x, y, z, rng.uniform(9, 16), rng.uniform(-5, 5), rng.uniform(-5, 5))
# sous-bois clairseme (foret seche) : herbes, fougeres, buissons
P = rng.uniform(lo, hi, size=(120000, 2))
P = P[zc.distance_polygone(P[:, 0], P[:, 1], r2w) < -5]
qP = zc.w2d(P)
P = P[zc.distance_polygone(qP[:, 0], qP[:, 1], np.array([(53, -1000), (140, -1004), (140, -966), (53, -968)], float)) > 2]
hp = G.sol(H, P)
for (x, y), z in zip(P, hp):
    if z < 20:
        continue
    u = rng.random()
    if u < 0.30:
        veg("herbe", x, y, z, rng.uniform(0.4, 0.9))
    elif u < 0.42:
        veg("fougere", x, y, z, rng.uniform(0.5, 1.1))
    elif u < 0.52:
        veg("sous_bois", x, y, z, rng.uniform(1.0, 2.2))
    elif u < 0.55:
        veg("debris", x, y, z, rng.uniform(0.8, 1.3))
    elif u < 0.56:
        veg("rocher_mousse", x, y, z, rng.uniform(0.8, 2.4), rng.uniform(-10, 10), rng.uniform(-10, 10))
for k in range(90):
    x, y = P[rng.integers(len(P))]
    veg("tronc_mort", x, y, G.sol(H, [x, y]) - 0.1, rng.uniform(0.8, 1.4), rng.uniform(-4, 4), rng.uniform(-4, 4))
# couvre-sol du Rain Forest Pack le long des sentiers et des pistes
CS = zc.bande_sentiers(lignes, rng, pas=0.7)
for x, y in CS:
    veg("couvre_sol", x, y, F.sol(x, y), rng.uniform(1.3, 2.2))
print("couvre-sol : %d" % len(CS))
F.d["vegetation"] = VEG
# plateau plus sec et plus lumineux (9 dec.) : un cinquieme de cran plus clair que la zone de depart, au-dessus des
# plafonds du bunker (66,5 m) avec un fondu court, pour ne pas eclaircir l'interieur
_xs = [r[0] for v_ in VEG.values() for r in v_]
_ys = [r[1] for v_ in VEG.values() for r in v_]
_zs = [r[2] for v_ in VEG.values() for r in v_]
F.d["post"] = [{"nom": "PP_Plateau_Lumiere", "min": [min(_xs), min(_ys), max(min(_zs) - 5.0, 66.5)],
                "max": [max(_xs), max(_ys), max(_zs) + 60.0], "priorite": 55.0, "fondu": 8.0, "dossier": "Ambiance", "reglages": {"auto_exposure_bias": -0.3}}]
print("vegetation : %s" % {k: len(v) for k, v in VEG.items()})


# ---------------------------------------------------------------- points de vue
def vue(nom, p, c, h_oeil=1.6, h_cible=1.6, heure=13, vol=False):
    """p, c : points monde (x, y) ou (x, y, z)."""
    zp = p[2] if len(p) == 3 else F.sol(p[0], p[1]) + h_oeil
    zc_ = c[2] if len(c) == 3 else F.sol(c[0], c[1]) + h_cible
    v = {"nom": nom, "pos": [p[0], p[1], zp], "cible": [c[0], c[1], zc_], "heure": heure}
    if vol:
        v["vol"] = True
    return v


import bunker1_details  # noqa: E402
bunker1_details.construire(F, B, veg, rng, {"SOL": SOL, "HS": HS, "EP": EP, "Y0": Y0, "X0": X0, "X1": X1, "z_porte": z_porte, "bx": bx,
                                            "by": by, "ECHELLE": zc.ECHELLE, "TX0": TX0, "TX1": TX1, "nseg": nseg, "lampes": LAMPES,
                                            "HX0": HX0, "HX1": HX1, "HY0": HY0, "HY1": HY1, "ZH": ZH, "portes_couloir": PORTES_COULOIR})
ent = wpt(Z["sortie_haute_G1"])
F.d["vues"] = [
    vue("plateau_foret", wpt([-310, -330]), wpt([-230, -640]), h_cible=8.0),
    vue("bunker_porte", B(-45, -935), B(-45, -956), h_cible=1.4),
    vue("mirador", wpt([-185, -845]), wpt(Z["mirador"]), h_cible=8.0),
    vue("escalier", (*B(-45, y_m(K0 + 3)), z_m(K0 + 3) + 1.6), (*B(-45, y_bas), SOL + 1.0), heure=11),
    vue("sas", (*B(-45, Y0 - 1.0), SOL + 1.6), (*B(-45, Y0 - 12), SOL + 1.4), heure=11),
    vue("couloir", (*B(-64, Y0 - 10), SOL + 1.6), (*B(20, Y0 - 10), SOL + 1.6), heure=11),
    vue("hangar", (*B(58, Y0 - 3), ZH + 1.7), (*B(100, Y0 - 10), ZH + 2.5), heure=11),
    vue("bunker_biais", B(-36, -941), B(-46, -957), h_cible=2.0),
    vue("dortoir", (*B(-50, Y0 - 14), SOL + 1.6), (*B(-64, Y0 - 26), SOL + 0.8), heure=11),
    vue("radio", (*B(-53, Y0 - 6.5), SOL + 1.6), (*B(-62, Y0 - 1), SOL + 1.0), heure=11),
    vue("armurerie", (*B(-24.5, Y0 - 6.5), SOL + 1.6), (*B(-37, Y0 - 1.5), SOL + 1.0), heure=11),
    vue("groupe", (*B(-36.5, Y0 - 14), SOL + 1.6), (*B(-41, Y0 - 21), SOL + 1.0), heure=11),
    vue("eperon", wpt([380, -1005]), wpt([120, -985]), h_cible=4.0),
    vue("bunker_nuit", B(-45, -930), B(-45, -956), h_cible=1.4, heure=23),
    vue("aerien_plateau", (*wpt([-260, -700]), 160.0), (*wpt([-45, -980]), 60.0), vol=True),
]
F.d["reperes"] = {"bunker_porte": [bx, by, z_porte], "sas": [*B(-45, Y0 - 4), SOL + 1.6], "hangar": [*B(78, Y0 - 10), ZH + 1.6]}
F.ecrit(os.path.join(zc.D, "fiche_plateau_bunker1.json"))
print("porte du bunker : monde (%.1f, %.1f), sol %.2f m ; interieur a %.1f m, hangar a %.1f m" % (bx, by, z_porte, SOL, ZH))
