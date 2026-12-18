# Selva - import automatique des sons déposés dans le dossier ImportSons (lancé par ImportSons/ImporterSons.bat).
#   python -I Tools/Sons/importer_sons.py [--essai] [--sans-unreal] [--dossier <autre dossier de dépôt>]
#
# Référence des noms : Tools/Sons/liste-sons-selva.txt (la liste de Hugo, codes AMB-001, PAS-017, FOL-002...).
# La table Tools/Sons/correspondance_liste_selva.json (faite par gen_correspondance.py) dit, pour chaque code, à quel
# son du jeu il se rattache, ou qu'il n'a pas encore de place dans le jeu.
#
# Pour chaque fichier audio du dossier (wav, mp3, ogg, flac, aiff, m4a) :
#   1. « S_Pas_Herbe_03.wav » (nom exact d'un fichier du jeu) : remplace ce fichier ;
#   2. « AMB-014 - Ambiance clairière (jour) - 01.wav » (code de la liste + nom) : on vérifie que le nom correspond
#      au code ; s'ils ne correspondent pas, on se fie au nom (et on le dit) ; le son s'ajoute comme variante ;
#   3. « Ambiance clairière (jour).wav » (nom de la liste sans code) : reconnu par le nom ;
#   4. « Pas.Herbe - mon pas.wav » (nom d'un son du jeu) : variante de ce son.
# Jamais de son inventé : si le jeu n'a pas de place pour ce son, ou si le nom n'est pas compris, le fichier va dans
# ImportSons\_a_verifier avec une explication dans A_LIRE.txt.
# Les fichiers importés vont dans ImportSons\_faits\<date>\ avec un journal technique ; le rapport en français
# simple est ImportSons\rapport_import.txt. Licence : .txt du même nom à côté du son, sinon « à préciser par Hugo ».
# Puis import Unreal sans ouvrir l'éditeur (refusé si l'éditeur est ouvert sur ce projet).
import datetime
import json
import os
import re
import shutil
import subprocess
import sys
import traceback
import unicodedata

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DROP = os.path.join(ROOT, "ImportSons")
MAN = os.path.join(ROOT, "Tools", "Sons", "manifest.json")
CORR = os.path.join(ROOT, "Tools", "Sons", "correspondance_liste_selva.json")
OUT = os.path.join(ROOT, "SourceAudio", "Sons")
LIC = os.path.join(ROOT, "ASSETS.md")
UPROJECT = os.path.join(ROOT, "Selva.uproject")
UE_CMD = os.environ.get("SELVA_UE_CMD", r"C:\Users\huglg\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe")
AUDIO = (".wav", ".mp3", ".ogg", ".flac", ".aif", ".aiff", ".m4a")
LIC_TITLE = "## Sons ajoutés par l'import automatique (dossier ImportSons)"

# Ce qu'est chaque son du jeu et où on l'entend, pour le rapport (« ajouté comme 2e variante de ... »).
KEY_FR = {
    "Amb.JungleJour": ("l'ambiance de la jungle en journée", "dehors, le jour, partout sur l'île"),
    "Amb.JungleNuit": ("l'ambiance de la jungle la nuit", "dehors, la nuit, partout sur l'île"),
    "Amb.PluieLegere": ("la pluie légère", "dehors quand il pleut un peu"),
    "Amb.PluieForte": ("la grosse pluie", "dehors pendant les averses"),
    "Amb.PluieAbri": ("la pluie sur un toit", "à l'abri sous un toit quand il pleut"),
    "Amb.Vent": ("le vent dans les arbres", "dehors, plus fort en hauteur"),
    "Amb.Grotte": ("l'ambiance des grottes", "dans les grottes"),
    "Amb.Riviere": ("le bruit des rivières", "près des rivières et ruisseaux"),
    "Amb.Rapides": ("les petits rapides", "près des rapides et du bassin de la cascade"),
    "Amb.Cascade": ("le bruit de la grande cascade", "près de la cascade"),
    "Amb.Mer": ("le ressac de la mer", "près des côtes, à travers la forêt"),
    "Amb.Feu": ("le crépitement du feu de camp", "près d'un feu allumé"),
    "Amb.Goutte": ("les gouttes d'eau en grotte", "dans les grottes, de temps en temps"),
    "Amb.OiseauJour": ("les chants d'oiseaux", "dehors le jour, de temps en temps autour de toi"),
    "Amb.Grenouille": ("les grenouilles et insectes de nuit", "dehors la nuit, de temps en temps autour de toi"),
    "Amb.Craquement": ("les branches qui craquent", "dans la forêt, de temps en temps autour de toi"),
    "Amb.SingeLointain": ("les singes hurleurs au loin", "à l'aube et le soir"),
    "Pas.Terre": ("les pas sur la terre", "quand tu marches sur la terre"),
    "Pas.Herbe": ("les pas dans l'herbe et les feuilles", "quand tu marches dans l'herbe"),
    "Pas.Boue": ("les pas dans la boue", "quand tu marches dans la boue"),
    "Pas.Eau": ("les pas dans l'eau", "quand tu marches dans l'eau peu profonde"),
    "Pas.Roche": ("les pas sur la roche", "quand tu marches sur la roche"),
    "Pas.Bois": ("les pas sur le bois", "quand tu marches sur un plancher en bois"),
    "Pas.Sable": ("les pas dans le sable", "quand tu marches sur le sable"),
    "Pas.Saut": ("le saut", "quand tu sautes"),
    "Pas.Atterrissage": ("l'atterrissage", "quand tu retombes d'un saut ou d'une chute"),
    "Veg.Feuillage": ("le passage dans les feuillages", "quand tu traverses fougères, buissons et palmes"),
    "Veg.Herbe": ("le passage dans les hautes herbes", "quand tu traverses de hautes herbes"),
    "Veg.Branches": ("le passage dans les branches", "quand tu traverses des branches basses"),
    "Arbre.Hache": ("le coup de hache dans un arbre", "quand tu coupes un arbre"),
    "Arbre.Craque": ("l'arbre qui craque", "juste avant qu'un arbre tombe"),
    "Arbre.Chute": ("l'arbre qui tombe", "quand un arbre tombe"),
    "Arbre.Impact": ("le tronc qui frappe le sol", "quand un arbre touche le sol"),
    "Buche.Ramasse": ("ramasser une bûche", "quand tu prends une bûche"),
    "Buche.Pose": ("poser une bûche", "quand tu lâches ou poses une bûche"),
    "Constr.Plan": ("poser un plan de construction", "quand tu poses un plan"),
    "Constr.Depot": ("déposer un matériau sur le chantier", "quand tu ajoutes une ressource à un chantier"),
    "Constr.Piece": ("une pièce qui se construit", "pendant une construction"),
    "Constr.Fini": ("une construction terminée", "quand une construction est finie"),
    "Constr.Annule": ("annuler ou démonter un plan", "quand tu annules un plan"),
    "Craft.Fabrique": ("la fabrication d'un objet", "quand tu fabriques un objet"),
    "Manger": ("manger", "quand tu manges"),
    "Boire": ("boire", "quand tu bois"),
    "Cuisson": ("la viande qui grille", "pendant la cuisson sur le feu"),
    "Feu.Allume": ("le feu qui prend", "quand tu allumes un feu"),
    "Objet.Ramasse": ("ramasser un objet", "quand tu ramasses un objet"),
    "Sac.Ouvre": ("ouvrir le sac", "quand tu ouvres le sac"),
    "Sac.Ferme": ("fermer le sac", "quand tu fermes le sac"),
    "UI.Clic": ("le clic des menus", "quand tu cliques dans un menu"),
    "UI.Survol": ("le survol des menus", "quand tu passes sur un bouton"),
    "UI.Ouvre": ("l'ouverture d'un menu", "quand un menu s'ouvre"),
    "UI.Carte": ("la carte", "quand tu ouvres la carte"),
    "UI.Refus": ("l'action refusée", "quand une action est impossible"),
    "Melee.Swing": ("le coup dans le vide", "quand tu frappes avec une arme"),
    "Melee.SwingLourd": ("le coup lourd", "quand tu fais un coup chargé"),
    "Melee.Blocage": ("le coup bloqué", "quand un coup est paré"),
    "Melee.GardeBrisee": ("la garde brisée", "quand une garde cède"),
    "Impact.Chair": ("le coup dans la chair", "quand un coup touche un ennemi ou un animal"),
    "Impact.Bois": ("le coup sur le bois", "quand un coup touche du bois"),
    "Impact.Pierre": ("le coup sur la pierre", "quand un coup touche de la pierre"),
    "Esquive": ("l'esquive", "quand tu esquives"),
    "Pistolet.Tir": ("le tir de pistolet", "quand on tire au pistolet"),
    "M4.Tir": ("le tir de fusil d'assaut", "quand on tire au M4"),
    "Sniper.Tir": ("le tir de fusil de précision", "quand on tire au fusil de précision"),
    "Arme.Queue": ("l'écho des coups de feu", "après chaque coup de feu"),
    "Arme.Recharge": ("l'arme qu'on arme", "quand tu prends une arme à feu en main"),
    "Arme.Vide": ("le clic à vide", "quand une arme est vide"),
    "Arc.Bande": ("l'arc qu'on bande", "quand tu tends l'arc"),
    "Arc.Relache": ("la flèche qu'on lâche", "quand tu tires à l'arc"),
    "Fleche.Impact": ("la flèche qui se plante", "quand une flèche touche"),
    "Harpon.Tir": ("le tir de harpon", "quand tu tires au harpon"),
    "LanceFlammes.Allume": ("l'allumage du lance-flammes", "quand il s'allume"),
    "LanceFlammes.Boucle": ("le jet de flammes", "pendant le jet"),
    "LanceFlammes.Eteint": ("l'arrêt du lance-flammes", "quand il s'éteint"),
    "Joueur.Douleur": ("la voix de douleur du joueur", "quand ton personnage est blessé"),
    "Joueur.Mort": ("la voix de mort du joueur", "quand ton personnage tombe"),
    "Animal.Ara": ("le cri de l'ara", "dans la forêt, autour de toi"),
    "Animal.Toucan": ("le cri du toucan", "dans la forêt, autour de toi"),
    "Animal.OiseauNuit": ("les oiseaux de nuit", "dehors la nuit"),
    "Mutant.Souffle": ("la respiration des mutants", "quand un mutant est proche"),
    "Mutant.Chuchote": ("les chuchotements des mutants", "quand un mutant est proche"),
    "Mutant.Rire": ("le rire des mutants", "quand un mutant est proche"),
    "Mutant.Os": ("les os qui craquent des mutants", "quand un mutant bouge"),
    "Mutant.Gargouille": ("les gargouillis des mutants", "quand un mutant est proche"),
    "Mutant.PasRapides": ("les pattes de l'Entrelacs", "quand l'Entrelacs se déplace"),
    "Mutant.Alerte": ("le cri d'un mutant qui te repère", "quand un mutant te voit"),
    "Mutant.Attaque": ("l'attaque d'un mutant", "quand un mutant attaque"),
    "Mutant.Douleur": ("la douleur d'un mutant", "quand tu touches un mutant"),
    "Mutant.Mort": ("la mort d'un mutant", "quand un mutant meurt"),
    "Mutant.Granulaire": ("les voix mêlées des mutants", "près des groupes de mutants"),
    "Mus.Decouverte": ("la musique de découverte", "quand tu découvres un lieu"),
    "Mus.Danger": ("la musique de danger", "quand un danger approche"),
    "Mus.Combat": ("la musique de combat", "pendant les combats"),
    "Mus.Tension": ("la musique de tension", "quand l'ambiance devient menaçante"),
    "Mus.Mort": ("la musique de mort", "quand tu meurs"),
    "Mus.Construit": ("la musique de construction finie", "quand une construction est terminée"),
}
ANIMAL_FR = {"Capybara": "du capybara", "Peccary": "du pécari", "Deer": "du cerf", "Tapir": "du tapir", "Caiman": "du caïman",
             "Jaguar": "du jaguar", "Monkey": "du singe", "Snake": "du serpent"}
ACT_FR = {"Idle": "le cri calme", "Alerte": "le cri d'alerte", "Attaque": "le cri d'attaque", "Douleur": "le cri de douleur",
          "Mort": "le cri de mort"}
MOTS_VIDES = {"de", "la", "le", "les", "du", "des", "sur", "en", "un", "une", "au", "aux", "et", "a", "d", "l", "dans"}


def decrire(key):
    if key in KEY_FR:
        return KEY_FR[key]
    p = key.split(".")
    if p[0] == "Animal" and len(p) == 3 and p[1] in ANIMAL_FR:
        return "%s %s" % (ACT_FR.get(p[2], "le cri"), ANIMAL_FR[p[1]]), "quand tu croises cet animal"
    return "le son « %s »" % key, "dans le jeu"


def norm(s):
    s = unicodedata.normalize("NFD", s.lower().replace("œ", "oe").replace("æ", "ae"))
    return "".join(c for c in s if unicodedata.category(c) != "Mn")


def mots(s):
    return {w for w in re.findall(r"[a-z0-9]+", norm(s)) if w not in MOTS_VIDES and (len(w) > 1 or w.isdigit())}


def ressemblance(texte, libelle):
    a, b = mots(texte), mots(libelle)
    if not a or not b:
        return 0.0
    if a <= b:  # le nom du fichier reprend une partie du libellé (« pas herbe » pour « Pas marche sur herbe courte »)
        return 0.6 + 0.4 * len(a) / len(b)
    return len(a & b) / max(len(a), len(b))


def de(quoi):
    for a, b in (("le ", "du "), ("les ", "des ")):
        if quoi.startswith(a):
            return b + quoi[len(a):]
    return "de " + quoi


def ordinal(n):
    return "1re" if n == 1 else "%de" % n


def ffmpeg(src, dst, stereo, trim):
    flt = []
    if trim:
        flt.append("silenceremove=start_periods=1:start_threshold=-55dB:start_silence=0.005,areverse,"
                   "silenceremove=start_periods=1:start_threshold=-60dB:start_silence=0.05,areverse")
    args = ["ffmpeg", "-v", "error", "-y", "-i", src]
    if flt:
        args += ["-af", ",".join(flt)]
    args += ["-ac", "2" if stereo else "1", "-ar", "44100", "-sample_fmt", "s16", dst]
    r = subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0 or not os.path.exists(dst):
        raise RuntimeError((r.stderr or "ffmpeg a échoué").strip().splitlines()[-1][:200])
    if trim:
        r = subprocess.run(["ffmpeg", "-v", "info", "-i", dst, "-af", "volumedetect", "-f", "null", "-"],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
        m = re.search(r"max_volume: (-?[\d.]+) dB", r.stderr or "")
        if m and abs(float(m.group(1)) + 3.0) > 0.5:
            tmp = dst + ".tmp.wav"
            subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", dst, "-af", "volume=%.2fdB" % (-3.0 - float(m.group(1))),
                            "-sample_fmt", "s16", tmp], check=True, capture_output=True)
            os.replace(tmp, dst)


def editor_open_on_project():
    try:
        out = subprocess.run(["powershell", "-NoProfile", "-Command",
                              "Get-CimInstance Win32_Process -Filter \"Name like 'UnrealEditor%'\" | ForEach-Object { $_.CommandLine }"],
                             capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=60).stdout or ""
    except Exception:
        return False
    proj = os.path.normcase(os.path.abspath(UPROJECT))
    for line in out.splitlines():
        if "-run=pythonscript" in line:
            continue
        if proj in os.path.normcase(line.replace("/", "\\")):
            return True
    return False


def source_text(path):
    side = os.path.splitext(path)[0] + ".txt"
    if os.path.exists(side):
        t = open(side, encoding="utf-8", errors="replace").read().strip().replace("\r", "").replace("\n", " ; ")
        return t or "à préciser par Hugo", side
    return "à préciser par Hugo", None


def identifier(base, corr, by_key, by_file):
    """Retourne un dict : key, target_file (si remplacement), code, libelle, note, ou raison (si à vérifier)."""
    if base.lower() in by_file:
        entry, f = by_file[base.lower()]
        return dict(key=entry["key"], target_file=f, libelle=None, code=None, note="")
    m = re.match(r"^([A-Z]+1?-\d{3})\b\s*[-_ ]*\s*(.*)$", base)
    if m:
        code, reste = m.group(1), m.group(2)
        texte = re.sub(r"\s*[-_ ]\s*\d{1,3}\s*$", "", reste).strip(" -_")  # retire « - 01 » à la fin
        if code not in corr and not texte:
            return dict(raison="le code %s n'existe pas dans liste-sons-selva.txt" % code)
        note = ""
        if texte and (code not in corr or ressemblance(texte, corr[code]["libelle"]) < 0.6):
            best = sorted(((ressemblance(texte, v["libelle"]), c) for c, v in corr.items()), reverse=True)[:2]
            if best and best[0][0] >= 0.6 and (len(best) < 2 or best[0][0] > best[1][0]):
                ancien = ("« %s »" % corr[code]["libelle"]) if code in corr else "aucun son de la liste"
                note = "Le code %s (%s) ne correspondait pas au nom « %s » : je me suis fié au nom, c'est %s." % (
                    code, ancien, texte, best[0][1])
                code = best[0][1]
            else:
                ancien = ("le code %s correspond à « %s »" % (code, corr[code]["libelle"])) if code in corr else \
                    "le code %s n'existe pas dans la liste" % code
                return dict(raison="%s, mais le nom du fichier dit « %s » : je n'ai pas su lequel croire. "
                                   "Corrige le code ou le nom, puis remets le fichier dans ImportSons." % (ancien, texte))
        v = corr[code]
        if not v["cle"]:
            return dict(raison="le jeu n'a pas encore de place pour « %s » (%s). Il sera utilisable quand ce son sera "
                               "branché dans le jeu ; garde-le ici." % (v["libelle"], code), note=note)
        return dict(key=v["cle"], target_file=None, code=code, libelle=v["libelle"], note=note, approx=v["approx"])
    first = re.split(r"\s+-\s+|\s", base)[0]
    if first in by_key:
        return dict(key=first, target_file=None, code=None, libelle=None, note="")
    # Nom de la liste sans code (« Ambiance clairière (jour) - 01 »).
    texte = re.sub(r"\s*[-_ ]\s*\d{1,3}\s*$", "", base).strip(" -_")
    best = sorted(((ressemblance(texte, v["libelle"]), c) for c, v in corr.items()), reverse=True)[:2]
    if best and best[0][0] >= 0.8 and (len(best) < 2 or best[0][0] > best[1][0]):
        code = best[0][1]
        v = corr[code]
        if not v["cle"]:
            return dict(raison="le jeu n'a pas encore de place pour « %s » (%s). Garde-le ici." % (v["libelle"], code))
        return dict(key=v["cle"], target_file=None, code=code, libelle=v["libelle"], note="Reconnu par son nom : %s." % code,
                    approx=v["approx"])
    return dict(raison="nom pas reconnu. Mets devant le code de liste-sons-selva.txt, par exemple "
                       "« AMB-014 - Ambiance clairière (jour) - 01.wav ».")


def main(argv):
    global DROP
    essai = "--essai" in argv
    sans_unreal = "--sans-unreal" in argv or essai
    if "--dossier" in argv:
        DROP = os.path.abspath(argv[argv.index("--dossier") + 1])
    os.makedirs(DROP, exist_ok=True)
    if shutil.which("ffmpeg") is None:
        print("\nJe ne trouve pas ffmpeg sur ce PC : c'est lui qui convertit les sons.\n"
              "Rien n'a été importé. Préviens Claude.\n")
        return 3
    if not os.path.exists(CORR):
        print("\nLa table de correspondance est absente (%s).\nRien n'a été importé. Préviens Claude.\n" % CORR)
        return 3
    if not sans_unreal and editor_open_on_project():
        print("\nUnreal est ouvert sur ce projet (%s).\nFerme-le, puis relance ImporterSons.bat : rien n'a été importé.\n" % ROOT)
        return 2
    manifest = json.load(open(MAN, encoding="utf-8"))
    corr = json.load(open(CORR, encoding="utf-8"))
    by_key = {e["key"]: e for e in manifest}
    by_file = {}
    for e in manifest:
        for f in e["files"]:
            by_file[os.path.splitext(os.path.basename(f))[0].lower()] = (e, f)
    files = sorted(f for f in os.listdir(DROP) if f.lower().endswith(AUDIO) and os.path.isfile(os.path.join(DROP, f)))
    stamp = datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S")
    done_dir = os.path.join(DROP, "_faits", stamp)
    check_dir = os.path.join(DROP, "_a_verifier")
    lignes, a_verifier, tech, lic_lines, a_ranger = [], [], [], [], []
    for name in files:
        src = os.path.join(DROP, name)
        base = os.path.splitext(name)[0].strip()
        r = identifier(base, corr, by_key, by_file)
        if "raison" in r:
            a_verifier.append((name, r["raison"], r.get("note", "")))
            continue
        key, entry = r["key"], by_key[r["key"]]
        target_file = r["target_file"]
        if target_file is None:
            stem = "S_" + key.replace(".", "_")
            group = entry["files"][0].split("/")[0] if entry["files"] else key.split(".")[0]
            used = {os.path.basename(f) for f in entry["files"]}
            i = 0
            while "%s_%02d.wav" % (stem, i) in used:
                i += 1
            target_file = "%s/%s_%02d.wav" % (group, stem, i)
        stereo = entry["loop"] and not entry["attenuation"]
        dst = os.path.join(OUT, target_file.replace("/", os.sep))
        if not essai:
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            try:
                ffmpeg(src, dst, stereo, trim=not entry["loop"])
            except Exception as ex:
                a_verifier.append((name, "je n'ai pas réussi à lire ce fichier audio (%s). Est-il abîmé ?" % ex, ""))
                continue
        replaced = target_file in entry["files"]
        if not replaced:
            entry["files"].append(target_file)
        num = entry["files"].index(target_file) + 1
        entry["provisoire"] = False
        origin, side = source_text(src)
        fsrc = entry.get("fileSources", [])
        fsrc = (fsrc + [entry.get("source", "")] * len(entry["files"]))[:len(entry["files"])]
        fsrc[num - 1] = "%s (import automatique : %s)" % (name, origin)
        entry["fileSources"] = fsrc
        entry["source"] = (entry.get("source", "") + " ; " if entry.get("source") else "") + "%s (import du %s : %s)" % (name, stamp[:10], origin)
        lic_lines.append("| %s | %s | %s | %s |" % (key, os.path.basename(target_file), name, origin))
        quoi, ou = decrire(key)
        titre = r["libelle"] or os.path.splitext(name)[0]
        if replaced:
            l = "- %s : remplace la %s version %s. Tu l'entendras %s." % (titre, ordinal(num), de(quoi), ou)
        else:
            l = "- %s : ajouté comme %s variante %s (le jeu en tire une au hasard). Tu l'entendras %s." % (
                titre, ordinal(num), de(quoi), ou)
        if r.get("approx"):
            l += " Remarque : %s." % r["approx"]
        if r.get("note"):
            l += " " + r["note"]
        if origin == "à préciser par Hugo":
            l += " Licence : à préciser (pas de fichier .txt à côté)."
        lignes.append(l)
        tech.append("%s -> %s (clé %s%s)" % (name, target_file, key, ", code %s" % r["code"] if r.get("code") else ""))
        a_ranger.append((src, side))
    n_ok = len(lignes)
    unreal = None
    if n_ok and not essai:
        # On enregistre d'abord le registre et les licences, puis seulement on range les fichiers.
        json.dump(manifest, open(MAN, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
        lic = open(LIC, encoding="utf-8").read() if os.path.exists(LIC) else "# Licences des assets\n"
        if LIC_TITLE not in lic:
            lic = lic.rstrip() + "\n\n" + LIC_TITLE + "\n\nSource et licence lues dans le fichier .txt de même nom déposé avec le son ; " \
                  "sinon « à préciser par Hugo ».\n\n| Clé | Fichier du jeu | Fichier déposé | Source et licence |\n|---|---|---|---|\n"
        open(LIC, "w", encoding="utf-8").write(lic.rstrip() + "\n" + "\n".join(lic_lines) + "\n")
        os.makedirs(done_dir, exist_ok=True)
        for src, side in a_ranger:
            shutil.move(src, os.path.join(done_dir, os.path.basename(src)))
            if side:
                shutil.move(side, os.path.join(done_dir, os.path.basename(side)))
        if not sans_unreal:
            if not os.path.exists(UE_CMD):
                unreal = (1, "Unreal introuvable (%s)" % UE_CMD)
            else:
                log = os.path.join(done_dir, "unreal.log")
                print("Import dans Unreal en cours (une à deux minutes)...")
                p = subprocess.run([UE_CMD, UPROJECT, "-run=pythonscript", "-script=" + os.path.join(ROOT, "Tools", "Sons", "import_sons.py"),
                                    "-unattended", "-nosplash", "-nullrhi", "-abslog=" + log],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                unreal = (p.returncode, log)
    if a_verifier and not essai:
        os.makedirs(check_dir, exist_ok=True)
        with open(os.path.join(check_dir, "A_LIRE.txt"), "a", encoding="utf-8-sig") as f:
            f.write("\nImport du %s\n" % stamp.replace("_", " à "))
            for name, raison, note in a_verifier:
                f.write("- %s : %s%s\n" % (name, raison, (" " + note) if note else ""))
        for name, _, _ in a_verifier:
            src = os.path.join(DROP, name)
            shutil.move(src, os.path.join(check_dir, name))
            side = os.path.splitext(src)[0] + ".txt"
            if os.path.exists(side):
                shutil.move(side, os.path.join(check_dir, os.path.basename(side)))
    # --- rapport en français simple ---
    L = ["Import des sons du %s%s" % (stamp[:10], " (ESSAI : rien n'a été modifié)" if essai else ""), ""]
    if not files:
        L.append("Aucun son dans le dossier ImportSons : dépose tes fichiers puis relance ImporterSons.bat.")
    if lignes:
        L.append("Sons ajoutés au jeu (%d) :" % n_ok)
        L += lignes
        L.append("")
    if a_verifier:
        L.append("Mis de côté dans le dossier _a_verifier (%d) :" % len(a_verifier))
        L += ["- %s : %s%s" % (n, r, (" " + nt) if nt else "") for n, r, nt in a_verifier]
        L.append("")
    if unreal is not None:
        if unreal[0] == 0:
            L.append("C'est prêt : lance le jeu pour les entendre.")
        else:
            L.append("Attention : la dernière étape (import dans Unreal) a échoué. Ferme Unreal s'il est ouvert, "
                     "puis préviens Claude : les sons sont convertis mais le jeu ne les a pas encore.")
    elif n_ok and essai:
        L.append("C'était un essai : relance sans --essai pour importer pour de vrai.")
    txt = "\n".join(L).rstrip() + "\n"
    if not essai:
        open(os.path.join(DROP, "rapport_import.txt"), "w", encoding="utf-8-sig").write(txt)
        if n_ok:
            with open(os.path.join(done_dir, "journal_technique.txt"), "w", encoding="utf-8") as f:
                f.write("\n".join(tech) + "\n")
                if unreal is not None:
                    f.write("Unreal : code %d, journal %s\n" % unreal)
    print(txt)
    return 0


def lancer():
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass
    try:
        return main(sys.argv[1:])
    except Exception:
        stamp = datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S")
        path = None
        for d in (DROP, os.path.join(ROOT, "ImportSons"), ROOT):
            try:
                path = os.path.join(d, "erreur_import_%s.txt" % stamp)
                open(path, "w", encoding="utf-8").write(traceback.format_exc())
                break
            except Exception:
                path = "(impossible d'écrire le détail)"
        print("\nL'import s'est arrêté sur une erreur imprévue.\n"
              "Tes fichiers n'ont pas été perdus : ceux qui ne sont pas dans _faits sont toujours dans ImportSons.\n"
              "Envoie à Claude le fichier : %s\n" % path)
        return 1


if __name__ == "__main__":
    sys.exit(lancer())
