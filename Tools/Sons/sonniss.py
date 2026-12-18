# Selva - lecture des archives gratuites Sonniss #GameAudioGDC sans les telecharger en entier.
# Les zip sont lus a distance par requetes HTTP « Range » : on lit le repertoire central, puis
# seulement les fichiers choisis. Licence : https://sonniss.com/gdc-bundle-license/ (usage libre dans
# le jeu, sans attribution ; interdit de redistribuer les sons seuls, donc pas sur la page d'ecoute).
#   python -I Tools/Sons/sonniss.py liste <urls.txt> <index.json>       -> index de tous les fichiers
#   python -I Tools/Sons/sonniss.py extrait <choix.json> <dossier>      -> extrait les fichiers choisis
import io
import json
import os
import sys
import time
import urllib.request
import zipfile

UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0 Safari/537.36"
REF = "https://sonniss.com/gameaudiogdc/"
BLOCK = 1 << 20


class HttpFile(io.RawIOBase):
    def __init__(self, url):
        self.url, self.pos, self.cache = url, 0, {}
        self.size = int(self._req("bytes=0-0").headers["Content-Range"].split("/")[-1])
        self.fetched = 0

    def _req(self, rng):
        for i in range(8):
            try:
                r = urllib.request.urlopen(urllib.request.Request(self.url, headers={"User-Agent": UA, "Referer": REF, "Range": rng}), timeout=120)
                if r.status == 206 and r.headers.get("Content-Range"):
                    return r
                r.close()
                raise IOError("pas de reponse partielle (%s)" % r.status)
            except Exception:
                if i == 7:
                    raise
                time.sleep(3 * (i + 1))

    def seekable(self):
        return True

    def readable(self):
        return True

    def tell(self):
        return self.pos

    def seek(self, off, whence=0):
        self.pos = off if whence == 0 else (self.pos + off if whence == 1 else self.size + off)
        return self.pos

    def _block(self, b):
        if b not in self.cache:
            if len(self.cache) > 64:
                self.cache.clear()
            lo = b * BLOCK
            hi = min(self.size, lo + BLOCK) - 1
            self.cache[b] = self._req("bytes=%d-%d" % (lo, hi)).read()
            self.fetched += len(self.cache[b])
        return self.cache[b]

    def read(self, n=-1):
        if n is None or n < 0:
            n = self.size - self.pos
        n = max(0, min(n, self.size - self.pos))
        out = bytearray()
        while n > 0:
            b, o = divmod(self.pos, BLOCK)
            chunk = self._block(b)[o:o + n]
            out += chunk
            self.pos += len(chunk)
            n -= len(chunk)
        return bytes(out)

    def readinto(self, buf):
        d = self.read(len(buf))
        buf[:len(d)] = d
        return len(d)


def liste(urls_file, out):
    idx = json.load(open(out, encoding="utf-8")) if os.path.exists(out) else {}
    for url in [u.strip() for u in open(urls_file) if u.strip()]:
        if url in idx:
            continue
        try:
            f = HttpFile(url)
            z = zipfile.ZipFile(f)
            idx[url] = {"size": f.size, "files": [[i.filename, i.file_size] for i in z.infolist() if not i.is_dir()]}
            print(len(idx[url]["files"]), round(f.size / 2**30, 2), "Go", url.rsplit("/", 1)[-1], flush=True)
        except Exception as e:
            print("ERREUR", url, e, flush=True)
        json.dump(idx, open(out, "w", encoding="utf-8"))


def extrait(choix_file, dest):
    choix = json.load(open(choix_file, encoding="utf-8"))  # [{url, name, out}]
    par_zip = {}
    for c in choix:
        par_zip.setdefault(c["url"], []).append(c)
    total = 0
    for url, items in par_zip.items():
        f = HttpFile(url)
        z = zipfile.ZipFile(f)
        for c in items:
            p = os.path.join(dest, c["out"])
            if os.path.exists(p):
                continue
            os.makedirs(os.path.dirname(p), exist_ok=True)
            data = z.read(c["name"])
            open(p, "wb").write(data)
        total += f.fetched
        print(len(items), "fichiers,", round(f.fetched / 2**20, 1), "Mo lus :", url.rsplit("/", 1)[-1], flush=True)
    print("TOTAL lu", round(total / 2**20, 1), "Mo")


if __name__ == "__main__":
    {"liste": liste, "extrait": extrait}[sys.argv[1]](*sys.argv[2:])
