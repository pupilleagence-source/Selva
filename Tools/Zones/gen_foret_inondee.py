"""Zone 1, foret inondee (varzea) et station de recherche Remanso 6 : fiche de construction (blockout).
Entrees : zones-suivantes-3d.json, zones_heightmap.r16 (relief_zones.py). Sortie : Tools/Zones/fiche_foret_inondee.json,
lue par build_zone.py dans l'editeur (sous-niveau /Game/Maps/Zones/L_Ile_ForetInondee).
Usage : python -I Tools/Zones/gen_foret_inondee.py
Tout ce qui est pose ici est PROVISOIRE (blocs gris/colores, troncs-cylindres) sauf l'eau, les volumes de nage et la brume :
l'habillage (vegetation, materiaux, objets) remplacera les blocs dossier par dossier."""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import zones_commun as zc  # noqa: E402
from zones_spec import Fiche  # noqa: E402

meta = zc.charge_meta()
G = zc.Grille(meta)
H = G.lit_r16(os.path.join(zc.D, "zones_heightmap.r16"))
Z = zc.charge_zones()["zone_inondee"]
F = Fiche("L_Ile_ForetInondee", H, G)
rng = np.random.default_rng(1806)
EAU = 0.0
W = zc.d2w                                   # donnees -> monde (m)


def wpt(p):
    w = W(p)
    return float(w[0]), float(w[1])


# ---------------------------------------------------------------- eau de la varzea, chenal noir, nage, brume
var_d = zc.lisse_polygone(Z["foret_inondee_varzea"][0], 6)
var_w = W(var_d)
mn, mx = var_w.min(0) - 40, var_w.max(0) + 40


def dans_varzea(x, y):
    dd = zc.distance_polygone(x, y, var_w)
    return dd < 30.0


def bord_eau(x, y):
    """alpha = eau peu profonde (fond visible pres du bord) : 1 a 0 m de fond, 0 a partir de 0,4 m."""
    prof = EAU - F.sol(x, y)
    a = float(np.clip(1.0 - prof / 0.4, 0.0, 1.0))
    return [1.0, 1.0, 1.0, a * a * (3 - 2 * a)]


n = F.nappe("SM_Varzea_Eau", "eau_brune", dans_varzea, (mn[0], mn[1], mx[0], mx[1]), EAU + 0.05, pas=5.0, couleur_fn=bord_eau)
print("eau de la varzea : %d triangles" % n)
ch = W(zc.lisse_ligne(Z["chenal_noir_nage"][0], 8))
# chenal : bande d'eau noire de 18 m juste au-dessus de l'eau brune, et volumes de nage le long du trace
P = zc.reechantillonne(ch, 4.0)
T = np.gradient(P, axis=0)
T /= np.linalg.norm(T, axis=1, keepdims=True)
Nn = np.stack([-T[:, 1], T[:, 0]], -1)
verts, tris, cols = [], [], []
for k, (p, nn) in enumerate(zip(P, Nn)):
    for f, a in ((-9.0, 0.0), (-5.0, 1.0), (5.0, 1.0), (9.0, 0.0)):
        q = p + nn * f
        verts.append([q[0], q[1], EAU + 0.07])
        cols.append([1, 1, 1, a])
for k in range(len(P) - 1):
    b0, b1 = 4 * k, 4 * (k + 1)
    for o in range(3):
        tris += [b0 + o, b0 + o + 1, b1 + o, b0 + o + 1, b1 + o + 1, b1 + o]
uv = [[0.0, v[1] / 10.0] for v in verts]
F.maillage("SM_Varzea_ChenalNoir", "eau_noire", verts, tris, uvs=uv, couleurs=cols, dossier="Eau")
seg = zc.reechantillonne(ch, 30.0)
for k in range(len(seg) - 1):
    a, b = seg[k], seg[k + 1]
    c = (a + b) / 2
    L = float(np.linalg.norm(b - a))
    yaw = math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))
    F.nage("Nage_Chenal_%02d" % k, float(c[0]), float(c[1]), EAU, L / 2 + 4.0, 7.5, 4.0, yaw)
# brume au ras de l'eau (volumes de brume locaux), surtout dans la moitie est (zone jouee en premier)
for k in range(60):
    p = rng.uniform(mn, mx)
    if zc.distance_polygone(np.array([p[0]]), np.array([p[1]]), var_w)[0] > -30:
        continue
    F.brume((p[0], p[1], EAU + 1.0), float(rng.uniform(60, 110)), 4.0, 0.035)

# ---------------------------------------------------------------- arbres de la varzea (PROVISOIRES : troncs et houppiers en blocs)
# troncs sur un semis de Poisson grossier ; pas d'arbre dans le chenal, sur les sentiers, ni sur l'ilot de la station
st_poly = W(np.array(Z["ilot_station_remanso6"][0], float))
st_c = st_poly.mean(0)
sentiers = [W(zc.lisse_ligne(s, 6)) for s in Z["sentier_principal"] + Z["sentier"]]
ext = (mn, mx)
pts = rng.uniform(mn, mx, size=(60000, 2))
dv = zc.distance_polygone(pts[:, 0], pts[:, 1], var_w)
pts = pts[dv < -4]
keep = np.ones(len(pts), bool)
d_ch, _ = zc.distance_ligne(pts[:, 0], pts[:, 1], ch)
keep &= d_ch > 11
for s in sentiers:
    ds, _ = zc.distance_ligne(pts[:, 0], pts[:, 1], s)
    keep &= ds > 3.0
keep &= zc.distance_polygone(pts[:, 0], pts[:, 1], st_poly) > 6
pts = pts[keep]
# eclaircissage : distance mini 7 m (grille de hachage)
sel = []
cell = {}
for p in pts:
    key = (int(p[0] // 7), int(p[1] // 7))
    ok = True
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            q = cell.get((key[0] + dx, key[1] + dy))
            if q is not None and (q[0] - p[0]) ** 2 + (q[1] - p[1]) ** 2 < 49:
                ok = False
    if ok:
        cell[key] = p
        sel.append(p)
sel = np.array(sel)
# HABILLAGE : vrais arbres des packs installes (zones_vegetation.py) ; False = troncs et houppiers provisoires en blocs
HABILLAGE = True
VEG = {}


def veg(fam, x, y, z, taille, tp=0.0, tr=0.0, yaw=None):
    VEG.setdefault(fam, []).append([round(float(x), 2), round(float(y), 2), round(float(z), 2),
                                    round(float(rng.uniform(0, 360) if yaw is None else yaw), 1), round(float(taille), 2),
                                    round(float(tp), 1), round(float(tr), 1)])


troncs, houp, racines = [], [], []
for x, y in sel:
    z = F.sol(x, y)
    hgt = float(rng.uniform(14, 30))
    d = float(rng.uniform(0.35, 0.9))
    if HABILLAGE:
        u = rng.random()
        if u < 0.58:
            veg("canopee", x, y, z, hgt + 4, rng.uniform(-3, 3), rng.uniform(-3, 3))
            if rng.random() < 0.18:                               # liane qui pend du houppier
                a = rng.uniform(0, 2 * math.pi)
                veg("liane", x + math.cos(a) * 1.2, y + math.sin(a) * 1.2, max(z, EAU), rng.uniform(5.0, 9.0))
            if rng.random() < 0.35:                               # racines tracantes (Rain Forest Pack)
                for _ in range(rng.choice([2, 3])):
                    a = rng.uniform(0, 360)
                    veg("racine", x + math.cos(math.radians(a)) * 1.0, y + math.sin(math.radians(a)) * 1.0, z, rng.uniform(0.8, 1.2), yaw=a)
        elif u < 0.84:
            veg("arbre_moyen", x, y, z, hgt * 0.7, rng.uniform(-4, 4), rng.uniform(-4, 4))
        else:
            veg("palmier_foret", x, y, z, rng.uniform(8, 14), rng.uniform(-6, 6), rng.uniform(-6, 6))
            d = 0.3
    else:
        troncs.append((x, y, z - 0.5 + hgt / 2, 0, 0, 0, d, d, hgt + 1))
        r = float(rng.uniform(4, 9))
        houp.append((x, y, z + hgt, 0, float(rng.uniform(0, 360)), 0, r * 2, r * 2, r * 0.9))
    if z < EAU + 0.1 and rng.random() < 0.35:                    # racines-echasses (provisoires) : 3 cones penches
        for k in range(3):
            a = rng.uniform(0, 2 * math.pi)
            racines.append((x + math.cos(a) * d, y + math.sin(a) * d, z + 0.8, 0, math.degrees(a), 25.0, d * 0.5, d * 0.5, 2.4))
if troncs:
    F.instances("Varzea_Troncs", "cylindre", troncs, "Provisoire/Arbres", cull=(250, 320), mat="tronc")
    F.instances("Varzea_Houppiers", "sphere", houp, "Provisoire/Arbres", cull=(400, 520), ombre=True, collision=False, mat="feuillage")
F.instances("Varzea_RacinesEchasses", "cone", racines, "Provisoire/Arbres", cull=(120, 160), collision=False, mat="tronc")
print("arbres : %d (racines-echasses sur %d)" % (len(sel), len(racines) // 3))

if HABILLAGE:
    # sous-bois : grille de 3,5 m bruitee sur la varzea ; selon la hauteur au-dessus de l'eau
    gx = np.arange(mn[0], mx[0], 3.5)
    gy = np.arange(mn[1], mx[1], 3.5)
    GX, GY = np.meshgrid(gx, gy)
    P = np.stack([GX.ravel(), GY.ravel()], -1) + rng.uniform(-1.6, 1.6, (GX.size, 2))
    P = P[zc.distance_polygone(P[:, 0], P[:, 1], var_w) < 0]
    hs = G.sol(H, P) - EAU
    d_chp, _ = zc.distance_ligne(P[:, 0], P[:, 1], ch)
    libre = (d_chp > 9) & (zc.distance_polygone(P[:, 0], P[:, 1], st_poly) > 3)
    for s in sentiers:
        ds_, _ = zc.distance_ligne(P[:, 0], P[:, 1], s)
        libre &= ds_ > 1.8
    n_sb = 0
    for (x, y), h, ok in zip(P, hs, libre):
        if not ok:
            continue
        u = rng.random()
        z = h + EAU
        if h > 0.15:                                              # terre seche : ilots, mottes, buttes des geants
            if u < 0.30:
                veg("fougere", x, y, z, rng.uniform(0.6, 1.4))
            elif u < 0.42:
                veg("sous_bois", x, y, z, rng.uniform(1.2, 2.6))
            elif u < 0.50:
                veg("palmier_bas", x, y, z, rng.uniform(1.8, 3.5))
            elif u < 0.60:
                veg("herbe", x, y, z, rng.uniform(0.4, 0.8))
            elif u < 0.63:
                veg("debris", x, y, z, rng.uniform(0.8, 1.3))
            else:
                continue
        elif h > -0.12:                                           # bord de l'eau
            if u < 0.35:
                veg("berge", x, y, z, rng.uniform(0.6, 1.3))
            else:
                continue
        elif h > -0.45:                                           # eau peu profonde : herbes qui sortent de l'eau
            if u < 0.10:
                veg("herbe_haute", x, y, z, rng.uniform(0.9, 1.5))
            else:
                continue
        else:
            continue
        n_sb += 1
    # troncs morts a demi noyes, rochers moussus sur les ilots
    for k in range(160):
        p = P[rng.integers(len(P))]
        veg("tronc_mort", p[0], p[1], G.sol(H, p) - 0.25, rng.uniform(0.8, 1.4), rng.uniform(-4, 4), rng.uniform(-4, 4))
    for k in range(40):
        p = P[rng.integers(len(P))]
        veg("arbre_mort", p[0], p[1], G.sol(H, p), rng.uniform(9, 16), rng.uniform(-6, 6), rng.uniform(-6, 6))
    for (x, y), h in zip(P[::23], hs[::23]):
        if h > 0.3 and rng.random() < 0.25:
            veg("rocher_mousse", x, y, h + EAU, rng.uniform(0.8, 2.2), rng.uniform(-10, 10), rng.uniform(-10, 10))
    print("sous-bois : %d plantes" % n_sb)

# arbres geants (fromager / ceiba) : tronc, contreforts, houppier ; le premier pres de l'etape 3 porte les rubans et la pancarte
for k, p in enumerate(Z["arbre_geant"]):
    x, y = wpt(p)
    z = F.sol(x, y)
    big = k == 0
    d = 5.0 if big else 3.6
    hgt = 52.0 if big else 44.0
    dos = "Provisoire/ArbresGeants"
    F.poteau(x, y, z - 1, d, hgt, "tronc", dos)
    for j in range(7 if big else 5):
        a = 360.0 / (7 if big else 5) * j + rng.uniform(-12, 12)
        L = (9.0 if big else 6.5) * rng.uniform(0.8, 1.15)
        hh = 5.5 if big else 4.0
        ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
        F.bloc("cube", (x + ca * (d / 2 + L / 2 - 0.8), y + sa * (d / 2 + L / 2 - 0.8), z + hh * 0.35), (L, 0.6, hh), "tronc", dos,
               yaw=a, pitch=-14.0)
    if HABILLAGE:
        veg("geant", x, y, z, hgt + 14, yaw=rng.uniform(0, 360))
        for k in range(6):                                        # racines du fromager
            a = 60.0 * k + rng.uniform(-15, 15)
            veg("racine", x + math.cos(math.radians(a)) * 2.5, y + math.sin(math.radians(a)) * 2.5, z, rng.uniform(1.2, 1.6), yaw=a)
    else:
        F.bloc("sphere", (x, y, z + hgt), (38 if big else 30, 38 if big else 30, 14), "feuillage", dos, collision=False)
    for j in range(4):                                            # grosses branches
        a = rng.uniform(0, 360)
        ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
        F.segment((x, y, z + hgt - 8), (x + ca * 14, y + sa * 14, z + hgt - 1), 0, 1.3, "tronc", dos)
    if big:
        F.texte((x, y, z + 3.6), "Fromager (provisoire)", 0.5, 0, "Reperes")
        # pancarte de bois clouee au tronc (cote sentier, a l'est)
        F.boite(x + d / 2 + 0.12, y, z + 1.4, 0.06, 1.0, 0.6, "bois", "Provisoire/Signes", yaw=0)
        F.texte((x + d / 2 + 0.2, y, z + 1.8), "REMANSO 6 ->", 0.22, 0, "Provisoire/Signes", couleur=(40, 25, 10))
# rubans orange (sur un tronc pose expres s'il n'y a pas d'arbre geant a cet endroit)
for p in Z["rubans_orange"]:
    x, y = wpt(p)
    z = F.sol(x, y)
    near = min(math.hypot(x - wpt(g)[0], y - wpt(g)[1]) for g in Z["arbre_geant"])
    r = 2.5 if near < 3 else 0.45
    if near >= 3:
        if HABILLAGE:
            veg("canopee", x, y, z, 24.0)
            r = 0.6
        else:
            F.poteau(x, y, z - 0.5, 0.9, 24.0, "tronc", "Provisoire/Arbres")
            F.bloc("sphere", (x, y, z + 23), (14, 14, 7), "feuillage", "Provisoire/Arbres", collision=False)
    F.poteau(x, y, z + 1.7, r * 2 + 0.06, 0.22, "orange", "Provisoire/Signes", collision=False)
    F.boite(x + r + 0.05, y, z + 1.1, 0.04, 0.12, 0.6, "orange", "Provisoire/Signes", collision=False)   # bout qui pend

# troncs-passerelles (abattus en travers de l'eau, a fleur)
for p, yaw in Z["troncs_passerelles"]:
    x, y = wpt(p)
    a = math.radians(yaw)
    L = 18.0
    pa = (x - math.cos(a) * L / 2, y - math.sin(a) * L / 2, EAU + 0.35)
    pb = (x + math.cos(a) * L / 2, y + math.sin(a) * L / 2, EAU + 0.25)
    F.segment(pa, pb, 0, 1.1, "tronc", "Provisoire/Passerelles")

# ---------------------------------------------------------------- station de recherche Remanso 6 (station_remanso6.py)
# repere local aligne sur le monde : origine au centre de l'ilot, x vers l'est, y vers le sud
import station_remanso6  # noqa: E402
cx, cy = float(st_c[0]), float(st_c[1])
zi = F.sol(cx, cy)                          # sol de l'ilot (~ +1,3 m)
ZF = station_remanso6.construire(F, veg, rng, cx, cy, zi, EAU, Z, wpt)
# objet clef E2 (marqueur) et canot de l'expedition coule (a)
ex, ey = wpt(Z["equipement_cle"][0]["pos"])
F.texte((ex, ey, F.sol(ex, ey) + 3.0), "E2 (equipement cle, marqueur)", 0.4, 0, "Reperes", couleur=(255, 220, 0))
F.boite(ex, ey, max(F.sol(ex, ey), ZF if math.hypot(ex - cx, ey - cy) < 40 else F.sol(ex, ey)), 0.8, 0.5, 0.4, "orange", "Provisoire/Objets")
kx, ky = wpt(Z["canot_coule"])
F.bloc("cube", (kx, ky, EAU - 0.1), (6.0, 1.6, 0.9), "metal_vert", "Provisoire/PetitsLieux", yaw=33, roll=-22, pitch=6)
F.boite(kx + 1.5, ky + 0.8, EAU - 0.2, 0.9, 0.6, 0.5, "orange", "Provisoire/PetitsLieux", yaw=20)

# ---------------------------------------------------------------- petits lieux, camps, campements, grotte, bunkers, caisses (marqueurs)
NOMS = {"a": "a - canot de l'expedition", "b": "b - mare aux caimans", "c": "c - bosquet de pains d'eau", "d": "d - grotte PG8",
        "e": "e - bunker PB5", "f": "f - petit lieu f"}
for pl in Z["petit_lieu"]:
    x, y = wpt(pl["pos"])
    F.texte((x, y, max(F.sol(x, y), EAU) + 4.0), NOMS.get(pl["lettre"], pl["lettre"]) + " (provisoire)", 0.5, 0, "Reperes",
            couleur=(150, 230, 255))
# b : mare aux caimans = eau plus profonde et noire, troncs couches ; c : pains d'eau = boules vertes qui flottent
bx, by = wpt([-1000, 300])
for k in range(5):
    a = rng.uniform(0, 2 * math.pi)
    F.segment((bx + math.cos(a) * 6, by + math.sin(a) * 6, EAU + 0.1), (bx + math.cos(a) * 15, by + math.sin(a) * 15, EAU + 0.2), 0, 0.8,
              "tronc", "Provisoire/PetitsLieux")
pains = []
px0, py0 = wpt([-620, 200])
for k in range(40):
    x, y = px0 + rng.normal(0, 7), py0 + rng.normal(0, 7)
    r = rng.uniform(0.18, 0.3)
    pains.append((x, y, EAU + r * 0.4, 0, 0, 0, r * 2, r * 2, r * 2))
F.instances("PainsDEau", "sphere", pains, "Provisoire/PetitsLieux", cull=(0, 120), collision=False, mat="fruit_vert")
for k in range(6):
    F.poteau(px0 + rng.normal(0, 6), py0 + rng.normal(0, 6), F.sol(px0, py0) - 0.5, 0.5, 12, "tronc", "Provisoire/PetitsLieux")

for nom, coul, liste in (("Camp des Brules", "rouge", Z["camp_brules"]), ("Camp des Enracines", "violet", Z["camp_enracines"]),
                         ("Campement abandonne", "bois", Z["campement_abandonne"])):
    for p in liste:
        x, y = wpt(p)
        z = max(F.sol(x, y), EAU)
        dos = "Provisoire/Camps"
        F.texte((x, y, z + 5), nom + " (provisoire)", 0.7, 0, "Reperes", couleur=(255, 120, 80))
        for k in range(5 if "Camp " in nom else 2):
            a = 2 * math.pi * k / 5 + 0.3
            F.bloc("cone", (x + math.cos(a) * 6, y + math.sin(a) * 6, z + 1.2), (3.2, 3.2, 2.6), coul, dos)
        F.poteau(x, y, z, 1.4, 0.3, "noir", dos)                      # foyer
        if nom != "Campement abandonne":
            for k in range(6):                                        # pieux de la palissade
                a = 2 * math.pi * k / 6
                F.poteau(x + math.cos(a) * 11, y + math.sin(a) * 11, z - 0.5, 0.3, 3.5, "tronc", dos)
for g in Z["grotte"]:
    x, y = wpt(g["pos"])
    z = F.sol(x, y)
    F.boite(x, y, z - 1.5, 6, 5, 4.5, "noir", "Provisoire/Entrees")
    for k in range(6):
        F.bloc("sphere", (x + rng.uniform(-6, 6), y + rng.uniform(-5, 5), z + rng.uniform(0, 4)), (4, 4, 3.5), "roche", "Provisoire/Entrees")
    F.texte((x, y, z + 6), "Grotte %s (provisoire)" % g["nom"], 0.7, 0, "Reperes", couleur=(200, 200, 255))
for b in Z["bunker"]:
    x, y = wpt(b["pos"])
    z = F.sol(x, y)
    F.boite(x, y, z - 0.5, 7, 5, 3.2, "beton", "Provisoire/Entrees")
    F.boite(x, y + 2.55, z, 1.4, 0.15, 2.2, "metal_rouille", "Provisoire/Entrees")
    F.texte((x, y, z + 4.5), "Bunker %s (provisoire)" % b["nom"], 0.7, 0, "Reperes", couleur=(200, 255, 200))
caisses = []
for p in Z["caisse"]:
    x, y = wpt(p)
    z = max(F.sol(x, y), EAU + 0.0)
    caisses.append((x, y, z + 0.25, 0, float(rng.uniform(0, 360)), 0, 0.9, 0.6, 0.5))
F.instances("Caisses", "cube", caisses, "Provisoire/Caisses", cull=(0, 150), mat="caisse")

# ---------------------------------------------------------------- sentiers (bandes de terre battue ; chaussee dans l'eau)
for k, s in enumerate(Z["sentier_principal"]):
    F.ruban("SM_Varzea_SentierPrincipal_%d" % k, "sentier", W(zc.lisse_ligne(s, 8)), 2.6, z_min=EAU - 0.12)
for k, s in enumerate(Z["sentier"]):
    F.ruban("SM_Varzea_Sentier_%d" % k, "sentier", W(zc.lisse_ligne(s, 8)), 1.6, z_min=EAU - 0.12)

# reperes de controle : centre de la station (mesures de fps) et points de vue des captures
rep = {"station": [cx, cy, ZF + 1.8]}
F.d["reperes"] = rep


def vue(nom, pos_d, cible_d, h_oeil=1.0, h_cible=None, monde=False, heure=13):
    """Point de vue : position et cible (donnees, ou monde si monde=True), hauteurs au-dessus du sol (ou de l'eau)."""
    p = pos_d if monde else wpt(pos_d)
    c = cible_d if monde else wpt(cible_d)
    zp = max(F.sol(*p), EAU - 0.45) + h_oeil
    zc_ = (max(F.sol(*c), EAU) + (h_cible if h_cible is not None else 1.6)) if len(c) == 2 else c[2]
    return {"nom": nom, "pos": [p[0], p[1], zp], "cible": [c[0], c[1], zc_], "heure": heure}


# cadrages des concept arts : entree de la varzea, fromager aux rubans, station de l'exterieur, labo, chenal noir, nuit
# nuit propre a la varzea : l'exposition ne remonte plus jusqu'a -4 EV comme ailleurs (nuit commune), elle s'arrete
# a -1,5 EV, d'ou une nuit ~2,5 diaphragmes plus sombre ; de jour la scene est bien au-dessus, rien ne change.
# La lampe frontale reste lisible (zone eclairee bien plus lumineuse que le plancher d'exposition).
# couvre-sol du Rain Forest Pack le long des sentiers, sur la terre seche seulement
nb_cs = 0
for x, y in zc.bande_sentiers(sentiers, rng, pas=0.7):
    z = F.sol(x, y)
    if z > EAU + 0.12:
        veg("couvre_sol", x, y, z, rng.uniform(1.3, 2.2))
        nb_cs += 1
print("couvre-sol : %d" % nb_cs)
F.d["vegetation"] = VEG
print("vegetation : %s" % {k: len(v) for k, v in VEG.items()})
# 9 dec. : memes reglages que la zone de depart (Tools/Ile/ambiance_ile.py, pose dans L_Ile) ; seule la nuit est propre a la
# varzea. Le volume ne vaut que la nuit (SelvaNightLocalVolume suit la nuit du cycle) : le jour est celui de la zone de depart.
# Plancher d'exposition de nuit -0,5 EV au lieu de -1 (cycle jour-nuit) : nuit plus noire sous la canopee inondee.
F.d["post"] = [{"nom": "PP_Varzea_Nuit", "classe": "SelvaNightLocalVolume", "min": [float(mn[0]), float(mn[1]), -20.0],
                "max": [float(mx[0]), float(mx[1]), 160.0], "priorite": 60.0, "fondu": 60.0, "dossier": "Ambiance",
                "reglages": {"auto_exposure_min_brightness": -0.5}}]

# point sur l'eau pour voir la station du nord-est (facade des labos et pan effondre) : premier point d'eau franche
# sur le rayon, puis 12 m de plus
sx_, sy_ = cx + 120, cy - 60
for ang in (-50, -35, -65, -20, -80):
    ux_, uy_ = math.cos(math.radians(ang)), math.sin(math.radians(ang))
    d_ = next((d for d in np.arange(40, 260, 2.0) if F.sol(cx - 10 + ux_ * d, cy - 12 + uy_ * d) < EAU - 0.3), None)
    if d_ is not None:
        sx_, sy_ = cx - 10 + ux_ * (d_ + 12), cy - 12 + uy_ * (d_ + 12)
        print("vue station_exterieur : angle %d, %.0f m de la station" % (ang, d_ + 12))
        break
# (9 dec.) plus de plancher d'exposition propre aux pieces de la station : l'exposition du jour est libre (-10..20 EV)
# comme dans la zone de depart, l'oeil s'y habitue deja a la penombre.
F.d["vues"] = [    vue("entree_varzea", [-600, 112], [-760, 175], h_oeil=1.6, h_cible=3.0),
    vue("fromager_rubans", [-668, 98], [-700, 120], h_oeil=1.6, h_cible=9.0),
    {"nom": "labo", "pos": [cx - 40, cy - 9, ZF + 0.95], "cible": [cx - 24, cy - 20, ZF + 1.2], "heure": 11},
    dict(vue("chenal_noir", [-765, 408], [-990, 300], h_oeil=1.2, h_cible=1.5), vol=True),
    # station vue de l'eau (en vol : un tp dans l'eau est refuse), oeil 1,4 m au-dessus de l'eau
    # l'ilot sec fait ~90 m de rayon : on se place sur l'eau a l'est, au-dela de la berge
    {"nom": "station_exterieur", "vol": True, "pos": [sx_, sy_, EAU + 1.4], "cible": [cx - 10, cy - 12, ZF + 2.0], "heure": 13},
    {"nom": "station_nuit", "vol": True, "pos": [sx_, sy_, EAU + 1.4], "cible": [cx - 10, cy - 12, ZF + 2.0], "heure": 23},
    # station de pres : facade nord (labos), angle nord-ouest, serre, labo central sous le trou du toit
    {"nom": "station_nord", "vol": True, "pos": [cx - 5, cy - 62, max(F.sol(cx - 5, cy - 62), EAU) + 1.7], "cible": [cx - 12, cy - 18, ZF + 2.0], "heure": 10},
    {"nom": "station_no", "vol": True, "pos": [cx - 75, cy - 50, max(F.sol(cx - 75, cy - 50), EAU) + 1.7], "cible": [cx - 30, cy - 10, ZF + 1.5], "heure": 16},
    {"nom": "serre", "vol": True, "pos": [cx + 2, cy + 13, F.sol(cx + 2, cy + 13) + 1.6], "cible": [cx + 14, cy + 3, F.sol(cx, cy) + 1.5], "heure": 12},
    {"nom": "labo_central", "pos": [cx - 19, cy - 9, ZF + 1.0], "cible": [cx - 8, cy - 20, ZF + 1.3], "heure": 12},
    {"nom": "dessus", "vol": True, "pos": [cx - 150, cy + 150, 650.0], "cible": [cx - 151, cy + 120, 0.0], "heure": 13},
    {"nom": "aerien_varzea", "vol": True, "pos": [cx - 280, cy + 200, 70.0], "cible": [cx - 10, cy - 10, 0.0], "heure": 13},
]
F.ecrit(os.path.join(zc.D, "fiche_foret_inondee.json"))
print("station : centre (%.1f, %.1f), sol %.2f m, plancher %.2f m" % (cx, cy, zi, ZF))
