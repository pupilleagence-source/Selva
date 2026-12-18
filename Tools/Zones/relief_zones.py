"""Relief des zones suivantes, applique par-dessus le relief de l'ile (Tools/Ile/gen_relief.py).
Entree : Tools/Ile/ile_heightmap.r16 et ile_meta.json. Sorties (dans Tools/Zones) :
  zones_heightmap.r16  relief complet a reimporter dans L_Ile (appliquer_zones_suivantes.py)
  zones_relief.json    niveaux d'eau et profils (riviere de la mission, varzea, bras mort) pour les scripts de construction
  apercu_zones.png     controle (python -I apercu_zones.py)
Usage : python -I Tools/Ile/gen_relief.py  puis  python -I Tools/Zones/relief_zones.py

Ce qui change (plans « zones suivantes », coordonnees des donnees, voir zones_commun.py) :
  zone 1  foret inondee (varzea) : cuvette sous l'eau (genoux), eau a la taille, chenal noir a la nage, ilots secs
          (+0,5 a 1,5 m), ilot de la station Remanso 6, buttes au pied des arbres geants, chaussee du sentier ;
  zone 2  plateau au-dessus de la falaise du depart : pente douce vers +50 m, butte du bunker 1 (+65 m), eperon rocheux,
          escarpement au-dessus du bras mort (eau), lit du ruisseau qui file vers la cascade ;
  zone 3  butte de la mission (+8 m sur ses abords), lit de la riviere large de 34 m (surface en pente douce).
La falaise du depart et les 30 m derriere elle ne bougent pas (falaises habillees de feat/zone-depart).
"""
import json
import os
import sys

import numpy as np
from scipy import ndimage as ndi

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import zones_commun as zc  # noqa: E402
from zones_commun import smoothstep as ss  # noqa: E402

meta = zc.charge_meta()
G = zc.Grille(meta)
H = G.lit_r16(os.path.join(zc.ILE, "ile_heightmap.r16"))
Z = zc.charge_zones()
Z1, Z2, Z3 = Z["zone_inondee"], Z["zone_bunker1"], Z["zone_mission"]
EAU_VARZEA = 0.0                 # meme niveau que le fleuve : l'eau brune de la varzea se pose dessus
sortie = {"eau_varzea_m": EAU_VARZEA}

# fenetre de travail (monde) couvrant les trois zones, et coordonnees des donnees de chaque sommet
w_a = zc.d2w([-2900, -1550])
w_b = zc.d2w([900, 1150])
(sj, si), WX, WY = G.fenetre(w_a[0], w_a[1], w_b[0], w_b[1])
h = H[sj, si].astype(np.float64).copy()
h0 = h.copy()
q = zc.w2d(np.stack([WX, WY], -1))
X, Y = q[..., 0], q[..., 1]
shape = h.shape
n1 = zc.bruit(shape, [(30, 1.0), (9, 0.5)], 801)            # bruit fin (m ~ 2 x sommets)
n2 = zc.bruit(shape, [(120, 1.0), (40, 0.4)], 802)
print("fenetre %d x %d sommets" % (shape[1], shape[0]))


def dist_poly(poly):
    return zc.distance_polygone(X, Y, zc.lisse_polygone(poly, 6))


def melange(cible, poids):
    global h
    h = h * (1 - poids) + cible * poids


# ---------------------------------------------------------------- zone 1 : foret inondee
R2 = [(-560, 110), (-471, 27), (-393, -51), (-315, -129), (-238, -206), (-160, -284), (-82, -362), (-4, -440), (120, -470), (260, -440),
      (430, -480), (520, -620), (500, -900), (450, -1000), (380, -1080), (300, -1120), (330, -1170), (300, -1240), (270, -1290),
      (150, -1420), (-300, -1450), (-700, -1250), (-760, -600), (-700, -50)]
d_r2 = zc.distance_polygone(X, Y, np.array(R2, float))
d_var = dist_poly(Z1["foret_inondee_varzea"][0])
w_var = ss(25.0, -35.0, d_var)                                  # 0 a 25 m dehors, 1 a 35 m dedans
# eau aux genoux, avec des mottes de racines et de vase qui affleurent ca et la (~1/6 de la surface)
fond = EAU_VARZEA - 0.48 + 0.10 * n1 + 0.08 * n2 + 0.75 * np.clip(n2 + 0.5 * n1 - 0.9, 0, 1)
# la falaise du depart (et 30 m de son pied) ne bouge pas
cl = zc.lisse_ligne(Z2["falaise_depart_84m"][0], 8)
d_cl, _ = zc.distance_ligne(X, Y, cl)
# et le plateau (> 70 m) reste debout au-dessus de la varzea, mais seulement dans sa region R2 du plan (+40 m) :
# a l'ouest de R2, l'ancien plateau de l'ile laissait une butte de 85 m autour du fromager de l'etape 3
garde = ss(15.0, 45.0, d_cl) * np.maximum(ss(72.0, 58.0, h0), ss(0.0, 40.0, d_r2))
melange(np.minimum(h, fond), w_var * garde)
# eau a la taille
d_t = dist_poly(Z1["eau_a_la_taille"][0])
melange(EAU_VARZEA - 1.05 + 0.08 * n1, ss(12.0, -12.0, d_t) * w_var)
# chenal noir : lit de 14 m de large, 2,6 m sous l'eau (on nage)
ch = zc.lisse_ligne(Z1["chenal_noir_nage"][0], 8)
d_ch, _ = zc.distance_ligne(X, Y, ch)
h = np.minimum(h, h * (1 - ss(14.0, 6.0, d_ch)) + (EAU_VARZEA - 2.6) * ss(14.0, 6.0, d_ch))
sortie["chenal_noir"] = {"ligne_monde": zc.d2w(ch).round(2).tolist(), "largeur_m": 16.0, "fond_m": EAU_VARZEA - 2.6}
# ilots secs (+0,5 a 1,5 m) et ilot de la station (+1,3 m, plat)
for k, poly in enumerate(Z1["ilot_sec"]):
    d_i = dist_poly(poly)
    dome = EAU_VARZEA + 0.55 + 0.7 * ss(0, -25, d_i) + 0.15 * n1
    melange(dome, ss(9.0, -3.0, d_i))
d_st = dist_poly(Z1["ilot_station_remanso6"][0])
melange(EAU_VARZEA + 1.3 + 0.05 * n1, ss(10.0, -4.0, d_st))
# arbres geants : petite butte de racines (rayon 12 m, +0,6 m au-dessus de l'eau)
for p in Z1["arbre_geant"]:
    r = np.hypot(X - p[0], Y - p[1])
    h = np.maximum(h, (EAU_VARZEA + 0.6) * ss(13.0, 5.0, r) + h * (1 - ss(13.0, 5.0, r)))
# chaussee du sentier principal dans l'eau : a la cheville (-0,15 m), large de 3 m
for ln in Z1["sentier_principal"]:
    L = zc.lisse_ligne(ln, 8)
    d_s, _ = zc.distance_ligne(X, Y, L)
    w_s = ss(5.0, 1.5, d_s) * w_var
    h = np.where(w_s > 0, np.maximum(h, h * (1 - w_s) + (EAU_VARZEA - 0.15) * w_s), h)
print("zone 1 : fond %.2f .. %.2f m" % (h[w_var > 0.99].min(), h[w_var > 0.99].max()))

# ---------------------------------------------------------------- zone 2 : plateau et bunker 1
# region : derriere la falaise du depart, a l'ouest de l'escarpement du bras mort
w_r2 = ss(260.0, -10.0, d_r2)
_t50 = Z2["courbe_niveau"][1]["trace"]
# prolongee loin a l'ouest et a l'est : sans cela la pente changeait d'un coup au-dela des bouts du trace
l50 = zc.lisse_ligne([[_t50[0][0] - 900, _t50[0][1]]] + _t50 + [[_t50[-1][0] + 900, _t50[-1][1]]], 8)
d_50, _ = zc.distance_ligne(X, Y, l50)
nord_50 = Y < np.interp(X, l50[:, 0], l50[:, 1])              # au nord de la courbe +50
t = np.where(nord_50, 1.0, d_cl / np.maximum(d_cl + d_50, 1.0))
plat = 84.0 - 32.0 * ss(0.0, 1.0, t) + 1.2 * n2 + 0.3 * n1
# butte du bunker : courbe +65 m, sommet arrondi a ~71 m
c65 = np.array(Z2["courbe_niveau"][0]["trace"], float)
d_65 = zc.distance_polygone(X, Y, zc.lisse_polygone(c65, 6))
butte = np.where(d_65 < 0, 65.0 + 6.5 * ss(0.0, -70.0, d_65), 65.0 - 0.16 * d_65) + 0.25 * n1
plat = np.maximum(plat, butte)
# eperon : dalle de roche a 61 m, reliee a la butte
d_ep = dist_poly(Z2["eperon_rocheux"][0])
plat = np.maximum(plat, 61.0 + 0.4 * n1 - 9.0 * ss(0.0, 45.0, d_ep))
# rien cote plage (sud-est de la falaise), et le plateau du depart garde ses 84 m sur ~60 m avant de suivre le plan
SUD = [(-560, 110), (-471, 27), (-393, -51), (-315, -129), (-238, -206), (-160, -284), (-82, -362), (-4, -440), (120, -470), (260, -440),
       (430, -480), (900, -480), (900, 1300), (-560, 1300)]
d_sud = zc.distance_polygone(X, Y, np.array(SUD, float))
w2 = w_r2 * ss(60.0, 200.0, d_cl) * ss(0.0, 40.0, d_sud) * ss(20.0, 90.0, d_var)
melange(plat, w2)
# bras mort au pied de l'escarpement : eau a 0, fond -3,5 m, paroi raide (dans les 8 m)
BM = [(270, -1290), (300, -1240), (330, -1170), (300, -1120), (380, -1080), (450, -1000), (540, -960), (760, -980), (760, -1600), (200, -1600)]
d_bm = zc.distance_polygone(X, Y, zc.lisse_polygone(np.array(BM, float), 4))
w_bm = ss(4.0, -8.0, d_bm)
melange(-3.5 + 0.3 * n1, w_bm)
sortie["bras_mort"] = {"polygone_monde": zc.d2w(np.array(BM, float)).round(1).tolist(), "eau_m": 0.0}
# ruisseau vers la cascade : lit de 3 m, 1,2 m sous les berges ; sa fin rejoint le haut de la cascade du relief
rs = np.array(Z2["ruisseau_vers_cascade"][0], float)
rs[-1] = zc.w2d(np.array(meta["reperes"]["cascade_haut"][:2]))
rl = zc.lisse_ligne(rs, 8)
d_rs, s_rs = zc.distance_ligne(X, Y, rl)
w_rs = ss(7.0, 1.5, d_rs) * w_r2 * ss(10.0, 40.0, d_cl)
h = np.minimum(h, h * (1 - w_rs) + (h - 1.2) * w_rs)
# bunker 1 enterre (gen_plateau_bunker1.py, repere des donnees) : la terre recouvre tout l'interieur d'au moins
# 1,2 m (rien ne perce le toit), et une encoche au niveau de l'eperon degage la bouche du hangar a planeur.
# On n'y descend pas a pied (le relief n'a pas de trou) : des passages (ASelvaPassage) relient la porte du blockhaus au
# haut de l'escalier interieur, et le bout du tunnel au fond du hangar, qui est pose a l'air libre dans une encoche.
# bloc principal + bas de l'escalier (haut de l'escalier : plafond ~68,1 m) ; tunnel a part (plafond ~65 m)
BK_EMPRISE = [(-72, -1040), (-17, -1040), (-17, -968), (-41, -968), (-41, -961), (-49, -961), (-49, -968), (-72, -968)]
BK_TOIT = 68.6
BK_TUNNEL = [(-20, -988), (51, -988), (51, -979), (-20, -979)]
BK_TOIT_TUNNEL = 65.4
for poly, toit in ((BK_EMPRISE, BK_TOIT), (BK_TUNNEL, BK_TOIT_TUNNEL)):
    d_bk = zc.distance_polygone(X, Y, np.array(poly, float))
    h = np.maximum(h, h * (1 - ss(10.0, 0.0, d_bk)) + (toit + 1.2 + 0.2 * n1) * ss(10.0, 0.0, d_bk))
# encoche du hangar (55..100 x -997..-971, 7 m) : sol plat a 61 m, abaisse ou remonte, a l'air libre jusqu'a l'eperon
BK_ENCOCHE = [(53, -1000), (140, -1004), (140, -966), (53, -968)]
d_en = zc.distance_polygone(X, Y, np.array(BK_ENCOCHE, float))
w_en = ss(3.0, -1.0, d_en)
h = h * (1 - w_en) + 61.0 * w_en
sortie["bunker1"] = {"emprise_donnees": BK_EMPRISE, "tunnel_donnees": BK_TUNNEL, "encoche_donnees": BK_ENCOCHE, "toit_m": BK_TOIT,
                     "toit_tunnel_m": BK_TOIT_TUNNEL}
print("zone 2 : butte %.1f m, eperon %.1f m" % (h[d_65 < -40].max() if (d_65 < -40).any() else -1, h[d_ep < -5].mean() if (d_ep < -5).any() else -1))

# ---------------------------------------------------------------- zone 3 : mission
# riviere : large et lente, surface de 7 m (pied du tepui) a 0 m (entree dans la varzea). Les collines de l'ile la
# coupaient a 40 m de haut : on lui creuse une vallee (fond plat jusqu'a ~250 m, versants jusqu'a ~450 m)
# en amont, le trace du plan est prolonge par celui de la carte (ile-x2-carte.json) jusqu'au pied du tepui
AMONT = [[-2703, -923], [-2455, -878], [-2252, -856]]
rv = zc.lisse_ligne(AMONT + Z3["riviere_largeur_34m"][0], 10)
pts = zc.reechantillonne(rv, 4.0)
pw = zc.d2w(pts)
s_pts = np.concatenate([[0], np.cumsum(np.hypot(*(pts[1:] - pts[:-1]).T))])
surf = EAU_VARZEA + 7.0 * (1.0 - s_pts / s_pts[-1])
d_rv, s_rv = zc.distance_ligne(X, Y, pts)
surf_here = np.interp(s_rv, s_pts, surf)
vallee = surf_here + 0.9 + 0.035 * np.maximum(d_rv - 17.0, 0) + 0.5 * n2 * ss(30, 120, d_rv)
w_va = ss(470.0, 260.0, d_rv) * ss(40.0, -10.0, d_var)  # pas dans la varzea (deja plus basse)
w_va = np.maximum(w_va, ss(470.0, 260.0, d_rv) * (d_var > 0))
w_va = w_va * ss(110.0, 80.0, h0)                         # le tepui (> 100 m) ne bouge pas
h = np.minimum(h, h * (1 - w_va) + vallee * w_va)
# butte de la mission : +8 m sur ses abords (apres la vallee)
d_bt = dist_poly(Z3["butte_mission_+8m"][0])
anneau = (d_bt > 80) & (d_bt < 200)
haut = float(np.median(h[anneau])) + 8.0
melange(haut + 0.3 * n1 + 0.4 * n2 * ss(0, -60, d_bt), ss(45.0, -15.0, d_bt))
sortie["butte_mission_m"] = round(haut, 2)
print("zone 3 : butte a %.1f m" % haut)
lit = surf_here - 3.2 * ss(17.0, 4.0, d_rv) - 0.4
berge = surf_here + 0.6 + 0.04 * np.maximum(d_rv - 17.0, 0)
cible = np.where(d_rv < 17.0, lit, np.minimum(h, berge))
w_rv = ss(40.0, 17.0, d_rv)
h = np.where(d_rv < 40.0, np.minimum(h, h * (1 - w_rv) + cible * w_rv), h)
h = np.where(d_rv < 17.0, lit, h)
sortie["riviere_mission"] = {"points_monde": pw.round(2).tolist(), "surface_m": surf.round(3).tolist(), "largeur_m": 34.0}
print("zone 3 : riviere de %.1f m a %.1f m sur %.0f m" % (surf[0], surf[-1], s_pts[-1]))

# ---------------------------------------------------------------- sorties
H[sj, si] = h.astype(np.float32)
G.ecrit_r16(H, os.path.join(zc.D, "zones_heightmap.r16"))
diff = np.abs(h - h0)
print("sommets modifies (> 5 cm) : %d, ecart max %.1f m" % ((diff > 0.05).sum(), diff.max()))
# hauteurs aux reperes des plans (monde)
rep = {}
for nom, p in [("station", [-810, 220]), ("fromager_etape3", [-700, 80]), ("chenal", [-930, 380]), ("bunker_porte", Z2["porte_bunker"]),
               ("eperon", [300, -1000]), ("mirador", Z2["mirador"]), ("sortie_haute_G1", Z2["sortie_haute_G1"]), ("mission", [-1300, -460]),
               ("ponton_mission", Z3["ponton"][1])]:
    w = zc.d2w(p)
    rep[nom] = [round(float(w[0]), 1), round(float(w[1]), 1), round(G.sol(H, w), 2)]
    print("%-16s monde %s" % (nom, rep[nom]))
sortie["reperes"] = rep
json.dump(sortie, open(os.path.join(zc.D, "zones_relief.json"), "w", encoding="utf-8"), indent=1)
print("ok")
