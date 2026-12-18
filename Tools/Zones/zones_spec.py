"""Construction d'une « fiche » de zone (JSON lu par build_zone.py dans l'editeur) : blocs, murs avec ouvertures,
maillages generes (eau, sentiers), instances, lumieres, volumes de nage, textes.
Toutes les positions sont en METRES dans le monde (build_zone.py convertit en cm). Hors editeur, numpy seulement."""
import json
import math
import os

import numpy as np

import zones_commun as zc


class Fiche:
    def __init__(self, carte, relief_H, grille):
        self.d = {"carte": carte, "blocs": [], "maillages": [], "instances": [], "lumieres": [], "nage": [], "textes": [],
                  "brumes": [], "acteurs": []}
        self.H = relief_H
        self.G = grille

    # ------------------------------------------------------------ sol
    def sol(self, x, y):
        return float(self.G.sol(self.H, [x, y]))

    # ------------------------------------------------------------ blocs (cube, cylindre, sphere, cone ; taille = dimensions totales)
    def bloc(self, forme, pos, taille, mat, dossier, yaw=0.0, pitch=0.0, roll=0.0, collision=True, ombre=True, nom=None):
        self.d["blocs"].append({"forme": forme, "pos": [round(float(v), 3) for v in pos], "taille": [round(float(v), 3) for v in taille],
                                "rot": [round(float(pitch), 2), round(float(yaw), 2), round(float(roll), 2)], "mat": mat,
                                "dossier": dossier, "collision": collision, "ombre": ombre, "nom": nom})

    def boite(self, cx, cy, z0, sx, sy, sz, mat, dossier, yaw=0.0, **kw):
        """Boite posee : z0 = dessous."""
        self.bloc("cube", (cx, cy, z0 + sz / 2.0), (sx, sy, sz), mat, dossier, yaw=yaw, **kw)

    def poteau(self, x, y, z0, diam, haut, mat, dossier, **kw):
        self.bloc("cylindre", (x, y, z0 + haut / 2.0), (diam, diam, haut), mat, dossier, **kw)

    def segment(self, a, b, z, diam, mat, dossier, forme="cylindre", epais=None, **kw):
        """Piece allongee de a a b (points 3D), cylindre couche ou poutre."""
        a, b = np.asarray(a, float), np.asarray(b, float)
        v = b - a
        L = float(np.linalg.norm(v))
        yaw = math.degrees(math.atan2(v[1], v[0]))
        pitch = math.degrees(math.atan2(v[2], math.hypot(v[0], v[1])))
        c = (a + b) / 2.0
        if forme == "cylindre":
            # le cylindre est vertical : on le couche le long de X (pitch -90 puis lacet)
            self.bloc("cylindre", c, (diam, diam, L), mat, dossier, yaw=yaw, pitch=pitch - 90.0, **kw)
        else:
            self.bloc("cube", c, (L, epais or diam, diam), mat, dossier, yaw=yaw, pitch=pitch, **kw)

    def mur(self, a, b, z0, haut, ep, mat, dossier, ouvertures=(), **kw):
        """Mur droit de a a b (x, y) avec ouvertures [(abscisse du centre en m depuis a, largeur, bas, haut)]."""
        a, b = np.asarray(a, float), np.asarray(b, float)
        L = float(np.linalg.norm(b - a))
        u = (b - a) / max(L, 1e-6)
        yaw = math.degrees(math.atan2(u[1], u[0]))
        # trace du mur pour les modeles de Blender (Tools/Zones/Batiments) : memes murs, memes baies, memes collisions
        self.d.setdefault("murs", []).append({"a": [round(float(v), 3) for v in a], "b": [round(float(v), 3) for v in b],
                                              "z0": round(float(z0), 3), "haut": round(float(haut), 3), "ep": round(float(ep), 3),
                                              "mat": mat, "dossier": dossier, "collision": kw.get("collision", True),
                                              "ouvertures": [[round(float(v), 3) for v in o] for o in ouvertures]})
        # baies superposees (fenetres de l'etage au-dessus de celles du rez) : une colonne a plusieurs vides. Avant le
        # 8 dec., la seconde baie de la colonne rebouchait la premiere (pans pleins en dessous et au-dessus de chacune).
        cols = {}
        for c, w, lo, hi in ouvertures:
            k = (round(max(0.0, c - w / 2), 3), round(min(L, c + w / 2), 3))
            cols.setdefault(k, []).append((lo, hi))
        t = 0.0
        for (t0, t1) in sorted(cols):
            if t0 > t + 0.01:
                self._pan(a, u, t, t0, z0, z0 + haut, ep, yaw, mat, dossier, **kw)
            zc_ = 0.0
            for lo, hi in sorted(cols[(t0, t1)]):
                if lo > zc_ + 0.01:
                    self._pan(a, u, t0, t1, z0 + zc_, z0 + lo, ep, yaw, mat, dossier, **kw)
                zc_ = max(zc_, hi)
            if zc_ < haut - 0.01:
                self._pan(a, u, t0, t1, z0 + zc_, z0 + haut, ep, yaw, mat, dossier, **kw)
            t = max(t, t1)
        if t < L - 0.01:
            self._pan(a, u, t, L, z0, z0 + haut, ep, yaw, mat, dossier, **kw)

    def _pan(self, a, u, t0, t1, zb, zh, ep, yaw, mat, dossier, **kw):
        c = a + u * (t0 + t1) / 2.0
        kw.setdefault("nom", "pan")                     # pan de mur : les modeles de Blender le refont d'apres « murs »
        self.bloc("cube", (c[0], c[1], (zb + zh) / 2.0), (t1 - t0, ep, zh - zb), mat, dossier, yaw=yaw, **kw)

    # ------------------------------------------------------------ maillage genere (sommets en m, monde)
    def maillage(self, nom, mat, verts, tris, uvs=None, couleurs=None, normales=None, collision=False, ombre=False, dossier="Eau"):
        verts = np.asarray(verts, float)
        n = len(verts)
        # sens des faces : d'apres le rendu (nappes en [a, c, b] vues de dos, sentiers en ruban vus de face), la face avant
        # d'un triangle (v0, v1, v2) a pour normale (v1 - v0) x (v2 - v0) calcule ici en metres (x, y, z du monde).
        # On retourne les triangles dont la face avant ne regarde pas du cote de la normale des sommets (le haut par defaut) :
        # une nappe vue de dos dans une matiere double face est eclairee par en dessous, donc noire (eau noire du 8 dec.).
        T = np.asarray(tris, int).reshape(-1, 3).copy()
        nn = np.asarray(normales, float) if normales is not None else np.tile([0, 0, 1.0], (n, 1))
        fa = np.cross(verts[T[:, 1]] - verts[T[:, 0]], verts[T[:, 2]] - verts[T[:, 0]])
        dos = (fa * nn[T[:, 0]]).sum(1) < 0
        T[dos] = T[dos][:, [0, 2, 1]]
        tris = T
        self.d["maillages"].append({
            "nom": nom, "mat": mat, "dossier": dossier, "collision": collision, "ombre": ombre,
            "vertices": np.round(verts * 100.0, 1).tolist(), "triangles": np.asarray(tris, int).ravel().tolist(),
            "uvs": np.round(np.asarray(uvs if uvs is not None else verts[:, :2] / 10.0, float), 4).tolist(),
            "colors": np.round(np.asarray(couleurs if couleurs is not None else np.ones((n, 4)), float), 3).tolist(),
            "normals": np.round(np.asarray(normales if normales is not None else np.tile([0, 0, 1.0], (n, 1)), float), 4).tolist()})

    def nappe(self, nom, mat, masque_fn, bornes, z, pas=8.0, dossier="Eau", couleur_fn=None):
        """Surface plane a l'altitude z sur les cellules ou masque_fn(x, y) est vrai (grille de « pas » m).
        couleur_fn(x, y) -> [r, g, b, a] : couleur de sommet (ex. alpha = eau peu profonde, lue par la matiere)."""
        x0, y0, x1, y1 = bornes
        xs = np.arange(x0, x1 + pas, pas)
        ys = np.arange(y0, y1 + pas, pas)
        XX, YY = np.meshgrid(xs, ys)
        M = masque_fn(XX, YY)
        cell = M[:-1, :-1] | M[1:, :-1] | M[:-1, 1:] | M[1:, 1:]
        idx = -np.ones(XX.shape, int)
        used = np.zeros(XX.shape, bool)
        used[:-1, :-1] |= cell
        used[1:, :-1] |= cell
        used[:-1, 1:] |= cell
        used[1:, 1:] |= cell
        idx[used] = np.arange(used.sum())
        verts = np.stack([XX[used], YY[used], np.full(used.sum(), z)], -1)
        tris = []
        for j, i in zip(*np.where(cell)):
            a, b, c, d = idx[j, i], idx[j, i + 1], idx[j + 1, i], idx[j + 1, i + 1]
            tris += [a, c, b, b, c, d]
        uvs = np.stack([np.zeros(len(verts)), verts[:, 1] / 10.0], -1)        # UV x = 0 (ecume nulle pour M_SelvaWater)
        cols = [couleur_fn(float(v[0]), float(v[1])) for v in verts] if couleur_fn else None
        self.maillage(nom, mat, verts, tris, uvs=uvs, couleurs=cols, dossier=dossier)
        return len(tris) // 3

    def ruban(self, nom, mat, ligne, largeur, dz=0.04, pas=2.0, dossier="Sentiers", z_min=None):
        """Bande posee sur le relief le long d'une ligne (sentier) : 3 sommets de large, suit le sol."""
        P = zc.reechantillonne(ligne, pas)
        if len(P) < 2:
            return
        T = np.gradient(P, axis=0)
        T /= np.maximum(np.linalg.norm(T, axis=1, keepdims=True), 1e-6)
        N = np.stack([-T[:, 1], T[:, 0]], -1)
        verts, uvs, cols = [], [], []
        s = 0.0
        for k, (p, n) in enumerate(zip(P, N)):
            if k:
                s += float(np.linalg.norm(P[k] - P[k - 1]))
            for f, a in ((-0.5, 0.0), (0.0, 1.0), (0.5, 0.0)):
                q = p + n * largeur * f
                z = self.sol(q[0], q[1])
                if z_min is not None:
                    z = max(z, z_min)
                verts.append([q[0], q[1], z + dz])
                uvs.append([f + 0.5, s / largeur])
                cols.append([1, 1, 1, a])
        tris = []
        for k in range(len(P) - 1):
            b0, b1 = 3 * k, 3 * (k + 1)
            for o in (0, 1):
                tris += [b0 + o, b1 + o, b0 + o + 1, b0 + o + 1, b1 + o, b1 + o + 1]
        self.maillage(nom, mat, verts, tris, uvs=uvs, couleurs=cols, dossier=dossier)

    # ------------------------------------------------------------ instances (HISM d'un maillage du projet)
    def instances(self, nom, mesh, transforms, dossier, cull=(0, 0), ombre=True, collision=True, mat=None):
        """transforms : liste de (x, y, z, pitch, yaw, roll, sx, sy, sz), metres et degres."""
        self.d["instances"].append({"nom": nom, "mesh": mesh, "mat": mat, "dossier": dossier, "cull_m": list(cull), "ombre": ombre,
                                    "collision": collision, "t": [[round(float(v), 3) for v in t] for t in transforms]})

    # ------------------------------------------------------------ modeles de Blender (Tools/Zones/Batiments)
    def remplace(self, *prefixes):
        """Les blocs de ces dossiers sont remplaces par des modeles : invisibles mais gardant leur collision (parcours,
        portes, montee du clocher inchanges) ; ceux sans collision ne sont plus poses."""
        self.d.setdefault("remplaces", []).extend(prefixes)

    def modele(self, asset, pos, yaw=0.0, dossier="Batiments", echelle=1.0, ombre=True, pitch=0.0, roll=0.0, cull=0.0):
        """Maillage importe (/Game/Ile/Zones/Batiments/...), pose a pos (m) ; sans collision (celle des blocs reste)."""
        self.d.setdefault("modeles", []).append({"asset": asset, "pos": [round(float(v), 3) for v in pos], "yaw": round(float(yaw), 3),
                                                 "pitch": round(float(pitch), 3), "roll": round(float(roll), 3),
                                                 "echelle": echelle, "dossier": dossier, "ombre": ombre, "cull": cull})

    # ------------------------------------------------------------ divers
    def lumiere(self, pos, couleur, intensite, rayon, dossier, ombre=False, type_="point"):
        self.d["lumieres"].append({"pos": list(map(float, pos)), "couleur": list(couleur), "intensite": intensite, "rayon": rayon,
                                   "ombre": ombre, "type": type_, "dossier": dossier})

    def nage(self, nom, cx, cy, surface, demi_x, demi_y, profondeur, yaw=0.0):
        self.d["nage"].append({"nom": nom, "centre": [cx, cy], "surface": surface, "demi": [demi_x, demi_y], "profondeur": profondeur, "yaw": yaw})

    def texte(self, pos, texte, taille, yaw, dossier, couleur=(255, 255, 255)):
        self.d["textes"].append({"pos": list(map(float, pos)), "texte": texte, "taille": taille, "yaw": yaw, "dossier": dossier,
                                 "couleur": list(couleur)})

    def brume(self, pos, rayon, haut, densite, dossier="Brume"):
        self.d["brumes"].append({"pos": list(map(float, pos)), "rayon": rayon, "haut": haut, "densite": densite, "dossier": dossier})

    def acteur(self, classe, pos, yaw, dossier, nom, proprietes=None):
        self.d["acteurs"].append({"classe": classe, "pos": list(map(float, pos)), "yaw": yaw, "dossier": dossier, "nom": nom,
                                  "proprietes": proprietes or {}})

    def ecrit(self, chemin):
        json.dump(self.d, open(chemin, "w", encoding="utf-8"), ensure_ascii=False)
        nb = {k: len(v) for k, v in self.d.items() if isinstance(v, list)}
        nb["instances_total"] = sum(len(i["t"]) for i in self.d["instances"])
        print("fiche %s : %s (%.1f Mo)" % (os.path.basename(chemin), nb, os.path.getsize(chemin) / 1e6))
