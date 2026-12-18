# Selva - table de correspondance « code de liste-sons-selva.txt » -> « son du jeu » (clé du registre).
#   python -I Tools/Sons/gen_correspondance.py
# Lit Tools/Sons/liste-sons-selva.txt (la liste de référence de Hugo, 2010 sons) et Tools/Sons/manifest.json,
# écrit Tools/Sons/correspondance_liste_selva.json :
#   { "AMB-014": {"libelle": "Ambiance clairière (jour)", "cle": "Amb.JungleJour",
#                 "approx": "le jeu n'a pas encore d'ambiance propre à ce lieu ..."}, ... }
# « cle » vaut null quand le jeu n'a pas encore de place pour ce son : l'outil d'import met alors le fichier de
# côté dans ImportSons\_a_verifier au lieu d'inventer une clé. Les règles sont écrites à la main ci-dessous, par
# catégorie ; il suffit de relancer ce script quand le jeu gagne de nouveaux sons.
import json
import os
import re
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
LISTE = os.path.join(HERE, "liste-sons-selva.txt")
MAN = os.path.join(HERE, "manifest.json")
OUT = os.path.join(HERE, "correspondance_liste_selva.json")


def norm(s):
    s = unicodedata.normalize("NFD", s.lower().replace("œ", "oe").replace("æ", "ae"))
    s = "".join(c for c in s if unicodedata.category(c) != "Mn")
    return re.sub(r"\s+", " ", s).strip()


def lire_liste(path=LISTE):
    out = {}
    for line in open(path, encoding="utf-8-sig"):
        m = re.match(r"^([A-Z]+1?-\d{3})\s*\|\s*([^|]+?)\s*\|", line)
        if m:
            out[m.group(1)] = m.group(2)
    return out


LIEU_NATUREL = ("plage", "lisiere", "sous-bois", "clairiere", "falaise", "plateau", "foret inondee", "marecage",
                "mangrove", "berge", "bassin de cascade", "crete")
APPROX_LIEU = "le jeu n'a pas encore d'ambiance propre à ce lieu : ton son servira d'ambiance de jungle générale"

ANIMAUX = {"capybara": "Capybara", "pecari": "Peccary", "tapir": "Tapir", "caiman": "Caiman", "jaguar": "Jaguar",
           "singe hurleur": "Monkey", "singe capucin": "Monkey", "serpent venimeux": "Snake", "anaconda": "Snake"}
ANI_ACT = [  # (motif dans l'action, action du jeu)
    (r"douleur", "Douleur"), (r"\bmort\b", "Mort"),
    (r"idle|broute|grognements de troupeau|fouille|sifflement d'appel|souffle|grognement grave|grognement sourd|"
     r"ronronnement|hurlement proche|pepiements", "Idle"),
    (r"alerte|fuite|claquement de dents|sifflement de menace|toux de chasse|feulement|sifflement$", "Alerte"),
    (r"charge|attaque|morsure|claquement de machoire|roulade|rugissement|dispute|frappe", "Attaque"),
]
MUT_ACT = [
    (r"presence|respiration", "Mutant.Souffle", ""),
    (r"murmures|chuchotements", "Mutant.Chuchote", ""),
    (r"rire", "Mutant.Rire", ""),
    (r"repere le joueur", "Mutant.Alerte", ""),
    (r": attaque$", "Mutant.Attaque", ""),
    (r"douleur", "Mutant.Douleur", ""),
    (r": mort$", "Mutant.Mort", ""),
    (r"os qui craquent|cou qui s'etire|bois et racines qui craquent", "Mutant.Os", ""),
    (r"chair / sang en mouvement", "Mutant.Gargouille", "le jeu joue ce son comme gargouillis du mutant"),
]


def cle_pour(code, lib):
    """Retourne (clé du jeu ou None, précision sur l'approximation)."""
    cat = code.split("-")[0]
    t = norm(lib)
    if cat == "AMB":
        if "grotte" in t:
            return "Amb.Grotte", ""
        if any(l in t for l in LIEU_NATUREL):
            if "(nuit)" in t or "(crepuscule)" in t:
                return "Amb.JungleNuit", APPROX_LIEU
            if "(jour)" in t or "(aube)" in t:
                return "Amb.JungleJour", APPROX_LIEU
        return None, ""
    if cat == "AMB1":
        if re.search(r"oiseau chanteur|pepiement court", t):
            return "Amb.OiseauJour", ""
        if "craquement de branche" in t or "grincement de tronc" in t:
            return "Amb.Craquement", ""
        if re.search(r"grillon|grenouille|crapaud", t):
            return "Amb.Grenouille", ""
        if "grotte : goutte" in t:
            return "Amb.Goutte", ""
        return None, ""
    if cat == "MET":
        abri = re.search(r"toit en palmes|toit en bois|tole|toile de tente", t)
        sol = re.search(r"canopee|sol de la foret", t)
        if t.startswith("pluie"):
            if abri:
                return "Amb.PluieAbri", ""
            if sol:
                return ("Amb.PluieLegere", "") if re.search(r"bruine|legere", t) else ("Amb.PluieForte", "")
            return None, ""
        if t.startswith("vent") and "canopee" in t:
            return "Amb.Vent", ""
        return None, ""
    if cat == "EAU":
        if re.search(r"ruisseau rapide|riviere avec rapides", t):
            return "Amb.Rapides", ""
        if re.search(r"ruisseau calme|riviere large calme", t):
            return "Amb.Riviere", ""
        if "cascade 50 m" in t:
            return "Amb.Cascade", ""
        if "ressac sur plage" in t:
            return "Amb.Mer", "le jeu joue ce ressac au loin, à travers la forêt"
        if re.search(r"marcher dans l'eau aux (chevilles|genoux)", t):
            return "Pas.Eau", ""
        if re.search(r"boire a la main", t):
            return "Boire", ""
        return None, ""
    if cat == "PAS":
        m = re.match(r"pas (marche|course|accroupi|saut \(impulsion\)|atterrissage leger|atterrissage lourd|"
                     r"glissade / derapage|pivot / frottement) sur (.+)$", t)
        if m:
            act, sol = m.groups()
            if act.startswith("saut"):
                return "Pas.Saut", ""
            if act.startswith("atterrissage"):
                return "Pas.Atterrissage", ""
            if act.startswith(("glissade", "pivot")):
                return None, ""
            for motif, k, ap in ((r"^terre", "Pas.Terre", ""), (r"^racines", "Pas.Terre", "le jeu n'a pas de pas propres aux racines"),
                                 (r"^boue", "Pas.Boue", ""), (r"herbe|feuilles mortes|litiere|mousse", "Pas.Herbe", ""),
                                 (r"^sable", "Pas.Sable", ""), (r"galets|gravier|^roche", "Pas.Roche", ""),
                                 (r"eau peu profonde", "Pas.Eau", ""), (r"plancher en bois|rondins", "Pas.Bois", ""),
                                 (r"pont de cordes", "Pas.Bois", "le jeu n'a pas de pas propres au pont de cordes")):
                if re.search(motif, sol):
                    return k, ap
            return None, ""
        if t.startswith("chute du joueur"):
            return "Pas.Atterrissage", ""
        return None, ""
    if cat == "FOL":
        plante = t.split(" : ")[0]
        if " : " in t and re.search(r"frolement|traversee|sortie", t):
            if re.search(r"fougere|buisson|palmes|feuilles geantes|lianes", plante):
                return "Veg.Feuillage", ""
            if re.search(r"hautes herbes|roseaux", plante):
                return "Veg.Herbe", ""
            if re.search(r"bambou|branches basses|epineux", plante):
                return "Veg.Branches", ""
            return None, ""
        if "ecarter des branches" in t:
            return "Veg.Branches", ""
        if "plante qui se redresse" in t:
            return "Veg.Feuillage", ""
        return None, ""
    if cat == "VOIX":
        if re.search(r": douleur (legere|forte)$", t):
            return "Joueur.Douleur", "le jeu a pour l'instant une seule voix de douleur pour les quatre personnages"
        if re.search(r": mort$", t):
            return "Joueur.Mort", "le jeu a pour l'instant une seule voix de mort pour les quatre personnages"
        return None, ""
    if cat == "ARB":
        if re.match(r"hache sur ", t):
            return "Arbre.Hache", ""
        if re.match(r"machette / couteau sur ", t):
            return "Arbre.Hache", "le jeu joue le même son pour la hache et la machette sur un arbre"
        if "craquement avant chute" in t:
            return "Arbre.Craque", ""
        if ": chute" in t or "feuilles et branches qui retombent" in t:
            return "Arbre.Chute", ""
        if "impact au sol" in t:
            return "Arbre.Impact", ""
        if t == "buche : ramasser":
            return "Buche.Ramasse", ""
        if t in ("buche : lacher au sol", "buche : poser sur une pile"):
            return "Buche.Pose", ""
        if t.startswith("ramasser : "):
            return "Objet.Ramasse", "le jeu joue le même son pour ramasser tous les objets"
        return None, ""
    if cat == "CON":
        if re.search(r"fantome : position valide|poser un plan au sol", t):
            return "Constr.Plan", ""
        if re.search(r"annuler un plan|: demonter$", t):
            return "Constr.Annule", ""
        if re.search(r"plan termine|structure terminee", t):
            return "Constr.Fini", ""
        if "deposer sur le chantier" in t:
            return "Constr.Depot", ""
        if "piece qui se met en place" in t:
            return "Constr.Piece", ""
        return None, ""
    if cat == "SUR":
        if re.search(r"flamme qui prend|allumer un feu de camp", t):
            return "Feu.Allume", ""
        if re.match(r"feu (petit|moyen|gros) : crepitement", t):
            return "Amb.Feu", ""
        if re.match(r"cuisson (viande|poisson|fruit) : gresillement", t):
            return "Cuisson", ""
        if t.startswith("manger : "):
            return "Manger", "le jeu joue le même son pour tout ce qu'on mange"
        if t.startswith("boire : "):
            return "Boire", "le jeu joue le même son pour tout ce qu'on boit"
        return None, ""
    if cat == "INV":
        fixe = {"sac : ouvrir le sac": "Sac.Ouvre", "sac : fermer le sac": "Sac.Ferme", "sac : survol d'un objet": "UI.Survol",
                "sac : sac trop lourd (refus)": "UI.Refus", "fabrication : fabrication reussie": "Craft.Fabrique",
                "fabrication : fabrication impossible": "UI.Refus", "carte papier : deplier / replier": "UI.Carte"}
        if t in fixe:
            return fixe[t], ""
        if re.match(r"objet .+ : prendre$", t):
            return "Objet.Ramasse", "le jeu joue le même son pour ramasser tous les objets"
        return None, ""
    if cat == "MEL":
        if t == "esquive (alt)":
            return "Esquive", ""
        if t == "parade parfaite":
            return "Melee.Blocage", ""
        act = t.split(" : ")[-1]
        for motif, k in ((r"swing leger|swing dans le vide", "Melee.Swing"), (r"swing lourd", "Melee.SwingLourd"),
                         (r"impact (chair|os)", "Impact.Chair"), (r"impact (bois|vegetation)", "Impact.Bois"),
                         (r"impact (pierre|metal)", "Impact.Pierre"), (r"bloquer un coup", "Melee.Blocage"),
                         (r"garde brisee", "Melee.GardeBrisee")):
            if re.search(motif, act):
                return k, "le jeu joue le même son pour toutes les armes de corps à corps"
        return None, ""
    if cat == "GORE":
        if re.search(r"eclaboussure de sang|blessure ouverte|lame qui sort de la chair", t):
            return "Impact.Chair", "le jeu le joue comme coup dans la chair"
        return None, ""
    if cat == "ARM":
        arme = t.split(" : ")[0]
        act = t.split(" : ", 1)[-1]
        if "queue de tir lointaine" in act:
            return "Arme.Queue", "le jeu joue le même écho pour toutes les armes à feu"
        if arme in ("pistolet", "fusil d'assaut m4", "fusil de precision"):
            k = {"pistolet": "Pistolet.Tir", "fusil d'assaut m4": "M4.Tir", "fusil de precision": "Sniper.Tir"}[arme]
            if re.match(r"tir \((proche|entendu)|tir entendu", act):
                return k, ""
            if act == "clic a vide":
                return "Arme.Vide", ""
            if re.match(r"rechargement complet|mecanique", act):
                return "Arme.Recharge", "le jeu joue ce son quand on prend l'arme en main"
            return None, ""
        if arme == "arc":
            if re.match(r"bander|tenir bande", act):
                return "Arc.Bande", ""
            if act == "relacher":
                return "Arc.Relache", ""
            return None, ""
        if t == "harpon : tir":
            return "Harpon.Tir", ""
        if arme == "lance-flammes":
            if act.startswith("allumage"):
                return "LanceFlammes.Allume", ""
            if act.startswith("flamme (boucle)"):
                return "LanceFlammes.Boucle", ""
            if act in ("fin de jet", "plus de carburant"):
                return "LanceFlammes.Eteint", ""
            return None, ""
        if re.match(r"impact de fleche / carreau : (chair|bois|terre)", t):
            return "Fleche.Impact", ""
        m = re.match(r"impact de balle : (chair|bois|pierre)$", t)
        if m:
            return {"chair": "Impact.Chair", "bois": "Impact.Bois", "pierre": "Impact.Pierre"}[m.group(1)], ""
        return None, ""
    if cat == "ANI":
        if t.startswith("singe hurleur : hurlement de groupe"):
            return "Amb.SingeLointain", ""
        if re.match(r"ara : (cri|couple)", t):
            return "Animal.Ara", ""
        if t.startswith("toucan : appel"):
            return "Animal.Toucan", ""
        if re.match(r"chouette / hibou : (hululement|cri)|engoulevent : chant|oiseau tinamou", t):
            return "Animal.OiseauNuit", ""
        if re.match(r"grenouilles .*: (chant|choeur)|crapaud buffle : chant", t):
            return "Amb.Grenouille", ""
        if " : " in t:
            bete, act = t.split(" : ", 1)
            if bete in ANIMAUX:
                for motif, a in ANI_ACT:
                    if re.search(motif, act):
                        ap = "le jeu a un seul type de singe pour l'instant" if bete == "singe capucin" else (
                            "le jeu a un seul type de serpent pour l'instant" if bete == "anaconda" else "")
                        return "Animal.%s.%s" % (ANIMAUX[bete], a), ap
        return None, ""
    if cat == "MUT":
        if re.match(r"entrelacs : (pas sur|pattes de tarentule)", t):
            return "Mutant.PasRapides", ""
        if "cou qui s'etire" in t:
            return "Mutant.Os", ""
        for motif, k, ap in MUT_ACT:
            if re.search(motif, t):
                return k, ap or "le jeu joue pour l'instant les mêmes voix pour tous les mutants"
        return None, ""
    if cat == "MUS":
        fixe = {"MUS-001": "Mus.Decouverte", "MUS-003": "Mus.Danger", "MUS-004": "Mus.Danger", "MUS-007": "Mus.Mort",
                "MUS-009": "Mus.Construit", "MUS-017": "Mus.Tension", "MUS-022": "Mus.Combat", "MUS-023": "Mus.Combat"}
        return fixe.get(code), ""
    if cat == "UI":
        fixe = {"UI-001": "UI.Survol", "UI-002": "UI.Clic", "UI-003": "UI.Clic", "UI-004": "UI.Clic", "UI-006": "UI.Ouvre",
                "UI-013": "UI.Refus", "UI-020": "UI.Refus", "UI-022": "UI.Carte"}
        return fixe.get(code), ""
    return None, ""


def main():
    liste = lire_liste()
    cles = {e["key"] for e in json.load(open(MAN, encoding="utf-8"))}
    table, mauvaises = {}, []
    for code, lib in liste.items():
        k, ap = cle_pour(code, lib)
        if k and k not in cles:
            mauvaises.append("%s -> %s" % (code, k))
            k = None
        table[code] = {"libelle": lib, "cle": k, "approx": ap if k else ""}
    if mauvaises:
        print("ERREUR : clés absentes du jeu :", ", ".join(mauvaises))
        return 1
    json.dump(table, open(OUT, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    n = sum(1 for v in table.values() if v["cle"])
    print("%d codes lus, %d rattachés à un son du jeu, %d sans place dans le jeu pour l'instant" % (len(table), n, len(table) - n))
    par_cle = {}
    for c, v in table.items():
        if v["cle"]:
            par_cle.setdefault(v["cle"], []).append(c)
    sans = sorted(cles - set(par_cle))
    print("Sons du jeu sans aucun code de la liste :", ", ".join(sans) or "aucun")
    return 0


if __name__ == "__main__":
    sys.exit(main())
