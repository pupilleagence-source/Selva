# Croquis du bunker 1 (objet BunkerSketch, caisse A de la salle du code de G1).
# Feuille de carnet a petits carreaux, pliee en quatre, dessinee au crayon : le plateau, la sortie haute
# de la grotte, un sentier et l'emplacement du bunker 1, avec le code de la porte. Rien d'autre (pas de
# spoiler). Dessin original, fait ici ; sortie : T_G1_Croquis.png (2048 x 1448), importee par build_g1v2.py.
#   python croquis_bunker.py <dossier de sortie>
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H = 2048, 1448
rng = np.random.default_rng(22171515)


def font(size, bold=False):
    for name in (("segoeprb.ttf" if bold else "segoepr.ttf"), "Inkfree.ttf", "comic.ttf", "arial.ttf"):
        p = os.path.join("C:/Windows/Fonts", name)
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def paper():
    base = np.zeros((H, W, 3), np.float32)
    base[:] = (226, 219, 196)
    # grain et taches de vieillissement
    g = rng.random((H // 6, W // 6)).astype(np.float32)
    g = np.asarray(Image.fromarray((g * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), np.float32) / 255.0
    base *= (0.94 + 0.08 * g)[..., None]
    yy, xx = np.mgrid[0:H, 0:W]
    # bords jaunis
    edge = np.minimum.reduce([xx, yy, W - 1 - xx, H - 1 - yy]).astype(np.float32)
    base *= (0.86 + 0.14 * np.clip(edge / 160.0, 0, 1))[..., None]
    # rond de tasse, tres pale
    cx, cy, r = 1700, 1180, 140
    dist = np.hypot(xx - cx, yy - cy)
    ring = np.exp(-((dist - r) / 7.0) ** 2) * 0.05 + (dist < r) * 0.012
    base *= (1 - ring)[..., None]
    img = Image.fromarray(np.clip(base, 0, 255).astype(np.uint8), "RGB")
    d = ImageDraw.Draw(img, "RGBA")
    # petits carreaux bleus passes
    for x in range(40, W, 52):
        d.line([(x, 0), (x, H)], fill=(120, 150, 190, 38), width=2)
    for y in range(40, H, 52):
        d.line([(0, y), (W, y)], fill=(120, 150, 190, 38), width=2)
    # marge rouge
    d.line([(150, 0), (150, H)], fill=(190, 70, 70, 60), width=3)
    return img


def wobble(pts, amp=2.5, step=14):
    """Polyligne redecoupee et un peu tremblee (main levee)."""
    out = []
    for (x0, y0), (x1, y1) in zip(pts[:-1], pts[1:]):
        n = max(1, int(math.hypot(x1 - x0, y1 - y0) / step))
        for i in range(n):
            t = i / n
            out.append((x0 + (x1 - x0) * t + rng.normal(0, amp), y0 + (y1 - y0) * t + rng.normal(0, amp)))
    out.append(pts[-1])
    return out


def pencil(d, pts, width=4, passes=2, alpha=150):
    for _ in range(passes):
        d.line(wobble(pts), fill=(52, 50, 48, alpha), width=width, joint="curve")


def blob(cx, cy, r, n=48, rough=0.12, seed=0):
    rr = np.random.default_rng(seed)
    k = rr.uniform(0, 2 * math.pi, 3)
    pts = []
    for i in range(n + 1):
        a = 2 * math.pi * i / n
        f = 1 + rough * (math.sin(2 * a + k[0]) + 0.6 * math.sin(3 * a + k[1]) + 0.4 * math.sin(5 * a + k[2]))
        pts.append((cx + r[0] * f * math.cos(a), cy + r[1] * f * math.sin(a)))
    return pts


def text(d, xy, s, size, bold=False, angle=0.0, img=None, alpha=200):
    f = font(size, bold)
    if not angle:
        d.text(xy, s, font=f, fill=(45, 43, 42, alpha))
        return
    bb = d.textbbox((0, 0), s, font=f)
    layer = Image.new("RGBA", (bb[2] + 20, bb[3] + 20), (0, 0, 0, 0))
    ImageDraw.Draw(layer).text((10, 10), s, font=f, fill=(45, 43, 42, alpha))
    layer = layer.rotate(angle, expand=True, resample=Image.BICUBIC)
    img.alpha_composite(layer, (int(xy[0]), int(xy[1])))


def main(out_dir):
    img = paper().convert("RGBA")
    ink = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(ink)

    # titre
    text(d, (220, 70), "Plateau  -  bunker 1", 92, bold=True)
    pencil(d, [(220, 205), (1010, 198)], width=4)

    # bord du plateau (falaise) avec hachures vers l'exterieur
    rim = blob(1000, 780, (640, 430), n=64, rough=0.10, seed=3)
    pencil(d, rim, width=5, passes=3)
    cx, cy = 1000, 780
    for i in range(0, len(rim) - 1):
        if i % 2:
            continue
        x, y = rim[i]
        vx, vy = x - cx, y - cy
        L = math.hypot(vx, vy)
        pencil(d, [(x, y), (x + vx / L * 34, y + vy / L * 34)], width=3, passes=1, alpha=120)
    text(d, (1600, 300), "falaise", 46, img=ink, angle=-18)

    # bosquets (petits nuages griffonnes)
    for k, (bx, by, s) in enumerate([(650, 560, 70), (760, 640, 55), (1250, 1000, 75), (1380, 920, 50), (560, 930, 60), (1180, 520, 45)]):
        pencil(d, blob(bx, by, (s, s * 0.7), n=26, rough=0.25, seed=40 + k), width=3, passes=1, alpha=130)

    # sortie haute de la grotte (en bas a gauche du plateau)
    gx, gy = 610, 1060
    arch = [(gx - 55, gy + 25)] + [(gx + 55 * math.cos(a), gy + 25 - 60 * math.sin(a)) for a in np.linspace(math.pi, 0, 14)] + [(gx + 55, gy + 25)]
    pencil(d, arch, width=5, passes=2)
    d.polygon([(gx - 40, gy + 22), (gx + 40, gy + 22), (gx + 30, gy - 15), (gx - 30, gy - 15)], fill=(40, 38, 36, 110))
    text(d, (gx + 80, gy + 10), "sortie haute (grotte)", 42)

    # sentier en pointilles jusqu'au bunker
    bx, by = 1310, 660
    path = [(gx + 40, gy - 40), (720, 960), (860, 930), (960, 850), (1040, 820), (1150, 760), (bx - 70, by + 50)]
    fine = wobble(path, amp=1.5, step=10)
    for i in range(0, len(fine) - 1, 3):
        d.line([fine[i], fine[i + 1]], fill=(50, 48, 46, 170), width=5)
    text(d, (880, 965), "sentier", 40, img=ink, angle=12, alpha=170)

    # le bunker : carre ferme, croix, entree
    sq = [(bx - 70, by - 60), (bx + 70, by - 60), (bx + 70, by + 60), (bx - 70, by + 60), (bx - 70, by - 60)]
    pencil(d, sq, width=6, passes=3, alpha=180)
    pencil(d, [(bx - 70, by - 60), (bx + 70, by + 60)], width=5, passes=2)
    pencil(d, [(bx + 70, by - 60), (bx - 70, by + 60)], width=5, passes=2)
    d.rectangle([bx - 22, by + 54, bx + 22, by + 66], fill=(40, 38, 36, 160))   # porte
    text(d, (bx + 100, by - 95), "BUNKER 1", 70, bold=True)
    pencil(d, [(bx + 100, by - 10), (bx + 470, by - 16)], width=3, passes=1, alpha=120)
    text(d, (bx + 100, by + 10), "porte côté sud", 40)
    # entourage appuye
    pencil(d, blob(bx, by, (150, 125), n=40, rough=0.06, seed=9), width=3, passes=2, alpha=140)

    # nord
    nx, ny = 1800, 150
    pencil(d, [(nx, ny + 120), (nx, ny)], width=5, passes=2)
    pencil(d, [(nx - 25, ny + 40), (nx, ny), (nx + 25, ny + 40)], width=5, passes=2)
    text(d, (nx - 20, ny - 80), "N", 60, bold=True)

    # le code, encadre et souligne deux fois
    text(d, (230, 1300), "code :", 54)
    text(d, (430, 1262), "22171515", 100, bold=True)
    pencil(d, [(405, 1262), (1110, 1258), (1114, 1398), (409, 1402), (405, 1262)], width=4, passes=2)
    pencil(d, [(425, 1414), (1100, 1410)], width=3, passes=1)
    pencil(d, [(445, 1428), (1090, 1424)], width=3, passes=1)

    ink = ink.filter(ImageFilter.GaussianBlur(0.7))
    img.alpha_composite(ink)

    # pliures en quatre : un trait clair et une ombre de chaque cote
    over = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    od = ImageDraw.Draw(over)
    for i in range(-10, 11):
        a = int(26 * (1 - abs(i) / 10))
        col = (255, 255, 255, a) if i < 0 else (60, 50, 40, a)
        od.line([(W // 2 + i, 0), (W // 2 + i, H)], fill=col)
        od.line([(0, H // 2 + i), (W, H // 2 + i)], fill=col)
    img.alpha_composite(over)

    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, "T_G1_Croquis.png")
    img.convert("RGB").save(out)
    print("[G1] croquis du bunker : %s" % out)


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "out"))
