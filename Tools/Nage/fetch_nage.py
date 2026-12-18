# Selva - sons de nage CC0 de Freesound (apercus HQ en mp3, sans compte ni cle d'API).
#   python -I Tools/Nage/fetch_nage.py
# Repris de Tools/Sons/fetch_freesound.py (branche feat/sons) : meme verification de licence.
# Pour chaque recherche de RECHERCHES : resultats filtres « Creative Commons 0 » et duree, tries par note ;
# la page de chaque son est relue pour confirmer la licence CC0 avant de telecharger l'apercu.
# Sortie : SourceAudio/Telechargements/Freesound/<id>.mp3 et sources.json (id, titre, auteur, lien, licence).
import html
import json
import os
import re
import sys
import time
import urllib.parse
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "SourceAudio", "Nage", "Freesound")
UA = "Selva-sound-fetch/1.0"

# Sons choisis a l'ecoute du titre parmi les resultats CC0 (recherches « swimming », « splash »,
# « gasp », « bubbles underwater », « underwater ambience »), relus un par un : licence CC0 verifiee
# sur la page avant le telechargement. cle -> [(auteur, id)]
CHOIX = {
    "Brasse": [("swordofkings128", 398041), ("craigsmith", 675570), ("tbsounddesigns", 530158), ("13FPanska_Marval_Luk", 379334)],
    "Entree": [("Nox_Sound", 585744), ("bruno.auzet", 529793), ("felix.blume", 434978), ("cribbler", 396311)],
    "Sortie": [("Sadiquecat", 844507), ("gis_sweden", 425140)],
    "Plonge": [("SilverIllusionist", 864103), ("Sadiquecat", 739835)],
    "Bulles": [("ristooooo1", 539823), ("jeremy123", 460100), ("BMacZero", 96125), ("BMacZero", 96126)],
    "Halete": [("abrmy", 547906), ("ranman22", 677888), ("9voltfan", 736458)],
    "SousEau": [("Nox_Sound", 482116), ("Merrick079", 567347)],
    "BrasseSous": [("Tim_Verberne", 484187)],
}

def get(url):
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read()


def search(query, dmin, dmax):
    f = 'license:"Creative Commons 0" duration:[%s TO %s]' % (dmin, dmax)
    url = "https://freesound.org/search/?" + urllib.parse.urlencode({"q": query, "f": f, "s": "Rating (highest first)"})
    page = get(url).decode("utf-8", "replace")
    ids = []
    for m in re.finditer(r'href="/people/([^/]+)/sounds/(\d+)/"', page):
        if (m.group(1), m.group(2)) not in ids:
            ids.append((m.group(1), m.group(2)))
    return ids


def sound_info(user, sid):
    url = "https://freesound.org/people/%s/sounds/%s/" % (user, sid)
    page = get(url).decode("utf-8", "replace")
    if "Creative Commons 0" not in page:
        return None
    title = re.search(r"<title>Freesound - (.*?) by ", page)
    prev = re.search(r"https://cdn\.freesound\.org/previews/\d+/%s_\d+-lq\.mp3" % sid, page)
    if not prev:
        return None
    return {
        "id": int(sid),
        "author": user,
        "title": html.unescape(title.group(1)) if title else str(sid),
        "url": url,
        "license": "CC0 1.0 (Creative Commons 0)",
        "preview": prev.group(0).replace("-lq.mp3", "-hq.mp3"),
    }


def main():
    os.makedirs(OUT, exist_ok=True)
    src_path = os.path.join(OUT, "sources.json")
    sources = json.load(open(src_path, encoding="utf-8")) if os.path.exists(src_path) else {}
    for key, picks in CHOIX.items():
        got = [s for s in sources.get(key, []) if os.path.exists(os.path.join(OUT, "%d.mp3" % s["id"]))]
        for user, sid in picks:
            if any(s["id"] == sid for s in got):
                continue
            time.sleep(2.5)
            try:
                info = sound_info(user, str(sid))
            except Exception as ex:
                print("page illisible", key, sid, ex)
                continue
            if not info:
                print("refuse (pas CC0 ou pas d'apercu)", key, sid)
                continue
            time.sleep(1.0)
            try:
                data = get(info["preview"])
            except Exception:
                data = get(info["preview"].replace("-hq.mp3", "-lq.mp3"))
            open(os.path.join(OUT, "%d.mp3" % sid), "wb").write(data)
            got.append(info)
            print("%-11s %8s %-22s %s (%d ko)" % (key, sid, user[:22], info["title"][:50], len(data) // 1024))
        sources[key] = got
        json.dump(sources, open(src_path, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print("termine :", sum(len(v) for v in sources.values()), "sons")


if __name__ == "__main__":
    main()
