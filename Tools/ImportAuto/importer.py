# Selva - import automatique des modeles 3D, personnages, animations et textures deposes dans ImportModeles\.
#   python -I Tools\ImportAuto\importer.py            importe (editeur Unreal ferme)
#   python -I Tools\ImportAuto\importer.py --essai    dit ce qui serait fait, sans rien modifier
#   python -I Tools\ImportAuto\importer.py --annuler  defait le dernier import (remet les anciennes versions)
#   --dossier <chemin>  autre dossier de depot (pour les essais)
# Etapes : lecture de chaque fichier par Blender (squelette, animations, taille), puis import par Unreal sans fenetre
# (Tools/ImportAuto/ue_import.py), puis rapport en francais simple et rangement des fichiers.
import datetime
import json
import os
import re
import shutil
import subprocess
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
UPROJECT = os.path.join(ROOT, "Selva.uproject")
UE_CMD = os.environ.get("SELVA_UE_CMD", r"C:\Users\huglg\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe")
BLENDER = os.environ.get("SELVA_BLENDER", r"C:\Program Files\Blender Foundation\Blender 5.2\blender.exe")
WORK = os.path.join(ROOT, "Saved", "ImportAuto")

MODELS = (".fbx", ".glb", ".gltf", ".obj", ".blend")
IMAGES = (".png", ".jpg", ".jpeg", ".tga", ".tif", ".tiff", ".exr", ".bmp", ".psd")
NL = "\n"
IGNORE = ("lisezmoi.txt", "rapport_import.txt", "desktop.ini", "thumbs.db")
PREFIX_GENRE = {"sm": "objet", "sk": "personnage", "a": "animation", "anim": "animation", "t": "texture"}
GENRE_FR = {"objet": "objet (décor ou objet fixe)", "personnage": "personnage ou créature (avec squelette)",
            "animation": "animation", "texture": "textures"}
KIND_FR = {"BaseColor": "couleur", "Normal": "relief (normal)", "Roughness": "rugosité", "Metallic": "métal", "AO": "occlusion"}
SUFFIX_KIND = [
    ("basecolor", "BaseColor"), ("base_color", "BaseColor"), ("albedo", "BaseColor"), ("diffuse", "BaseColor"),
    ("couleur", "BaseColor"), ("color", "BaseColor"), ("col", "BaseColor"), ("bc", "BaseColor"), ("d", "BaseColor"),
    ("normalgl", "Normal"), ("normaldx", "Normal"), ("normal", "Normal"), ("nrm", "Normal"), ("nor", "Normal"), ("n", "Normal"),
    ("roughness", "Roughness"), ("rugosite", "Roughness"), ("rough", "Roughness"), ("r", "Roughness"),
    ("metallic", "Metallic"), ("metalness", "Metallic"), ("metal", "Metallic"), ("m", "Metallic"),
    ("ambientocclusion", "AO"), ("occlusion", "AO"), ("ao", "AO"),
    ("orm", "ORM"), ("arm", "ORM"),
]


def ascii_name(s):
    s = unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode()
    s = re.sub(r"[^A-Za-z0-9_]+", "_", s).strip("_")
    return s or "Sans_nom"


def split_prefix(base):
    m = re.match(r"^(SM|SK|A|ANIM|T)_(.+)$", base, re.I)
    if m:
        return m.group(1).lower(), m.group(2)
    return "", base


def texture_kind(base):
    """'SM_Caisse_BaseColor' -> ('SM_Caisse', 'BaseColor')."""
    m = re.match(r"^(.*?)[_\- .]([A-Za-z]+)$", base)
    if not m:
        return base, None
    stem, suf = m.group(1), m.group(2).lower()
    for s, k in SUFFIX_KIND:
        if suf == s:
            return stem, k
    return base, None


def editor_open_on_project():
    try:
        out = subprocess.run(["powershell", "-NoProfile", "-Command",
                              "Get-CimInstance Win32_Process -Filter \"Name like 'UnrealEditor%'\" | ForEach-Object { $_.CommandLine }"],
                             capture_output=True, text=True, encoding="utf-8", errors="replace").stdout
    except Exception:
        return False
    me = os.path.normcase(os.path.abspath(UPROJECT))
    for line in out.splitlines():
        if "-run=" in line:
            continue
        m = re.search(r'"?([A-Za-z]:\\[^"]+?\.uproject)"?', line)
        if m and os.path.normcase(os.path.abspath(m.group(1))) == me:
            return True
    return False


MAX_MO = 300      # au-dela, l import Interchange dure des heures
MAX_ANIMS = 60    # 1150 animations d un coup : 28 s chacune au debut, 5 min chacune apres 500


def blender_inspect(path, prepare):
    out_json = os.path.join(WORK, "lecture_%s.json" % ascii_name(os.path.basename(path)))
    args = [BLENDER, "-b", "--factory-startup", "--python", os.path.join(HERE, "blender_inspecter.py"), "--", path, out_json]
    if prepare:
        args.append(prepare)
    if os.path.exists(out_json):
        os.remove(out_json)
    subprocess.run(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=600)
    if not os.path.exists(out_json):
        return {"ok": False, "erreur": "Blender n'a rien rendu"}
    return json.load(open(out_json, encoding="utf-8"))


def split_orm(path, stem):
    """Carte ORM/ARM (occlusion, rugosite, metal dans R, V, B) -> trois cartes separees."""
    from PIL import Image
    im = Image.open(path).convert("RGB")
    r, g, b = im.split()
    outs = []
    for ch, kind in ((r, "AO"), (g, "Roughness"), (b, "Metallic")):
        p = os.path.join(WORK, "%s_%s.png" % (ascii_name(stem), kind))
        ch.save(p)
        outs.append((p, kind))
    return outs


def plan(drop):
    """Liste les fichiers deposes et les regroupe : modeles (avec leurs textures), jeux de textures, refus."""
    files = []
    for dirpath, dirs, names in os.walk(drop):
        dirs[:] = [d for d in dirs if not d.startswith("_")]
        for n in names:
            if n.lower() in IGNORE or n.lower().endswith(".bat") or n.lower().endswith(".txt") and os.path.exists(os.path.join(dirpath, os.path.splitext(n)[0])):
                continue
            files.append(os.path.join(dirpath, n))
    models, images, refused = [], [], []
    for f in files:
        ext = os.path.splitext(f)[1].lower()
        if ext in MODELS:
            models.append(f)
        elif ext in IMAGES:
            images.append(f)
        elif ext == ".txt":
            continue  # note texte posee a cote d'un fichier
        elif ext in (".zip", ".rar", ".7z"):
            refused.append((f, "archive compressée : dézippe-la dans ce dossier puis relance"))
        elif ext in (".max", ".ma", ".mb", ".c4d", ".3ds", ".dae", ".stl", ".ply", ".usd", ".usdz", ".abc"):
            refused.append((f, "format %s non pris en charge : exporte-le en FBX (ou GLB) depuis ton logiciel" % ext))
        else:
            refused.append((f, "ce n'est ni un modèle 3D (fbx, glb, gltf, obj, blend) ni une image"))
    # textures rattachees a un modele : meme nom de base (prefixe SM_/SK_/T_ ignore), par exemple
    # SM_Caisse.fbx + SM_Caisse_BaseColor.png ou T_Caisse_Normal.png
    model_keys = {}
    for m in models:
        _, rest = split_prefix(os.path.splitext(os.path.basename(m))[0])
        model_keys[ascii_name(rest).lower()] = m
    companions = {m: [] for m in models}
    sets = {}
    for img in images:
        base = os.path.splitext(os.path.basename(img))[0]
        stem, kind = texture_kind(base)
        _, rest = split_prefix(stem)
        key = ascii_name(rest).lower()
        if kind and key in model_keys:
            companions[model_keys[key]].append((img, kind, base))
        elif kind:
            sets.setdefault(key, {"stem": stem, "cartes": []})["cartes"].append((img, kind, base))
        else:
            # image seule sans genre reconnu : texture de couleur (ou remplacement d'une texture du jeu par son nom)
            sets.setdefault(ascii_name(base).lower(), {"stem": base, "cartes": []})["cartes"].append((img, "BaseColor", base))
    return models, companions, sets, refused


def tex_block(stem, cards, notes):
    cartes = []
    for (img, kind, base) in cards:
        if kind == "ORM":
            try:
                for p, k in split_orm(img, stem):
                    cartes.append({"chemin": p, "genre": k, "nom": "T_%s_%s" % (ascii_name(split_prefix(stem)[1]), k), "source": img})
                notes.append("carte %s découpée en occlusion, rugosité et métal" % os.path.basename(img))
            except Exception as ex:
                notes.append("carte %s illisible (%s)" % (os.path.basename(img), ex))
            continue
        nm = "T_%s_%s" % (ascii_name(split_prefix(stem)[1]), kind)
        cartes.append({"chemin": img, "genre": kind, "nom": nm, "source": img})
    return {"nom": ascii_name(split_prefix(stem)[1]), "cartes": cartes}


def describe_size(cm):
    if not cm:
        return ""
    def f(v):
        return ("%.0f cm" % v) if v < 100 else ("%.2f m" % (v / 100)).replace(".", ",")
    x, y, z = cm
    return "%s × %s, hauteur %s" % (f(x), f(y), f(z))


def ue_run(log):
    p = subprocess.run([UE_CMD, UPROJECT, "-run=pythonscript", "-script=" + os.path.join(HERE, "ue_import.py").replace("\\", "/"),
                        "-unattended", "-nosplash", "-nullrhi", "-abslog=" + log],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return p.returncode


def content_files(pkg):
    rel = pkg[len("/Game/"):].replace("/", os.sep)
    base = os.path.join(ROOT, "Content", rel)
    return [base + e for e in (".uasset", ".uexp", ".ubulk") if os.path.exists(base + e)]


def annuler(drop):
    sd = os.path.join(drop, "_sauvegardes")
    todo = sorted(f for f in (os.listdir(sd) if os.path.isdir(sd) else []) if f.startswith("import_") and f.endswith(".json"))
    last = os.path.join(sd, todo[-1]) if todo else ""
    if not last:
        print("Rien à annuler : aucun import enregistré.")
        return 1
    if editor_open_on_project():
        print("Unreal est ouvert sur ce projet : ferme-le, puis relance.")
        return 1
    d = json.load(open(last, encoding="utf-8"))
    n_del = n_rest = 0
    for pkg in d.get("crees", []):
        for f in content_files(pkg):
            os.remove(f)
            n_del += 1
    bdir = os.path.join(d["sauvegardes"], "Content")
    for dirpath, _, names in os.walk(bdir):
        for n in names:
            src = os.path.join(dirpath, n)
            dst = os.path.join(ROOT, "Content", os.path.relpath(src, bdir))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(src, dst)
            n_rest += 1
    for src, dst in d.get("deplaces", []):
        if os.path.exists(dst) and not os.path.exists(src):
            os.makedirs(os.path.dirname(src), exist_ok=True)
            shutil.move(dst, src)
    # dossiers devenus vides
    for top in (os.path.join(ROOT, "Content", "Importes"), os.path.join(drop, "_faits")):
        for dirpath, dirs, names in sorted(os.walk(top), key=lambda t: -len(t[0])):
            if not os.listdir(dirpath) and dirpath != top:
                os.rmdir(dirpath)
    os.rename(last, last.replace("import_", "annule_"))
    print("Import du %s annulé : %d fichiers supprimés, %d fichiers remis comme avant ; tes fichiers sont revenus dans le dossier."
          % (d.get("date", "?"), n_del, n_rest))
    return 0


def main(argv):
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    essai = "--essai" in argv
    drop = os.path.join(ROOT, "ImportModeles")
    if "--dossier" in argv:
        drop = os.path.abspath(argv[argv.index("--dossier") + 1])
    if "--annuler" in argv:
        return annuler(drop)
    os.makedirs(WORK, exist_ok=True)
    for f in os.listdir(WORK):
        if f.startswith(("lecture_", "reciblee_", "prepare_")) or f in ("resultat.json",):
            try:
                os.remove(os.path.join(WORK, f))
            except OSError:
                pass
    stamp = datetime.datetime.now()
    date_txt = stamp.strftime("%d/%m/%Y %H:%M")
    models, companions, sets, refused = plan(drop)
    if not models and not sets and not refused:
        print("Le dossier ImportModeles est vide : dépose tes fichiers dedans puis relance.")
        return 0
    if not essai and editor_open_on_project():
        print("Unreal est ouvert sur ce projet : ferme-le (après avoir enregistré), puis relance l'import.")
        return 1
    print("Lecture des fichiers...")
    items, refus = [], list(refused)
    notes_by_id = {}
    for i, m in enumerate(sorted(models)):
        base = os.path.splitext(os.path.basename(m))[0]
        pre, rest = split_prefix(base)
        ext = os.path.splitext(m)[1].lower()
        prep = os.path.join(WORK, "prepare_%d.fbx" % i)
        mo = os.path.getsize(m) / 1e6
        if mo > MAX_MO:
            refus.append((m, "fichier trop lourd (%d Mo, limite %d Mo) : Unreal mettrait des heures, voire des jours. "
                             "Sépare-le dans Blender : le modèle seul, puis une animation par fichier" % (mo, MAX_MO)))
            continue
        info = blender_inspect(m, prep if ext == ".blend" else "")
        if info.get("ok") and len(info.get("animations") or []) > MAX_ANIMS:
            refus.append((m, "le fichier contient %d animations (limite %d par fichier) : Unreal ralentit à chaque animation "
                             "et ne finirait pas. Sépare-les dans Blender en plusieurs fichiers" % (len(info["animations"]), MAX_ANIMS)))
            continue
        notes = []
        if not info.get("ok"):
            if ext == ".blend":
                refus.append((m, "Blender n'a pas pu ouvrir ce fichier (%s)" % info.get("erreur", "")))
                continue
            notes.append("lecture préalable impossible (%s) : on se fie au nom" % info.get("erreur", ""))
        # genre : prefixe du nom, sinon contenu du fichier
        g_file = ""
        if info.get("ok"):
            if info["squelette"] and info["maillages"] > 0 and info["maillages_lies"] > 0:
                g_file = "personnage"
            elif info["squelette"] and info["animations"] and info["maillages_lies"] == 0:
                g_file = "animation"
            elif info["maillages"] > 0:
                g_file = "objet"
        genre = PREFIX_GENRE.get(pre, "")
        if genre == "texture":
            genre = ""
        if not genre:
            genre = g_file
            if genre:
                notes.append("pas de préfixe dans le nom : reconnu comme %s d'après son contenu" % GENRE_FR[genre])
        elif g_file and genre != g_file:
            if genre == "animation" and g_file == "personnage" and info["animations"]:
                notes.append("le fichier contient aussi un modèle : seule l'animation est prise")
            elif genre == "objet" and g_file == "personnage":
                notes.append("le fichier a un squelette : il est importé comme objet fixe, sans animation (préfixe SM_)")
            elif genre in ("personnage", "animation") and g_file == "objet":
                refus.append((m, "le nom dit %s mais le fichier n'a pas de squelette" % GENRE_FR[genre]))
                continue
        if not genre:
            refus.append((m, "je n'ai trouvé ni maillage ni animation dans ce fichier"))
            continue
        if genre == "animation" and info.get("ok") and not info["animations"]:
            refus.append((m, "le fichier n'a aucune image d'animation"))
            continue
        # nom de l'element dans le jeu
        nom = ascii_name(base)
        if not pre:
            nom = {"objet": "SM_", "personnage": "SK_", "animation": "A_"}[genre] + nom
        # un fichier sans prefixe peut aussi porter le nom exact d'un element du jeu : essai des deux noms cote Unreal
        item = {"id": i, "fichier": os.path.relpath(m, drop), "chemin": m, "genre": genre, "nom_asset": nom,
                "nom_brut": ascii_name(base), "info": info if info.get("ok") else {}, "textures": None}
        if genre == "animation" and info.get("ok") and info["squelette"] and info["maillages_lies"] == 0:
            # squelette sans maillage : Blender ajoute un minuscule maillage porteur (Unreal en a besoin pour le reciblage)
            prep2 = os.path.join(WORK, "prepare_%d.fbx" % i)
            info2 = blender_inspect(m, prep2) if ext != ".blend" else info
            if info2.get("fbx_prepare") and os.path.exists(info2["fbx_prepare"]):
                item["fbx_prepare_reciblage"] = info2["fbx_prepare"]
        if ext == ".blend":
            item["fbx_prepare"] = info.get("fbx_prepare", "")
        if companions.get(m):
            item["textures"] = tex_block(rest, companions[m], notes)
        notes_by_id[i] = notes
        items.append(item)
    for j, (key, s) in enumerate(sorted(sets.items())):
        notes = []
        tb = tex_block(s["stem"], s["cartes"], notes)
        nom = ascii_name(s["stem"]) if len(s["cartes"]) == 1 else tb["nom"]
        if len(s["cartes"]) == 1:
            nom = ascii_name(os.path.splitext(os.path.basename(s["cartes"][0][0]))[0])
        iid = 1000 + j
        items.append({"id": iid, "fichier": ", ".join(os.path.relpath(c[0], drop) for c in s["cartes"]),
                      "chemins": [c[0] for c in s["cartes"]], "genre": "texture", "nom_asset": nom, "textures": tb, "info": {}})
        notes_by_id[iid] = notes
    # ----- import par Unreal
    bdir = os.path.join(drop, "_sauvegardes", stamp.strftime("%Y-%m-%d_%Hh%M"))
    job = {"essai": essai, "sauvegardes": bdir, "fichiers": items}
    for it in items:
        # pour le reciblage d'une animation sans maillage, Unreal lit la version preparee
        if it.get("fbx_prepare_reciblage"):
            it["fbx_prepare_anim"] = it["fbx_prepare_reciblage"]
    json.dump(job, open(os.path.join(WORK, "travail.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    results = {}
    if items:
        print("Import dans Unreal (sans fenêtre, en général une à trois minutes ; plus long pour les gros fichiers)...")
        log = os.path.join(WORK, "unreal.log")
        rc = ue_run(log)
        rpath = os.path.join(WORK, "resultat.json")
        if os.path.exists(rpath):
            out = json.load(open(rpath, encoding="utf-8"))
            for r in out.get("resultats", []):
                results[r["id"]] = r
            if out.get("erreur"):
                print("Unreal a signalé une erreur générale (détail dans Saved\\ImportAuto\\unreal.log).")
        else:
            print("Unreal n'a rien rendu (code %s) : rien n'a été modifié. Détail dans Saved\\ImportAuto\\unreal.log." % rc)
    # ----- rapport et rangement
    lines = ["IMPORT DU %s%s" % (date_txt, "  (ESSAI : rien n'a été modifié)" if essai else ""), ""]
    done_dir = os.path.join(drop, "_faits", stamp.strftime("%Y-%m-%d_%Hh%M"))
    check_dir = os.path.join(drop, "_a_verifier")
    moved, created, check_lines = [], [], []
    n_ok = n_check = n_rep = 0

    def move(src, dst_dir):
        if essai or not os.path.exists(src):
            return
        rel = os.path.relpath(src, drop)
        dst = os.path.join(dst_dir, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        if os.path.exists(dst):
            os.remove(dst)
        shutil.move(src, dst)
        moved.append((src, dst))
        note = os.path.splitext(src)[0] + ".txt"
        if os.path.exists(note):
            shutil.move(note, os.path.splitext(dst)[0] + ".txt")

    for it in items:
        r = results.get(it["id"])
        notes = notes_by_id.get(it["id"], [])
        srcs = it.get("chemins") or [it["chemin"]] + [c["source"] for c in ((it.get("textures") or {}).get("cartes") or [])]
        srcs = list(dict.fromkeys(srcs))
        head = "• " + it["fichier"]
        if r is None:
            lines += [head, "   NON FAIT : Unreal n'a pas traité ce fichier (voir Saved\\ImportAuto\\unreal.log). Il reste dans le dossier.", ""]
            continue
        st = r.get("statut")
        rem = notes + r.get("remarques", [])
        if essai:
            if r.get("remplace"):
                lines += [head, "   remplacerait l'élément du jeu %s" % r["cibles"][0]]
                if r.get("ou"):
                    lines.append("   visible en jeu dans : " + " ; ".join(r["ou"]))
            elif r.get("cibles"):
                lines += [head, "   À VÉRIFIER : plusieurs éléments du jeu portent ce nom : " + ", ".join(r["cibles"])]
            else:
                lines += [head, "   serait importé comme nouvel élément : %s « %s »" % (GENRE_FR[it["genre"]], it["nom_asset"])]
                if it["genre"] == "animation":
                    lines.append("   " + ("même squelette que le personnage : import direct" if r.get("compatible") else "squelette différent : serait reciblée sur le personnage"))
            for n in rem:
                lines.append("   - " + n)
            lines.append("")
            continue
        if st in ("importe", "remplace"):
            n_ok += 1
            n_rep += st == "remplace"
            created += r.get("crees", [])
            asset = r.get("asset", "")
            folder_ui = asset.replace("/Game/", "Content > ").rsplit("/", 1)[0].replace("/", " > ")
            if st == "remplace":
                lines.append(head)
                lines.append("   REMPLACE l'élément du jeu « %s » (%s)." % (asset.rsplit("/", 1)[1], folder_ui))
                if r.get("ou"):
                    lines.append("   Tu le verras en jeu : " + " ; ".join(r["ou"]) + ".")
                else:
                    lines.append("   Je n'ai trouvé aucune carte ni aucun code qui l'utilise : il est remplacé, mais tu ne le verras peut-être nulle part.")
                lines.append("   L'ancienne version est gardée (AnnulerDernierImport.bat la remet).")
            else:
                g = it["genre"]
                lines.append(head)
                lines.append("   %s « %s »." % ({"objet": "NOUVEL OBJET", "personnage": "NOUVEAU PERSONNAGE", "animation": "NOUVELLE ANIMATION", "texture": "NOUVEAU MATÉRIAU"}[g], asset.rsplit("/", 1)[1]))
                lines.append("   Dans l'éditeur : %s." % folder_ui)
                if g == "animation":
                    lines.append("   Le jeu ne la joue pas encore : pour qu'elle remplace une animation du jeu, donne au fichier le nom de"
                                 " celle-ci (liste dans LISEZMOI), ou demande-moi de la brancher.")
                elif g == "texture":
                    lines.append("   Le jeu ne l'utilise pas encore : c'est un matériau prêt à poser sur un objet.")
                else:
                    lines.append("   Le jeu ne l'utilise pas encore : il est prêt à être posé dans une carte"
                                 " (ou donne au fichier le nom d'un élément du jeu pour le remplacer).")
            if r.get("taille_cm"):
                lines.append("   Taille : " + describe_size(r["taille_cm"]) + ".")
            if r.get("textures"):
                order = ["BaseColor", "Normal", "Roughness", "Metallic", "AO"]
                ks = sorted(r["textures"], key=lambda k: order.index(k) if k in order else 9)
                lines.append("   Textures appliquées : " + ", ".join(KIND_FR.get(k, k) for k in ks) + ".")
            if r.get("anims"):
                lines.append("   Animation%s : %s." % ("s" if len(r["anims"]) > 1 else "", ", ".join(r["anims"])))
            for n in rem:
                lines.append("   - " + n)
            lines.append("")
            for s in srcs:
                move(s, done_dir)
        else:
            n_check += 1
            created += r.get("crees", [])
            why = "; ".join(rem) or "raison inconnue"
            if st == "erreur":
                why = "l'import a échoué : " + why
            lines += [head, "   À VÉRIFIER : " + why + ". Le fichier est dans _a_verifier.", ""]
            check_lines.append("%s  %s : %s" % (date_txt, it["fichier"], why))
            for s in srcs:
                move(s, check_dir)
    for f, why in refus:
        n_check += 1
        lines += ["• " + os.path.relpath(f, drop), "   À VÉRIFIER : " + why + ". Le fichier est dans _a_verifier.", ""]
        check_lines.append("%s  %s : %s" % (date_txt, os.path.relpath(f, drop), why))
        move(f, check_dir)
    lines.append("Bilan : %d fichier%s importé%s, %d à vérifier." % (n_ok, "s" if n_ok > 1 else "", "s" if n_ok > 1 else "", n_check))
    if not essai and n_rep:
        lines.append("Ouvre le jeu normalement : les remplacements sont déjà en place.")
    if not essai and n_ok:
        lines.append("Pour défaire cet import : AnnulerDernierImport.bat (Unreal fermé).")
    text = "\n".join(lines) + "\n"
    if not essai:
        open(os.path.join(drop, "rapport_import.txt"), "w", encoding="utf-8").write(text)
        with open(os.path.join(drop, "_historique_imports.txt"), "a", encoding="utf-8") as h:
            h.write(text + "\n" + "-" * 60 + "\n")
        if check_lines:
            os.makedirs(check_dir, exist_ok=True)
            with open(os.path.join(check_dir, "A_LIRE.txt"), "a", encoding="utf-8") as h:
                h.write("\n".join(check_lines) + "\n")
        if created or any(r.get("sauvegardes") for r in results.values()) or moved:
            os.makedirs(os.path.join(drop, "_sauvegardes"), exist_ok=True)
            json.dump({"date": date_txt, "sauvegardes": bdir, "crees": sorted(set(created)), "deplaces": moved},
                      open(os.path.join(drop, "_sauvegardes", "import_%s.json" % stamp.strftime("%Y%m%d_%H%M%S")), "w", encoding="utf-8"),
                      ensure_ascii=False, indent=1)
    print()
    print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
