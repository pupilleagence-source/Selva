"""Outils communs aux scripts des zones suivantes (foret inondee, plateau du bunker 1, mission).

Reperes :
- donnees (zones-suivantes-3d.json, ile-x2-carte.json) : metres, origine = point de depart des donnees, +X est, +Y sud ;
- monde (Unreal, L_Ile) : metres, origine au centre du Landscape (comme Tools/Ile/ile_meta.json).
Passage donnees -> monde = calibration du GPS (Source/Selva/SelvaMapSettings.h) : origine (2200 ; 820) m, 1,01 m par metre,
PLUS un recalage local : la zone de depart du relief a ete agrandie a part (x2), sa falaise de 84 m tombe ~88 m plus au
sud-est que la « falaise_depart_84m » des plans. Pres du depart (plateau du bunker 1, est de la foret inondee) on decale
donc les plans de RECALAGE ; l'effet s'eteint en s'eloignant (mission : quelques metres), voir poids_recalage().
"""
import json
import os

import numpy as np

D = os.path.dirname(os.path.abspath(__file__))
ILE = os.path.join(os.path.dirname(D), "Ile")
ORIGINE = (2200.0, 820.0)
ECHELLE = 1.01
# mesure le 8 dec. 2026 (falaise du plan ajustee sur les pentes > 35 deg du relief, composante perpendiculaire seulement)
RECALAGE = (45.0, 76.0)
RECALAGE_CENTRE = (-150.0, -500.0)       # donnees : coeur du plateau et de la falaise du depart
RECALAGE_PLEIN, RECALAGE_NUL = 600.0, 1300.0


def charge_zones():
    return json.load(open(os.path.join(D, "zones-suivantes-3d.json"), encoding="utf-8"))


def charge_meta():
    return json.load(open(os.path.join(ILE, "ile_meta.json"), encoding="utf-8"))


def smoothstep(e0, e1, x):
    t = np.clip((np.asarray(x, np.float64) - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def poids_recalage(a):
    d = np.hypot(a[..., 0] - RECALAGE_CENTRE[0], a[..., 1] - RECALAGE_CENTRE[1])
    return smoothstep(RECALAGE_NUL, RECALAGE_PLEIN, d)


def d2w(p):
    """Point(s) des donnees -> monde (m), recalage compris."""
    a = np.asarray(p, np.float64)
    w = poids_recalage(a)
    return np.stack([ORIGINE[0] + a[..., 0] * ECHELLE + RECALAGE[0] * w, ORIGINE[1] + a[..., 1] * ECHELLE + RECALAGE[1] * w], -1)


def w2d(p):
    """Monde (m) -> donnees, inverse de d2w (quelques iterations du point fixe)."""
    a = np.asarray(p, np.float64)
    q = np.stack([(a[..., 0] - ORIGINE[0]) / ECHELLE, (a[..., 1] - ORIGINE[1]) / ECHELLE], -1)
    for _ in range(4):
        w = poids_recalage(q)
        q = np.stack([(a[..., 0] - ORIGINE[0] - RECALAGE[0] * w) / ECHELLE, (a[..., 1] - ORIGINE[1] - RECALAGE[1] * w) / ECHELLE], -1)
    return q


class Grille:
    """Grille du Landscape : indices <-> monde (m)."""

    def __init__(self, meta):
        self.nx, self.ny = meta["nx"], meta["ny"]
        self.res = meta["pas_m"]
        self.ox, self.oy = (self.nx - 1) / 2.0, (self.ny - 1) / 2.0
        self.zscale = meta["echelle_cm"][2]

    def w2i(self, p):
        a = np.asarray(p, np.float64)
        return np.stack([a[..., 0] / self.res + self.ox, a[..., 1] / self.res + self.oy], -1)

    def lit_r16(self, chemin):
        h16 = np.fromfile(chemin, "<u2").reshape(self.ny, self.nx).astype(np.float32)
        return (h16 - 32768.0) * self.zscale / 12800.0

    def ecrit_r16(self, H, chemin):
        h16 = np.clip(np.round(32768 + H * 12800.0 / self.zscale), 0, 65535).astype("<u2")
        h16.tofile(chemin)

    def fenetre(self, xmin, ymin, xmax, ymax):
        """Tranches d'indices couvrant un rectangle du monde (m), et coordonnees monde de ses sommets."""
        i0 = max(0, int((xmin / self.res) + self.ox))
        i1 = min(self.nx, int((xmax / self.res) + self.ox) + 2)
        j0 = max(0, int((ymin / self.res) + self.oy))
        j1 = min(self.ny, int((ymax / self.res) + self.oy) + 2)
        jj, ii = np.mgrid[j0:j1, i0:i1].astype(np.float64)
        return (slice(j0, j1), slice(i0, i1)), (ii - self.ox) * self.res, (jj - self.oy) * self.res

    def sol(self, H, p):
        """Hauteur (m) interpolee du relief en un point (ou des points) du monde."""
        from scipy import ndimage as ndi
        q = np.atleast_2d(self.w2i(p))
        v = ndi.map_coordinates(H, [q[:, 1], q[:, 0]], order=1, mode="nearest")
        return v if np.ndim(p) > 1 else float(v[0])


def dans_polygone(px, py, poly):
    """Masque des points (px, py) dans le polygone (liste de points, meme repere)."""
    poly = np.asarray(poly, np.float64)
    x, y = poly[:, 0], poly[:, 1]
    inside = np.zeros(np.shape(px), bool)
    n = len(poly)
    j = n - 1
    for i in range(n):
        cond = ((y[i] > py) != (y[j] > py)) & (px < (x[j] - x[i]) * (py - y[i]) / (y[j] - y[i] + 1e-12) + x[i])
        inside ^= cond
        j = i
    return inside


def lisse_polygone(poly, n=8):
    """Polygone ferme lisse (Catmull-Rom), comme les plans."""
    P = np.asarray(poly, np.float64)
    out = []
    m = len(P)
    for i in range(m):
        p0, p1, p2, p3 = P[(i - 1) % m], P[i], P[(i + 1) % m], P[(i + 2) % m]
        for t in np.linspace(0, 1, n, endpoint=False):
            t2, t3 = t * t, t * t * t
            out.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3))
    return np.array(out)


def lisse_ligne(pts, n=8):
    """Polyligne ouverte lissee (Catmull-Rom), extremites conservees."""
    P = np.asarray(pts, np.float64)
    if len(P) < 3:
        return np.array([P[0] + (P[-1] - P[0]) * t for t in np.linspace(0, 1, n * 2)])
    Q = np.vstack([P[0] * 2 - P[1], P, P[-1] * 2 - P[-2]])
    out = []
    for i in range(1, len(Q) - 2):
        p0, p1, p2, p3 = Q[i - 1], Q[i], Q[i + 1], Q[i + 2]
        for t in np.linspace(0, 1, n, endpoint=False):
            t2, t3 = t * t, t * t * t
            out.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3))
    out.append(P[-1])
    return np.array(out)


def reechantillonne(ligne, pas):
    """Points tous les « pas » metres le long d'une polyligne."""
    L = np.asarray(ligne, np.float64)
    seg = np.hypot(*(L[1:] - L[:-1]).T)
    s = np.concatenate([[0], np.cumsum(seg)])
    t = np.linspace(0, s[-1], max(2, int(s[-1] / pas) + 1))
    return np.stack([np.interp(t, s, L[:, 0]), np.interp(t, s, L[:, 1])], -1)


def bande_sentiers(lignes, rng, pas=1.5, dmin=1.4, dmax=14.0):
    """Points de part et d'autre des sentiers (couvre-sol : feuilles, lierre au sol), plus serres pres du bord."""
    pts = []
    for L in lignes:
        R = reechantillonne(L, pas)
        for k in range(len(R) - 1):
            a, b = R[k], R[k + 1]
            t = b - a
            n = float(np.hypot(*t))
            if n < 1e-6:
                continue
            nrm = np.array([-t[1], t[0]]) / n
            for sg in (-1.0, 1.0):
                d = dmin + (dmax - dmin) * rng.random() ** 1.6
                pts.append(a + t * rng.random() + nrm * sg * d)
    return np.array(pts).reshape(-1, 2)


def distance_ligne(px, py, ligne):
    """Distance (m) de chaque point a une polyligne, et abscisse curviligne (m) du point le plus proche."""
    L = np.asarray(ligne, np.float64)
    best = np.full(np.shape(px), np.inf)
    s_best = np.zeros(np.shape(px))
    s0 = 0.0
    for a, b in zip(L[:-1], L[1:]):
        ab = b - a
        l2 = float(ab @ ab) + 1e-9
        t = np.clip(((px - a[0]) * ab[0] + (py - a[1]) * ab[1]) / l2, 0, 1)
        dx, dy = px - (a[0] + t * ab[0]), py - (a[1] + t * ab[1])
        d = np.sqrt(dx * dx + dy * dy)
        m = d < best
        best = np.where(m, d, best)
        s_best = np.where(m, s0 + t * np.sqrt(l2), s_best)
        s0 += np.sqrt(l2)
    return best, s_best


def distance_polygone(px, py, poly):
    """Distance signee (m) au bord d'un polygone : negative dedans."""
    P = np.vstack([poly, poly[:1]])
    d, _ = distance_ligne(px, py, P)
    return np.where(dans_polygone(px, py, poly), -d, d)


def bruit(shape, octaves, seed):
    """Bruit fractal lisse (octaves : liste de (longueur d'onde en sommets, amplitude))."""
    from scipy import ndimage as ndi
    r = np.random.default_rng(seed)
    out = np.zeros(shape, np.float32)
    for wl, amp in octaves:
        gs = (max(2, int(shape[0] / wl) + 3), max(2, int(shape[1] / wl) + 3))
        g = r.standard_normal(gs).astype(np.float32)
        z = ndi.zoom(g, (shape[0] / (gs[0] - 2), shape[1] / (gs[1] - 2)), order=3)[: shape[0], : shape[1]]
        out += amp * z
    return out
