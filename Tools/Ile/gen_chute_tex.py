"""Texture des filets d'eau de la chute (9 dec.) : bruit etire dans le sens de la chute, raccordable sur ses quatre bords.
  R : gros filets (paquets d'eau), G : filets fins, B : ecume en paquets (voiles sur les gradins, pied de la chute).
Ecrit depart_chute_filets.png (512 x 1024), importe par cirque_depart.py."""
import os
import numpy as np
from PIL import Image

D = os.path.dirname(os.path.abspath(__file__))
W, H = 512, 1024


def bruit(seed, lx, ly, oct_=3):
    """Bruit periodique : spectre gaussien anisotrope (longueurs de correlation lx, ly en pixels), plusieurs octaves."""
    rng = np.random.default_rng(seed)
    fx = np.fft.fftfreq(W)[None, :]
    fy = np.fft.fftfreq(H)[:, None]
    out = np.zeros((H, W))
    for o in range(oct_):
        k = 2.0 ** o
        spec = np.exp(-0.5 * ((fx * lx / k * 2 * np.pi) ** 2 + (fy * ly / k * 2 * np.pi) ** 2))
        n = np.fft.ifft2(np.fft.fft2(rng.normal(size=(H, W))) * spec).real
        out += n / (n.std() + 1e-9) / k
    out = (out - out.mean()) / (out.std() + 1e-9)
    return out


def etale(n, lo, hi):
    return np.clip((n - lo) / (hi - lo), 0.0, 1.0)


gros = etale(bruit(1, 16.0, 240.0), -1.0, 1.2)
fins = etale(bruit(2, 5.0, 100.0), -0.9, 1.3)
# les filets se tordent un peu : decalage lateral lent le long de la chute
ecume = etale(bruit(3, 9.0, 22.0), -0.7, 1.3) * 0.7 + etale(bruit(4, 3.0, 7.0), -0.5, 1.5) * 0.3
img = np.stack([gros, fins, ecume], -1)
Image.fromarray((img * 255.0 + 0.5).astype(np.uint8)).save(os.path.join(D, "depart_chute_filets.png"))
print("filets : %d x %d, moyennes %.2f %.2f %.2f" % (W, H, gros.mean(), fins.mean(), ecume.mean()))
