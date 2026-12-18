# Generateur du blocage (blocs gris) de la grotte G1 "Grotte de la berge".
# Sort g1_data.json : liste d'acteurs a poser dans la carte (boites, reperes, lampes, points du parcours, zones).
# Unites : cm. X vers l'est, Y a droite, Z vers le haut. Lacet positif = de +X vers +Y.
import json
import math
import sys

T = 100.0            # epaisseur des parois
W_G, H_G = 350.0, 320.0   # galerie principale
W_B, H_B = 100.0, 110.0   # boyau (accroupi) : 0,9 m au gabarit, 1,1 m ici car la capsule accroupie fait 84 cm
STUB = 150.0

actors = []          # tout ce qui sera pose
samples = []         # (element, x, y, r, zlo, zhi) pour le controle des croisements
links = set()        # paires d'elements voisins (on ne les compare pas)
main_path = []       # [x, y, z, label]
stats = {}


def d2r(a):
    return math.radians(a)


def fwd(yaw):
    return (math.cos(d2r(yaw)), math.sin(d2r(yaw)))


def rgt(yaw):
    return (-math.sin(d2r(yaw)), math.cos(d2r(yaw)))


def add3(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def mul3(a, k):
    return (a[0] * k, a[1] * k, a[2] * k)


def box(name, c, size, yaw=0.0, pitch=0.0, mat="gris", folder="Blocs"):
    actors.append(dict(kind="box", name=name, folder="G1/" + folder, loc=[round(v, 1) for v in c],
                       rot=[round(pitch, 3), round(yaw, 3), 0.0],
                       scale=[round(size[0] / 100.0, 4), round(size[1] / 100.0, 4), round(size[2] / 100.0, 4)], mat=mat))


def label(text, p, yaw, size=36.0, color=(230, 200, 90)):
    actors.append(dict(kind="label", text=text, loc=[round(v, 1) for v in p], yaw=round(yaw, 2), size=size, color=list(color)))


def light(p, lumens=1.0, radius=1600.0):
    actors.append(dict(kind="light", loc=[round(v, 1) for v in p], k=lumens, radius=radius))


def gate(name, c, size, yaw, gate_type):
    actors.append(dict(kind="gate", name=name, loc=[round(v, 1) for v in c], yaw=round(yaw, 3), scale=[size[0] / 100.0, size[1] / 100.0, size[2] / 100.0], type=gate_type))


def threshold(name, c, yaw, w, h):
    actors.append(dict(kind="threshold", name=name, loc=[round(c[0], 1), round(c[1], 1), round(c[2] + h / 2.0, 1)], yaw=round(yaw, 3), scale=[1.0, w / 400.0, h / 400.0]))


def barricade(name, c, yaw, w, h):
    actors.append(dict(kind="barricade", name=name, loc=[round(c[0], 1), round(c[1], 1), round(c[2] + h / 2.0, 1)], yaw=round(yaw, 3), width=w, height=h))


def link(a, b):
    links.add((a, b))
    links.add((b, a))


class Turtle(object):
    def __init__(self, p, yaw):
        self.p = tuple(p)
        self.yaw = yaw
        self.pts = [self.p]

    def f(self, length, dz=0.0):
        lh = math.sqrt(max(length * length - dz * dz, 0.0))
        d = fwd(self.yaw)
        self.p = (self.p[0] + d[0] * lh, self.p[1] + d[1] * lh, self.p[2] + dz)
        self.pts.append(self.p)
        return self

    def t(self, a):
        self.yaw += a
        return self

    def leg(self, slope_len, dz, stub=STUB):
        """Bout plat, pente, bout plat."""
        self.f(stub)
        self.f(slope_len, dz)
        self.f(stub)
        return self

    def climb(self, slope_len, pitch_deg, stub=380.0):
        return self.leg(slope_len, slope_len * math.sin(d2r(pitch_deg)), stub)


def corridor(name, pts, w, h, folder, floor_mat="gris", cap_end=False, lights=True, light_step=1200.0):
    """Galerie le long d'une ligne brisee. Les coudes se font entre deux troncons plats."""
    n = len(pts) - 1
    segs = []
    for i in range(n):
        a, b = pts[i], pts[i + 1]
        dx, dy, dz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        lh = math.hypot(dx, dy)
        ln = math.sqrt(lh * lh + dz * dz)
        segs.append(dict(A=a, B=b, Lh=lh, L=ln, dz=dz, yaw=math.degrees(math.atan2(dy, dx)), pitch=math.degrees(math.asin(dz / ln)),
                         f=(dx / lh, dy / lh), ws={1: 0.0, -1: 0.0}, we={1: 0.0, -1: 0.0}))
    for i in range(1, n):
        a, b = segs[i - 1], segs[i]
        dyaw = (b["yaw"] - a["yaw"] + 180.0) % 360.0 - 180.0
        if abs(dyaw) < 0.5:
            for sd in (1, -1):
                a["we"][sd] = 30.0
                b["ws"][sd] = -30.0
            continue
        if abs(a["dz"]) > 1.0 or abs(b["dz"]) > 1.0:
            raise ValueError("coude sur une pente dans " + name)
        hw = w / 2.0
        for sd in (1, -1):
            na = (rgt(a["yaw"])[0] * sd * hw, rgt(a["yaw"])[1] * sd * hw)
            nb = (rgt(b["yaw"])[0] * sd * hw, rgt(b["yaw"])[1] * sd * hw)
            rx, ry = nb[0] - na[0], nb[1] - na[1]
            det = a["f"][0] * (-b["f"][1]) + b["f"][0] * a["f"][1]
            u = (rx * (-b["f"][1]) + b["f"][0] * ry) / det
            v = (a["f"][0] * ry - a["f"][1] * rx) / det
            outer = u > 0
            a["we"][sd] = u + (T if outer else 0.0)
            b["ws"][sd] = v - (T if outer else 0.0)
        # dalles de raccord au sol et au plafond, alignees sur le troncon d'arrivee (ne debordent pas sur les pentes)
        j = a["B"]
        hl = max((hw + T) * math.tan(d2r(abs(dyaw) / 2.0)), 40.0) + 10.0
        box("%s_coude%d_sol" % (name, i), (j[0], j[1], j[2] - T / 2.0 - 0.5), (2 * hl, 2 * (hw + T), T), yaw=a["yaw"], mat=floor_mat, folder=folder)
        box("%s_coude%d_plafond" % (name, i), (j[0], j[1], j[2] + h + T / 2.0 + 0.5), (2 * hl, 2 * (hw + T), T), yaw=a["yaw"], folder=folder)
    dist = 0.0
    next_light = min(light_step / 2.0, sum(s["L"] for s in segs) / 2.0)
    for i, s in enumerate(segs):
        a, b = s["A"], s["B"]
        p = d2r(s["pitch"])
        y = s["yaw"]
        f3 = (math.cos(p) * math.cos(d2r(y)), math.cos(p) * math.sin(d2r(y)), math.sin(p))
        up = (-math.sin(p) * math.cos(d2r(y)), -math.sin(p) * math.sin(d2r(y)), math.cos(p))
        mid = ((a[0] + b[0]) / 2.0, (a[1] + b[1]) / 2.0, (a[2] + b[2]) / 2.0)
        sloped = abs(s["dz"]) > 1.0
        # sol : sur une pente, prolonge du cote bas (glisse sous le plat voisin)
        ext_lo = 40.0 if sloped else 0.0
        sgn_lo = -1.0 if s["dz"] > 0 else 1.0     # sens du cote bas le long de f3
        c = add3(add3(mid, mul3(up, -T / 2.0)), mul3(f3, sgn_lo * ext_lo / 2.0))
        box("%s_sol%d" % (name, i), c, (s["L"] + ext_lo, w + 2 * T, T), yaw=y, pitch=s["pitch"], mat=floor_mat, folder=folder)
        # plafond : sur une pente, prolonge du cote haut
        hp = h / math.cos(p) + (4.0 if sloped else 0.0)      # garde la hauteur libre h a la verticale, meme au pied des pentes
        ext_hi = (hp * abs(math.sin(p)) + 30.0) if sloped else 0.0
        c = add3(add3(mid, mul3(up, hp + T / 2.0)), mul3(f3, -sgn_lo * ext_hi / 2.0))
        box("%s_plafond%d" % (name, i), c, (s["L"] + ext_hi, w + 2 * T, T), yaw=y, pitch=s["pitch"], folder=folder)
        # murs : boites verticales (lacet seul), assez hautes pour couvrir la pente
        zlo = min(a[2], b[2]) - T
        zhi = max(a[2], b[2]) + h / math.cos(p) + T + (40.0 if sloped else 0.0)
        for sd in (1, -1):
            s0 = s["ws"][sd]
            s1 = s["Lh"] + s["we"][sd]
            if s1 - s0 < 1.0:
                continue
            m = (s0 + s1) / 2.0
            cx = a[0] + s["f"][0] * m + rgt(y)[0] * sd * (w / 2.0 + T / 2.0)
            cy = a[1] + s["f"][1] * m + rgt(y)[1] * sd * (w / 2.0 + T / 2.0)
            box("%s_mur%d%s" % (name, i, "d" if sd > 0 else "g"), (cx, cy, (zlo + zhi) / 2.0), (s1 - s0, T, zhi - zlo), yaw=y, folder=folder)
        # echantillons pour le controle des croisements, et lampes de chantier
        k = 0.0
        while k <= s["L"]:
            q = add3(a, mul3(f3, k))
            samples.append((name, q[0], q[1], w / 2.0, q[2] - T, q[2] + h + T, min(dist + k, 1e9), i))
            k += 100.0
        if lights:
            while next_light <= dist + s["L"]:
                q = add3(a, mul3(f3, next_light - dist))
                light((q[0], q[1], q[2] + max(h - 50.0, 55.0)), radius=1600.0 if h > 150 else 700.0, lumens=1.0 if h > 150 else 0.35)
                next_light += light_step
        dist += s["L"]
    if cap_end:
        s = segs[-1]
        b = s["B"]
        c = (b[0] + s["f"][0] * T / 2.0, b[1] + s["f"][1] * T / 2.0, b[2] + h / 2.0)
        box(name + "_fond", c, (T, w + 2 * T, h + 2 * T), yaw=s["yaw"], folder=folder)
    stats[name] = dist
    return dist


def room(name, e, yaw, length, width, height, openings, folder, floor_mat="gris", lights=True, floor=True, roof_hole=None):
    """Salle rectangulaire. e = milieu du mur d'entree (face interieure, au sol). Renvoie les ancres des ouvertures."""
    fx, fy = fwd(yaw)
    rx, ry = rgt(yaw)

    def pt(lx, ly, lz=0.0):
        return (e[0] + fx * lx + rx * ly, e[1] + fy * lx + ry * ly, e[2] + lz)

    if floor:
        box(name + "_sol", pt(length / 2.0, 0.0, -T / 2.0), (length + 2 * T, width + 2 * T, T), yaw=yaw, mat=floor_mat, folder=folder)
    if roof_hole:
        # trou rectangulaire (x0, x1, y0, y1) en coordonnees de la salle : plafond en quatre dalles
        hx0, hx1, hy0, hy1 = roof_hole
        zc = height + T / 2.0
        for k_, (x0, x1, y0, y1) in enumerate(((-T, hx0, -width / 2.0 - T, width / 2.0 + T), (hx1, length + T, -width / 2.0 - T, width / 2.0 + T),
                                               (hx0, hx1, -width / 2.0 - T, hy0), (hx0, hx1, hy1, width / 2.0 + T))):
            box("%s_plafond%d" % (name, k_), pt((x0 + x1) / 2.0, (y0 + y1) / 2.0, zc), (x1 - x0, y1 - y0, T), yaw=yaw, folder=folder)
    else:
        box(name + "_plafond", pt(length / 2.0, 0.0, height + T / 2.0), (length + 2 * T, width + 2 * T, T), yaw=yaw, folder=folder)
    anchors = {}
    for wall in ("back", "front", "left", "right"):
        ops = sorted([o for o in openings if o["wall"] == wall], key=lambda o: o["pos"])
        span = (-width / 2.0 - T, width / 2.0 + T) if wall in ("back", "front") else (0.0, length)
        cur = span[0]
        pieces = []
        for o in ops:
            a, b = o["pos"] - o["w"] / 2.0, o["pos"] + o["w"] / 2.0
            z0 = o.get("z0", 0.0)
            if a > cur + 0.5:
                pieces.append((cur, a, 0.0, height))
            if z0 + o["h"] < height - 0.5:
                pieces.append((a, b, z0 + o["h"], height))
            if z0 > 0.5:
                pieces.append((a, b, 0.0, z0))
            cur = b
            if wall == "back":
                anchors[o["name"]] = (pt(0.0, o["pos"], z0), yaw + 180.0)
            elif wall == "front":
                anchors[o["name"]] = (pt(length, o["pos"], z0), yaw)
            elif wall == "left":
                anchors[o["name"]] = (pt(o["pos"], -width / 2.0, z0), yaw - 90.0)
            else:
                anchors[o["name"]] = (pt(o["pos"], width / 2.0, z0), yaw + 90.0)
        if cur < span[1] - 0.5:
            pieces.append((cur, span[1], 0.0, height))
        for k, (a, b, z0, z1) in enumerate(pieces):
            m = (a + b) / 2.0
            ln = b - a
            zc = (z0 + z1) / 2.0
            if wall == "back":
                c, size = pt(-T / 2.0, m, zc), (T, ln, z1 - z0)
            elif wall == "front":
                c, size = pt(length + T / 2.0, m, zc), (T, ln, z1 - z0)
            elif wall == "left":
                c, size = pt(m, -width / 2.0 - T / 2.0, zc), (ln, T, z1 - z0)
            else:
                c, size = pt(m, width / 2.0 + T / 2.0, zc), (ln, T, z1 - z0)
            box("%s_mur_%s%d" % (name, wall, k), c, size, yaw=yaw, folder=folder)
    # echantillons
    lx = 50.0
    while lx < length:
        ly = -width / 2.0 + 50.0
        while ly < width / 2.0:
            q = pt(lx, ly)
            samples.append((name, q[0], q[1], 25.0, e[2] - T, e[2] + height + T, 1e9, -1))
            ly += 100.0
        lx += 100.0
    if lights:
        nx = max(1, int(round(length / 1300.0)))
        ny = max(1, int(round(width / 1300.0)))
        for ix in range(nx):
            for iy in range(ny):
                light(pt(length * (ix + 0.5) / nx, -width / 2.0 + width * (iy + 0.5) / ny, min(height - 70.0, 450.0)), radius=1900.0, lumens=1.3)
    anchors["_pt"] = pt
    anchors["_center"] = pt(length / 2.0, 0.0)
    return anchors


def op(name, wall, pos, w=W_G, h=H_G, z0=0.0):
    return dict(name=name, wall=wall, pos=pos, w=w, h=h, z0=z0)


def run_from(anchor):
    return Turtle(anchor[0], anchor[1])


def walk(pts, labels=None):
    """Ajoute des points au chemin principal. labels : {indice: nom du passage}."""
    for i, p in enumerate(pts):
        lab = (labels or {}).get(i, "")
        if main_path and math.dist(main_path[-1][:3], p) < 5.0:
            if lab:
                main_path[-1][3] = lab
            continue
        main_path.append([p[0], p[1], p[2], lab])


def connect(a, b, stub=STUB, flat=120.0):
    """Ligne brisee entre deux ancres (sortie de a, entree dans b), plate aux coudes."""
    pa, ya = a
    pb, yb_out = b                      # yb_out : normale sortante du mur de b
    da = fwd(ya)
    db = fwd(yb_out)
    a1 = (pa[0] + da[0] * stub, pa[1] + da[1] * stub, pa[2])
    b1 = (pb[0] + db[0] * stub, pb[1] + db[1] * stub, pb[2])
    cx, cy = b1[0] - a1[0], b1[1] - a1[1]
    cl = math.hypot(cx, cy)
    cx, cy = cx / cl, cy / cl
    a2 = (a1[0] + cx * flat, a1[1] + cy * flat, pa[2])
    b2 = (b1[0] - cx * flat, b1[1] - cy * flat, pb[2])
    return [pa, a1, a2, b2, b1, pb]


# =======================================================================================
# PLAN DE G1
# =======================================================================================

# --- Exterieur : berge au pied de la falaise ---
box("Berge_sol", (-2000.0, 0.0, -50.0), (4000.0, 6000.0, 100.0), folder="Exterieur")
for sd in (1, -1):
    box("Falaise_%s" % ("d" if sd > 0 else "g"), (50.0, sd * 1650.0, 600.0), (100.0, 2700.0, 1400.0), folder="Exterieur")
box("Falaise_linteau", (50.0, 0.0, 875.0), (100.0, 600.0, 850.0), folder="Exterieur")

# 1. Porche (20 m) : gueule de 4 m pour la barricade, salle eclairee par le jour, seuil au fond.
neck = Turtle((0.0, 0.0, 0.0), 0.0).f(400.0)
corridor("Gueule", neck.pts, 400.0, 350.0, "01_Porche", lights=False)
porch = room("Porche", neck.p, 0.0, 2000.0, 1200.0, 600.0, [op("in", "back", 0.0, 400.0, 350.0), op("out", "front", 200.0)], "01_Porche", lights=False)
link("Gueule", "Porche")
walk([(-900.0, 0.0, 0.0), (0.0, 0.0, 0.0), neck.p], {1: "Entrée (gueule du porche)"})
label("G1 · GROTTE DE LA BERGE\nPorche : jour, ancien camp (butin C)", porch["_pt"](700.0, 0.0, 330.0), 180.0, 44.0)
barricade("G1_Barricade_berge", (200.0, 0.0, 0.0), 0.0, 400.0, 350.0)
threshold("G1_Seuil_berge", porch["out"][0], porch["out"][1], W_G, H_G)
label("Emplacement de barricade (4 m)", (430.0, 0.0, 300.0), 0.0, 26.0)
label("SEUIL\nles mutants ne le franchissent pas avant 15 h", porch["_pt"](1900.0, 200.0, 380.0), 180.0, 30.0)

# 2. Galerie d'entree (80 m, pente douce), un coude casse la vue.
g = run_from(porch["out"]).leg(3700.0, -400.0).t(-30.0).leg(3700.0, -400.0)
corridor("Galerie_entree", g.pts, W_G, H_G, "02_Galerie_entree")
link("Porche", "Galerie_entree")
walk(g.pts, {0: "Seuil"})
label("GALERIE D'ENTRÉE (80 m)\nchauves-souris : elles se taisent, puis s'envolent", add3(g.pts[1], (0.0, 0.0, 250.0)), 180.0, 30.0)

# 3. Premiere fourche : a gauche le boyau de la voix (cul-de-sac), a droite le chemin (craie).
fork = room("Fourche", g.p, g.yaw, 600.0, 600.0, 350.0, [op("in", "back", 0.0), op("main", "right", 300.0), op("boyau", "left", 300.0, W_B, H_B)], "03_Fourche")
link("Galerie_entree", "Fourche")
label("PREMIÈRE FOURCHE\nà gauche : une voix connue dit « par ici » (boyau)\nà droite : marques de craie, le bon chemin", fork["_pt"](560.0, 0.0, 240.0), g.yaw + 180.0, 24.0)
b1 = run_from(fork["boyau"]).f(2500.0)
corridor("Boyau_voix", b1.pts, W_B, H_B, "03_Fourche", light_step=800.0)
link("Fourche", "Boyau_voix")
cds = room("Cul_de_sac", b1.p, b1.yaw, 600.0, 600.0, 250.0, [op("in", "back", 0.0, W_B, H_B)], "03_Fourche")
link("Boyau_voix", "Cul_de_sac")
label("CUL-DE-SAC\nun Greffé de dos refait ses gestes\nbutin C à ses pieds", cds["_pt"](560.0, 0.0, 170.0), b1.yaw + 180.0, 22.0)

c1 = run_from(fork["main"]).leg(2700.0, -100.0)
corridor("Liaison_campement", c1.pts, W_G, H_G, "03_Fourche")
link("Fourche", "Liaison_campement")
walk(c1.pts, {0: "Fourche", 3: "Salle du campement"})

# 4. Salle du campement (25 m) : trois Greffes au repos, deux niches.
camp = room("Campement", c1.p, c1.yaw, 2500.0, 2000.0, 600.0,
            [op("in", "back", 0.0), op("out", "right", 2000.0), op("niche1", "left", 800.0, 200.0, 220.0), op("niche2", "left", 1700.0, 200.0, 220.0)], "04_Campement")
link("Liaison_campement", "Campement")
label("SALLE DU CAMPEMENT (25 m)\n3 Greffés au repos, lampes visibles de loin\n2 niches facultatives, on peut aussi se battre\nbutin C sur des caisses", camp["_pt"](300.0, 0.0, 330.0), c1.yaw + 180.0, 32.0)
for k in ("niche1", "niche2"):
    nt = run_from(camp[k]).f(200.0)
    corridor("Campement_" + k, nt.pts, 200.0, 220.0, "04_Campement", cap_end=True, lights=False)
    link("Campement", "Campement_" + k)
    label("Niche", add3(nt.pts[0], (0.0, 0.0, 240.0)), nt.yaw + 180.0, 22.0)
for k, (lx, ly) in enumerate(((1100.0, 250.0), (1400.0, -150.0), (1650.0, 300.0))):
    box("Greffe_repere%d" % k, camp["_pt"](lx, ly, 90.0), (45.0, 45.0, 180.0), yaw=c1.yaw, mat="verrou", folder="04_Campement")

c2 = run_from(camp["out"]).leg(2200.0, -50.0)
corridor("Liaison_lianes1", c2.pts, W_G, H_G, "04_Campement")
link("Campement", "Liaison_lianes1")
walk(c2.pts, {0: "Salle du campement (sortie)"})

# 5. Salle des lianes 1 : premier point de passage.
l1 = room("Lianes1", c2.p, c2.yaw, 1300.0, 1300.0, 500.0, [op("in", "back", 0.0), op("out", "front", 0.0)], "05_Lianes1")
link("Liaison_lianes1", "Lianes1")
label("SALLE DES LIANES 1\npoint de passage (vers 10 min)", l1["_pt"](250.0, 0.0, 300.0), c2.yaw + 180.0, 32.0)
walk([l1["_center"]], {0: "Salle des lianes 1"})
actors.append(dict(kind="checkpoint", name="G1_PointDePassage_1", loc=list(add3(l1["_center"], (0.0, 0.0, 100.0))), yaw=c2.yaw))

# 6. Galerie du ruisseau (120 m) : eau aux chevilles ; a mi-chemin, le siphon part a gauche (verrou plongee).
s1 = run_from(l1["out"]).leg(3700.0, -80.0).t(-30.0).leg(1400.0, -40.0)
corridor("Ruisseau_a", s1.pts, W_G, H_G, "06_Ruisseau", floor_mat="eau")
link("Lianes1", "Ruisseau_a")
walk(s1.pts)
label("GALERIE DU RUISSEAU (120 m)\nde l'eau aux chevilles, qui fait du bruit", add3(s1.pts[1], (0.0, 0.0, 250.0)), c2.yaw + 180.0, 30.0)
sj = room("Siphon_carrefour", s1.p, s1.yaw, 600.0, 500.0, H_G, [op("in", "back", 0.0), op("out", "front", 0.0), op("siphon", "left", 300.0, 300.0, 280.0)], "06_Ruisseau", floor_mat="eau")
link("Ruisseau_a", "Siphon_carrefour")
s2 = run_from(sj["out"]).leg(1400.0, -40.0).t(30.0).leg(3700.0, -90.0)
corridor("Ruisseau_b", s2.pts, W_G, H_G, "06_Ruisseau", floor_mat="eau")
link("Siphon_carrefour", "Ruisseau_b")
walk(s2.pts, {0: "Siphon (mi-ruisseau)"})
label("Petite frayeur :\nun Pendu tombe derrière le dernier de la file", add3(s2.pts[4], (0.0, 0.0, 250.0)), s2.yaw + 180.0, 26.0)
# le siphon et la salle noyee
sp = run_from(sj["siphon"]).leg(600.0, -200.0).f(1800.0)
corridor("Siphon", sp.pts, 300.0, 280.0, "06_Ruisseau", floor_mat="eau", light_step=900.0)
link("Siphon_carrefour", "Siphon")
noy = room("Salle_noyee", sp.p, sp.yaw, 800.0, 800.0, 300.0, [op("in", "back", 0.0, 300.0, 280.0)], "06_Ruisseau", floor_mat="eau")
link("Siphon", "Salle_noyee")
gp = sj["siphon"]
# G1 est la premiere grotte : aucun verrou (demande de Hugo, 5 dec. 2026).
# gate("G1_Verrou_plongee", (gp[0][0] + fwd(gp[1])[0] * 130.0, gp[0][1] + fwd(gp[1])[1] * 130.0, gp[0][2] + 140.0), (60.0, 300.0, 280.0), gp[1], "DIVE")
label("SIPHON (passage libre)\nsiphon noyé (18 m) puis salle noyée\ncaisse étanche : butin B", sj["_pt"](300.0, 150.0, 250.0), gp[1] + 180.0, 24.0, (255, 140, 40))
label("SALLE NOYÉE\ncaisse étanche : butin B", noy["_pt"](700.0, 0.0, 200.0), sp.yaw + 180.0, 24.0)

# 7. Salle du code (20 m) : le nombre peint sur la paroi du fond, butin A.
code = room("Salle_code", s2.p, s2.yaw, 2000.0, 1600.0, 600.0, [op("in", "back", 0.0), op("out", "right", 1500.0)], "07_Salle_code", roof_hole=(640.0, 1160.0, -340.0, 180.0))
link("Ruisseau_b", "Salle_code")
label("SALLE DU CODE (20 m)\nle code ne se lit qu'éclairé en face\ncroquis du bunker 1, lampe frontale (butin A)\ngrosse frayeur : trois lampes s'allument derrière", code["_pt"](300.0, 0.0, 330.0), s2.yaw + 180.0, 30.0)
label("22171515", code["_pt"](1990.0, 0.0, 300.0), s2.yaw + 180.0, 150.0, (255, 255, 255))
label("Arrivée du raccourci\n(corde du puits, depuis le mur fragile)", code["_pt"](900.0, -80.0, 420.0), s2.yaw + 180.0, 22.0, (255, 140, 40))
walk([s2.p], {0: "Salle du code"})

c3 = run_from(code["out"]).f(800.0)
corridor("Liaison_lianes2", c3.pts, W_G, H_G, "07_Salle_code")
link("Salle_code", "Liaison_lianes2")
walk(c3.pts)

# 8. Salle des lianes 2 : second point de passage, dans une alcove juste apres la salle du code.
l2 = room("Lianes2", c3.p, c3.yaw, 1200.0, 1200.0, 500.0, [op("in", "back", 0.0), op("out", "right", 600.0)], "08_Lianes2")
link("Liaison_lianes2", "Lianes2")
label("SALLE DES LIANES 2\npoint de passage (vers 20 min)", l2["_pt"](250.0, 0.0, 300.0), c3.yaw + 180.0, 32.0)
walk([l2["_center"]], {0: "Salle des lianes 2"})
actors.append(dict(kind="checkpoint", name="G1_PointDePassage_2", loc=list(add3(l2["_center"], (0.0, 0.0, 100.0))), yaw=c3.yaw + 90.0))

# 9. La remontee (pente forte) : paliers, deux boyaux, le puits (piolet), le mur fragile (pioche).
PENTE = 16.0
LAND = dict(length=500.0, width=500.0, height=H_G)


def landing(name, t, extra, **kw):
    r = room(name, t.p, t.yaw, kw.get("length", LAND["length"]), kw.get("width", LAND["width"]), kw.get("height", LAND["height"]),
             [op("in", "back", 0.0), op("out", "front", 0.0)] + extra, "09_Remontee")
    return r


ra = run_from(l2["out"]).climb(2400.0, PENTE)
corridor("Remontee_a", ra.pts, W_G, H_G, "09_Remontee")
link("Lianes2", "Remontee_a")
walk(ra.pts)
label("LA REMONTÉE (pente forte)\nfuite vers la sortie haute, poursuivi", add3(ra.pts[1], (0.0, 0.0, 250.0)), ra.yaw + 180.0, 30.0)
la = landing("Palier_A", ra, [op("boyau", "right", 250.0, W_B, H_B)])
link("Remontee_a", "Palier_A")
rb = run_from(la["out"]).climb(900.0, PENTE).t(90.0).climb(600.0, PENTE)
corridor("Remontee_b", rb.pts, W_G, H_G, "09_Remontee")
link("Palier_A", "Remontee_b")
walk(rb.pts, {0: "Palier A (premier boyau)"})
lb = landing("Palier_B", rb, [op("boyau", "right", 250.0, W_B, H_B)])
link("Remontee_b", "Palier_B")
by2 = connect(la["boyau"], lb["boyau"])
corridor("Boyau_remontee_1", by2, W_B, H_B, "09_Remontee", light_step=700.0)
link("Palier_A", "Boyau_remontee_1")
link("Palier_B", "Boyau_remontee_1")
label("Boyau (accroupi)\nsème les poursuivants", la["_pt"](250.0, 200.0, 200.0), ra.yaw - 90.0, 20.0)

# la remontee repasse au-dessus de la salle du code : mur fragile (pioche) et puits du raccourci
rc = run_from(lb["out"]).climb(500.0, PENTE).t(90.0).climb(2400.0, PENTE).f(1875.0)
corridor("Remontee_c", rc.pts, W_G, H_G, "09_Remontee")
link("Palier_B", "Remontee_c")
walk(rc.pts)
lf = landing("Palier_F", rc, [op("mur", "right", 250.0, 300.0, 280.0)])
link("Remontee_c", "Palier_F")
gm = lf["mur"]
# gate("G1_Verrou_pioche", (gm[0][0] + fwd(gm[1])[0] * 50.0, gm[0][1] + fwd(gm[1])[1] * 50.0, gm[0][2] + 140.0), (100.0, 300.0, 280.0), gm[1] + 180.0, "PICKAXE")
rs = run_from(gm).f(300.0)
corridor("Raccourci_amorce", rs.pts, 300.0, 280.0, "09_Remontee", light_step=600.0)
link("Palier_F", "Raccourci_amorce")
CODE_TOP = s2.p[2] + 600.0 + T
shaft_h = rs.p[2] + 280.0 - CODE_TOP
rsh = room("Puits_raccourci", (rs.p[0], rs.p[1], CODE_TOP), rs.yaw, 500.0, 500.0, shaft_h, [op("in", "back", 0.0, 300.0, 280.0, rs.p[2] - CODE_TOP)], "09_Remontee", floor=False)
link("Raccourci_amorce", "Puits_raccourci")
link("Puits_raccourci", "Salle_code")
rope_top = rs.p[2] + 250.0
rope_bot = s2.p[2] + 60.0
actors.append(dict(kind="rope", name="G1_Corde_raccourci", loc=[round(v, 1) for v in rsh["_pt"](250.0, 0.0, (rope_top + rope_bot) / 2.0 - CODE_TOP)], yaw=round(rs.yaw, 3), length=rope_top - rope_bot, half_width=240.0))
for k_ in range(3):
    light(rsh["_pt"](250.0, 0.0, shaft_h * (k_ + 0.5) / 3.0), lumens=1.0, radius=1500.0)
stats["puits_raccourci_m"] = round((rs.p[2] - s2.p[2]) / 100.0, 1)
stats["puits_raccourci_dans_salle_code"] = [round(v) for v in (lambda q: ((q[0] - s2.p[0]) * fwd(s2.yaw)[0] + (q[1] - s2.p[1]) * fwd(s2.yaw)[1], (q[0] - s2.p[0]) * rgt(s2.yaw)[0] + (q[1] - s2.p[1]) * rgt(s2.yaw)[1]))(rsh["_center"])]
label("RACCOURCI (passage libre)\nraccourci : puits et corde vers la salle du code, filon de minerai", lf["_pt"](250.0, -220.0, 250.0), rc.yaw + 90.0, 22.0, (255, 140, 40))
label("PUITS DU RACCOURCI\ncorde à descendre (à coder)", add3(rs.pts[0], (0.0, 0.0, 300.0)), rs.yaw + 180.0, 20.0, (255, 140, 40))

rc2 = run_from(lf["out"]).climb(900.0, PENTE)
corridor("Remontee_c2", rc2.pts, W_G, H_G, "09_Remontee")
link("Palier_F", "Remontee_c2")
walk(rc2.pts, {0: "Mur fragile (verrou pioche)"})
# le puits : palier haut de 12 m + corniche, paroi de calcite
SHAFT_H = 1200.0 + 300.0
pu = room("Puits", rc2.p, rc2.yaw, 600.0, 600.0, SHAFT_H, [op("in", "back", 0.0), op("out", "front", 0.0)], "09_Remontee")
link("Remontee_c2", "Puits")
box("Puits_corniche", pu["_pt"](300.0, -175.0, 1200.0 - 15.0), (600.0, 250.0, 30.0), yaw=rc2.yaw, mat="calcite", folder="09_Remontee")
box("Puits_calcite", pu["_pt"](300.0, -300.0 + 6.0, 600.0), (420.0, 12.0, 1200.0), yaw=rc2.yaw, mat="calcite", folder="Verrous")
label("VERROU PIOLET\npuits de 12 m, paroi de calcite\ncorniche : munitions rares, Graine-mémoire", pu["_pt"](300.0, -280.0, 240.0), rc2.yaw + 90.0, 22.0, (255, 140, 40))
light(pu["_pt"](300.0, 0.0, 1100.0), lumens=1.3, radius=1900.0)

rd = run_from(pu["out"]).climb(900.0, PENTE).t(30.0).climb(1200.0, PENTE)
corridor("Remontee_d", rd.pts, W_G, H_G, "09_Remontee")
link("Puits", "Remontee_d")
walk(rd.pts, {0: "Puits (verrou piolet)"})
ld = landing("Palier_D", rd, [op("boyau", "left", 250.0, W_B, H_B)])
link("Remontee_d", "Palier_D")
re_ = run_from(ld["out"]).climb(900.0, PENTE).t(-60.0).climb(900.0, PENTE)
corridor("Remontee_e", re_.pts, W_G, H_G, "09_Remontee")
link("Palier_D", "Remontee_e")
walk(re_.pts, {0: "Palier D (second boyau)"})
le = landing("Palier_E", re_, [op("boyau", "left", 250.0, W_B, H_B)])
link("Remontee_e", "Palier_E")
by3 = connect(ld["boyau"], le["boyau"])
corridor("Boyau_remontee_2", by3, W_B, H_B, "09_Remontee", light_step=700.0)
link("Palier_D", "Boyau_remontee_2")
link("Palier_E", "Boyau_remontee_2")
label("Boyau (accroupi)\nsème les poursuivants", ld["_pt"](250.0, -200.0, 200.0), rd.yaw + 90.0, 20.0)

rg = run_from(le["out"]).climb(800.0, PENTE).t(-30.0).f(1500.0)
corridor("Remontee_g", rg.pts, W_G, H_G, "09_Remontee")
link("Palier_E", "Remontee_g")
walk(rg.pts)

# 10. Sortie haute : seuil, terrasse au sommet de la falaise.
ex, exyaw = rg.p, rg.yaw
ef = fwd(exyaw)
box("Terrasse_sol", (ex[0] + ef[0] * 1500.0, ex[1] + ef[1] * 1500.0, ex[2] - 50.0), (3000.0, 3000.0, 100.0), yaw=exyaw, folder="Exterieur")
for sd in (1, -1):
    r_ = rgt(exyaw)
    box("Terrasse_paroi_%s" % ("d" if sd > 0 else "g"), (ex[0] + ef[0] * 50.0 + r_[0] * sd * 925.0, ex[1] + ef[1] * 50.0 + r_[1] * sd * 925.0, ex[2] + 400.0),
        (100.0, 1300.0, 1000.0), yaw=exyaw, folder="Exterieur")
box("Terrasse_linteau", (ex[0] + ef[0] * 50.0, ex[1] + ef[1] * 50.0, ex[2] + H_G + 290.0), (100.0, 550.0, 580.0), yaw=exyaw, folder="Exterieur")
threshold("G1_Seuil_haut", (ex[0] - ef[0] * 300.0, ex[1] - ef[1] * 300.0, ex[2]), exyaw, W_G, H_G)
barricade("G1_Barricade_haute", (ex[0] - ef[0] * 120.0, ex[1] - ef[1] * 120.0, ex[2]), exyaw, W_G, H_G)
label("SORTIE HAUTE\nseuil : les mutants s'arrêtent net\net regardent le groupe partir", (ex[0] - ef[0] * 500.0, ex[1] - ef[1] * 500.0, ex[2] + 250.0), exyaw + 180.0, 30.0)
walk([ex, (ex[0] + ef[0] * 900.0, ex[1] + ef[1] * 900.0, ex[2])], {0: "Sortie haute (seuil)", 1: "Terrasse"})

# =======================================================================================
# Zones de grotte, depart, navigation, parcours
# =======================================================================================
xs = [q_[1] for q_ in samples]
ys = [q_[2] for q_ in samples]
zlo = min(q_[4] for q_ in samples)
zhi = max(q_[5] for q_ in samples)
stats["emprise"] = [min(xs), max(xs), min(ys), max(ys), zlo, zhi]


zones = []


def zone(name, c, size, yaw=0.0):
    zones.append((c, size, yaw))
    actors.append(dict(kind="zone", name=name, loc=[round(v, 1) for v in c], yaw=round(yaw, 3),
                       scale=[size[0] / 2000.0, size[1] / 2000.0, size[2] / 800.0]))


def in_zone(q):
    for c, size, yaw in zones:
        dx, dy = q[0] - c[0], q[1] - c[1]
        f_, r_ = fwd(yaw), rgt(yaw)
        if abs(dx * f_[0] + dy * f_[1]) <= size[0] / 2.0 and abs(dx * r_[0] + dy * r_[1]) <= size[1] / 2.0 and abs(q[2] - c[2]) <= size[2] / 2.0:
            return True
    return False


BERGE = (-4000.0, 0.0, -3000.0, 3000.0)            # exterieur devant le porche
ZG = 2000.0
cells = {}
for q_ in samples:
    if q_[0] == "Gueule" and q_[1] < 150.0:
        continue
    for dx_ in (-250.0, 0.0, 250.0):
        for dy_ in (-250.0, 0.0, 250.0):
            cells.setdefault((int((q_[1] + dx_) // ZG), int((q_[2] + dy_) // ZG)), []).append(q_)


def outside(x, y, z):
    if BERGE[0] <= x <= -5.0 and BERGE[2] <= y <= BERGE[3] and z > -150.0:
        return True
    return (x - ex[0]) * ef[0] + (y - ex[1]) * ef[1] > -20.0 and z > ex[2] - 150.0 and math.hypot(x - ex[0], y - ex[1]) < 4500.0


for (cx_, cy_), qs in sorted(cells.items()):
    z0, z1 = min(q_[4] for q_ in qs) - 50.0, max(q_[5] for q_ in qs) + 50.0
    x0, x1, y0, y1 = cx_ * ZG, (cx_ + 1) * ZG, cy_ * ZG, (cy_ + 1) * ZG
    # on rogne la case si elle deborde sur un exterieur
    bad = [(x, y) for x in (x0 + 10, (x0 + x1) / 2, x1 - 10) for y in (y0 + 10, (y0 + y1) / 2, y1 - 10) if outside(x, y, z1 - 60.0) or outside(x, y, max(z0 + 60.0, ex[2] - 100.0) if z1 > ex[2] else z0 + 60.0)]
    if bad:
        # case de bord : petites boites autour de chaque echantillon
        for sx_ in range(4):
            for sy_ in range(4):
                xa, ya = x0 + sx_ * ZG / 4.0, y0 + sy_ * ZG / 4.0
                sub = [q_ for q_ in qs if xa - 250.0 <= q_[1] <= xa + ZG / 4.0 + 250.0 and ya - 250.0 <= q_[2] <= ya + ZG / 4.0 + 250.0]
                if not sub:
                    continue
                za, zb = min(q_[4] for q_ in sub) - 50.0, max(q_[5] for q_ in sub) + 50.0
                if any(outside(x, y, zb - 60.0) for x in (xa + 5, xa + ZG / 8.0, xa + ZG / 4.0 - 5) for y in (ya + 5, ya + ZG / 8.0, ya + ZG / 4.0 - 5)):
                    continue
                zone("G1_ZoneGrotte_%d_%d_%d%d" % (cx_, cy_, sx_, sy_), (xa + ZG / 8.0, ya + ZG / 8.0, (za + zb) / 2.0), (ZG / 4.0, ZG / 4.0, zb - za))
    else:
        zone("G1_ZoneGrotte_%d_%d" % (cx_, cy_), ((x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0), (ZG, ZG, z1 - z0))
miss = {}
for q_ in samples:
    if q_[0] == "Gueule" and q_[1] < 150.0:
        continue
    if not in_zone((q_[1], q_[2], q_[4] + T + 100.0)):
        miss[q_[0]] = miss.get(q_[0], 0) + 1
stats["hors_zone"] = miss
leak = 0
for ix in range(-3900, 0, 150):
    for iy in range(-2900, 2901, 150):
        leak += in_zone((ix, iy, 100.0))
r2 = rgt(exyaw)
for d_ in range(50, 2900, 150):
    for l_ in range(-1400, 1401, 150):
        leak += in_zone((ex[0] + ef[0] * d_ + r2[0] * l_, ex[1] + ef[1] * d_ + r2[1] * l_, ex[2] + 100.0))
stats["exterieur_dans_zone"] = leak

stats["sortie"] = [ex[0], ex[1], ex[2], exyaw]
actors.append(dict(kind="start", loc=[-1200.0, 0.0, 110.0], yaw=0.0))
# Retour vers la jungle : au bout de la berge, on arrive devant, tourne vers la grotte.
actors.append(dict(kind="portal", name="G1_Passage_jungle", loc=[-2900.0, 0.0, 135.0], yaw=180.0, target="/Game/Maps/L_Jungle", portal="G1"))
actors.append(dict(kind="nav", loc=[(min(xs) + max(xs)) / 2.0, (min(ys) + max(ys)) / 2.0, (zlo + zhi) / 2.0],
                   scale=[(max(xs) - min(xs) + 3000.0) / 200.0, (max(ys) - min(ys) + 3000.0) / 200.0, (zhi - zlo + 600.0) / 200.0]))

total = 0.0
for i in range(1, len(main_path)):
    total += math.dist(main_path[i - 1][:3], main_path[i][:3])
stats["chemin_principal_m"] = round(total / 100.0, 1)
def side_path(tag, pts, labels):
    for i_, q in enumerate(pts):
        actors.append(dict(kind="wp", tag=tag, order="%03d" % (i_ * 10), label=labels.get(i_, ""), loc=[round(q[0], 1), round(q[1], 1), round(q[2] + 20.0, 1)]))


side_path("Boyau1", [fork["_center"]] + b1.pts + [cds["_center"]], {1: "Entrée du boyau de la voix", 2: "Bout du boyau", 3: "Cul-de-sac"})
stats["boyau2_pente_deg"] = round(math.degrees(math.atan2(by2[3][2] - by2[2][2], math.hypot(by2[3][0] - by2[2][0], by2[3][1] - by2[2][1]))), 1)
side_path("Boyau2", [la["_center"]] + by2 + [lb["_center"]], {1: "Entrée du boyau de la remontée", 6: "Sortie du boyau", 7: "Palier B"})
side_path("Raccourci", [lf["_center"], add3(gm[0], (-fwd(gm[1])[0] * 80.0, -fwd(gm[1])[1] * 80.0, 0.0))], {1: "Devant le mur fragile"})
side_path("Corde", [lf["_center"], add3(gm[0], (-fwd(gm[1])[0] * 80.0, -fwd(gm[1])[1] * 80.0, 0.0)), rs.p, (rsh["_center"][0], rsh["_center"][1], rs.p[2]), (rsh["_center"][0] + 1.0, rsh["_center"][1], s2.p[2])], {2: "Bord du puits", 4: "Pied de la corde (salle du code)"})
for i, p in enumerate(main_path):
    actors.append(dict(kind="wp", order="%03d" % (i * 10), label=p[3], loc=[round(p[0], 1), round(p[1], 1), round(p[2] + 20.0, 1)]))

# --- Controle des croisements entre elements non voisins ---
# Croisement = l'interieur de l'un mord sur l'interieur ou les parois de l'autre.
length_of = {k: v for k, v in stats.items() if isinstance(v, float)}
neigh = {}
for a_, b_ in links:
    neigh.setdefault(a_, set()).add(b_)
cell = 500.0
grid = {}
for idx, sm in enumerate(samples):
    grid.setdefault((int(sm[1] // cell), int(sm[2] // cell)), []).append(idx)


def end_dist(sm):
    if sm[0] not in length_of or sm[6] > 1e8:
        return 1e9
    return min(sm[6], length_of[sm[0]] - sm[6])


clash = {}
for idx, sm in enumerate(samples):
    cx, cy = int(sm[1] // cell), int(sm[2] // cell)
    for gx in (cx - 1, cx, cx + 1):
        for gy in (cy - 1, cy, cy + 1):
            for j in grid.get((gx, gy), ()):
                o = samples[j]
                if o[0] <= sm[0] or (sm[0], o[0]) in links:
                    continue
                if neigh.get(sm[0], set()) & neigh.get(o[0], set()):
                    if end_dist(sm) < 450.0 or end_dist(o) < 450.0:
                        continue
                d_ = math.hypot(sm[1] - o[1], sm[2] - o[2])
                if d_ < sm[3] + o[3] + T and sm[4] < o[5] and o[4] < sm[5]:
                    key = (sm[0], o[0])
                    c_ = clash.setdefault(key, [0, 1e9])
                    c_[0] += 1
                    c_[1] = min(c_[1], d_ - sm[3] - o[3])
stats["croisements"] = {"%s x %s" % k_: "%d points, paroi la plus fine %.0f cm" % (v_[0], v_[1]) for k_, v_ in clash.items()}
stats["acteurs"] = {}
for a in actors:
    stats["acteurs"][a["kind"]] = stats["acteurs"].get(a["kind"], 0) + 1

out = sys.argv[1] if len(sys.argv) > 1 else "g1_data.json"
json.dump(dict(actors=actors, stats=stats, path=main_path, samples=[[q_[0], round(q_[1]), round(q_[2]), round(q_[3]), round(q_[4]), round(q_[5])] for q_ in samples[::2]]),
          open(out, "w", encoding="utf-8"), ensure_ascii=True)
print(json.dumps({k: v for k, v in stats.items() if k not in ("acteurs",)}, ensure_ascii=False, indent=1))
print(stats["acteurs"])
print("points du parcours :")
for p in main_path:
    if p[3]:
        print("  %-34s x=%7.0f y=%7.0f z=%6.0f" % (p[3], p[0], p[1], p[2]))
