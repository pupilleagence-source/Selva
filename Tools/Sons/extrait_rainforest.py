# Selva - extrait les .wav d'origine des SoundWave du Rain Forest Pack (Kaizen Digital Interactive, Fab).
#   python -I Tools/Sons/extrait_rainforest.py <dossier Content/RainforestPack/Audio>
# Un SoundWave importé garde son fichier source (bloc RIFF/WAVE) dans le .uasset : on le recopie tel quel,
# sans ouvrir l'éditeur. Sortie : SourceAudio/Telechargements/RainForestPack/<nom>.wav (non versionné).
# Licence : Fab Standard License (achat de Hugo, 8 déc. 2026), utilisable dans Selva, pas redistribuable seul.
import os
import struct
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "SourceAudio", "Telechargements", "RainForestPack")


def extract(path):
    data = open(path, "rb").read()
    found = []
    pos = 0
    while True:
        i = data.find(b"RIFF", pos)
        if i < 0:
            break
        size = struct.unpack_from("<I", data, i + 4)[0]
        if data[i + 8:i + 12] == b"WAVE" and i + 8 + size <= len(data):
            found.append(data[i:i + 8 + size])
            pos = i + 8 + size
        else:
            pos = i + 4
    return found


def main():
    src = sys.argv[1]
    os.makedirs(OUT, exist_ok=True)
    for name in sorted(os.listdir(src)):
        if not name.startswith("A_") or not name.endswith(".uasset"):
            continue
        waves = extract(os.path.join(src, name))
        for n, w in enumerate(waves):
            out = os.path.join(OUT, name[:-7] + ("" if n == 0 else "_%d" % n) + ".wav")
            open(out, "wb").write(w)
            print(out, len(w))
        if not waves:
            print("aucun RIFF dans", name)


if __name__ == "__main__":
    main()
