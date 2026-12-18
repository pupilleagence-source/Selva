"""Zone 3 : mission en ruine au bord de la riviere (sous-niveau L_Ile_Mission). Ecrit Tools/Zones/fiche_mission.json.

python -I Tools/Zones/gen_mission.py   (apres relief_zones.py ; puis build_zone.py mission, puis appliquer_zones_suivantes.py)

Donnees : zones-suivantes-3d.json, cle zone_mission (metres, origine = barque, +X est, +Y sud), converties par zc.d2w.
Le relief (butte +8 m, lit de la riviere large de 34 m, surface de 7 m a 0 m) est deja dans relief_zones.py.
PROVISOIRE (blocs) : batiments, enceinte, clocher, ponton, bac, pont, camps, caisses, reperes. Definitif : eau, nage,
vegetation (packs installes), tombes (Megascans Old Gravestone / Old Tomb), tyrolienne fixe du clocher (ASelvaZipline).
"""
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import numpy as np  # noqa: E402

import zones_commun as zc  # noqa: E402
import mission_details as MD  # noqa: E402
from zones_spec import Fiche  # noqa: E402

meta = zc.charge_meta()
G = zc.Grille(meta)
H = G.lit_r16(os.path.join(zc.D, "zones_heightmap.r16"))
ZONES = zc.charge_zones()
Z = ZONES["zone_mission"]
REL = json.load(open(os.path.join(zc.D, "zones_relief.json"), encoding="utf-8"))
F = Fiche("L_Ile_Mission", H, G)
rng = np.random.default_rng(3103)
rd = np.random.default_rng(4242)                  # details des batiments (mission_details.py)
W = zc.d2w
DM = "Provisoire/Mission"


def wpt(p):
    w = W(np.asarray(p, float))
    return float(w[0]), float(w[1])


# ---------------------------------------------------------------- repere rigide de la mission (murs droits)
ORIG_D = np.array([-1300.0, -460.0])
ORIG_W = np.array(wpt(ORIG_D))


def M(xd, yd):
    return (float(ORIG_W[0] + (xd - ORIG_D[0]) * zc.ECHELLE), float(ORIG_W[1] + (yd - ORIG_D[1]) * zc.ECHELLE))


def sol_min(x0, y0, x1, y1):
    """Sol le plus bas aux coins et au centre d'une emprise (donnees)."""
    pts = [M(x0, y0), M(x1, y0), M(x0, y1), M(x1, y1), M((x0 + x1) / 2, (y0 + y1) / 2)]
    return min(F.sol(*p) for p in pts)


def sol_plancher(x0, y0, x1, y1, zbas):
    """Dessus du plancher d'une emprise : au-dessus du sol le plus haut (grille de 9 x 9), mais pas plus de 0,42 m
    au-dessus du sol le plus bas (marche franchissable aux portes)."""
    zmax = max(F.sol(*M(x, y)) for x in np.linspace(x0, x1, 9) for y in np.linspace(y0, y1, 9))
    return min(zmax + 0.04, zbas + 0.42)


# ---------------------------------------------------------------- riviere : surface en pente (7 m -> 0 m), nage
RV = REL["riviere_mission"]
rp = np.array(RV["points_monde"], float)
rs = np.array(RV["surface_m"], float)
T = np.gradient(rp, axis=0)
T /= np.maximum(np.linalg.norm(T, axis=1, keepdims=True), 1e-6)
Nn = np.stack([-T[:, 1], T[:, 0]], -1)
verts, tris, cols = [], [], []
LARG = 20.0                                       # demi-largeur de la nappe (lit de 17 m + berges noyees)
for p, nn, s in zip(rp, Nn, rs):
    for f in (-LARG, -LARG / 3, LARG / 3, LARG):
        q = p + nn * f
        verts.append([q[0], q[1], s + 0.05])
        cols.append([1, 1, 1, 1.0 if abs(f) > LARG / 2 else 0.0])   # alpha : eau peu profonde des berges (matiere eau_brune)
for k in range(len(rp) - 1):
    b0, b1 = 4 * k, 4 * (k + 1)
    for o in range(3):
        tris += [b0 + o, b0 + o + 1, b1 + o, b0 + o + 1, b1 + o + 1, b1 + o]
uv = [[0.0, v[1] / 10.0] for v in verts]
F.maillage("SM_Mission_Riviere", "eau_brune", verts, tris, uvs=uv, couleurs=cols, dossier="Eau")
seg_i = list(range(0, len(rp), 8)) + [len(rp) - 1]
for k in range(len(seg_i) - 1):
    a, b = rp[seg_i[k]], rp[seg_i[k + 1]]
    c = (a + b) / 2
    L = float(np.linalg.norm(b - a))
    yaw = math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))
    surf = float((rs[seg_i[k]] + rs[seg_i[k + 1]]) / 2)
    F.nage("Nage_Riviere_%02d" % k, float(c[0]), float(c[1]), surf, L / 2 + 3.0, 17.5, 4.2, yaw)


def surface_riviere(x, y):
    d, s = zc.distance_ligne(np.array([x]), np.array([y]), rp)
    seglen = np.concatenate([[0], np.cumsum(np.hypot(*(rp[1:] - rp[:-1]).T))])
    return float(np.interp(s[0], seglen, rs)), float(d[0])


# ---------------------------------------------------------------- enceinte en briques chaulees (troncons, breches)
X0, X1, Y0, Y1 = Z["enceinte_murs"][0][0], Z["enceinte_murs"][1][0], Z["enceinte_murs"][0][1], Z["enceinte_murs"][2][1]
DE = DM + "/Enceinte"


def mur_troncons(a, b, portes, nom):
    """Mur de a a b (donnees) en troncons de 8 m de hauteur variable ; portes = [(abscisse, largeur)] ouvertes."""
    a, b = np.array(a, float), np.array(b, float)
    L = float(np.linalg.norm(b - a))
    u = (b - a) / L
    t = 0.0
    while t < L - 0.1:
        t1 = min(L, t + 8.0)
        ouvert = [(c - w / 2, c + w / 2) for c, w in portes if c + w / 2 > t and c - w / 2 < t1]
        pieces = [(t, t1)]
        for o0, o1 in ouvert:
            nv = []
            for p0, p1 in pieces:
                if o0 > p0:
                    nv.append((p0, min(p1, o0)))
                if o1 < p1:
                    nv.append((max(p0, o1), p1))
            pieces = nv
        for p0, p1 in pieces:
            if p1 - p0 < 0.3:
                continue
            h = float(rng.choice([2.7, 2.7, 2.5, 2.2, 1.6, 0.9]))         # troncons plus ou moins effondres
            c0, c1 = a + u * p0, a + u * p1
            ca, cb = M(*c0), M(*c1)
            z = min(F.sol(*ca), F.sol(*cb)) - 0.3
            F.mur(ca, cb, z, h + 0.3, 0.5, "blanc_sale", DE)
            if h < 1.0:                                                   # gravats au pied d'un troncon tombe
                for _ in range(3):
                    q = M(*(c0 + (c1 - c0) * rng.uniform(0, 1) + np.array([rng.uniform(-1.5, 1.5), rng.uniform(-1.5, 1.5)])))
                    F.bloc("cube", (q[0], q[1], F.sol(*q) + 0.2), (rng.uniform(0.4, 1.0), 0.5, 0.3), "brique", DE + "/Gravats",
                           yaw=rng.uniform(0, 180), pitch=rng.uniform(-15, 15), collision=False)
        t = t1


mur_troncons((X0, Y0), (X1, Y0), [(X1 - X0 - 22.0, 4.0)], "nord")                  # cote du clocher : poterne a l'est
mur_troncons((X0, Y1), (X1, Y1), [(80.0, 6.0)], "sud")                            # porche (sentier principal)
mur_troncons((X0, Y0), (X0, Y1), [(80.0, 5.0)], "ouest")                          # breche vers le cimetiere et le ponton
mur_troncons((X1, Y0), (X1, Y1), [(40.0, 5.0)], "est")                            # portail vers le verger
px, py = M(-1300, Y1)
for dx in (-3.6, 3.6):                                                            # piliers du porche
    F.boite(px + dx, py, F.sol(px + dx, py) - 0.3, 1.0, 1.0, 3.8, "blanc_sale", DE)


# ---------------------------------------------------------------- batiments (repere M), murs avec ouvertures
def bat(nom, cx, cy, w, h, haut, portes, fenetres=True, mat="blanc_sale", toit=0.0, etage=False, dossier=None):
    """Batiment rectangulaire en ruine : centre (donnees), w en X, h en Y ; portes = [(cote, abscisse, largeur)].
    toit = part du toit de tole encore en place (0..1), le reste est tombe a l'interieur."""
    dos = dossier or (DM + "/" + nom)
    x0, x1, y0, y1 = cx - w / 2, cx + w / 2, cy - h / 2, cy + h / 2
    z0 = sol_min(x0, y0, x1, y1) - 0.15
    a, b = M(x0, y0), M(x1, y1)
    z0f = sol_plancher(x0, y0, x1, y1, z0 + 0.15)
    F.boite((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, z0 - 0.4, abs(b[0] - a[0]), abs(b[1] - a[1]), z0f - z0 + 0.4, "carrelage", dos)  # dalle
    cotes = {"n": (M(x0, y0), M(x1, y0), w), "s": (M(x0, y1), M(x1, y1), w), "o": (M(x0, y0), M(x0, y1), h), "e": (M(x1, y0), M(x1, y1), h)}
    for c, (p, q, L) in cotes.items():
        ouv = [(t, lw, 0.0, min(haut - 0.6, 2.6 if lw < 3 else 4.5)) for cc, t, lw in portes if cc == c]
        if fenetres:
            for t in np.arange(3.5, L - 2.0, 5.0):
                if all(abs(t - o[0]) > o[1] / 2 + 1.2 for o in ouv):
                    ouv.append((float(t), 1.4, 1.0, 2.4))
                    if etage:
                        ouv.append((float(t), 1.4, 4.2, 5.6))
        F.mur(p, q, z0, haut, 0.45, mat, dos + "/Murs", ouvertures=ouv)
        MD.ouvertures(F, rd, p, q, z0, 0.45, ouv, dos)
    if etage:                                                             # plancher de l'etage, en partie effondre
        for k in range(4):
            if rng.random() < 0.55:
                yy = y0 + h * (k + 0.5) / 4
                cpt = M(cx, yy)
                F.boite(cpt[0], cpt[1], z0 + 3.4, w - 0.9, h / 4 - 0.1, 0.25, "bois", dos)
            else:
                cpt = M(cx + rng.uniform(-w / 4, w / 4), y0 + h * (k + 0.5) / 4)
                F.bloc("cube", (cpt[0], cpt[1], z0 + 1.2), (w / 3, h / 4, 0.25), "bois", dos, pitch=rng.uniform(15, 30),
                       yaw=rng.uniform(-20, 20))
    # toit de tole a deux pans (faitage le long de X) : charpente et toles en lanieres, en place, pendues ou tombees
    MD.toit(F, rd, a[0], b[0], a[1], b[1], z0 + haut, z0f, toit, dos, axe="x")
    return z0


B_ = {b["nom"]: b for b in Z["batiments"]}
nef = B_["nef eglise"]
cl = B_["clocher"]
# nef : du pied du clocher (y -510) a la facade sur la cour (y -459) ; murs hauts de 9 m, toit de tole presque tout tombe
NY0 = cl["centre"][1] + cl["h"] / 2                       # -510
NY1 = nef["centre"][1] + nef["h"] / 2 + 0.5               # ~ -459
ncx, nw = nef["centre"][0], nef["w"]
zn = sol_min(ncx - nw / 2, NY0, ncx + nw / 2, NY1) - 0.15
dn = DM + "/Eglise"
a, b = M(ncx - nw / 2, NY0), M(ncx + nw / 2, NY1)
znf = sol_plancher(ncx - nw / 2, NY0, ncx + nw / 2, NY1, zn + 0.15)                  # dessus du dallage de la nef
F.boite((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, zn - 0.4, abs(b[0] - a[0]), abs(b[1] - a[1]), znf - zn + 0.4, "carrelage", dn)
hn = 9.0
fen = [(float(t), 2.0, 3.0, 7.0) for t in np.arange(6.0, NY1 - NY0 - 4.0, 7.0)]
F.mur(M(ncx - nw / 2, NY0), M(ncx - nw / 2, NY1), zn, hn, 0.6, "blanc_sale", dn + "/Murs", ouvertures=fen)
MD.ouvertures(F, rd, M(ncx - nw / 2, NY0), M(ncx - nw / 2, NY1), zn, 0.6, fen, dn)
fen_e = fen[:-1] + [(fen[-1][0], 3.0, 0.0, 2.6)]
F.mur(M(ncx + nw / 2, NY0), M(ncx + nw / 2, NY1), zn, hn, 0.6, "blanc_sale", dn + "/Murs", ouvertures=fen_e)
MD.ouvertures(F, rd, M(ncx + nw / 2, NY0), M(ncx + nw / 2, NY1), zn, 0.6, fen_e, dn)
F.mur(M(ncx - nw / 2, NY1), M(ncx + nw / 2, NY1), zn, hn + 3.0, 0.7, "blanc_sale", dn + "/Murs",
      ouvertures=[(nw / 2, 3.6, 0.0, 5.2), (nw / 2, 2.2, 7.4, 10.2)])          # facade : grande porte et oculus
MD.facade(F, rd, M(ncx - nw / 2, NY1), M(ncx + nw / 2, NY1), zn, hn + 3.0, 0.7, 3.6, 5.2, dn + "/Facade")
for side in (-1, 1):                                                              # bouts du mur nord (de part et d'autre du clocher)
    F.mur(M(ncx + side * nw / 2, NY0), M(ncx + side * (cl["w"] / 2), NY0), zn, hn, 0.6, "blanc_sale", dn + "/Murs")
# charpente : quelques entraits encore en place, toles tombees dans la nef
for k, yy in enumerate(np.arange(NY0 + 4, NY1 - 2, 6.5)):
    if rng.random() < 0.55:
        F.segment((*M(ncx - nw / 2, yy), zn + hn - 0.2), (*M(ncx + nw / 2, yy), zn + hn - 0.2), 0, 0.3, "bois", dn + "/Charpente",
                  forme="cube", epais=0.25, collision=False)
# toit de la nef (faitage nord-sud) : il n'en reste presque rien, les toles sont dans la nef
_na, _nb = M(ncx - nw / 2, NY0), M(ncx + nw / 2, NY1)
MD.toit(F, rd, _na[0], _nb[0], _na[1], _nb[1], zn + hn, znf, 0.12, dn, axe="y", pente=24.0)
for k in range(5):                                                                # bancs renverses, autel
    c = M(ncx + rng.choice([-5, 5]) + rng.uniform(-1, 1), NY1 - 8 - k * 5)
    F.bloc("cube", (c[0], c[1], znf + 0.25), (4.5, 0.5, 0.45), "bois", dn + "/Mobilier", yaw=rng.uniform(-25, 25), roll=rng.uniform(-60, 0))
c = M(ncx, NY0 + 4.5)
F.boite(c[0], c[1], znf, 3.0, 1.2, 1.1, "blanc_sale", dn + "/Mobilier")

# ---------------------------------------------------------------- clocher carre penche de 3 degres vers la riviere (ouest)
TILT = 3.0
st, ct = math.sin(math.radians(TILT)), math.cos(math.radians(TILT))
TCX, TCY = cl["centre"]
TC = np.array(M(TCX, TCY))
TZ = sol_min(TCX - 5, TCY - 5, TCX + 5, TCY + 5) - 0.2
DT = DM + "/Clocher"
SC = zc.ECHELLE


def T3(dx, dy, dz):
    """Point local du clocher (m, x vers l'est, y vers le sud, z depuis la base) -> monde, penche vers l'ouest."""
    return (float(TC[0] + (dx * ct - dz * st) * SC), float(TC[1] + dy * SC), float(TZ + dx * st + dz * ct))


def tb(dx, dy, dz, sx, sy, sz, mat, sous="", **kw):
    """Boite du clocher : centre local, tailles, penchee avec la tour."""
    F.bloc("cube", T3(dx, dy, dz), (sx * SC, sy * SC, sz), mat, DT + sous, pitch=TILT, **kw)


HT = 21.0                                     # plateforme du beffroi
HB = 25.0                                     # haut des murs
E = 0.5
# murs pleins de 0 a HT (porte cote nef au sud, porte cote ouest), beffroi ajoure de HT a HB
for side in (-1, 1):
    # murs est/ouest (perpendiculaires a x)
    if side < 0:
        tb(-4.75, -3.0, 1.4, E, 4.0, 2.8, "blanc_sale", "/Murs")          # porte ouest de 2 m (y -1 a 1)
        tb(-4.75, 3.0, 1.4, E, 4.0, 2.8, "blanc_sale", "/Murs")
        tb(-4.75, 0.0, (2.8 + HT) / 2, E, 10.0, HT - 2.8, "blanc_sale", "/Murs")
    else:
        tb(4.75, 0.0, HT / 2, E, 10.0, HT, "blanc_sale", "/Murs")
    # murs nord/sud
    if side > 0:
        tb(-3.8, 4.75, 1.3, 2.4, E, 2.6, "blanc_sale", "/Murs")           # porte sud (depuis la nef) : x -2.6 a -1.0
        tb(1.85, 4.75, 1.3, 6.3, E, 2.6, "blanc_sale", "/Murs")
        tb(0.0, 4.75, (2.6 + HT) / 2, 10.0, E, HT - 2.6, "blanc_sale", "/Murs")
    else:
        tb(0.0, -4.75, HT / 2, 10.0, E, HT, "blanc_sale", "/Murs")
for k in (-1, 1):                                                       # beffroi : piliers d'angle et appuis
    for j in (-1, 1):
        tb(k * 4.25, j * 4.25, HT + (HB - HT) / 2, 1.5, 1.5, HB - HT, "blanc_sale", "/Beffroi")
for (dx, dy, sx, sy) in ((0, -4.75, 7.0, E), (0, 4.75, 7.0, E), (-4.75, 0, E, 7.0), (4.75, 0, E, 7.0)):
    tb(dx, dy, HT + 0.5, sx, sy, 1.0, "blanc_sale", "/Beffroi")           # appui (parapet de 1 m)
    tb(dx, dy, HB - 0.4, sx, sy, 0.8, "blanc_sale", "/Beffroi")           # linteau
tb(0, 0, HB + 0.15, 10.6, 10.6, 0.3, "beton", "/Beffroi")                 # dalle du toit
# escalier interieur : volees de 3 m (pente 27 deg), paliers alternes ; chaque piece suit l'inclinaison de la tour
for k in range(1, 8):
    xs = 3.0 if k % 2 else -3.0
    ya, yb = (3.0, -3.0) if k % 2 else (-3.0, 3.0)
    za, zb_ = 3.0 * (k - 1), 3.0 * k
    F.segment(T3(xs, ya, za + 0.0), T3(xs, yb, zb_), 0, 0.3, "bois", DT + "/Escalier", forme="cube", epais=2.0 * SC)
    yl = -3.75 if k % 2 else 3.75
    if k < 7:
        tb(0.0, yl, zb_ - 0.15, 9.0, 1.5, 0.3, "bois", "/Escalier")
tb(0.0, 3.75, -0.15, 9.0, 1.5, 0.3, "bois", "/Escalier")                 # palier du bas (cote porte)
# plateforme du beffroi : tout l'interieur sauf la tremie au-dessus de la derniere volee (x 2..4,5 ; y -3..4,5)
tb(-1.25, 0.0, HT - 0.15, 6.5, 9.0, 0.3, "bois", "/Beffroi")
tb(3.25, -3.75, HT - 0.15, 2.5, 1.5, 0.3, "bois", "/Beffroi")
tb(3.25, 4.5, HT + 0.4, 2.5, 0.12, 1.0, "bois", "/Beffroi")              # garde-corps de la tremie
tb(2.0, 0.75, HT + 0.4, 0.12, 7.5, 1.0, "bois", "/Beffroi")
# cloche (bronze verdi) pendue a une poutre
tb(0.0, 0.0, HB - 1.2, 9.0, 0.35, 0.35, "bois", "/Beffroi")
# grappin et corde (vrais objets a ramasser) et depart de la tyrolienne de 410 m vers l'autre rive
gp = T3(-2.5, 2.5, HT + 0.3)
F.acteur("SelvaItemPickup", gp, 0, DT + "/Objets", "Grappin_Clocher", proprietes={"item_id": "Grapple", "count": 1})
gp = T3(-3.2, 2.5, HT + 0.3)
F.acteur("SelvaItemPickup", gp, 0, DT + "/Objets", "Corde_Clocher", proprietes={"item_id": "Rope", "count": 3})
ZA = T3(-4.6, 0.0, HT + 2.1)
bx_, by_ = wpt(Z["tyrolienne_410m"][1])
zb_sol = F.sol(bx_, by_)
F.poteau(bx_, by_, zb_sol - 1.0, 0.6, 6.0, "tronc", DM + "/Tyrolienne")                     # poteau d'arrivee (autre rive)
F.boite(bx_ + 0.6, by_, zb_sol, 1.2, 1.2, 0.4, "bois", DM + "/Tyrolienne")
ZB = (bx_, by_, zb_sol + 4.6)
F.acteur("SelvaZipline", ZA, 0, DM + "/Tyrolienne", "Tyrolienne_Clocher",
         proprietes={"fixed_end_b": {"x": ZB[0] * 100.0, "y": ZB[1] * 100.0, "z": ZB[2] * 100.0}})
LZIP = math.dist(ZA, ZB)
print("tyrolienne : direction %.0f deg" % math.degrees(math.atan2(ZB[1] - ZA[1], ZB[0] - ZA[0])))
# parcours de test de la montee (commande « walkpath walk Clocher ») : porte ouest, palier du bas, 7 volees, beffroi
_pts = [(-7.0, 0.0, 0.0), (-3.6, 0.0, 0.0), (-1.0, 3.7, 0.0), (3.0, 3.7, 0.0)]
for k in range(1, 8):
    xs = 3.0 if k % 2 else -3.0
    yb = -3.7 if k % 2 else 3.7
    _pts.append((xs, yb, 3.0 * k))
    if k < 7:
        _pts.append((-xs, yb, 3.0 * k))
_pts += [(1.0, -3.7, HT), (-2.5, 1.5, HT), (-3.8, 0.0, HT)]
for i, (dx, dy, dz) in enumerate(_pts):
    F.acteur("TargetPoint", T3(dx, dy, dz + 0.05), 0, DT + "/Parcours", "Clocher_%02d" % i, proprietes={"tags": ["Clocher", "%02d" % i]})
F.texte((ZA[0] - 1.0, ZA[1], ZA[2] + 1.2), "Tyrolienne %d m (E)" % round(LZIP), 0.3, 180, "Reperes", couleur=(255, 220, 120))

# ---------------------------------------------------------------- ecole, maison, annexe, cour
ec, ma, an, co = B_["ecole"], B_["maison"], B_["annexe"], B_["cour"]
bat("Ecole", ec["centre"][0], ec["centre"][1], ec["w"], ec["h"], 4.2, [("n", 8.0, 1.6), ("n", 30.0, 1.6), ("e", 9.0, 1.6)], toit=0.45)
for k in range(8):                                                                # pupitres
    c = M(ec["centre"][0] - 14 + (k % 4) * 6, ec["centre"][1] - 3 + (k // 4) * 5)
    zc0 = sol_min(ec["centre"][0] - 1, ec["centre"][1] - 1, ec["centre"][0] + 1, ec["centre"][1] + 1)
    F.bloc("cube", (c[0], c[1], zc0 + 0.4), (1.2, 0.6, 0.7), "bois", DM + "/Ecole/Mobilier", yaw=rng.uniform(-20, 20), roll=rng.choice([0, 0, 70]))
bat("Maison", ma["centre"][0], ma["centre"][1], ma["w"], ma["h"], 7.0, [("e", 9.0, 1.4), ("n", 20.0, 1.4)], toit=0.15, etage=True)
bat("Annexe", an["centre"][0], an["centre"][1], an["w"], an["h"], 2.4, [("o", 17.0, 2.5)], toit=0.0, fenetres=False)
a, b = M(co["centre"][0] - co["w"] / 2, co["centre"][1] - co["h"] / 2), M(co["centre"][0] + co["w"] / 2, co["centre"][1] + co["h"] / 2)
zco = sol_min(co["centre"][0] - co["w"] / 2, co["centre"][1] - co["h"] / 2, co["centre"][0] + co["w"] / 2, co["centre"][1] + co["h"] / 2)
F.boite((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, zco - 0.35, abs(b[0] - a[0]), abs(b[1] - a[1]), 0.4, "carrelage", DM + "/Cour")
c = M(*co["centre"])
F.poteau(c[0], c[1], zco - 0.3, 2.2, 1.1, "blanc_sale", DM + "/Cour")              # puits
F.poteau(c[0], c[1], zco + 0.75, 1.6, 0.06, "noir", DM + "/Cour", collision=False)
for dx in (-1.0, 1.0):
    F.poteau(c[0] + dx, c[1], zco, 0.15, 2.6, "bois", DM + "/Cour")
F.segment((c[0] - 1.1, c[1], zco + 2.5), (c[0] + 1.1, c[1], zco + 2.5), 0, 0.15, "bois", DM + "/Cour")

# ---------------------------------------------------------------- cimetiere (tombes Megascans), verger envahi
VEG = {}


def veg(fam, x, y, z, taille, tp=0.0, tr=0.0, yaw=None):
    VEG.setdefault(fam, []).append([round(float(x), 2), round(float(y), 2), round(float(z), 2),
                                    round(float(rng.uniform(0, 360) if yaw is None else yaw), 1), round(float(taille), 2),
                                    round(float(tp), 1), round(float(tr), 1)])


for i in range(4):
    for j in range(3):
        x, y = wpt([-1440 + 9 * i, -470 + 12 * j])
        z = F.sol(x, y)
        fam = "tombeau" if (i + j) % 3 == 0 else "tombe"
        veg(fam, x, y, z - 0.05, 2.2 if fam == "tombeau" else 1.2, rng.uniform(-6, 6), rng.uniform(-8, 8), yaw=90 + rng.uniform(-8, 8))
        if fam == "tombe" and rng.random() < 0.5:                                    # croix de bois (provisoire)
            F.poteau(x + 1.0, y, z - 0.3, 0.12, 1.8, "bois", DM + "/Cimetiere", collision=False)
            F.boite(x + 1.0, y, z + 1.1, 0.1, 0.8, 0.1, "bois", DM + "/Cimetiere", collision=False)
cx0, cy0 = wpt([-1447, -477])
cx1, cy1 = wpt([-1406, -440])
for (p, q) in (((cx0, cy0), (cx1, cy0)), ((cx1, cy0), (cx1, cy1)), ((cx1, cy1), (cx0, cy1)), ((cx0, cy1), (cx0, cy0))):
    F.mur(p, q, min(F.sol(*p), F.sol(*q)) - 0.3, 1.0, 0.35, "blanc_sale", DM + "/Cimetiere", ouvertures=[(math.dist(p, q) / 2, 2.0, 0.0, 1.0)])
for i in range(3):
    for j in range(3):
        x, y = wpt([-1190 + 18 * i + rng.uniform(-2, 2), -560 + 18 * j + rng.uniform(-2, 2)])
        z = F.sol(x, y)
        if (i + j) % 2:                                                              # manguier / ramboutan (pack)
            veg("fruitier_rf", x, y, z, rng.uniform(8, 11), rng.uniform(-4, 4), rng.uniform(-4, 4))
        else:
            veg("fruitier", x, y, z, rng.uniform(1.2, 1.7), rng.uniform(-6, 6), rng.uniform(-6, 6))  # Poly Haven, echelle
        for _ in range(4):
            veg(rng.choice(["bananier", "palmier_bas", "sous_bois"]), x + rng.uniform(-8, 8), y + rng.uniform(-8, 8),
                F.sol(x, y) - 0.05, rng.uniform(1.5, 4.0))

# jacarandas (Poly Haven, 19,5 m a l'echelle 1) : un dans un coin de la cour, un devant l'ecole, arbres remarquables
for (dx, dy, sc) in ((co["w"] / 2 - 3, -co["h"] / 2 + 3, 0.75), (-co["w"] / 2 + 2, co["h"] / 2 + 6, 0.6)):
    x, y = M(co["centre"][0] + dx, co["centre"][1] + dy)
    veg("jacaranda", x, y, F.sol(x, y), sc, yaw=rng.uniform(0, 360))

# ---------------------------------------------------------------- ponton pourri, bac a cable, piles du pont effondre
DP = DM + "/Riviere"
pa, pb = np.array(wpt(Z["ponton"][0])), np.array(wpt(Z["ponton"][1]))
F.ruban("SM_Mission_SentierPonton", "sentier", np.array([pa, pb]), 1.6)
# le ponton part de la berge vers le milieu de la riviere
d_all, s_all = zc.distance_ligne(np.array([pb[0]]), np.array([pb[1]]), rp)
segl = np.concatenate([[0], np.cumsum(np.hypot(*(rp[1:] - rp[:-1]).T))])
cxr = np.array([np.interp(s_all[0], segl, rp[:, 0]), np.interp(s_all[0], segl, rp[:, 1])])
surf_p = float(np.interp(s_all[0], segl, rs))
dirp = (cxr - pb) / max(np.linalg.norm(cxr - pb), 1e-6)
p0 = cxr - dirp * 21.0                                                    # au bord du lit (17 m) + 4 m de berge
p1 = p0 + dirp * 13.0
zdk = surf_p + 0.9
yawp = math.degrees(math.atan2(dirp[1], dirp[0]))
F.ruban("SM_Mission_SentierPonton2", "sentier", np.array([pb, p0]), 1.6)
for k in range(17):                                                       # planches (certaines manquent ou penchent)
    if rng.random() < 0.2:
        continue
    q = p0 + dirp * (0.4 + k * 0.75)
    F.bloc("cube", (q[0], q[1], zdk - rng.uniform(0, 0.15)), (0.6, 2.6, 0.08), "bois", DP + "/Ponton", yaw=yawp,
           roll=rng.uniform(-4, 4) if rng.random() < 0.8 else rng.uniform(-25, 25))
for k in range(5):
    for side in (-1, 1):
        q = p0 + dirp * (k * 3.0) + np.array([-dirp[1], dirp[0]]) * side * 1.2
        F.poteau(q[0], q[1], surf_p - 3.5, 0.25, 3.5 + 1.0 - (0.6 if k == 4 and side > 0 else 0.0), "tronc", DP + "/Ponton")
for side in (-1, 1):
    a_ = p0 + np.array([-dirp[1], dirp[0]]) * side * 1.25
    b_ = p1 + np.array([-dirp[1], dirp[0]]) * side * 1.25
    F.segment((a_[0], a_[1], zdk - 0.12), (b_[0], b_[1], zdk - 0.12), 0, 0.2, "bois", DP + "/Ponton", forme="cube", epais=0.15)
# bac : barge de bois plate, amarree au cable tendu d'une rive a l'autre
bxw, byw = wpt(Z["bac"])
sb, db = surface_riviere(bxw, byw)
c0, c1 = np.array(wpt(Z["cable_du_bac"][0])), np.array(wpt(Z["cable_du_bac"][1]))
ucab = (c1 - c0) / np.linalg.norm(c1 - c0)
yawc = math.degrees(math.atan2(ucab[1], ucab[0]))
bq = c0 + ucab * 14.0
F.boite(bq[0], bq[1], sb - 0.25, 9.0, 4.2, 0.55, "bois", DP + "/Bac", yaw=yawc)
for side in (-1, 1):
    F.boite(bq[0] - ucab[1] * side * 2.0, bq[1] + ucab[0] * side * 2.0, sb + 0.3, 9.0, 0.15, 0.7, "bois", DP + "/Bac", yaw=yawc)
for p in (c0, c1):
    F.poteau(p[0], p[1], F.sol(*p) - 1.0, 0.45, 5.0, "tronc", DP + "/Bac")
hc = (F.sol(*c0) + 3.8, F.sol(*c1) + 3.8)
mid = (c0 + c1) / 2
F.segment((c0[0], c0[1], hc[0]), (mid[0], mid[1], min(hc) - 1.2), 0, 0.05, "metal_rouille", DP + "/Bac", collision=False)
F.segment((mid[0], mid[1], min(hc) - 1.2), (c1[0], c1[1], hc[1]), 0, 0.05, "metal_rouille", DP + "/Bac", collision=False)
F.segment((bq[0], bq[1], sb + 0.9), (bq[0], bq[1], sb + 0.9 + 1.0), 0, 0.08, "metal_rouille", DP + "/Bac", collision=False)
# pont effondre : 4 piles de beton, un tablier encore pose cote est, les autres dans l'eau
q0, q1 = np.array(wpt(Z["pont_effondre"][0])), np.array(wpt(Z["pont_effondre"][1]))
uq = (q1 - q0) / np.linalg.norm(q1 - q0)
yawq = math.degrees(math.atan2(uq[1], uq[0]))
Lq = float(np.linalg.norm(q1 - q0))
piles = [q0 + uq * Lq * t for t in (0.08, 0.36, 0.64, 0.92)]
hz = []
for k, p in enumerate(piles):
    s_, d_ = surface_riviere(*p)
    zb0 = min(F.sol(*p), s_ - 3.0) - 0.5
    top = s_ + 6.5 - (2.5 if k == 1 else 0.0)                              # la 2e pile est cassee
    F.boite(p[0], p[1], zb0, 2.4, 4.2, top - zb0, "beton", DP + "/Pont", yaw=yawq + 90)
    hz.append(top)
a_, b_ = piles[2], piles[3]
F.segment((a_[0], a_[1], hz[2] + 0.3), (b_[0], b_[1], hz[3] + 0.3), 0, 0.6, "beton", DP + "/Pont", forme="cube", epais=4.0)
for (a_, b_, zz) in ((piles[0], piles[1], 0), (piles[1], piles[2], 1)):
    m_ = (a_ + b_) / 2
    s_, _ = surface_riviere(*m_)
    F.bloc("cube", (m_[0], m_[1], s_ + 0.6), (float(np.linalg.norm(b_ - a_)) - 1.0, 4.0, 0.6), "beton", DP + "/Pont", yaw=yawq,
           pitch=rng.choice([-14, 12]), roll=rng.uniform(-8, 8))

# ---------------------------------------------------------------- sentiers, rubans orange, camps, grotte, bunker, caisses, reperes
for k, s in enumerate(Z["sentier_principal"]):
    F.ruban("SM_Mission_SentierPrincipal_%d" % k, "sentier", W(zc.lisse_ligne(s, 8)), 2.4)
for k, s in enumerate(Z["sentier"]):
    F.ruban("SM_Mission_Sentier_%d" % k, "sentier", W(zc.lisse_ligne(s, 8)), 1.5)
for p in Z["rubans_orange"]:
    x, y = wpt(p)
    z = F.sol(x, y)
    F.poteau(x + 1.5, y, z - 0.5, 0.9, 24.0, "tronc", "Provisoire/Arbres")
    F.poteau(x + 1.5, y, z + 1.7, 0.96, 0.22, "orange", "Provisoire/Signes", collision=False)
    F.boite(x + 2.0, y, z + 1.1, 0.04, 0.12, 0.6, "orange", "Provisoire/Signes", collision=False)
for nom, coul, liste in (("Camp des Brules", "rouge", Z["camp_brules"]), ("Camp des Enracines", "violet", Z["camp_enracines"]),
                         ("Campement abandonne", "bois", Z["campement_abandonne"])):
    for p in liste:
        x, y = wpt(p)
        z = F.sol(x, y)
        dos = "Provisoire/Camps"
        F.texte((x, y, z + 5), nom + " (provisoire)", 0.7, 0, "Reperes", couleur=(255, 120, 80))
        for k in range(5 if "Camp " in nom else 2):
            a = 2 * math.pi * k / 5 + 0.3
            F.bloc("cone", (x + math.cos(a) * 6, y + math.sin(a) * 6, F.sol(x + math.cos(a) * 6, y + math.sin(a) * 6) + 1.2), (3.2, 3.2, 2.6), coul, dos)
        F.poteau(x, y, z, 1.4, 0.3, "noir", dos)
        if "Camp " in nom:
            for k in range(6):
                a = 2 * math.pi * k / 6
                F.poteau(x + math.cos(a) * 11, y + math.sin(a) * 11, F.sol(x + math.cos(a) * 11, y + math.sin(a) * 11) - 0.5, 0.3, 3.5, "tronc", dos)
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
    s_, d_ = surface_riviere(x, y)
    z = max(F.sol(x, y), s_ + 0.1 if d_ < 20 else -99)
    caisses.append((x, y, z + 0.25, 0, float(rng.uniform(0, 360)), 0, 0.9, 0.6, 0.5))
F.instances("Caisses", "cube", caisses, "Provisoire/Caisses", cull=(0, 150), mat="caisse")
for e in Z["equipement_cle"]:
    x, y = wpt(e["pos"])
    z = F.sol(x, y)
    F.boite(x, y, z, 1.0, 0.6, 0.6, "orange", "Provisoire/Equipement")
    F.texte((x, y, z + 2.0), "Equipement %s (provisoire)" % e["code"], 0.4, 0, "Reperes", couleur=(255, 200, 80))
for pl in Z["petit_lieu"]:
    x, y = wpt(pl["pos"])
    F.texte((x, y, F.sol(x, y) + 4.0), "%s (provisoire)" % pl["lettre"], 0.5, 0, "Reperes", couleur=(150, 230, 255))

# ---------------------------------------------------------------- vegetation : foret de riviere autour de la mission
# emprise : rectangle des donnees de la zone ; pas dans la varzea (zone 1) ni sur le plateau (zone 2)
var_w = W(zc.lisse_polygone(ZONES["zone_inondee"]["foret_inondee_varzea"][0], 6))
R2 = [(-560, 110), (-471, 27), (-393, -51), (-315, -129), (-238, -206), (-160, -284), (-82, -362), (-4, -440), (120, -470), (260, -440),
      (430, -480), (520, -620), (500, -900), (450, -1000), (380, -1080), (300, -1120), (330, -1170), (300, -1240), (270, -1290),
      (150, -1420), (-300, -1450), (-700, -1250), (-760, -600), (-700, -50)]
r2w = W(np.array(R2, float))
lo, hi = np.array(wpt([-2000, -990])), np.array(wpt([-880, 20]))
lignes = [W(zc.lisse_ligne(s, 6)) for s in Z["sentier_principal"] + Z["sentier"]] + [np.array([pa, pb, p0])]
zipl = np.array([ZA[:2], ZB[:2]])
cab = np.array([c0, c1])


def filtre(P, marge_sentier, arbre):
    ok = zc.distance_polygone(P[:, 0], P[:, 1], var_w) > 25
    ok &= zc.distance_polygone(P[:, 0], P[:, 1], r2w) > 15
    for L_ in lignes:
        d_, _ = zc.distance_ligne(P[:, 0], P[:, 1], L_)
        ok &= d_ > marge_sentier
    d_rv, _ = zc.distance_ligne(P[:, 0], P[:, 1], rp)
    ok &= d_rv > (22.0 if arbre else 18.5)
    q = zc.w2d(P)
    dans_enc = (q[:, 0] > X0 - 2) & (q[:, 0] < X1 + 2) & (q[:, 1] > Y0 - 2) & (q[:, 1] < Y1 + 2)
    ok &= ~dans_enc
    ok &= ~((q[:, 0] > -1452) & (q[:, 0] < -1400) & (q[:, 1] > -482) & (q[:, 1] < -435))          # cimetiere
    ok &= ~((q[:, 0] > -1200) & (q[:, 0] < -1145) & (q[:, 1] > -570) & (q[:, 1] < -515))          # verger
    if arbre:
        d_, _ = zc.distance_ligne(P[:, 0], P[:, 1], zipl)
        ok &= d_ > 9.0                                                                           # couloir de la tyrolienne
        d_, _ = zc.distance_ligne(P[:, 0], P[:, 1], cab)
        ok &= d_ > 6.0
        for p in piles:
            ok &= np.hypot(P[:, 0] - p[0], P[:, 1] - p[1]) > 8
    return ok


pts = rng.uniform(lo, hi, size=(60000, 2))
pts = pts[filtre(pts, 3.5, True)]
hs = G.sol(H, pts)
sel, cell = [], {}
for p, h in zip(pts, hs):
    key = (int(p[0] // 10), int(p[1] // 10))
    if any((c := cell.get((key[0] + dx, key[1] + dy))) is not None and (c[0] - p[0]) ** 2 + (c[1] - p[1]) ** 2 < 100
           for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
        continue
    cell[key] = p
    sel.append((p[0], p[1], h))
for x, y, z in sel:
    s_, d_ = surface_riviere(x, y)
    u = rng.random()
    if d_ < 45 and u < 0.45:                                                     # berges : palmiers et cocotiers
        veg("cocotier" if u < 0.15 else "palmier_foret", x, y, z, rng.uniform(9, 16))
    elif u < 0.55:
        veg("canopee", x, y, z, rng.uniform(22, 32), rng.uniform(-2, 2), rng.uniform(-2, 2))
    elif u < 0.83:
        veg("arbre_moyen", x, y, z, rng.uniform(12, 18), rng.uniform(-3, 3), rng.uniform(-3, 3))
    elif u < 0.95:
        veg("palmier_foret", x, y, z, rng.uniform(9, 14))
    else:
        veg("arbre_mort", x, y, z, rng.uniform(9, 15), rng.uniform(-5, 5), rng.uniform(-5, 5))
# arbres geants (fromagers) : le pack n'a pas de vrai ceiba, le chene-liege geant tient la place (provisoire)
for p in Z["arbre_geant"]:
    x, y = wpt(p)
    veg("geant", x, y, F.sol(x, y), rng.uniform(46, 56), yaw=rng.uniform(0, 360))
# la nef envahie : trois arbres dans la nef, sous-bois et lianes sur les murs
for (dx, dy, hh) in ((-5, 12, 14), (6, 26, 11), (-3, 38, 16)):
    c = M(ncx + dx, NY0 + dy)
    veg("arbre_moyen", c[0], c[1], znf, hh, rng.uniform(-4, 4), rng.uniform(-4, 4))
for k in range(70):
    c = M(ncx + rng.uniform(-nw / 2 + 1, nw / 2 - 1), rng.uniform(NY0 + 1, NY1 - 1))
    veg(rng.choice(["sous_bois", "fougere", "herbe_haute"]), c[0], c[1], znf, rng.uniform(0.6, 2.2))
for k in range(40):
    side = rng.choice([-1, 1])
    c = M(ncx + side * (nw / 2 + 0.45), rng.uniform(NY0 + 1, NY1 - 1))
    veg("liane", c[0], c[1], zn - 0.2, rng.uniform(5, 9))
# cour et ruines : herbes et buissons a l'interieur de l'enceinte (pas dans les batiments)
P = rng.uniform(np.array(M(X0, Y0)), np.array(M(X1, Y1)), size=(2500, 2))
q = zc.w2d(P)
hors_bat = np.ones(len(P), bool)
for bb in Z["batiments"]:
    hors_bat &= ~((np.abs(q[:, 0] - bb["centre"][0]) < bb["w"] / 2 + 0.8) & (np.abs(q[:, 1] - bb["centre"][1]) < bb["h"] / 2 + 0.8))
hors_bat &= ~((np.abs(q[:, 0] - ncx) < nw / 2 + 0.8) & (q[:, 1] > NY0 - 6) & (q[:, 1] < NY1 + 0.8))
for (x, y), ok in zip(P, hors_bat):
    if ok:
        veg(rng.choice(["herbe", "herbe", "herbe_haute", "sous_bois", "fougere", "palmier_bas"]), x, y, F.sol(x, y), rng.uniform(0.5, 2.0))
# sous-bois de la foret (clairseme pres de la mission)
P = rng.uniform(lo, hi, size=(95000, 2))
P = P[filtre(P, 1.6, False)]
hp = G.sol(H, P)
for (x, y), z in zip(P, hp):
    u = rng.random()
    if u < 0.28:
        veg("herbe", x, y, z, rng.uniform(0.4, 0.9))
    elif u < 0.42:
        veg("fougere", x, y, z, rng.uniform(0.5, 1.2))
    elif u < 0.54:
        veg("sous_bois", x, y, z, rng.uniform(1.0, 2.4))
    elif u < 0.58:
        veg("palmier_bas", x, y, z, rng.uniform(1.5, 3.5))
    elif u < 0.61:
        veg("debris", x, y, z, rng.uniform(0.8, 1.3))
    elif u < 0.62:
        veg("rocher_mousse", x, y, z, rng.uniform(0.8, 2.4), rng.uniform(-10, 10), rng.uniform(-10, 10))
    elif u < 0.64:
        veg("liane", x, y, z, rng.uniform(4, 9))
# berges : herbes hautes et fougeres au bord de l'eau
Pb = rng.uniform(lo, hi, size=(80000, 2))
d_rv, _ = zc.distance_ligne(Pb[:, 0], Pb[:, 1], rp)
Pb = Pb[(d_rv > 17.5) & (d_rv < 26)]
Pb = Pb[filtre(Pb, 1.6, False)]
for (x, y) in Pb:
    veg("berge", x, y, F.sol(x, y), rng.uniform(0.6, 1.6))
for k in range(70):
    x, y = sel[rng.integers(len(sel))][:2]
    veg("tronc_mort", x + 3, y, G.sol(H, [x + 3, y]) - 0.1, rng.uniform(0.8, 1.4), rng.uniform(-4, 4), rng.uniform(-4, 4))
# couvre-sol du Rain Forest Pack : bords des sentiers (hors riviere et varzea), cimetiere et verger envahis
CS = zc.bande_sentiers(lignes, rng, pas=0.7)
d_rv, _ = zc.distance_ligne(CS[:, 0], CS[:, 1], rp)
CS = CS[(d_rv > 18.5) & (zc.distance_polygone(CS[:, 0], CS[:, 1], var_w) > 25)]
for x0, x1, y0, y1 in ((-1452, -1400, -482, -435), (-1200, -1145, -570, -515)):
    for _ in range(int((x1 - x0) * (y1 - y0) / 2.5)):
        CS = np.vstack([CS, np.array(wpt([rng.uniform(x0, x1), rng.uniform(y0, y1)]))[None, :2]])
for x, y in CS:
    veg("couvre_sol", x, y, F.sol(x, y), rng.uniform(1.3, 2.2))
print("couvre-sol : %d" % len(CS))
# details du clocher (chaines d'angle, corniches, cloche, toit en pyramide creve, lianes) et passe d'enduit tombe
MD.clocher(F, rd, T3, tb, HT, HB, TILT, DT, veg, SC)
print("enduit tombe, briques nues : %d pieces" % MD.ecailles(F, rd, DM, DE))
F.d["vegetation"] = VEG
print("vegetation : %s (%d)" % ({k: len(v) for k, v in VEG.items()}, sum(len(v) for v in VEG.values())))

# ---------------------------------------------------------------- lumiere plus franche sur la mission (clairiere, murs chaules)
mn_, mx_ = np.array(M(X0 - 120, Y0 - 120)), np.array(M(X1 + 60, Y1 + 120))
zm = F.sol(*M(-1300, -460))
F.d["post"] = [{"nom": "PP_Mission_Lumiere", "min": [float(mn_[0]), float(mn_[1]), zm - 40.0], "max": [float(mx_[0]), float(mx_[1]), zm + 80.0],
                "priorite": 55.0, "fondu": 40.0, "dossier": "Ambiance",
                # 9 dec. : un quart de cran plus clair que la zone de depart (-0,5 EV, ambiance_ile.py) et non plus 0,85 cran
                "reglages": {"auto_exposure_bias": -0.25}}]


# ---------------------------------------------------------------- points de vue
def vue(nom, p, c, h_oeil=1.6, h_cible=1.6, heure=13, vol=False):
    zp = p[2] if len(p) == 3 else F.sol(p[0], p[1]) + h_oeil
    zc_ = c[2] if len(c) == 3 else F.sol(c[0], c[1]) + h_cible
    v = {"nom": nom, "pos": [p[0], p[1], zp], "cible": [c[0], c[1], zc_], "heure": heure}
    if vol:
        v["vol"] = True
    return v


top = T3(-2.0, 2.0, HT + 1.6)
F.d["vues"] = [
    vue("arrivee_sud", wpt([-1290, -330]), M(-1300, -470), h_cible=8.0),
    vue("cour", M(-1300, -390), M(-1300, -455), h_oeil=5.0, h_cible=3.0, vol=True),   # au-dessus du portail sud : cour, ecole, maison, facade
    vue("nef", M(-1300, -463), M(-1300, -505), h_cible=5.0),
    vue("facade_eglise", M(ncx + 9, NY1 + 16), M(ncx - 2, NY1 - 4), h_oeil=1.7, h_cible=9.0),
    vue("clocher_pied", M(TCX - 16, TCY + 14), M(TCX, TCY), h_cible=16.0),
    vue("ecole_interieur", M(ec["centre"][0] - ec["w"] / 2 + 2.5, ec["centre"][1]), M(ec["centre"][0] + 6, ec["centre"][1] - 2), h_cible=2.5),
    vue("maison", M(ma["centre"][0] + ma["w"] / 2 + 12, ma["centre"][1] + 8), M(*ma["centre"]), h_cible=3.5),
    vue("clocher_escalier", T3(-2.5, 3.8, 1.6), T3(3.0, -3.0, 4.0)),
    vue("clocher_haut", top, (ZB[0], ZB[1], ZB[2])),
    vue("ponton_bac", (*wpt([-1520, -440]), F.sol(*wpt([-1520, -440])) + 1.7), (bq[0], bq[1], sb + 1.0)),
    vue("cimetiere", wpt([-1425, -490]), wpt([-1425, -450]), h_cible=0.8),
    vue("pont_effondre", wpt([-1650, -500]), (piles[2][0], piles[2][1], hz[2] - 2.0)),
    vue("aerien_mission", (*M(-1150, -330), zm + 90.0), (*M(-1320, -470), zm), vol=True),
]
F.d["reperes"] = {"mission": [*M(-1300, -440), zm + 1.0], "clocher_haut": list(top), "tyrolienne_b": list(ZB)}
F.ecrit(os.path.join(zc.D, "fiche_mission.json"))
print("mission : butte %.1f m ; clocher base %.1f m, beffroi %.1f m ; tyrolienne %.0f m (%.1f -> %.1f m)" % (zm, TZ, TZ + HT, LZIP, ZA[2], ZB[2]))
