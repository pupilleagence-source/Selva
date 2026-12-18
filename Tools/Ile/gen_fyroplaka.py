"""Decoupe les rochers de la numerisation « Rocks on the beach of Fyroplaka » (Fab, 70 Water) hors de leur plaque de sable.
Sortie : fyroplaka_rochers.json (un maillage par rocher, cm, z = 0 au niveau du sable, centre sur son emprise).
  python -I Tools/Ile/gen_fyroplaka.py"""
import io
import json
import os
import struct

import numpy as np
from PIL import Image

SRC = r"C:\Users\huglg\Documents\Fab-sources\rocks_fyroplaka\rocks_on_the_beach_of_fyroplaka.glb"
D = os.path.dirname(os.path.abspath(__file__))
d = open(SRC, "rb").read()
l = struct.unpack("<I", d[12:16])[0]
j = json.loads(d[20:20 + l])
bin0 = 20 + l + 8
CT = {5126: ("f4", 4), 5125: ("u4", 4), 5123: ("u2", 2)}
NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}


def acc(i):
    a = j["accessors"][i]
    bv = j["bufferViews"][a["bufferView"]]
    dt, sz = CT[a["componentType"]]
    n = NC[a["type"]]
    off = bin0 + bv.get("byteOffset", 0) + a.get("byteOffset", 0)
    st = bv.get("byteStride", sz * n)
    raw = np.frombuffer(d, dtype=np.uint8, count=st * (a["count"] - 1) + sz * n, offset=off)
    if st == sz * n:
        return raw.view(dt).reshape(a["count"], n).astype(np.float64 if dt == "f4" else np.int64)
    out = np.lib.stride_tricks.as_strided(raw, (a["count"], sz * n), (st, 1))
    return np.ascontiguousarray(out).view(dt).reshape(a["count"], n).astype(np.float64 if dt == "f4" else np.int64)


bv = j["bufferViews"][j["images"][0]["bufferView"]]
img = np.asarray(Image.open(io.BytesIO(d[bin0 + bv.get("byteOffset", 0): bin0 + bv.get("byteOffset", 0) + bv["byteLength"]])).convert("RGB"), dtype=np.float64) / 255.0
H, W = img.shape[:2]
P, N, UV, F = [], [], [], []
base = 0
for m in j["meshes"]:
    pr = m["primitives"][0]
    p = acc(pr["attributes"]["POSITION"])
    P.append(p)
    N.append(acc(pr["attributes"]["NORMAL"]))
    UV.append(acc(pr["attributes"]["TEXCOORD_0"]))
    F.append(acc(pr["indices"]).reshape(-1, 3) + base)
    base += len(p)
P, N, UV, F = np.vstack(P), np.vstack(N), np.vstack(UV), np.vstack(F)
# glTF (y vers le haut, metres) -> Unreal (z vers le haut, cm)
# les sommets sont deja z vers le haut (le noeud racine les tourne pour glTF) ; Unreal = (x, -y, z) en cm
P = np.stack([P[:, 0], -P[:, 1], P[:, 2]], 1) * 100.0
N = np.stack([N[:, 0], -N[:, 1], N[:, 2]], 1)
F = F[:, [0, 2, 1]]
px = np.clip((UV[:, 0] % 1.0) * W, 0, W - 1).astype(int)
py = np.clip((UV[:, 1] % 1.0) * H, 0, H - 1).astype(int)
c = img[py, px]
sat = (c.max(1) - c.min(1)) / np.maximum(c.max(1), 1e-3)
# plan du sable : moindres carres sur les sommets peu colores, deux tours
sel = sat < np.percentile(sat, 55)
for _ in range(3):
    A = np.c_[P[sel, 0], P[sel, 1], np.ones(sel.sum())]
    co, *_ = np.linalg.lstsq(A, P[sel, 2], rcond=None)
    h = P[:, 2] - (co[0] * P[:, 0] + co[1] * P[:, 1] + co[2])
    sel = np.abs(h) < 2.5
print("sommets %d, triangles %d ; hauteur au-dessus du sable : max %.1f cm, 95 %% %.1f cm ; saturation mediane %.2f" % (len(P), len(F), h.max(), np.percentile(h, 95), np.median(sat)))
garde = (h > 3.0) | ((h > 1.2) & (sat > np.percentile(sat[sel], 97)))
fk = garde[F].all(1)
F2 = F[fk]
# composantes connexes par union-find sur les sommets
par = np.arange(len(P))


def find(x):
    while par[x] != x:
        par[x] = par[par[x]]
        x = par[x]
    return x


for a, b, e in F2:
    ra, rb, re_ = find(a), find(b), find(e)
    if ra != rb:
        par[rb] = ra
    re_ = find(e)
    ra = find(a)
    if re_ != ra:
        par[re_] = ra
# soudure des sommets confondus (coutures d'UV) : meme position -> meme composante
key = {}
for i in np.unique(F2):
    k = tuple(np.round(P[i], 2))
    if k in key:
        ra, rb = find(key[k]), find(i)
        if ra != rb:
            par[rb] = ra
    else:
        key[k] = i
comp = np.array([find(v) for v in F2[:, 0]])
out = []
for r in sorted(set(comp), key=lambda r_: -(comp == r_).sum()):
    f = F2[comp == r]
    if len(f) < 1500:
        continue
    vid = np.unique(f)
    re = {v: i for i, v in enumerate(vid)}
    p = P[vid].copy()
    cx, cy = (p[:, 0].min() + p[:, 0].max()) / 2, (p[:, 1].min() + p[:, 1].max()) / 2
    hh = h[vid]
    p[:, 0] -= cx
    p[:, 1] -= cy
    p[:, 2] = hh
    out.append({"v": np.round(p, 2).tolist(), "n": np.round(N[vid], 3).tolist(), "uv": np.round(UV[vid], 5).tolist(),
                "f": [[re[a], re[b], re[e]] for a, b, e in f],
                "taille": [round(float(p[:, 0].max() - p[:, 0].min()), 1), round(float(p[:, 1].max() - p[:, 1].min()), 1), round(float(hh.max()), 1)]})
    print("rocher %d : %d triangles, %s cm" % (len(out), len(f), out[-1]["taille"]))
json.dump(out, open(os.path.join(D, "fyroplaka_rochers.json"), "w"))
