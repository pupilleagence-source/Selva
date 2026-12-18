# Selva - recupere des sons CC0 de Freesound (apercus HQ en mp3, sans compte ni cle d'API).
#   python -I Tools/Sons/fetch_freesound.py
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
OUT = os.path.join(ROOT, "SourceAudio", "Telechargements", "Freesound")
UA = "Selva-sound-fetch/1.0"

# cle du registre -> (recherche, nombre voulu, duree min s, duree max s)
RECHERCHES = {
    "Amb.JungleJour": ("tropical rainforest birds", 2, 40, 900),
    "Amb.JungleNuit": ("rainforest night ambience insects frogs", 2, 40, 600),
    "Amb.PluieLegere": ("light rain forest", 1, 30, 600),
    "Amb.PluieForte": ("heavy rain downpour", 1, 30, 600),
    "Amb.PluieAbri": ("rain tarp", 1, 20, 900),
    "Amb.Riviere": ("river stream flowing water", 1, 30, 600),
    "Amb.Cascade": ("waterfall", 1, 30, 600),
    "Amb.Vent": ("wind trees leaves", 1, 30, 600),
    "Amb.Grotte": ("cave ambience drips", 1, 30, 600),
    "Amb.Feu": ("campfire crackling", 1, 30, 600),
    "Cuisson": ("frying sizzle", 1, 8, 300),
    "Animal.Ara": ("macaw", 2, 1, 20),
    "Animal.Toucan": ("toucan", 1, 1, 20),
    "Animal.Monkey.Idle": ("howler monkey", 2, 3, 40),
    "Animal.OiseauNuit": ("owl hoot", 1, 1, 20),
    "Arbre.Hache": ("axe chop wood", 3, 0.2, 4),
    "Arbre.Chute": ("tree falling crack", 1, 1, 15),
    "Arbre.Impact": ("tree fall", 1, 0.5, 20),
    "Pas.Herbe": ("footstep grass", 2, 0.1, 30),
    "Pas.Terre": ("footstep dirt", 2, 0.1, 30),
    "Pas.Boue": ("footsteps mud", 1, 0.1, 30),
    "Pas.Eau": ("footsteps water splash", 1, 0.1, 30),
    "Pas.Roche": ("footsteps gravel stone", 1, 0.1, 30),
    "Pas.Sable": ("footsteps sand", 1, 0.1, 30),
    "Pistolet.Tir": ("pistol gunshot", 2, 0.2, 5),
    "M4.Tir": ("rifle gunshot", 2, 0.2, 5),
    "Sniper.Tir": ("sniper rifle shot", 1, 0.2, 6),
    "Arme.Queue": ("gunshot distant echo", 1, 0.5, 8),
    "Boire": ("drinking gulp", 1, 0.3, 6),
    "Manger": ("eating bite chewing", 1, 0.3, 6),
    "Feu.Allume": ("match strike ignite", 1, 0.3, 5),
}
# Passe du 8 decembre au soir (Hugo : plus aucun son de synthese) : sources supplementaires, cle « Src.* ».
RECHERCHES.update({
    "Src.PasHerbe": ("footstep grass single", 4, 0.1, 1.5),
    "Src.PasFeuilles": ("footstep leaves", 3, 0.1, 2),
    "Src.PasTerre": ("footstep dirt single", 3, 0.1, 1.5),
    "Src.PasBoue": ("footstep mud", 3, 0.1, 3),
    "Src.PasSable": ("footstep sand", 3, 0.1, 2),
    "Src.PasEau": ("footstep water splash", 3, 0.1, 2),
    "Src.PasRoche": ("footstep stone", 3, 0.1, 1.5),
    "Src.Saut": ("jump cloth foley", 2, 0.2, 2),
    "Src.Atterrissage": ("landing footsteps", 2, 0.2, 2),
    "Src.VegBuisson": ("bush rustle", 4, 0.3, 5),
    "Src.VegTraverse": ("walking through bushes", 2, 1, 20),
    "Src.VegFeuilles": ("leaves rustle", 3, 0.3, 6),
    "Src.VegHerbe": ("tall grass walk", 2, 0.5, 15),
    "Src.VegBranche": ("branch swish", 2, 0.2, 4),
    "Src.Jaguar": ("jaguar", 3, 0.5, 20),
    "Src.GrandFelin": ("big cat growl", 3, 0.5, 15),
    "Src.Capybara": ("capybara", 2, 0.3, 20),
    "Src.Cobaye": ("guinea pig squeal", 2, 0.3, 10),
    "Src.Pecari": ("peccary", 2, 0.3, 20),
    "Src.Cerf": ("deer bark", 2, 0.3, 10),
    "Src.CerfAlarme": ("deer alarm call", 2, 0.3, 10),
    "Src.Tapir": ("tapir", 2, 0.3, 20),
    "Src.Crocodile": ("crocodile", 2, 0.3, 20),
    "Src.Alligator": ("alligator hiss", 2, 0.3, 10),
    "Src.Capucin": ("capuchin monkey", 2, 0.5, 20),
    "Src.SingeCri": ("monkey scream", 3, 0.3, 10),
    "Src.Serpent": ("snake hiss", 3, 0.3, 6),
    "Src.Hache": ("wood chopping axe", 4, 0.2, 8),
    "Src.ArbreChute": ("tree falling", 3, 1, 15),
    "Src.ArbreCraque": ("tree creak", 2, 0.5, 8),
    "Src.Zombie": ("zombie growl", 3, 0.3, 8),
    "Src.Chuchote": ("creepy whisper", 3, 0.5, 10),
    "Src.RireCreepy": ("creepy laugh", 2, 0.5, 8),
    "Src.Gargouille": ("gurgle throat", 2, 0.3, 6),
    "Src.Souffle": ("heavy breathing monster", 2, 0.5, 8),
    "Src.Douleur": ("male grunt pain", 4, 0.2, 3),
    "Src.Mort": ("male death scream", 2, 0.5, 4),
    "Src.Grotte": ("cave ambience", 1, 30, 600),
    "Src.Goutte": ("water drip cave", 3, 0.2, 4),
    "Src.Buche": ("log drop wood", 3, 0.2, 3),
    "Src.Marteau": ("hammer nail wood", 3, 0.2, 4),
    "Src.Planche": ("wood plank place", 3, 0.2, 3),
    "Src.Corde": ("rope tie knot", 2, 0.3, 4),
    "Src.Pistolet": ("pistol shot", 3, 0.2, 4),
    "Src.ArcBande": ("bow draw string", 2, 0.3, 3),
    "Src.ArcTir": ("bow release arrow", 3, 0.2, 3),
    "Src.Fleche": ("arrow impact wood", 3, 0.1, 2),
    "Src.Harpon": ("speargun", 2, 0.2, 3),
    "Src.LanceFlammes": ("flamethrower", 2, 1, 15),
    "Src.Esquive": ("cloth whoosh", 3, 0.2, 2),
    "Src.MusTension": ("dark ambient drone loop", 2, 20, 240),
    "Src.MusCombat": ("tense percussion loop", 2, 10, 180),
    "Src.MusDanger": ("horror stinger", 2, 1, 10),
    "Src.MusMort": ("sad piano sting", 1, 2, 20),
    "Src.MusDecouverte": ("mysterious discovery music", 1, 2, 30),
    "Src.ArcBande2": ("bow draw creak", 2, 0.3, 3),
    "Src.Arbalete": ("crossbow shot", 2, 0.2, 3),
    "Src.FeuSouffle": ("fire whoosh burst", 2, 0.3, 4),
    "Src.CerfGrunt": ("deer grunt", 2, 0.3, 8),
    "Src.Tapir2": ("tapir whistle", 2, 0.3, 10),
    "Src.Leopard": ("leopard growl", 2, 0.5, 10),
    "Src.Lion": ("lion growl", 3, 0.5, 10),
    "Src.Tambours": ("battle drums loop", 2, 10, 180),
    "Src.Capybara2": ("capybara squeak", 2, 0.3, 10),
})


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
    only = set(sys.argv[1:])
    for key, (query, count, dmin, dmax) in RECHERCHES.items():
        if only and key not in only:
            continue
        got = [s for s in sources.get(key, []) if os.path.exists(os.path.join(OUT, "%d.mp3" % s["id"]))]
        if len(got) >= count:
            continue
        try:
            found = search(query, dmin, dmax)
        except Exception as ex:
            print("recherche impossible", key, ex)
            continue
        for user, sid in found:
            if len(got) >= count:
                break
            if any(s["id"] == int(sid) for s in got):
                continue
            time.sleep(0.7)
            info = sound_info(user, sid)
            if not info:
                continue
            dest = os.path.join(OUT, "%s.mp3" % sid)
            try:
                data = get(info["preview"])
            except Exception:
                data = get(info["preview"].replace("-hq.mp3", "-lq.mp3"))
            open(dest, "wb").write(data)
            info["query"] = query
            got.append(info)
            print("%-22s %8s %-28s %s (%d ko)" % (key, sid, user[:28], info["title"][:50], len(data) // 1024))
        sources[key] = got
        json.dump(sources, open(src_path, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print("termine :", sum(len(v) for v in sources.values()), "sons")


if __name__ == "__main__":
    main()
