# Selva - decoupe et niveau des sons de nage telecharges (fetch_nage.py).
#   python -I Tools/Nage/decoupe_nage.py <ffmpeg.exe>
# Entree : SourceAudio/Nage/Freesound/<id>.mp3 ; sortie : SourceAudio/Nage/Decoupe/S_Nage_<Sorte>_<NN>.wav
# (mono 44,1 kHz 16 bits, fondus courts, crete normalisee). Les morceaux sont choisis sur l'enveloppe
# (pics d'energie) des enregistrements : une brassee, une gerbe, une bulle par fichier.
import os
import subprocess
import sys
import wave

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "SourceAudio", "Nage", "Freesound")
OUT = os.path.join(ROOT, "SourceAudio", "Nage", "Decoupe")
SR = 44100

# sorte -> [(id, debut s, duree s, crete dB)]
DECOUPE = {
    "Brasse": [(530158, 3.30, 1.10, -4), (530158, 5.35, 1.10, -4), (530158, 8.55, 1.10, -4), (530158, 10.05, 1.10, -4), (398041, 0.0, 1.30, -4)],
    "BrasseSous": [(484187, 0.05, 1.30, -6), (484187, 2.95, 1.30, -6), (484187, 6.05, 1.30, -6), (484187, 9.10, 1.30, -6)],
    "Entree": [(585744, 0.0, 2.0, -2), (585744, 5.05, 2.0, -2), (434978, 0.05, 2.2, -2), (529793, 0.2, 2.4, -2), (396311, 0.0, 1.8, -2)],
    "Sortie": [(844507, 0.0, 3.0, -4), (425140, 0.3, 2.2, -4)],
    "Plonge": [(739835, 0.0, 2.1, -3), (864103, 0.0, 2.6, -3)],
    "Bulles": [(539823, 0.80, 0.9, -6), (539823, 2.45, 0.9, -6), (460100, 0.10, 1.6, -6), (96125, 0.0, 0.4, -8), (96126, 0.0, 0.4, -8)],
    "Halete": [(547906, 1.20, 1.9, -3), (677888, 0.0, 0.7, -3), (736458, 0.0, 0.6, -3)],
    "SousEau": [(482116, 0.0, 45.0, -12)],
}


def load(ffmpeg, sid):
    path = os.path.join(SRC, "%d.mp3" % sid)
    raw = subprocess.run([ffmpeg, "-loglevel", "error", "-i", path, "-ac", "1", "-ar", str(SR), "-f", "s16le", "-"], capture_output=True, check=True).stdout
    return np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0


def main():
    ffmpeg = sys.argv[1] if len(sys.argv) > 1 else "ffmpeg"
    os.makedirs(OUT, exist_ok=True)
    cache = {}
    for kind, cuts in DECOUPE.items():
        for n, (sid, start, dur, peak_db) in enumerate(cuts):
            if sid not in cache:
                cache[sid] = load(ffmpeg, sid)
            data = cache[sid]
            a = int(start * SR)
            b = min(len(data), a + int(dur * SR))
            part = data[a:b].copy()
            if len(part) < SR // 20:
                print("trop court", kind, sid)
                continue
            part -= part.mean()
            fade_in = min(len(part) // 4, int(0.008 * SR))
            fade_out = min(len(part) // 3, int((0.5 if kind == "SousEau" else 0.12) * SR))
            part[:fade_in] *= np.linspace(0.0, 1.0, fade_in)
            part[-fade_out:] *= np.linspace(1.0, 0.0, fade_out)
            if kind == "SousEau":
                # Boucle : le debut reprend la fin en fondu enchaine (1 s).
                x = SR
                head = part[:x].copy()
                part = part[x:]
                part[-x:] = part[-x:] * np.linspace(1.0, 0.0, x) + head * np.linspace(0.0, 1.0, x)
            top = float(np.max(np.abs(part))) or 1.0
            part *= (10 ** (peak_db / 20.0)) / top
            name = "S_Nage_%s_%02d.wav" % (kind, n)
            with wave.open(os.path.join(OUT, name), "wb") as w:
                w.setnchannels(1)
                w.setsampwidth(2)
                w.setframerate(SR)
                w.writeframes((np.clip(part, -1, 1) * 32767).astype(np.int16).tobytes())
            print("%-26s %6.2f s  (%d a %.2f s)" % (name, len(part) / SR, sid, start))


if __name__ == "__main__":
    main()
