# Selva - fabrique par synthese tous les sons PROVISOIRES du jeu (aucune source externe).
# Sortie : SourceAudio/Sons/<Groupe>/<Cle>_NN.wav (mono 16 bits) et Tools/Sons/manifest.json.
# Deterministe (graine tiree du nom de la cle) : relancer donne les memes fichiers.
#   python -I Tools/Sons/gen_sons.py            (tout)
#   python -I Tools/Sons/gen_sons.py Pas. Arbre  (seulement les cles qui commencent ainsi)
# Licence : creation originale du projet Selva (equivalent CC0), voir ASSETS.md.
import json
import os
import sys
import zlib

import numpy as np
from scipy import signal
from scipy.io import wavfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "SourceAudio", "Sons")
MANIFEST = os.path.join(os.path.dirname(__file__), "manifest.json")
SR = 44100
SR_AMB = 32000  # ambiances longues : frequence plus basse, fichiers plus legers

rng = np.random.default_rng(0)
sr = SR


# ---------------------------------------------------------------- outils DSP
def t_(dur):
    return np.arange(int(dur * sr)) / sr


def white(dur):
    return rng.standard_normal(int(dur * sr))


def pink(dur):
    n = int(dur * sr)
    x = rng.standard_normal(n)
    X = np.fft.rfft(x)
    f = np.arange(len(X)); f[0] = 1
    return np.fft.irfft(X / np.sqrt(f), n)


def brown(dur):
    x = np.cumsum(rng.standard_normal(int(dur * sr)))
    x = signal.sosfilt(signal.butter(1, 20, "hp", fs=sr, output="sos"), x)
    return x


def filt(x, kind, f, order=2):
    nyq = sr / 2 * 0.98
    if isinstance(f, (list, tuple)):
        f = [min(max(v, 10), nyq) for v in f]
        if f[0] >= f[1]:
            f[0] = f[1] * 0.7
    else:
        f = min(max(f, 10), nyq)
    return signal.sosfilt(signal.butter(order, f, kind, fs=sr, output="sos"), x)


def bp(x, lo, hi, order=2):
    return filt(x, "bandpass", [lo, hi], order)


def reson(x, f, q):
    """Resonateur (filtre passe-bande etroit)."""
    f = min(f, sr / 2 * 0.95)
    b, a = signal.iirpeak(f, q, fs=sr)
    return signal.lfilter(b, a, x)


def env_exp(dur, decay, attack=0.002):
    t = t_(dur)
    e = np.exp(-t / max(decay, 1e-4))
    na = max(1, int(attack * sr))
    e[:na] *= np.linspace(0, 1, na)
    return e


def env_ad(dur, a, d):
    n = int(dur * sr)
    e = np.zeros(n)
    na = max(1, int(a * sr)); nd = max(1, n - na)
    e[:na] = np.linspace(0, 1, na)
    e[na:] = np.linspace(1, 0, nd)[: n - na] ** 2
    return e


def fit(x, n):
    if len(x) >= n:
        return x[:n]
    return np.concatenate([x, np.zeros(n - len(x))])


def mix(*parts):
    n = max(len(p) for p in parts)
    return sum(fit(p, n) for p in parts)


def place(buf, x, at):
    i = int(at * sr)
    if i >= len(buf):
        return
    m = min(len(x), len(buf) - i)
    buf[i:i + m] += x[:m]


def sine(f, dur, phase=0.0):
    f = np.broadcast_to(np.asarray(f, dtype=float), (int(dur * sr),)) if np.ndim(f) else np.full(int(dur * sr), float(f))
    return np.sin(2 * np.pi * np.cumsum(f) / sr + phase)


def saw(f, dur):
    f = np.full(int(dur * sr), float(f)) if np.ndim(f) == 0 else np.asarray(f, dtype=float)
    ph = np.cumsum(f) / sr
    return 2 * (ph - np.floor(ph + 0.5))


def glide(f0, f1, dur, curve=1.0):
    t = np.linspace(0, 1, int(dur * sr)) ** curve
    return f0 * (f1 / f0) ** t


def modes(freqs, decays, dur, amps=None):
    out = np.zeros(int(dur * sr))
    for i, (f, d) in enumerate(zip(freqs, decays)):
        a = 1.0 if amps is None else amps[i]
        out += a * sine(f, dur, rng.uniform(0, 6.28)) * env_exp(dur, d, 0.0005)
    return out


def reverb(x, rt=1.2, wet=0.3, bright=4000):
    n = int(rt * sr)
    ir = rng.standard_normal(n) * np.exp(-6.9 * np.arange(n) / n)
    ir = filt(ir, "lowpass", bright)
    ir /= np.sqrt(np.sum(ir ** 2)) + 1e-9
    y = signal.fftconvolve(x, ir)[: len(x) + n]
    return fit(x, len(y)) * (1 - wet) + y * wet


def formant_voice(f0, dur, vowels, breath=0.15, jitter=0.02):
    """Voix grossiere : impulsions glottiques filtrees par 3 formants. vowels = liste de (F1,F2,F3) interpolee."""
    n = int(dur * sr)
    f0 = np.full(n, float(f0)) if np.ndim(f0) == 0 else fit(np.asarray(f0, float), n)
    f0 = f0 * (1 + jitter * filt(rng.standard_normal(n), "lowpass", 8))
    src = saw(f0, dur) + breath * rng.standard_normal(n)
    src = filt(src, "lowpass", 3500)
    segs = len(vowels)
    out = np.zeros(n)
    bounds = np.linspace(0, n, segs + 1).astype(int)
    for k in range(segs):
        seg = src[bounds[k]:bounds[k + 1]]
        if len(seg) == 0:
            continue
        y = sum(reson(seg, F, q) * g for F, q, g in zip(vowels[k], (6, 9, 12), (1.0, 0.6, 0.3)))
        out[bounds[k]:bounds[k + 1]] = y
    return filt(out, "lowpass", 6000)


def ringmod(x, f):
    return x * np.sin(2 * np.pi * f * np.arange(len(x)) / sr)


def granular(x, grain=0.06, density=40, dur=None, pitch_jit=0.0):
    dur = dur or len(x) / sr
    out = np.zeros(int(dur * sr) + int(grain * sr) + 1)
    g = int(grain * sr)
    w = np.hanning(g)
    for _ in range(int(density * dur)):
        src = rng.integers(0, max(1, len(x) - g))
        piece = x[src:src + g] * w[: len(x[src:src + g])]
        if rng.random() < 0.4:
            piece = piece[::-1]
        place(out, piece, rng.uniform(0, dur))
    return out


def pitch(x, ratio):
    idx = np.arange(0, len(x) - 1, ratio)
    return np.interp(idx, np.arange(len(x)), x)


def loopify(x, xfade=1.5):
    """Boucle sans couture : la fin se fond dans le debut."""
    X = int(xfade * sr)
    body = x[:-X].copy()
    tail = x[-X:]
    f = np.linspace(0, 1, X)
    body[:X] = body[:X] * np.sqrt(f) + tail * np.sqrt(1 - f)
    return body


def drops(dur, rate, f_lo, f_hi, decay=0.004, amp=(0.2, 1.0)):
    out = np.zeros(int(dur * sr) + sr)
    times = np.sort(rng.uniform(0, dur, int(rate * dur)))
    for t0 in times:
        d = 0.03
        f = rng.uniform(f_lo, f_hi)
        click = white(d) * env_exp(d, decay)
        click = reson(click, f, 3) * rng.uniform(*amp)
        place(out, click, t0)
    return out[: int(dur * sr)]


# ---------------------------------------------------------------- recettes
# Chaque recette renvoie un tableau mono (float). Les metadonnees vont au manifeste.
R = {}


def recipe(key, nvar=1, cls="SFX", att="Moyen", conc="", loop=False, vol=1.0, pmin=0.95, pmax=1.05, rate=SR, desc=""):
    def deco(fn):
        R[key] = dict(fn=fn, nvar=nvar, cls=cls, att=att, conc=conc, loop=loop, vol=vol, pmin=pmin, pmax=pmax, rate=rate, desc=desc)
        return fn
    return deco


# --- ambiances 2D en boucle
def chirp_bird(f0, f1, dur, trill=0.0):
    f = glide(f0, f1, dur, 0.7)
    if trill:
        f = f * (1 + 0.08 * np.sign(np.sin(2 * np.pi * trill * t_(dur))))
    return sine(f, dur) * env_ad(dur, 0.01, dur * 0.9)


def cicada(dur, fc, rate):
    n = white(dur)
    am = 0.5 + 0.5 * np.sin(2 * np.pi * rate * t_(dur))
    return bp(n, fc * 0.85, fc * 1.15, 3) * am


@recipe("Amb.JungleJour", cls="Ambiance", att="", loop=True, vol=0.55, pmin=1, pmax=1, rate=SR_AMB, desc="jungle de jour : bourdon, cigales, oiseaux")
def amb_jour():
    D = 32
    bed = filt(pink(D), "lowpass", 1500) * 0.15
    cic = np.zeros(int(D * sr))
    for k in range(3):
        start = rng.uniform(0, D - 8); ln = rng.uniform(5, 9)
        c = cicada(ln, rng.uniform(4200, 6500), rng.uniform(35, 70)) * env_ad(ln, ln * 0.4, ln * 0.6) * 0.25
        place(cic, c, start)
    birds = np.zeros(int(D * sr))
    for _ in range(45):
        d = rng.uniform(0.08, 0.35)
        b = chirp_bird(rng.uniform(1800, 4000), rng.uniform(1500, 5000), d, rng.choice([0, 0, 25, 40])) * rng.uniform(0.05, 0.25)
        place(birds, b, rng.uniform(0, D - 1))
    birds = reverb(birds, 1.6, 0.35)[: int(D * sr)]
    return loopify(bed + cic + birds)


@recipe("Amb.JungleNuit", cls="Ambiance", att="", loop=True, vol=0.6, pmin=1, pmax=1, rate=SR_AMB, desc="jungle de nuit : grillons, grenouilles, insectes")
def amb_nuit():
    D = 32
    out = filt(pink(D), "lowpass", 800) * 0.08
    for k in range(5):  # grillons
        f = rng.uniform(3800, 5200); rate = rng.uniform(2.5, 5)
        pulse = (np.sin(2 * np.pi * rate * t_(D)) > 0.3).astype(float)
        pulse = filt(pulse, "lowpass", 60)
        out += sine(f, D) * pulse * (0.6 + 0.4 * np.sin(2 * np.pi * 30 * t_(D))) * rng.uniform(0.04, 0.09)
    frogs = np.zeros(int(D * sr))
    for _ in range(70):  # grenouilles
        d = rng.uniform(0.05, 0.12); f = rng.uniform(350, 900)
        croak = (saw(f * 0.5, d) * 0.6 + sine(f, d)) * env_ad(d, 0.01, d * 0.8)
        croak = reson(croak, f, 4)
        rep = rng.integers(1, 4)
        for r in range(rep):
            place(frogs, croak * rng.uniform(0.05, 0.2), rng.uniform(0, D - 1) if r == 0 else 0)
    out += reverb(frogs, 1.4, 0.4)[: len(out)]
    out += cicada(D, 7000, 90) * 0.02
    return loopify(out)


@recipe("Amb.PluieLegere", cls="Ambiance", att="", loop=True, vol=0.5, pmin=1, pmax=1, rate=SR_AMB, desc="pluie legere sur les feuilles")
def amb_pluie_l():
    D = 24
    hiss = bp(pink(D), 1500, 9000) * 0.15
    return loopify(hiss + drops(D, 120, 1500, 6000) * 0.5)


@recipe("Amb.PluieForte", cls="Ambiance", att="", loop=True, vol=0.65, pmin=1, pmax=1, rate=SR_AMB, desc="averse forte")
def amb_pluie_f():
    D = 24
    hiss = bp(pink(D), 600, 12000) * 0.4 + filt(brown(D), "lowpass", 300) * 0.02
    return loopify(hiss + drops(D, 600, 1000, 7000) * 0.4)


@recipe("Amb.PluieAbri", cls="Ambiance", att="", loop=True, vol=0.6, pmin=1, pmax=1, rate=SR_AMB, desc="pluie sur un toit de bois/palmes")
def amb_pluie_abri():
    D = 24
    bed = filt(pink(D), "lowpass", 900) * 0.2
    return loopify(bed + drops(D, 300, 250, 900, decay=0.01) * 0.6 + drops(D, 40, 1500, 3000) * 0.2)


@recipe("Amb.Vent", cls="Ambiance", att="", loop=True, vol=0.45, pmin=1, pmax=1, rate=SR_AMB, desc="vent dans la canopee")
def amb_vent():
    D = 30
    gust = filt(rng.standard_normal(int(D * sr)), "lowpass", 0.25)
    gust = (gust - gust.min()) / (np.ptp(gust) + 1e-9)
    body = bp(brown(D), 150, 900) * (0.3 + gust)
    leaves = filt(white(D), "highpass", 3000) * gust ** 2 * 0.3
    return loopify(body / (np.abs(body).max() + 1e-9) + leaves)


@recipe("Amb.Grotte", cls="Ambiance", att="", loop=True, vol=0.5, pmin=1, pmax=1, rate=SR_AMB, desc="grotte : grondement sourd, gouttes, echo")
def amb_grotte():
    D = 30
    drone = filt(brown(D), "lowpass", 120) * 0.5
    drone /= np.abs(drone).max() + 1e-9
    dr = np.zeros(int(D * sr))
    for _ in range(35):
        d = 0.25
        f = glide(rng.uniform(1400, 2600), rng.uniform(700, 1200), d, 0.3)
        place(dr, sine(f, d) * env_exp(d, 0.03) * rng.uniform(0.2, 0.6), rng.uniform(0, D - 1))
    dr = reverb(dr, 2.5, 0.6, 3000)[: len(drone)]
    return loopify(drone * 0.25 + dr)


# --- emetteurs 3D
@recipe("Amb.Riviere", cls="Ambiance", att="Riviere", loop=True, vol=0.7, pmin=1, pmax=1, rate=SR_AMB, desc="riviere, eau courante")
def amb_riviere():
    D = 20
    flow = bp(pink(D), 300, 5000) * 0.3
    g = np.zeros(int(D * sr))
    for _ in range(int(D * 50)):
        d = rng.uniform(0.02, 0.08)
        f = glide(rng.uniform(300, 900), rng.uniform(900, 2000), d)
        place(g, sine(f, d) * env_ad(d, 0.005, d) * rng.uniform(0.05, 0.25), rng.uniform(0, D))
    return loopify(flow + g)


@recipe("Amb.Cascade", cls="Ambiance", att="Cascade", loop=True, vol=0.9, pmin=1, pmax=1, rate=SR_AMB, desc="cascade d'environ 50 m")
def amb_cascade():
    D = 20
    roar = filt(pink(D), "lowpass", 4000) * 0.7 + filt(brown(D), "lowpass", 150) * 0.03
    splash = bp(white(D), 2000, 9000) * 0.12
    return loopify(roar + splash)


@recipe("Amb.Feu", cls="SFX", att="Petit", loop=True, vol=0.6, pmin=1, pmax=1, rate=SR_AMB, desc="feu de camp : crepitements")
def amb_feu():
    D = 16
    roar = filt(brown(D), "lowpass", 400) * 0.02
    crack = drops(D, 25, 1500, 5000, decay=0.002, amp=(0.2, 1.0)) * 0.6 + drops(D, 8, 400, 900, 0.006) * 0.5
    return loopify(roar / (np.abs(roar).max() + 1e-9) * 0.3 + crack)


@recipe("Amb.Goutte", nvar=4, cls="Ambiance", att="Petit", vol=0.5, pmin=0.85, pmax=1.15, desc="goutte d'eau en grotte")
def amb_goutte():
    d = 0.4
    f = glide(rng.uniform(1500, 2500), rng.uniform(700, 1100), d, 0.3)
    return reverb(sine(f, d) * env_exp(d, 0.03), 1.8, 0.5)


@recipe("Amb.OiseauJour", nvar=6, cls="Ambiance", att="Loin", conc="Animal", vol=0.5, pmin=0.9, pmax=1.1, desc="chant d'oiseau ponctuel")
def oiseau_jour():
    out = np.zeros(int(1.6 * sr))
    n = rng.integers(2, 7); f0 = rng.uniform(1800, 4000)
    for k in range(n):
        d = rng.uniform(0.07, 0.2)
        place(out, chirp_bird(f0 * rng.uniform(0.8, 1.2), f0 * rng.uniform(0.7, 1.5), d, rng.choice([0, 30])), k * rng.uniform(0.12, 0.22))
    return reverb(out, 1.2, 0.25)


# --- pas par surface
def step_base(dur=0.25):
    return white(dur) * env_exp(dur, 0.025, 0.003)


@recipe("Pas.Terre", nvar=6, att="Pas", conc="Pas", vol=0.55, desc="pas sur terre")
def pas_terre():
    x = filt(step_base(), "lowpass", 1200) + sine(glide(110, 60, 0.25), 0.25) * env_exp(0.25, 0.02) * 0.6
    return mix(x, filt(drops(0.2, 40, 2000, 4000), "lowpass", 5000) * 0.1)


@recipe("Pas.Herbe", nvar=6, att="Pas", conc="Pas", vol=0.5, desc="pas dans l'herbe et les feuilles")
def pas_herbe():
    d = 0.3
    rustle = filt(white(d), "highpass", 2000) * env_ad(d, 0.03, 0.25) * (0.5 + rng.random(int(d * sr)) * 0.5)
    return mix(rustle * 0.7, filt(step_base(), "lowpass", 600) * 0.6)


@recipe("Pas.Boue", nvar=6, att="Pas", conc="Pas", vol=0.6, desc="pas dans la boue")
def pas_boue():
    d = 0.35
    body = filt(white(d), "lowpass", 900) * env_ad(d, 0.02, 0.3)
    suck = reson(white(d), 300, 6) * env_ad(d, 0.15, 0.2) * 0.8
    f = glide(320, 140, d)
    return body + suck + sine(f, d) * env_ad(d, 0.1, 0.25) * 0.3


@recipe("Pas.Eau", nvar=6, att="Pas", conc="Pas", vol=0.6, desc="pas dans l'eau peu profonde")
def pas_eau():
    d = 0.45
    splash = bp(white(d), 800, 7000) * env_exp(d, 0.08, 0.01)
    bub = np.zeros(int(d * sr))
    for _ in range(8):
        bd = 0.05
        place(bub, sine(glide(rng.uniform(500, 1500), rng.uniform(1500, 3000), bd), bd) * env_exp(bd, 0.015) * 0.3, rng.uniform(0.02, 0.3))
    return splash + bub


@recipe("Pas.Roche", nvar=6, att="Pas", conc="Pas", vol=0.5, desc="pas sur la roche")
def pas_roche():
    d = 0.2
    click = bp(white(d), 1500, 6000) * env_exp(d, 0.008)
    grit = filt(white(d), "highpass", 4000) * env_exp(d, 0.03) * 0.2
    return click + grit + sine(140, d) * env_exp(d, 0.015) * 0.4


@recipe("Pas.Bois", nvar=6, att="Pas", conc="Pas", vol=0.6, desc="pas sur plancher de bois")
def pas_bois():
    d = 0.3
    f = rng.uniform(150, 220)
    return modes([f, f * 2.3, f * 4.1, 900], [0.06, 0.04, 0.025, 0.01], d, [1, 0.5, 0.3, 0.3]) + filt(step_base(d), "lowpass", 2500) * 0.3


@recipe("Pas.Sable", nvar=6, att="Pas", conc="Pas", vol=0.5, desc="pas sur le sable")
def pas_sable():
    d = 0.3
    grains = drops(d, 900, 3000, 9000, 0.001, (0.05, 0.3)) * env_ad(d, 0.04, 0.25)
    return grains + filt(step_base(d), "lowpass", 500) * 0.5


@recipe("Pas.Saut", nvar=3, att="Pas", conc="Pas", vol=0.4, desc="impulsion de saut (souffle + vetement)")
def pas_saut():
    d = 0.3
    return bp(white(d), 300, 2500) * env_ad(d, 0.05, 0.25) * 0.6


@recipe("Pas.Atterrissage", nvar=3, att="Pas", conc="Pas", vol=0.8, desc="atterrissage lourd")
def pas_atterr():
    d = 0.5
    return filt(white(d), "lowpass", 900) * env_exp(d, 0.06) + sine(glide(90, 40, d), d) * env_exp(d, 0.08) * 0.8


# --- arbres, buches
def wood_hit(base=None, bright=1.0):
    d = 0.6
    f = base or rng.uniform(180, 260)
    m = modes([f, f * 2.1, f * 3.6, f * 5.9, 2300], [0.12, 0.08, 0.05, 0.03, 0.01], d, [1, 0.6, 0.4, 0.2, 0.3 * bright])
    return m + bp(white(d), 1000, 6000) * env_exp(d, 0.006) * bright


@recipe("Arbre.Hache", nvar=5, att="Moyen", conc="Impact", vol=0.9, desc="coup de hache dans le tronc")
def arbre_hache():
    return reverb(wood_hit(bright=1.4), 0.8, 0.15)


@recipe("Arbre.Craque", nvar=2, att="Loin", vol=1.0, pmin=0.9, pmax=1.05, desc="tronc qui craque avant la chute")
def arbre_craque():
    D = 1.8
    out = np.zeros(int(D * sr))
    times = np.sort(rng.uniform(0, D, 60) ** 1.6 / D ** 0.6)
    for k, t0 in enumerate(times):
        place(out, bp(white(0.03), 600, 5000) * env_exp(0.03, 0.004) * (0.2 + k / 60), t0)
    creak = reson(saw(glide(40, 70, D), D), 500, 5) * env_ad(D, 1.0, 0.8) * 0.3
    return reverb(out + creak, 1.2, 0.2)


@recipe("Arbre.Chute", att="Loin", vol=0.9, pmin=0.95, pmax=1.05, desc="arbre qui tombe (souffle et feuillage)")
def arbre_chute():
    D = 1.8
    sweep = np.zeros(int(D * sr))
    w = white(D)
    for i, fc in enumerate(np.linspace(400, 1800, 6)):
        seg = slice(int(i * D / 6 * sr), int((i + 1) * D / 6 * sr))
        sweep[seg] = bp(w[seg], fc * 0.6, fc * 1.4)
    leaves = filt(white(D), "highpass", 2500) * 0.4
    return (sweep + leaves) * env_ad(D, 1.4, 0.4)


@recipe("Arbre.Impact", att="Loin", conc="Impact", vol=1.0, pmin=0.9, pmax=1.05, desc="tronc qui frappe le sol")
def arbre_impact():
    D = 1.6
    thud = sine(glide(70, 30, D), D) * env_exp(D, 0.25) + filt(white(D), "lowpass", 500) * env_exp(D, 0.15)
    debris = drops(0.8, 60, 800, 4000) * 0.3
    return reverb(mix(thud, debris), 1.5, 0.25)


@recipe("Buche.Ramasse", nvar=3, att="Petit", vol=0.6, desc="buche ramassee")
def buche_ramasse():
    return mix(wood_hit(rng.uniform(250, 350), 0.5) * 0.5, filt(white(0.2), "highpass", 2000) * env_ad(0.2, 0.05, 0.15) * 0.3)


@recipe("Buche.Pose", nvar=3, att="Moyen", conc="Impact", vol=0.8, desc="buche posee ou lachee")
def buche_pose():
    return mix(wood_hit(rng.uniform(140, 200), 0.6), sine(glide(90, 50, 0.4), 0.4) * env_exp(0.4, 0.05) * 0.5)


# --- construction
def knock(f=None, d=0.35):
    return wood_hit(f or rng.uniform(300, 420), 1.0)[: int(d * sr)]


@recipe("Constr.Plan", att="Petit", vol=0.6, desc="plan pose (fantome valide)")
def constr_plan():
    d = 0.6
    sw = bp(white(d), 800, 3000) * env_ad(d, 0.25, 0.35) * 0.4
    return mix(sw, np.concatenate([np.zeros(int(0.25 * sr)), knock(500) * 0.5]))


@recipe("Constr.Depot", nvar=3, att="Moyen", vol=0.8, desc="ressource deposee sur le chantier")
def constr_depot():
    return buche_pose()


@recipe("Constr.Piece", nvar=3, att="Moyen", conc="Impact", vol=0.9, desc="piece qui se construit (coups de maillet)")
def constr_piece():
    out = np.zeros(int(0.9 * sr))
    for k in range(rng.integers(2, 4)):
        place(out, knock() * 0.8, k * rng.uniform(0.18, 0.26))
    return reverb(out, 0.6, 0.15)


@recipe("Constr.Fini", att="Moyen", vol=0.9, pmin=1, pmax=1, desc="structure terminee")
def constr_fini():
    out = np.zeros(int(1.6 * sr))
    for k, f in enumerate([300, 380, 450]):
        place(out, knock(f, 0.5) * 0.7, k * 0.12)
    place(out, marimba_chord([392, 494, 587], 1.2) * 0.5, 0.36)
    return reverb(out, 1.0, 0.2)


@recipe("Constr.Annule", att="Petit", vol=0.7, pmin=1, pmax=1, desc="plan annule / demonte")
def constr_annule():
    out = np.zeros(int(0.9 * sr))
    for k, f in enumerate([420, 330, 250]):
        place(out, knock(f, 0.35) * 0.6, k * 0.13)
    return out


# --- actions
@recipe("Craft.Fabrique", nvar=2, att="Petit", vol=0.7, desc="objet fabrique (froissement + noeud)")
def craft():
    d = 0.9
    rust = filt(white(d), "highpass", 1800) * env_ad(d, 0.2, 0.5) * 0.35
    return mix(rust, np.concatenate([np.zeros(int(0.5 * sr)), knock(380, 0.3) * 0.5]))


@recipe("Manger", nvar=3, att="Petit", vol=0.6, desc="mastication")
def manger():
    out = np.zeros(int(0.9 * sr))
    for k in range(3):
        d = 0.12
        place(out, bp(white(d), 800, 5000) * env_exp(d, 0.03) * rng.uniform(0.4, 0.8), k * 0.25 + rng.uniform(0, 0.04))
    return out


@recipe("Boire", nvar=2, att="Petit", vol=0.6, desc="gorgees d'eau")
def boire():
    out = np.zeros(int(1.0 * sr))
    for k in range(3):
        d = 0.15
        g = sine(glide(250, 500, d), d) * env_ad(d, 0.03, 0.12) + reson(white(d), 700, 8) * env_exp(d, 0.03) * 0.4
        place(out, g, k * 0.3)
    return out


@recipe("Cuisson", cls="SFX", att="Petit", loop=True, vol=0.5, pmin=1, pmax=1, rate=SR_AMB, desc="viande qui grille (boucle)")
def cuisson():
    D = 10
    sizzle = filt(white(D), "highpass", 3000) * (0.5 + 0.5 * filt(np.abs(white(D)), "lowpass", 6)) * 0.3
    return loopify(sizzle + drops(D, 30, 2000, 6000, 0.002) * 0.3)


@recipe("Feu.Allume", att="Petit", vol=0.8, pmin=0.95, pmax=1.05, desc="feu qui prend")
def feu_allume():
    d = 1.2
    whoomph = filt(white(d), "lowpass", 700) * env_ad(d, 0.25, 0.9)
    return whoomph + drops(d, 30, 1500, 5000, 0.002) * 0.5


@recipe("Objet.Ramasse", nvar=3, cls="SFX", att="Petit", vol=0.5, desc="objet ramasse")
def ramasse():
    d = 0.3
    rustle = filt(white(d), "highpass", 1500) * env_ad(d, 0.03, 0.2) * 0.5
    thump = sine(glide(300, 200, 0.12), 0.12) * env_exp(0.12, 0.03) * 0.4
    return mix(rustle, thump)


@recipe("Sac.Ouvre", cls="UI", att="", vol=0.5, pmin=0.97, pmax=1.03, desc="sac ouvert (tissu)")
def sac_ouvre():
    d = 0.45
    return bp(white(d), 1200, 7000) * env_ad(d, 0.1, 0.3) * (0.6 + 0.4 * np.sin(2 * np.pi * 30 * t_(d)))


@recipe("Sac.Ferme", cls="UI", att="", vol=0.45, pmin=0.97, pmax=1.03, desc="sac ferme")
def sac_ferme():
    return sac_ouvre()[::-1].copy()


@recipe("UI.Clic", cls="UI", att="", vol=0.4, pmin=1, pmax=1, desc="clic d'interface (bois)")
def ui_clic():
    return knock(900, 0.08) * 0.5


@recipe("UI.Survol", cls="UI", att="", vol=0.2, pmin=1, pmax=1, desc="survol d'interface")
def ui_survol():
    d = 0.05
    return sine(1800, d) * env_exp(d, 0.012) * 0.3


@recipe("UI.Ouvre", cls="UI", att="", vol=0.4, pmin=1, pmax=1, desc="ouverture d'un menu")
def ui_ouvre():
    d = 0.3
    return bp(white(d), 1500, 6000) * env_ad(d, 0.08, 0.2) * 0.4 + sine(glide(500, 800, d), d) * env_exp(d, 0.08) * 0.2


@recipe("UI.Carte", cls="UI", att="", vol=0.5, pmin=0.97, pmax=1.03, desc="carte GPS / papier")
def ui_carte():
    d = 0.5
    paper = filt(white(d), "highpass", 2500) * env_ad(d, 0.05, 0.4) * (0.5 + 0.5 * (rng.random(int(d * sr)) > 0.7))
    return mix(paper * 0.5, sine(1200, 0.08) * env_exp(0.08, 0.02) * 0.15)


@recipe("UI.Refus", cls="UI", att="", vol=0.45, pmin=1, pmax=1, desc="action refusee")
def ui_refus():
    out = np.zeros(int(0.35 * sr))
    for k, f in enumerate([220, 165]):
        d = 0.14
        place(out, (saw(f, d) * 0.3 + sine(f, d)) * env_ad(d, 0.005, 0.13) * 0.4, k * 0.15)
    return filt(out, "lowpass", 2000)


# --- combat
def whoosh(d, lo, hi, amt=1.0):
    w = white(d)
    n = int(d * sr); out = np.zeros(n)
    steps = 8
    for i in range(steps):
        fc = lo * (hi / lo) ** (np.sin(np.pi * (i + 0.5) / steps))
        seg = slice(int(i * n / steps), int((i + 1) * n / steps))
        out[seg] = bp(w[seg], fc * 0.6, fc * 1.5)
    return out * np.sin(np.pi * np.linspace(0, 1, n)) ** 2 * amt


@recipe("Melee.Swing", nvar=4, att="Moyen", conc="Impact", vol=0.6, desc="coup leger dans le vide")
def melee_swing():
    return whoosh(0.28, 400, 2500)


@recipe("Melee.SwingLourd", nvar=3, att="Moyen", conc="Impact", vol=0.75, desc="coup lourd / charge")
def melee_swing_lourd():
    return whoosh(0.45, 200, 1500) + filt(white(0.45), "lowpass", 300) * env_ad(0.45, 0.2, 0.25) * 0.3


@recipe("Impact.Chair", nvar=4, att="Moyen", conc="Impact", vol=0.85, desc="impact dans la chair")
def impact_chair():
    d = 0.35
    thud = filt(white(d), "lowpass", 700) * env_exp(d, 0.04) + sine(glide(120, 60, d), d) * env_exp(d, 0.05) * 0.7
    squish = reson(white(d), rng.uniform(350, 600), 4) * env_exp(d, 0.06) * 0.5
    return thud + squish


@recipe("Impact.Bois", nvar=4, att="Moyen", conc="Impact", vol=0.8, desc="impact sur bois")
def impact_bois():
    return wood_hit(rng.uniform(200, 320), 1.2)


@recipe("Impact.Pierre", nvar=4, att="Moyen", conc="Impact", vol=0.8, desc="impact sur pierre")
def impact_pierre():
    d = 0.4
    return bp(white(d), 1500, 9000) * env_exp(d, 0.01) + modes([1800, 2700, 4100], [0.05, 0.03, 0.02], d, [0.3, 0.2, 0.15])


@recipe("Melee.Blocage", nvar=3, att="Moyen", conc="Impact", vol=0.85, desc="coup bloque")
def melee_blocage():
    d = 0.5
    return mix(modes([520, 1240, 2050, 3300], [0.12, 0.08, 0.05, 0.03], d, [0.6, 0.5, 0.35, 0.2]), wood_hit(220, 0.8) * 0.6)


@recipe("Melee.GardeBrisee", nvar=2, att="Moyen", conc="Impact", vol=1.0, desc="garde brisee")
def melee_garde():
    d = 0.8
    return mix(melee_blocage() * 1.2, arbre_craque()[: int(0.4 * sr)] * 0.5, sine(glide(150, 50, d), d) * env_exp(d, 0.1) * 0.5)


@recipe("Esquive", nvar=3, att="Petit", vol=0.5, desc="esquive (vetement, souffle)")
def esquive():
    return whoosh(0.35, 300, 1200) * 0.8 + filt(white(0.35), "highpass", 3000) * env_ad(0.35, 0.1, 0.2) * 0.2


def gun(body_f, body_d, crack_d, size):
    D = 0.8
    crack = white(D) * env_exp(D, crack_d, 0.0003)
    body = sine(glide(body_f, body_f * 0.4, D), D) * env_exp(D, body_d) * size
    mid = filt(white(D), "lowpass", 2500) * env_exp(D, body_d * 0.8) * 0.8
    return reverb(crack + body + mid, 0.7, 0.15)


@recipe("Pistolet.Tir", nvar=3, att="Tir", conc="Tir", vol=1.0, desc="tir de pistolet (proche)")
def pistolet():
    return gun(160, 0.05, 0.004, 0.8)


@recipe("M4.Tir", nvar=3, att="Tir", conc="Tir", vol=1.0, desc="tir de fusil d'assaut (proche)")
def m4():
    return gun(120, 0.07, 0.005, 1.0)


@recipe("Sniper.Tir", nvar=2, att="Tir", conc="Tir", vol=1.0, desc="tir de fusil de precision (proche)")
def sniper():
    return gun(90, 0.12, 0.007, 1.3)


@recipe("Arme.Queue", nvar=3, att="TirLoin", conc="Tir", vol=0.7, pmin=0.9, pmax=1.1, desc="queue lointaine d'un coup de feu (echo dans la jungle)")
def arme_queue():
    D = 2.5
    x = filt(white(D), "lowpass", 900) * env_exp(D, 0.6, 0.01)
    return reverb(x, 2.0, 0.6, 1500)


@recipe("Arme.Recharge", nvar=2, att="Petit", vol=0.7, desc="rechargement")
def recharge():
    out = np.zeros(int(1.3 * sr))
    for t0, f in [(0.0, 2400), (0.35, 1800), (0.9, 2800), (1.05, 2200)]:
        place(out, (bp(white(0.06), f * 0.7, f * 1.4) * env_exp(0.06, 0.006) + modes([f, f * 1.5], [0.02, 0.015], 0.06, [0.3, 0.2])), t0)
    return out


@recipe("Arme.Vide", att="Petit", vol=0.6, pmin=0.97, pmax=1.03, desc="clic a vide")
def arme_vide():
    return bp(white(0.08), 2000, 6000) * env_exp(0.08, 0.004) + modes([3100], [0.01], 0.08, [0.3])


@recipe("Arc.Bande", nvar=2, att="Petit", vol=0.5, desc="arc bande (bois et corde qui grincent)")
def arc_bande():
    D = 0.9
    creak = reson(saw(glide(25, 45, D), D), 900, 6) * env_ad(D, 0.7, 0.2)
    return creak * 0.4 + filt(white(D), "highpass", 4000) * env_ad(D, 0.5, 0.3) * 0.05


@recipe("Arc.Relache", nvar=3, att="Moyen", vol=0.8, desc="fleche lachee (corde + souffle)")
def arc_relache():
    d = 0.5
    twang = modes([110, 220, 330, 440], [0.12, 0.08, 0.05, 0.03], d, [0.7, 0.4, 0.2, 0.1])
    return mix(twang, whoosh(0.3, 1500, 4000) * 0.6)


@recipe("Fleche.Impact", nvar=4, att="Moyen", conc="Impact", vol=0.8, desc="fleche qui se plante")
def fleche_impact():
    d = 0.35
    return wood_hit(rng.uniform(300, 450), 0.9)[: int(d * sr)] * 0.8 + modes([95], [0.08], d, [0.4])


@recipe("Harpon.Tir", nvar=2, att="Moyen", vol=0.9, desc="tir de harpon (ressort + sifflement)")
def harpon():
    d = 0.6
    return mix(modes([70, 140, 600], [0.15, 0.1, 0.04], d, [0.8, 0.4, 0.3]), whoosh(0.4, 600, 2500) * 0.7, bp(white(d), 2000, 6000) * env_exp(d, 0.005))


@recipe("LanceFlammes.Allume", att="Moyen", vol=0.9, pmin=1, pmax=1, desc="allumage du lance-flammes")
def lf_allume():
    d = 0.9
    click = bp(white(0.05), 2000, 6000) * env_exp(0.05, 0.004)
    whoomph = filt(white(d), "lowpass", 900) * env_ad(d, 0.15, 0.75)
    return mix(click, np.concatenate([np.zeros(int(0.08 * sr)), whoomph]))


@recipe("LanceFlammes.Boucle", cls="SFX", att="Moyen", loop=True, vol=0.85, pmin=1, pmax=1, desc="jet de flamme (boucle)")
def lf_boucle():
    D = 6
    roar = filt(brown(D), "lowpass", 1200); roar /= np.abs(roar).max() + 1e-9
    hiss = bp(white(D), 1500, 7000) * 0.25
    return loopify(roar * 0.6 + hiss + drops(D, 40, 1000, 5000, 0.002) * 0.3, 1.0)


@recipe("LanceFlammes.Eteint", att="Moyen", vol=0.7, pmin=1, pmax=1, desc="extinction du lance-flammes")
def lf_eteint():
    d = 0.8
    return bp(white(d), 800, 6000) * env_exp(d, 0.2) * 0.6


@recipe("Joueur.Douleur", nvar=4, cls="Voix", att="Moyen", conc="Voix", vol=0.7, desc="joueur blesse (souffle coupe)")
def joueur_douleur():
    d = 0.35
    v = formant_voice(glide(rng.uniform(150, 200), 120, d), d, [(700, 1200, 2500), (500, 1000, 2400)], breath=0.6)
    return v * env_ad(d, 0.02, 0.3)


@recipe("Joueur.Mort", cls="Voix", att="Moyen", conc="Voix", vol=0.8, pmin=1, pmax=1, desc="joueur a terre / mort")
def joueur_mort():
    d = 1.2
    return formant_voice(glide(180, 90, d), d, [(700, 1100, 2500), (450, 900, 2300), (350, 800, 2200)], breath=0.8) * env_ad(d, 0.05, 1.1)


# --- animaux (cris par espece : Idle, Alerte, Attaque, Douleur, Mort)
def growl(f0, d, rough=0.5, vowels=((500, 900, 2400),)):
    v = formant_voice(f0 * (1 + rough * 0.3 * filt(rng.standard_normal(int(d * sr)), "lowpass", 40)), d, list(vowels), breath=1.0 * rough)
    am = 1 + rough * np.sin(2 * np.pi * rng.uniform(18, 30) * t_(d))
    return v * am


def animal(species, kind):
    s, k = species, kind
    if s == "Capybara":
        if k in ("Idle", "Alerte"):
            out = np.zeros(int(0.8 * sr))
            for i in range(3 if k == "Alerte" else 2):
                d = 0.08
                place(out, chirp_bird(rng.uniform(900, 1300), rng.uniform(700, 1100), d) * 0.8, i * 0.15)
            return out
        if k == "Douleur":
            return chirp_bird(1600, 900, 0.3) * 0.9
        if k == "Mort":
            return chirp_bird(1200, 500, 0.6) * env_ad(0.6, 0.05, 0.55)
        return growl(220, 0.3, 0.6)
    if s == "Peccary":
        if k == "Idle":
            return growl(rng.uniform(90, 120), 0.25, 0.7, [(400, 800, 2200)])
        if k == "Alerte":  # claquement de dents
            out = np.zeros(int(0.6 * sr))
            for i in range(5):
                place(out, bp(white(0.03), 1500, 5000) * env_exp(0.03, 0.004), i * 0.09)
            return out + fit(growl(110, 0.4, 0.8), len(out)) * 0.5
        if k == "Attaque":
            return growl(150, 0.45, 1.0, [(600, 1000, 2400)])
        if k == "Douleur":
            return growl(glide(300, 500, 0.4), 0.4, 0.8, [(800, 1300, 2600)])
        return growl(glide(250, 90, 0.9), 0.9, 0.9) * env_ad(0.9, 0.05, 0.85)
    if s == "Deer":
        if k in ("Idle", "Alerte"):
            return growl(rng.uniform(300, 380), 0.18, 0.4, [(800, 1400, 2700)]) * env_ad(0.18, 0.01, 0.17)
        if k == "Douleur":
            return growl(glide(500, 350, 0.4), 0.4, 0.6, [(900, 1500, 2800)])
        if k == "Mort":
            return growl(glide(400, 150, 0.8), 0.8, 0.7) * env_ad(0.8, 0.02, 0.75)
        return growl(280, 0.3, 0.6)
    if s == "Tapir":
        if k in ("Idle", "Alerte"):  # sifflement aigu
            d = 0.6 if k == "Idle" else 0.9
            return sine(glide(2400, 3000, d, 0.5) * (1 + 0.01 * np.sin(2 * np.pi * 7 * t_(d))), d) * env_ad(d, 0.05, d * 0.8) * 0.6
        if k == "Douleur":
            return sine(glide(3200, 2000, 0.5), 0.5) * env_ad(0.5, 0.02, 0.45) * 0.6 + growl(200, 0.5, 0.6) * 0.3
        if k == "Mort":
            return growl(glide(200, 80, 1.0), 1.0, 0.6) * env_ad(1.0, 0.05, 0.9)
        return growl(170, 0.4, 0.8)
    if s == "Caiman":
        if k == "Idle":  # grondement tres grave
            d = 1.2
            return filt(saw(glide(35, 30, d), d) + filt(white(d), "lowpass", 200), "lowpass", 300) * env_ad(d, 0.2, 0.9)
        if k in ("Alerte", "Attaque"):  # souffle / sifflement
            d = 0.8
            return bp(white(d), 1500, 8000) * env_ad(d, 0.05, 0.7) * 0.8 + filt(white(d), "lowpass", 200) * env_ad(d, 0.05, 0.6) * 0.3
        if k == "Douleur":
            return growl(70, 0.6, 1.0, [(300, 700, 2000)])
        return growl(glide(60, 30, 1.2), 1.2, 1.0, [(300, 600, 2000)]) * env_ad(1.2, 0.05, 1.1)
    if s == "Jaguar":
        if k in ("Idle", "Alerte"):  # toux rauque en serie (« scie »)
            n = 3 if k == "Idle" else 6
            out = np.zeros(int((n * 0.45 + 0.5) * sr))
            for i in range(n):
                d = 0.3
                g = growl(rng.uniform(85, 110), d, 1.0, [(350, 700, 2000)]) * env_ad(d, 0.03, 0.27)
                g += filt(white(d), "lowpass", 900) * env_ad(d, 0.03, 0.27) * 0.4
                place(out, g, i * 0.45)
            return out
        if k == "Attaque":
            d = 0.9
            return growl(glide(140, 100, d), d, 1.2, [(600, 1000, 2400), (400, 800, 2200)]) * env_ad(d, 0.05, 0.8)
        if k == "Douleur":
            return growl(glide(220, 150, 0.5), 0.5, 1.0, [(700, 1200, 2500)])
        return growl(glide(120, 50, 1.4), 1.4, 1.0) * env_ad(1.4, 0.05, 1.3)
    if s == "Monkey":
        if k in ("Idle", "Alerte"):  # hurlement grave et puissant, porte loin
            d = 2.4 if k == "Idle" else 3.0
            f0 = glide(rng.uniform(120, 150), rng.uniform(90, 110), d, 0.8)
            v = formant_voice(f0, d, [(350, 800, 2300), (650, 1100, 2500), (700, 1150, 2500), (400, 800, 2300)], breath=1.2)
            v = v * (1 + 0.6 * np.sin(2 * np.pi * 3.5 * t_(d))) * env_ad(d, 0.4, d * 0.6)
            return reverb(v, 2.0, 0.4)
        if k == "Attaque":
            return growl(260, 0.5, 1.2, [(800, 1300, 2600)])
        if k == "Douleur":
            return formant_voice(glide(500, 700, 0.4), 0.4, [(900, 1500, 2800)], breath=0.5)
        return formant_voice(glide(300, 100, 1.2), 1.2, [(700, 1100, 2500), (400, 800, 2300)], breath=0.8) * env_ad(1.2, 0.05, 1.1)
    if s == "Snake":
        d = 0.9 if k != "Mort" else 0.6
        x = filt(white(d), "highpass", 2500) * env_ad(d, 0.08 if k != "Attaque" else 0.01, d * 0.8)
        if k == "Attaque":
            x = mix(x, whoosh(0.2, 800, 2500) * 0.5)
        return x * (0.5 if k == "Idle" else 0.9)
    raise KeyError(s)


SPECIES = ["Capybara", "Peccary", "Deer", "Tapir", "Caiman", "Jaguar", "Monkey", "Snake"]
SPECIES_ATT = {"Monkey": "TresLoin", "Jaguar": "Loin", "Caiman": "Moyen", "Tapir": "Loin"}
for _s in SPECIES:
    for _k in ["Idle", "Alerte", "Attaque", "Douleur", "Mort"]:
        def _mk(s=_s, k=_k):
            return lambda: reverb(animal(s, k), 0.8, 0.12)
        recipe(f"Animal.{_s}.{_k}", nvar=2 if _k in ("Idle", "Alerte", "Douleur") else 1, cls="SFX",
               att=SPECIES_ATT.get(_s, "Moyen"), conc="Animal", vol=0.9, pmin=0.92, pmax=1.08,
               desc=f"{_s} : cri {_k} (synthese source-filtre)")(_mk())


@recipe("Animal.Ara", nvar=3, cls="Ambiance", att="Loin", conc="Animal", vol=0.6, pmin=0.9, pmax=1.1, desc="ara (cri rauque)")
def ara():
    d = 0.35
    f = glide(rng.uniform(1200, 1600), rng.uniform(900, 1300), d)
    x = (saw(f, d) + white(d) * 0.4) * (1 + np.sin(2 * np.pi * 70 * t_(d)))
    return reverb(bp(x, 700, 4500) * env_ad(d, 0.02, 0.3), 1.0, 0.25)


@recipe("Animal.Toucan", nvar=2, cls="Ambiance", att="Loin", conc="Animal", vol=0.5, pmin=0.9, pmax=1.1, desc="toucan (croassements repetes)")
def toucan():
    out = np.zeros(int(1.4 * sr))
    for i in range(4):
        d = 0.12
        place(out, bp(saw(rng.uniform(500, 650), d) + white(d) * 0.3, 400, 2500) * env_ad(d, 0.01, 0.1), i * 0.3)
    return reverb(out, 1.0, 0.25)


@recipe("Animal.OiseauNuit", nvar=2, cls="Ambiance", att="Loin", conc="Animal", vol=0.5, pmin=0.95, pmax=1.05, desc="oiseau de nuit (sifflement descendant, type ibijau)")
def oiseau_nuit():
    out = np.zeros(int(3.5 * sr))
    f0 = rng.uniform(800, 1000)
    for i, r in enumerate([1.0, 0.9, 0.8, 0.7, 0.6]):
        d = 0.5
        place(out, sine(glide(f0 * r, f0 * r * 0.92, d), d) * env_ad(d, 0.05, 0.45) * 0.6, i * 0.6)
    return reverb(out, 2.0, 0.4)


# --- mutants : voix humaines deformees, pas de rugissement
def whisper(d):
    """Chuchotement : souffle filtre par des formants de syllabes."""
    n_syl = max(2, int(d * 5))
    vow = [(rng.uniform(300, 800), rng.uniform(900, 2200), rng.uniform(2300, 3000)) for _ in range(n_syl)]
    src = filt(white(d), "highpass", 400)
    n = int(d * sr); out = np.zeros(n)
    b = np.linspace(0, n, n_syl + 1).astype(int)
    for k in range(n_syl):
        seg = src[b[k]:b[k + 1]]
        y = sum(reson(seg, F, 5) * g for F, g in zip(vow[k], (0.8, 1.0, 0.6)))
        y = y + filt(seg, "highpass", 5000) * (0.6 if rng.random() < 0.4 else 0.05)  # consonnes sifflantes
        e = np.sin(np.pi * np.linspace(0, 1, len(y))) ** 0.7
        out[b[k]:b[k + 1]] = y * e
    return out


@recipe("Mutant.Souffle", nvar=4, cls="Voix", att="Moyen", conc="Mutant", vol=0.6, pmin=0.85, pmax=1.1, desc="souffle humain rauque (inspiration/expiration)")
def mutant_souffle():
    d = rng.uniform(1.0, 1.6)
    inh = bp(white(d / 2), 400, 3000) * env_ad(d / 2, d * 0.35, d * 0.15)
    exh = filt(white(d / 2), "lowpass", 1200) * env_ad(d / 2, 0.05, d * 0.45) * 1.2
    x = np.concatenate([inh, exh])
    x = mix(x, formant_voice(90, d, [(400, 900, 2300)], breath=2.0) * env_ad(d, d * 0.5, d * 0.5) * 0.2)
    return reverb(x, 0.8, 0.2)


@recipe("Mutant.Chuchote", nvar=5, cls="Voix", att="Moyen", conc="Mutant", vol=0.55, pmin=0.8, pmax=1.15, desc="chuchotements inintelligibles, morceaux inverses")
def mutant_chuchote():
    d = rng.uniform(1.2, 2.5)
    x = whisper(d)
    if rng.random() < 0.6:
        cut = int(len(x) * rng.uniform(0.3, 0.6))
        x[cut:] = x[cut:][::-1]
    return reverb(x, 1.4, 0.35, 3000)


@recipe("Mutant.Rire", nvar=3, cls="Voix", att="Moyen", conc="Mutant", vol=0.6, pmin=0.8, pmax=1.1, desc="rire etouffe, module en anneau")
def mutant_rire():
    n = rng.integers(4, 8)
    out = np.zeros(int((n * 0.2 + 0.6) * sr))
    for i in range(n):
        d = 0.16
        v = formant_voice(rng.uniform(110, 160), d, [(600, 1100, 2500)], breath=1.5) * env_ad(d, 0.01, 0.14)
        place(out, v, i * 0.19)
    out = filt(out, "lowpass", 1800)  # etouffe (bouche fermee / derriere la main)
    out = out * 0.6 + ringmod(out, 31) * 0.5
    return reverb(out, 1.2, 0.3)


@recipe("Mutant.Os", nvar=4, cls="SFX", att="Moyen", conc="Mutant", vol=0.75, pmin=0.85, pmax=1.15, desc="craquements d'os (articulations qui se deboitent)")
def mutant_os():
    out = np.zeros(int(0.8 * sr))
    for i in range(rng.integers(2, 6)):
        d = 0.06
        c = bp(white(d), 1500, 7000) * env_exp(d, 0.004) + modes([rng.uniform(600, 1200)], [0.01], d, [0.4])
        place(out, c * rng.uniform(0.5, 1), rng.uniform(0, 0.5))
    out += filt(drops(0.8, 30, 300, 900, 0.004), "lowpass", 1500) * 0.3
    return out


@recipe("Mutant.Gargouille", nvar=3, cls="Voix", att="Moyen", conc="Mutant", vol=0.65, pmin=0.85, pmax=1.1, desc="gargouillis (gorge pleine de liquide)")
def mutant_gargouille():
    d = rng.uniform(0.8, 1.4)
    v = formant_voice(rng.uniform(70, 95), d, [(300, 700, 2000), (450, 900, 2200)], breath=1.0)
    bubbles = np.zeros(int(d * sr))
    for _ in range(int(d * 25)):
        bd = 0.04
        place(bubbles, sine(glide(rng.uniform(150, 400), rng.uniform(400, 900), bd), bd) * env_exp(bd, 0.012), rng.uniform(0, d))
    am = 0.5 + 0.5 * np.abs(np.sin(2 * np.pi * 9 * t_(d)))
    return reverb((v * 0.6 + bubbles * 0.8) * am * env_ad(d, 0.1, d * 0.8), 0.9, 0.2)


@recipe("Mutant.PasRapides", nvar=4, cls="SFX", att="Pas", conc="Pas", vol=0.6, pmin=0.9, pmax=1.15, desc="pas multiples rapides type tarentule (Entrelacs)")
def mutant_pas():
    d = 0.6
    out = np.zeros(int(d * sr))
    for i in range(rng.integers(6, 11)):
        dd = 0.03
        place(out, (bp(white(dd), 1200, 5000) * env_exp(dd, 0.003) + filt(white(dd), "lowpass", 400) * env_exp(dd, 0.008) * 0.6) * rng.uniform(0.4, 1), i * 0.055 + rng.uniform(0, 0.015))
    return out


@recipe("Mutant.Alerte", nvar=3, cls="Voix", att="Loin", conc="Mutant", vol=0.75, pmin=0.85, pmax=1.1, desc="halètement etrangle qui monte (alerte)")
def mutant_alerte():
    d = rng.uniform(0.9, 1.3)
    gasp = bp(white(d), 600, 4000) * env_ad(d, d * 0.8, d * 0.2)
    v = formant_voice(glide(160, 340, d, 2.0), d, [(500, 1000, 2400), (800, 1300, 2700)], breath=1.0) * env_ad(d, d * 0.85, d * 0.15)
    x = gasp * 0.6 + v * 0.5 + ringmod(v, 47) * 0.3
    return reverb(x, 1.3, 0.3)


@recipe("Mutant.Attaque", nvar=3, cls="Voix", att="Moyen", conc="Mutant", vol=0.8, pmin=0.85, pmax=1.1, desc="expiration rageuse, grognement humain")
def mutant_attaque():
    d = 0.5
    v = formant_voice(rng.uniform(110, 150), d, [(650, 1100, 2500)], breath=1.4) * env_ad(d, 0.02, 0.45)
    return v + filt(white(d), "lowpass", 2500) * env_ad(d, 0.02, 0.4) * 0.5


@recipe("Mutant.Douleur", nvar=3, cls="Voix", att="Moyen", conc="Mutant", vol=0.75, pmin=0.85, pmax=1.15, desc="gemissement aigu chevrotant (inverse en partie)")
def mutant_douleur():
    d = 0.7
    f = glide(rng.uniform(250, 320), rng.uniform(350, 450), d) * (1 + 0.05 * np.sin(2 * np.pi * 11 * t_(d)))
    v = formant_voice(f, d, [(400, 2000, 2800), (350, 2200, 2900)], breath=0.6) * env_ad(d, 0.03, 0.65)
    if rng.random() < 0.5:
        v = v[::-1].copy()
    return reverb(v, 1.0, 0.25)


@recipe("Mutant.Mort", nvar=2, cls="Voix", att="Moyen", conc="Mutant", vol=0.8, pmin=0.9, pmax=1.05, desc="rale long et gargouillant")
def mutant_mort():
    d = 2.0
    v = formant_voice(glide(120, 50, d), d, [(500, 1000, 2400), (350, 700, 2100), (300, 650, 2000)], breath=1.5)
    rattle = 0.6 + 0.4 * (np.sin(2 * np.pi * glide(25, 8, d).cumsum() / sr) > 0)
    return reverb(v * rattle * env_ad(d, 0.05, 1.9), 1.2, 0.25)


@recipe("Mutant.Granulaire", nvar=3, cls="Voix", att="Moyen", conc="Mutant", vol=0.5, pmin=0.8, pmax=1.0, desc="nappe de voix hachees (granulaire), pour les groupes et la memoire de la foret")
def mutant_granulaire():
    src = np.concatenate([whisper(1.5), formant_voice(130, 1.0, [(600, 1100, 2500), (350, 2000, 2800)], breath=1.0)])
    x = granular(src, 0.08, 30, 3.0)
    return reverb(pitch(x, rng.uniform(0.7, 0.9)), 2.0, 0.45, 2500)


# --- musique (creation procedurale)
def marimba(f, d):
    return modes([f, f * 3.9, f * 10.6], [0.35, 0.08, 0.02], d, [1, 0.35, 0.1])


def marimba_chord(fs, d):
    return sum(marimba(f, d) for f in fs) / len(fs)


def pad(fs, d, att=0.8, rel=1.5):
    x = sum(saw(f * (1 + rng.uniform(-0.003, 0.003)), d) + saw(f * 1.004, d) for f in fs)
    x = filt(x, "lowpass", 1200)
    n = int(d * sr)
    e = np.ones(n); na = int(att * sr); nr = int(rel * sr)
    e[:na] = np.linspace(0, 1, na); e[-nr:] *= np.linspace(1, 0, nr)
    return x * e / len(fs)


def drum(f, d=0.5, noise=0.3):
    return sine(glide(f * 1.8, f, d, 0.2), d) * env_exp(d, 0.12) + filt(white(d), "lowpass", 2000) * env_exp(d, 0.03) * noise


def midi(n):
    return 440 * 2 ** ((n - 69) / 12)


@recipe("Mus.Decouverte", cls="Musique", att="", vol=0.6, pmin=1, pmax=1, desc="stinger decouverte d'un lieu (arpege marimba + nappe)")
def mus_decouverte():
    D = 4.5
    out = pad([midi(57), midi(64), midi(69)], D, 0.5, 2.5) * 0.4
    for i, n in enumerate([69, 72, 76, 79, 81]):
        place(out, marimba(midi(n), 1.5) * 0.5, 0.2 + i * 0.16)
    return reverb(out, 2.5, 0.35)


@recipe("Mus.Danger", cls="Musique", att="", vol=0.6, pmin=1, pmax=1, desc="stinger danger proche (cluster grave qui enfle)")
def mus_danger():
    D = 4.0
    x = pad([midi(36), midi(37), midi(43)], D, 2.5, 1.2) * 0.8
    x += filt(white(D), "lowpass", 400) * env_ad(D, 3.0, 1.0) * 0.1
    hit = np.zeros(int(D * sr)); place(hit, drum(45, 1.5, 0.5), 2.6)
    return reverb(x + hit, 2.5, 0.35)


@recipe("Mus.Combat", cls="Musique", att="", loop=True, vol=0.55, pmin=1, pmax=1, desc="boucle de combat (percussions, ostinato grave), 8 mesures a 100 bpm")
def mus_combat():
    bpm = 100; beat = 60 / bpm
    D = beat * 4 * 4 + 1.0
    out = np.zeros(int(D * sr))
    pat_low = [0, 1.5, 2, 3, 3.5]
    for bar in range(4):
        for b in pat_low:
            place(out, drum(55, 0.6, 0.4) * 0.9, (bar * 4 + b) * beat)
        for b in [1, 3]:
            place(out, drum(140, 0.3, 1.2) * 0.5, (bar * 4 + b) * beat)
        for b in np.arange(0, 4, 0.5):
            place(out, filt(white(0.05), "highpass", 5000) * env_exp(0.05, 0.01) * 0.2, (bar * 4 + b) * beat)
        for i, n in enumerate([40, 40, 43, 41] if bar % 2 == 0 else [40, 40, 46, 45]):
            place(out, filt(saw(midi(n), beat * 0.9), "lowpass", 500) * env_exp(beat * 0.9, 0.25) * 0.3, (bar * 4 + i) * beat)
    return loopify(out, 1.0)


@recipe("Mus.Tension", cls="Musique", att="", loop=True, vol=0.45, pmin=1, pmax=1, rate=SR_AMB, desc="nappe de tension (intensite basse), battements lents")
def mus_tension():
    D = 24
    x = pad([midi(38), midi(38.3), midi(45)], D + 1.5, 3.0, 0.1)
    x = x * (0.7 + 0.3 * np.sin(2 * np.pi * 0.08 * t_(D + 1.5)))
    return loopify(x, 1.5)


@recipe("Mus.Mort", cls="Musique", att="", vol=0.6, pmin=1, pmax=1, desc="stinger mort (nappe mineure descendante)")
def mus_mort():
    D = 6
    out = np.zeros(int(D * sr))
    for i, ch in enumerate([[57, 60, 64], [55, 58, 62], [53, 57, 60]]):
        place(out, pad([midi(n) for n in ch], 2.6, 0.5, 1.2) * 0.5, i * 1.6)
    return reverb(out, 3.0, 0.4)


@recipe("Mus.Construit", cls="Musique", att="", vol=0.5, pmin=1, pmax=1, desc="stinger construction terminee (accord marimba)")
def mus_construit():
    out = np.zeros(int(2.5 * sr))
    for i, n in enumerate([67, 71, 74]):
        place(out, marimba(midi(n), 2.0) * 0.6, i * 0.07)
    return reverb(out, 1.5, 0.3)


# ---------------------------------------------------------------- generation
def group_of(key):
    return key.split(".")[0]


def asset_name(key, i):
    return "S_" + key.replace(".", "_") + f"_{i:02d}"


def render(key, spec):
    global rng, sr
    files = []
    for i in range(spec["nvar"]):
        rng = np.random.default_rng(zlib.crc32(f"{key}#{i}".encode()))
        sr = spec["rate"]
        x = np.asarray(spec["fn"](), dtype=float)
        x = np.nan_to_num(x)
        x = x - np.mean(x)
        peak = np.abs(x).max() + 1e-9
        x = x / peak * 0.89
        if not spec["loop"]:
            # fondu de fin de 10 ms et coupe du silence final
            nz = np.where(np.abs(x) > 1e-3)[0]
            if len(nz):
                x = x[: min(len(x), nz[-1] + int(0.02 * sr))]
            f = min(len(x), int(0.01 * sr))
            x[-f:] *= np.linspace(1, 0, f)
        d = os.path.join(OUT, group_of(key))
        os.makedirs(d, exist_ok=True)
        name = asset_name(key, i)
        wavfile.write(os.path.join(d, name + ".wav"), sr, (x * 32767).astype(np.int16))
        files.append(f"{group_of(key)}/{name}.wav")
    return files


def main():
    only = sys.argv[1:]
    manifest = []
    old = {}
    if os.path.exists(MANIFEST):
        old = {e["key"]: e for e in json.load(open(MANIFEST, encoding="utf-8"))}
    for key, spec in R.items():
        if only and not any(key.startswith(p) for p in only) and key in old:
            manifest.append(old[key])
            continue
        files = render(key, spec)
        manifest.append(dict(key=key, files=files, soundClass=spec["cls"], attenuation=spec["att"], concurrency=spec["conc"],
                             loop=spec["loop"], volume=spec["vol"], pitchMin=spec["pmin"], pitchMax=spec["pmax"],
                             provisoire=True, source="synthese Tools/Sons/gen_sons.py", desc=spec["desc"]))
        print(f"{key}: {len(files)}")
    with open(MANIFEST, "w", encoding="utf-8") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=1)
    print(f"{len(manifest)} cles, {sum(len(e['files']) for e in manifest)} fichiers")


if __name__ == "__main__":
    main()
