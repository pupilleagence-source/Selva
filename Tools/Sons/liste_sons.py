# Génère la liste exhaustive des sons de Selva (fichier .txt) avec le nombre de variantes.
import sys, itertools

OUT = sys.argv[1]
cats = []  # (titre, note, [(cle, nb, desc)])


PREFIXES = {}


def cat(titre, note="", prefix=None):
    cats.append((titre, note, []))
    PREFIXES[titre] = prefix


def s(cle, nb, desc):
    cats[-1][2].append((cle, nb, desc))


# ---------------------------------------------------------------- PAS DU JOUEUR
SURF = [
    ("Terre", "terre battue sèche"), ("TerreHumide", "terre humide, collante"), ("Herbe", "herbe rase"),
    ("HerbeHaute", "hautes herbes qui frottent les jambes"), ("FeuillesMortes", "litière de feuilles sèches, craquante"),
    ("FeuillesMouillees", "litière détrempée, molle"), ("Mousse", "mousse épaisse, très étouffé"), ("Boue", "boue, succion"),
    ("BoueProfonde", "boue jusqu'aux chevilles, arrachement"), ("SableSec", "sable sec de plage"), ("SableMouille", "sable mouillé, bord de mer"),
    ("Gravier", "gravier, cailloux"), ("Roche", "roche sèche"), ("RocheMouillee", "roche mouillée, glissante"),
    ("Racines", "racines et bois au sol"), ("Brindilles", "brindilles et petites branches qui cassent"), ("Bambou", "bambou au sol, creux"),
    ("PlancherBois", "plancher construit en rondins"), ("PlancherCreux", "plateforme en hauteur, bois qui résonne"),
    ("Planche", "planches clouées"), ("Metal", "tôle, épave, carlingue"), ("MetalGrille", "grille, escalier métallique"),
    ("Beton", "béton, bunker"), ("Carrelage", "sol carrelé (installations)"), ("Moquette", "moquette, intérieur de l'avion/bunker"),
    ("EauFlaque", "flaque, 2-3 cm"), ("EauCheville", "eau aux chevilles"), ("EauGenou", "eau aux genoux, on pousse l'eau"),
    ("GrotteRoche", "roche de grotte, plus de réverbération sèche"), ("GrotteGravats", "gravats et éboulis de grotte"),
    ("Os", "tapis d'os (antres des mutants)"), ("Chair", "sol couvert de chair / tripes (antres)"), ("Tissu", "tissus, toiles, sacs au sol"),
    ("Corde", "pont de corde, filet"), ("Tronc", "marcher sur un tronc couché"),
]
ACT = [("Marche", 10), ("Course", 10), ("Accroupi", 8), ("Saut", 5), ("AtterrissageLeger", 5),
       ("AtterrissageLourd", 5), ("Glissade", 4), ("DemiTour", 6)]
cat("PAS DU JOUEUR (et des compagnons)",
    "Une clé par surface et par allure. Le matériau physique du sol choisit la surface. Les compagnons utilisent les mêmes sons, plus bas.", prefix="PAS")
for (k, d), (a, n) in itertools.product(SURF, ACT):
    s("Pas.%s.%s" % (k, a), n, "%s — %s" % (d, a.lower()))

cat("MOUVEMENTS DU CORPS DU JOUEUR (foley)", "Bruits de vêtements et d'équipement qui accompagnent chaque mouvement.", prefix="FOL")
for k, n, d in [
    ("Foley.Vetement.Marche", 10, "frottement du pantalon et de la veste à la marche"),
    ("Foley.Vetement.Course", 10, "vêtements à la course, plus ample"),
    ("Foley.Vetement.Accroupi", 6, "s'accroupir / se relever"),
    ("Foley.Equipement.Cliquetis", 10, "sac, boucles, sangles qui bougent"),
    ("Foley.Sac.Secousse", 6, "sac à dos qui rebondit en course"),
    ("Foley.Gilet.Marche", 8, "gilet pare-balles qui frotte"),
    ("Foley.Saut.Effort", 6, "impulsion du saut, tissu + souffle"),
    ("Foley.Escalade.Prise", 10, "main qui agrippe la roche / le bois"),
    ("Foley.Escalade.Pied", 10, "pied qui cherche appui"),
    ("Foley.Echelle.Montee", 8, "barreaux d'échelle en bois"),
    ("Foley.Corde.Montee", 8, "grimper à une corde"),
    ("Foley.Corde.Glisse", 4, "descendre en rappel, corde qui file dans les gants"),
    ("Foley.Allonge", 4, "s'allonger au sol / sur le lit"),
    ("Foley.Releve", 4, "se relever du sol"),
    ("Foley.Chute.Roule", 4, "chute avec roulade"),
    ("Foley.Corps.Sol", 6, "corps qui tombe au sol (KO, mort)"),
]:
    s(k, n, d)

cat("TRAVERSÉE DE LA VÉGÉTATION (interactions)",
    "Ce qui manque le plus aujourd'hui : chaque plante traversée doit faire un bruit, plus ou moins fort selon la vitesse.", prefix="VEG")
VEG = [("Fougere", "fougères"), ("Buisson", "buisson dense"), ("HerbesHautes", "hautes herbes"), ("Palme", "grandes palmes, feuilles de bananier"),
       ("Bambou", "bosquet de bambous qui s'entrechoquent"), ("Liane", "lianes et rideaux de lianes"), ("Branchages", "branches basses qui fouettent"),
       ("Epineux", "buisson épineux qui accroche les vêtements"), ("Roseaux", "roseaux au bord de l'eau"), ("FeuillesMouillees", "végétation après la pluie, gouttes qui tombent")]
for (k, d), (sp, n) in itertools.product(VEG, [("Lent", 8), ("Rapide", 8), ("Sortie", 4)]):
    s("Veg.%s.%s" % (k, sp), n, "%s — %s" % (d, {"Lent": "marche lente", "Rapide": "course", "Sortie": "on sort de la plante, feuilles qui se referment"}[sp]))
for k, n, d in [("Veg.Ecarte", 8, "écarter des feuilles à la main"), ("Veg.Cueillir", 8, "arracher une plante / une herbe"),
                ("Veg.CueillirBaies", 6, "cueillir des baies"), ("Veg.Couper.Machette", 10, "couper la végétation à la machette"),
                ("Veg.Couper.Couteau", 8, "couper une liane au couteau"), ("Veg.Tombe", 6, "plante coupée qui retombe"),
                ("Veg.Secoue.Arbuste", 6, "arbuste qu'on bouscule"), ("Veg.GouttesChute", 8, "gouttes qui tombent des feuilles quand on passe sous la pluie")]:
    s(k, n, d)

# ---------------------------------------------------------------- ARBRES, BOIS, PIERRE
cat("ARBRES ET BOIS", prefix="ARB")
ESS = [("Petit", "arbre fin"), ("Moyen", "arbre moyen"), ("Gros", "gros tronc"), ("Palmier", "palmier, fibreux"), ("Bambou", "tige de bambou, creux")]
for (k, d) in ESS:
    s("Arbre.Hache.%s" % k, 12, "coup de hache dans un %s" % d)
    s("Arbre.Craque.%s" % k, 4, "le %s craque avant de tomber" % d)
    s("Arbre.Chute.%s" % k, 4, "chute du %s, bruissement du feuillage" % d)
    s("Arbre.Impact.%s" % k, 4, "le %s touche le sol" % d)
for k, n, d in [
    ("Arbre.Hache.Rate", 6, "coup qui glisse sur l'écorce"), ("Arbre.Copeaux", 10, "copeaux qui volent"),
    ("Arbre.Feuillage.Secoue", 8, "le feuillage tremble à chaque coup"), ("Arbre.Branches.Chute", 6, "branches et fruits qui tombent pendant la coupe"),
    ("Arbre.Rebond", 4, "le tronc rebondit après l'impact"), ("Arbre.Souche", 4, "dernier craquement de la souche"),
    ("Arbre.Chute.Eau", 3, "arbre qui tombe dans l'eau"), ("Arbre.Chute.Lointain", 4, "arbre abattu loin (mutants, autres joueurs)"),
    ("Arbre.Grince.Vent", 8, "arbre qui grince dans le vent"), ("Arbre.Branche.Casse", 8, "branche qui casse seule dans la forêt"),
    ("Buche.Hache.Coupe", 10, "couper un tronc en bûches"), ("Buche.Ramasse", 8, "ramasser une bûche"), ("Buche.Pose", 8, "poser une bûche"),
    ("Buche.Lache", 6, "lâcher une bûche au sol"), ("Buche.Epaule", 4, "charger une bûche sur l'épaule"),
    ("Buche.Roule", 4, "bûche qui roule sur une pente"), ("Buche.Traineau.Charge", 6, "bûche posée sur le traîneau"),
    ("Buche.Fend", 8, "fendre une bûche en planches"), ("Baton.Ramasse", 6, "ramasser un bâton"), ("Baton.Casse", 6, "casser un bâton"),
    ("Pierre.Ramasse", 8, "ramasser une pierre"), ("Pierre.Pose", 8, "poser une pierre"), ("Pierre.Lache", 6, "lâcher une pierre"),
    ("Pierre.Roule", 4, "pierre qui roule"), ("Pierre.Lancee.Impact", 8, "pierre lancée qui touche le sol"),
    ("Pierre.Taille", 8, "tailler une pierre"), ("Rocher.Eboulement", 3, "éboulement de rochers"),
]:
    s(k, n, d)

# ---------------------------------------------------------------- OUTILS ET ARMES DE MÊLÉE
cat("ARMES DE MÊLÉE ET OUTILS", "Une clé par arme : maniement, coups dans l'air, impacts par matière.", prefix="MEL")
ARMES = [("Hache", "hache"), ("HacheTactique", "hache tactique"), ("Machette", "machette"), ("Couteau", "couteau"), ("Lance", "lance artisanale"),
         ("Massue", "massue en bois"), ("Gourdin", "gourdin clouté"), ("Katana", "lame longue"), ("PiedDeBiche", "pied-de-biche"), ("Pelle", "pelle"),
         ("Poings", "mains nues")]
MAT = [("Chair", "chair"), ("ChairCritique", "coup critique dans la chair"), ("Os", "os qui craque"), ("Bois", "bois"), ("Pierre", "pierre"),
       ("Metal", "métal"), ("Terre", "sol de terre"), ("Feuillage", "feuillage"), ("Eau", "eau"), ("Tissu", "tissu / sac")]
for k, d in ARMES:
    s("Melee.%s.Equipe" % k, 3, "sortir la %s" % d)
    s("Melee.%s.Range" % k, 3, "ranger la %s" % d)
    s("Melee.%s.Swing" % k, 10, "coup léger dans l'air, %s" % d)
    s("Melee.%s.SwingLourd" % k, 8, "coup chargé dans l'air, %s" % d)
    s("Melee.%s.Charge" % k, 3, "on arme le coup lourd, %s" % d)
    for m, md in MAT:
        s("Impact.%s.%s" % (k, m), 8, "%s qui touche : %s" % (d, md))
    s("Melee.%s.Blocage" % k, 6, "parade avec la %s" % d)
    s("Melee.%s.Lancer" % k, 4, "lancer la %s" % d)
for k, n, d in [("Melee.GardeBrisee", 6, "garde brisée"), ("Melee.Parade.Parfaite", 6, "parade parfaite, son net et brillant"),
                ("Melee.Effort.Leger", 12, "souffle du joueur sur un coup léger"), ("Melee.Effort.Lourd", 10, "cri d'effort sur un coup lourd"),
                ("Esquive.Roulade", 6, "roulade"), ("Esquive.Pas", 8, "pas d'esquive"), ("Melee.Arme.Casse", 4, "arme qui se brise"),
                ("Melee.Arme.Usee", 4, "avertissement : arme presque cassée"), ("Melee.Achevement", 6, "achever un ennemi au sol"),
                ("Melee.Sang.Giclee", 10, "giclée de sang"), ("Melee.Sang.Goutte", 8, "sang qui goutte de l'arme"),
                ("Melee.Lame.Retire", 6, "retirer la lame d'un corps")]:
    s(k, n, d)

# ---------------------------------------------------------------- ARMES À DISTANCE
cat("ARMES À FEU", "Tir proche et tir lointain séparés, plus la queue (écho) qui dépend du lieu : forêt, plage, grotte, intérieur.", prefix="FEU")
FEU = [("Pistolet", "pistolet"), ("Revolver", "revolver"), ("FusilChasse", "fusil de chasse"), ("FusilPompe", "fusil à pompe"),
       ("M4", "fusil d'assaut"), ("Sniper", "fusil de précision"), ("PistoletFusee", "pistolet de détresse")]
for k, d in FEU:
    for p, n, pd in [("Tir", 8, "tir, proche"), ("Tir.Lointain", 6, "tir entendu de loin"), ("Queue.Foret", 4, "écho en forêt"),
                     ("Queue.Plage", 4, "écho à découvert"), ("Queue.Grotte", 4, "écho en grotte"), ("Queue.Interieur", 4, "écho en intérieur"),
                     ("Mecanique", 6, "mécanique de l'arme à chaque tir"), ("Douille", 8, "douille qui tombe (le son change avec le sol)"),
                     ("Vide", 4, "clic à vide"), ("Recharge.Sortie", 3, "chargeur retiré"), ("Recharge.Entree", 3, "chargeur inséré"),
                     ("Recharge.Culasse", 3, "culasse / pompe"), ("Equipe", 3, "sortir l'arme"), ("Range", 3, "ranger l'arme"),
                     ("Visee.Entre", 2, "épauler"), ("Visee.Sort", 2, "baisser l'arme")]:
        s("%s.%s" % (k, p), n, "%s : %s" % (d, pd))
for k, n, d in [("Balle.Impact.Chair", 10, "balle dans la chair"), ("Balle.Impact.Bois", 8, "balle dans le bois"),
                ("Balle.Impact.Pierre", 8, "balle sur la pierre, ricochet"), ("Balle.Impact.Metal", 8, "balle sur métal"),
                ("Balle.Impact.Terre", 8, "balle dans la terre"), ("Balle.Impact.Eau", 6, "balle dans l'eau"),
                ("Balle.Impact.Feuillage", 6, "balle à travers les feuilles"), ("Balle.Sifflement", 8, "balle qui passe près de l'oreille"),
                ("Balle.Ricochet", 8, "ricochet qui siffle"), ("Arme.Enrayee", 3, "arme enrayée"), ("Munitions.Ramasse", 6, "ramasser des munitions")]:
    s(k, n, d)

cat("ARC, ARBALÈTE, HARPON, LANCE-FLAMMES, EXPLOSIFS", prefix="ARC")
for k, n, d in [
    ("Arc.Equipe", 3, "sortir l'arc"), ("Arc.Range", 3, "ranger l'arc"), ("Arc.Encoche", 6, "encocher une flèche"), ("Arc.Bande", 6, "tendre la corde"),
    ("Arc.TenuTremble", 3, "corde tenue longtemps, bois qui grince"), ("Arc.Relache", 8, "tir de flèche"), ("Arc.Annule", 3, "détendre sans tirer"),
    ("Arc.Moderne.Relache", 6, "arc à poulies, tir"), ("Arbalete.Tir", 6, "tir d'arbalète"), ("Arbalete.Arme", 4, "réarmer l'arbalète"),
    ("Fleche.Vol", 6, "flèche qui passe en sifflant"), ("Fleche.Impact.Chair", 8, "flèche dans la chair"), ("Fleche.Impact.Bois", 8, "flèche plantée dans le bois"),
    ("Fleche.Impact.Terre", 6, "flèche dans la terre"), ("Fleche.Impact.Pierre", 6, "flèche qui casse sur la pierre"), ("Fleche.Impact.Eau", 4, "flèche dans l'eau"),
    ("Fleche.Feu.Allume", 3, "allumer une flèche enflammée"), ("Fleche.Feu.Vol", 4, "flèche enflammée en vol"), ("Fleche.Retire", 6, "récupérer une flèche"),
    ("Harpon.Tir", 4, "tir de harpon"), ("Harpon.Tir.SousEau", 4, "tir de harpon sous l'eau"), ("Harpon.Corde", 4, "corde qui se déroule"),
    ("Harpon.Impact.Poisson", 4, "harpon qui touche un poisson"), ("Harpon.Recharge", 3, "recharger le harpon"),
    ("LanceFlammes.Allume", 3, "allumage"), ("LanceFlammes.Boucle", 3, "jet de flammes en boucle"), ("LanceFlammes.Eteint", 3, "extinction"),
    ("LanceFlammes.Vide", 2, "réservoir vide"), ("LanceFlammes.Recharge", 2, "recharger le combustible"),
    ("Explosif.Molotov.Allume", 3, "allumer un cocktail Molotov"), ("Explosif.Molotov.Casse", 6, "le cocktail se brise et s'embrase"),
    ("Explosif.Bombe.Meche", 3, "mèche qui grésille"), ("Explosif.Explosion.Proche", 6, "explosion proche"), ("Explosif.Explosion.Lointain", 4, "explosion lointaine"),
    ("Explosif.Debris", 8, "débris qui retombent"), ("Explosif.Acouphene", 2, "sifflement d'oreille après une explosion"),
    ("Lancer.Objet", 6, "lancer un objet"), ("Lancer.Lance", 4, "lancer la lance"), ("Lance.Plantee", 6, "lance plantée"),
]:
    s(k, n, d)

# ---------------------------------------------------------------- JOUEUR
cat("VOIX ET CORPS DU JOUEUR", "Prévoir une voix masculine et une voix féminine : chaque clé est à doubler (déjà compté).", prefix="JOU")
for k, n, d in [
    ("Joueur.Douleur.Legere", 10, "petite blessure"), ("Joueur.Douleur.Forte", 10, "grosse blessure"), ("Joueur.Douleur.Feu", 6, "brûlure"),
    ("Joueur.Douleur.Chute", 6, "réception douloureuse"), ("Joueur.Mort", 6, "mort"), ("Joueur.Mort.Noyade", 3, "mort par noyade"),
    ("Joueur.Effort.Saut", 8, "petit souffle au saut"), ("Joueur.Effort.Soulever", 6, "soulever une charge lourde"),
    ("Joueur.Souffle.Essouffle", 8, "essoufflé après la course"), ("Joueur.Souffle.Calme", 4, "respiration calme (cachette)"),
    ("Joueur.Souffle.Peur", 6, "respiration de panique"), ("Joueur.Apnee.Inspire", 3, "grande inspiration avant de plonger"),
    ("Joueur.Apnee.Remonte", 6, "remonter à la surface, inspiration"), ("Joueur.Apnee.Manque", 4, "manque d'air sous l'eau"),
    ("Joueur.Tousse", 6, "toux (fumée, poussière)"), ("Joueur.Faim.Ventre", 6, "ventre qui gargouille"), ("Joueur.Soif", 4, "gorge sèche"),
    ("Joueur.Fatigue.Baille", 4, "bâillement"), ("Joueur.Froid.Grelotte", 4, "claquer des dents"), ("Joueur.Malade.Vomit", 3, "vomir"),
    ("Joueur.Coeur.Battement", 4, "battements de cœur (peu de vie)"), ("Joueur.Soin.Bandage", 4, "se bander"), ("Joueur.Soin.Pommade", 3, "appliquer un soin"),
    ("Joueur.Soin.Seringue", 3, "injection"), ("Joueur.Dort", 3, "s'endormir"), ("Joueur.Reveil", 4, "se réveiller"),
    ("Joueur.Siffle", 4, "siffler pour appeler un compagnon"), ("Joueur.Appel", 6, "« par ici ! », appel court"),
    ("Joueur.Rire", 3, "petit rire"), ("Joueur.Surpris", 6, "sursaut"), ("Joueur.Peur.Cri", 4, "cri de peur"),
    ("Joueur.Boit.Gorgees", 6, "boire, gorgées"), ("Joueur.Mange.Mache", 8, "mâcher"), ("Joueur.Mange.Croque", 6, "croquer un fruit"),
    ("Joueur.Mange.Avale", 4, "avaler"),
]:
    s(k, n * 2, d + " (×2 voix)")

# ---------------------------------------------------------------- EAU
cat("EAU ET NAGE", prefix="EAU")
for k, n, d in [
    ("Eau.Entre", 6, "entrer dans l'eau"), ("Eau.Sort", 6, "sortir de l'eau, ruissellement"), ("Eau.Plonge", 6, "plongeon"),
    ("Eau.Plonge.Lourd", 4, "chute dans l'eau de haut"), ("Nage.Surface.Brasse", 10, "nage en surface"), ("Nage.Surface.Rapide", 8, "nage rapide"),
    ("Nage.SousEau.Brasse", 8, "brasse sous l'eau"), ("Nage.SousEau.Boucle", 3, "ambiance sous l'eau (étouffée)"),
    ("Nage.SousEau.Bulles", 8, "bulles qui remontent"), ("Nage.SousEau.Ecoute", 2, "filtre : sons du dessus entendus de dessous"),
    ("Eau.Eclaboussure.Petite", 8, "petite éclaboussure"), ("Eau.Eclaboussure.Grosse", 6, "grosse éclaboussure (animal, mutant)"),
    ("Eau.Objet.Tombe", 8, "objet qui tombe dans l'eau"), ("Eau.Ruisselle.Corps", 4, "eau qui coule du corps en sortant"),
    ("Eau.Gourde.Remplir", 4, "remplir la gourde"), ("Eau.Gourde.Boire", 6, "boire à la gourde"), ("Eau.Main.Boire", 6, "boire dans ses mains"),
    ("Eau.Bouteille.Ouvre", 3, "ouvrir une bouteille"), ("Eau.Pot.Remplir", 4, "remplir une marmite"),
    ("Eau.Puits.Seau", 4, "seau qu'on remonte"), ("Eau.Pecher.Lance", 6, "planter la lance dans l'eau"),
    ("Eau.Poisson.Saute", 6, "poisson qui saute"), ("Eau.Poisson.Debat", 4, "poisson qui se débat sur la rive"),
]:
    s(k, n, d)

# ---------------------------------------------------------------- AMBIANCES
cat("AMBIANCES (lits stéréo longs, 2-3 min, plus sons ponctuels en 3D)",
    "Chaque ambiance = un lit continu + une liste de sons ponctuels joués au hasard autour du joueur. Jour, nuit, aube, crépuscule par zone.", prefix="AMB")
ZONES = [("Jungle", "jungle dense"), ("Clairiere", "clairière"), ("Plage", "plage"), ("Falaise", "falaise et vent du large"), ("Riviere", "bord de rivière"),
         ("Marais", "marais, mangrove"), ("Montagne", "hauteurs, crêtes"), ("Bambouseraie", "bambouseraie"), ("Lac", "bord de lac"),
         ("Cascade", "cirque de la cascade"), ("Ruines", "ruines, village abandonné"), ("Campement", "abords du campement")]
MOM = [("Aube", 2), ("Jour", 3), ("Crepuscule", 2), ("Nuit", 3)]
for (z, zd), (m, n) in itertools.product(ZONES, MOM):
    s("Amb.%s.%s" % (z, m), n, "lit d'ambiance : %s, %s" % (zd, m.lower()))
for k, n, d in [
    ("Amb.Pluie.Legere", 3, "pluie fine"), ("Amb.Pluie.Moyenne", 3, "pluie"), ("Amb.Pluie.Forte", 3, "averse tropicale"),
    ("Amb.Pluie.Orage", 3, "pluie d'orage"), ("Amb.Pluie.Abri.Tente", 2, "pluie sur une tente"), ("Amb.Pluie.Abri.Bois", 3, "pluie sur un toit en bois"),
    ("Amb.Pluie.Abri.Palmes", 2, "pluie sur un toit en palmes"), ("Amb.Pluie.Abri.Tole", 2, "pluie sur de la tôle"),
    ("Amb.Pluie.Feuillage", 3, "pluie sur la canopée"), ("Amb.Pluie.Eau", 2, "pluie sur l'eau"), ("Amb.Pluie.Debut", 3, "la pluie commence"),
    ("Amb.Pluie.Fin", 3, "la pluie s'arrête, dernières gouttes"), ("Amb.ApresPluie.Gouttes", 3, "gouttes qui tombent des arbres"),
    ("Amb.Tonnerre.Proche", 8, "coup de tonnerre proche"), ("Amb.Tonnerre.Lointain", 8, "grondement lointain"), ("Amb.Eclair.Claque", 4, "claquement de foudre"),
    ("Amb.Vent.Faible", 3, "vent léger dans les feuilles"), ("Amb.Vent.Fort", 3, "vent fort"), ("Amb.Vent.Rafale", 8, "rafale ponctuelle"),
    ("Amb.Vent.Tempete", 2, "tempête"), ("Amb.Vent.Hauteur", 3, "vent en hauteur, sur la falaise"), ("Amb.Vent.Grotte", 3, "courant d'air dans une grotte"),
    ("Amb.Mer.Calme", 3, "mer calme"), ("Amb.Mer.Agitee", 3, "mer agitée"), ("Amb.Mer.Vague.Proche", 12, "vague qui se brise près de soi"),
    ("Amb.Mer.Vague.Rocher", 8, "vague contre les rochers"), ("Amb.Mer.Ressac", 4, "ressac sur les galets"), ("Amb.Mer.Lointain", 3, "mer entendue de l'intérieur des terres"),
    ("Amb.Riviere.Calme", 3, "rivière lente"), ("Amb.Riviere.Courant", 3, "rivière rapide"), ("Amb.Ruisseau", 3, "petit ruisseau"),
    ("Amb.Rapides", 3, "rapides"), ("Amb.Cascade.Proche", 2, "cascade, au pied"), ("Amb.Cascade.Moyen", 2, "cascade à 50 m"),
    ("Amb.Cascade.Lointain", 2, "cascade au loin"), ("Amb.Lac.Clapotis", 3, "clapotis sur la rive"), ("Amb.Marais.Bulles", 6, "bulles de vase"),
    ("Amb.Source", 2, "petite source qui coule"),
]:
    s(k, n, d)
for k, n, d in [
    ("Amb.Insectes.Jour", 4, "nappe d'insectes du jour"), ("Amb.Insectes.Nuit", 4, "nappe d'insectes de nuit"), ("Amb.Cigales", 6, "cigales, montée et descente"),
    ("Amb.Grillons", 4, "grillons"), ("Amb.Moustique.Passe", 8, "moustique qui passe à l'oreille"), ("Amb.Mouche.Passe", 8, "mouche qui passe"),
    ("Amb.Abeilles.Essaim", 3, "essaim / ruche"), ("Amb.Grenouilles.Choeur", 4, "chœur de grenouilles"), ("Amb.Grenouille.Seule", 10, "grenouille isolée"),
    ("Amb.Crapaud", 6, "crapaud"), ("Amb.Gecko", 6, "gecko qui claque"), ("Amb.Oiseau.Canopee", 20, "oiseaux dans la canopée, chants variés"),
    ("Amb.Oiseau.Petit", 15, "petits passereaux proches"), ("Amb.Oiseau.Ara", 10, "aras qui crient"), ("Amb.Oiseau.Toucan", 8, "toucans"),
    ("Amb.Oiseau.Perroquet", 8, "perroquets"), ("Amb.Oiseau.Rapace", 6, "rapace qui crie haut"), ("Amb.Oiseau.Nuit", 10, "oiseaux nocturnes"),
    ("Amb.Oiseau.Hibou", 6, "chouette / hibou"), ("Amb.Oiseau.Mouette", 8, "oiseaux de mer"), ("Amb.Oiseau.Envol", 10, "nuée qui s'envole quand on approche"),
    ("Amb.Oiseau.Battements", 8, "battements d'ailes proches"), ("Amb.Singe.Hurleur.Lointain", 6, "singes hurleurs au loin"),
    ("Amb.Singe.Branches", 8, "singes qui bougent dans les branches"), ("Amb.Craquement.Branche", 12, "craquement dans le sous-bois"),
    ("Amb.Craquement.Lointain", 8, "craquement lointain (inquiétant)"), ("Amb.Feuilles.Bruissement", 10, "bruissement soudain des feuilles"),
    ("Amb.Fruit.Tombe", 8, "fruit / noix de coco qui tombe"), ("Amb.Animal.Fuite", 8, "petit animal qui détale dans les feuilles"),
    ("Amb.Bois.Grince", 8, "arbre qui grince"), ("Amb.Pierre.Roule", 6, "petite pierre qui dévale"),
]:
    s(k, n, d)

cat("AMBIANCES INQUIÉTANTES (présence des mutants, sans les voir)", prefix="PEU")
for k, n, d in [
    ("Amb.Peur.Silence", 3, "la forêt se tait : nappe très basse"), ("Amb.Peur.Chuchotement", 10, "chuchotements lointains"),
    ("Amb.Peur.Pas.Lointain", 10, "pas qui courent au loin"), ("Amb.Peur.Branche.Casse", 8, "branche cassée tout près, derrière"),
    ("Amb.Peur.Cri.Lointain", 8, "cri de mutant au loin"), ("Amb.Peur.Tambour", 6, "battements sourds, rituel lointain"),
    ("Amb.Peur.Chant", 4, "chant de groupe lointain"), ("Amb.Peur.Rire", 6, "rire étouffé"), ("Amb.Peur.Respiration", 6, "respiration derrière la tente"),
    ("Amb.Peur.Grattement", 8, "grattement sur le bois du camp"), ("Amb.Peur.Drone", 4, "nappe sonore grave (montée de tension)"),
]:
    s(k, n, d)

cat("GROTTES ET SOUTERRAINS", prefix="GRO")
for k, n, d in [
    ("Amb.Grotte.Lit", 4, "silence de grotte, souffle grave"), ("Amb.Grotte.Profonde", 3, "grotte profonde, plus sourde"),
    ("Amb.Grotte.Eau", 3, "grotte avec rivière souterraine"), ("Amb.Grotte.Goutte", 16, "goutte qui tombe (eau, pierre, flaque)"),
    ("Amb.Grotte.Ecoulement", 4, "filet d'eau sur la paroi"), ("Amb.Grotte.Chauves.Souris", 6, "chauves-souris qui s'envolent"),
    ("Amb.Grotte.Chauves.Souris.Cris", 6, "cris de chauves-souris"), ("Amb.Grotte.Pierre.Tombe", 8, "petite pierre qui tombe"),
    ("Amb.Grotte.Craquement", 6, "la roche travaille"), ("Amb.Grotte.Echo.Lointain", 6, "écho d'un bruit lointain"),
    ("Amb.Grotte.Vent", 3, "courant d'air"), ("Amb.Grotte.Antre", 3, "antre de mutants : bourdonnement de mouches, odeur"),
    ("Amb.Grotte.Mouches", 4, "mouches sur les restes"), ("Amb.Grotte.Rampe", 6, "ramper dans un boyau étroit"),
    ("Amb.Grotte.Corde.Descente", 4, "descente en corde"), ("Amb.Grotte.Lampe.Allume", 3, "allumer la frontale"),
    ("Amb.Grotte.Lampe.Eteint", 3, "éteindre la frontale"), ("Amb.Grotte.Lampe.Pile", 2, "pile faible, grésillement"),
]:
    s(k, n, d)

cat("LIEUX ET OBJETS DU DÉCOR (émetteurs 3D posés dans les cartes)", prefix="DEC")
for k, n, d in [
    ("Decor.Avion.Carcasse.Vent", 3, "vent dans la carcasse de l'avion"), ("Decor.Avion.Tole.Grince", 6, "tôle qui grince"),
    ("Decor.Avion.Alarme", 2, "alarme qui agonise (début)"), ("Decor.Avion.Etincelles", 6, "câbles qui grésillent"),
    ("Decor.Bunker.Ventilation", 3, "ventilation du bunker"), ("Decor.Bunker.Neon", 3, "néon qui bourdonne / clignote"),
    ("Decor.Bunker.Porte", 4, "lourde porte blindée"), ("Decor.Bunker.Generateur", 2, "générateur"), ("Decor.Bunker.Ordinateur", 4, "ordinateurs, bips"),
    ("Decor.Radio.Statique", 4, "radio grésillante"), ("Decor.Radio.Voix", 6, "message radio lointain (indices)"),
    ("Decor.Cabane.Porte", 6, "porte de cabane qui grince"), ("Decor.Volet.Claque", 6, "volet qui claque au vent"),
    ("Decor.Carillon", 3, "carillon de bois / os au vent"), ("Decor.Totem.Os", 6, "effigie d'os qui s'entrechoquent"),
    ("Decor.Drapeau.Vent", 3, "toile qui claque"), ("Decor.Corde.Grince", 6, "corde tendue qui grince (Pendus)"),
    ("Decor.Mouches.Cadavre", 3, "mouches sur un cadavre"), ("Decor.Feu.Camp.Mutant", 3, "feu de camp ennemi"),
    ("Decor.Bateau.Coque", 4, "coque échouée qui grince"), ("Decor.Golf.Voiturette", 3, "voiturette électrique"),
]:
    s(k, n, d)

# ---------------------------------------------------------------- SURVIE
cat("SURVIE : FEU, CUISSON, NOURRITURE, SOINS, SOMMEIL", prefix="SUR")
for k, n, d in [
    ("Feu.Briquet.Ouvre", 4, "ouvrir le briquet"), ("Feu.Briquet.Molette", 6, "molette du briquet"), ("Feu.Briquet.Flamme", 4, "flamme du briquet"),
    ("Feu.Briquet.Ferme", 4, "fermer le briquet"), ("Feu.Allume", 6, "le feu prend"), ("Feu.Boucle.Petit", 3, "petit feu"),
    ("Feu.Boucle.Moyen", 3, "feu de camp"), ("Feu.Boucle.Grand", 3, "grand feu"), ("Feu.Craque", 16, "crépitements ponctuels"),
    ("Feu.Bois.Ajoute", 6, "ajouter du bois"), ("Feu.Braises", 3, "braises qui rougeoient"), ("Feu.Eteint.Eau", 4, "éteindre à l'eau, vapeur"),
    ("Feu.Eteint.Pluie", 3, "feu qui s'éteint sous la pluie"), ("Feu.Torche.Allume", 4, "allumer une torche"), ("Feu.Torche.Boucle", 3, "torche qui brûle"),
    ("Feu.Torche.Agite", 6, "torche agitée (souffle)"), ("Feu.Torche.Eteint", 3, "torche éteinte"), ("Feu.Incendie.Boucle", 3, "végétation en feu"),
    ("Feu.Incendie.Craque", 8, "structure qui brûle et craque"), ("Feu.Brule.Chair", 4, "chair qui brûle"),
    ("Cuisson.Grille", 3, "viande qui grésille"), ("Cuisson.Pose", 6, "poser la viande sur le feu"), ("Cuisson.Retourne", 6, "retourner la viande"),
    ("Cuisson.Pret", 3, "c'est cuit"), ("Cuisson.Brule", 3, "c'est brûlé"), ("Cuisson.Marmite.Bout", 3, "marmite qui bout"),
    ("Cuisson.Marmite.Remue", 6, "remuer la soupe"), ("Cuisson.Ajoute.Ingredient", 6, "ajouter un ingrédient"),
    ("Sechoir.Pose", 4, "suspendre de la viande au séchoir"), ("Sechoir.Retire", 4, "décrocher la viande séchée"),
    ("Manger.Viande", 8, "manger de la viande"), ("Manger.Fruit", 8, "manger un fruit"), ("Manger.Baies", 6, "manger des baies"),
    ("Manger.Conserve.Ouvre", 3, "ouvrir une conserve"), ("Manger.Conserve.Mange", 6, "manger une conserve"), ("Manger.Barre", 4, "barre énergétique, emballage"),
    ("Manger.Champignon", 4, "champignon"), ("Manger.Mauvais", 4, "manger quelque chose d'avarié"), ("Boire.Soda", 4, "canette ouverte et bue"),
    ("Boire.Eau", 6, "boire de l'eau"), ("Boire.Mauvaise", 3, "eau sale, crachat"), ("Noix.Coco.Ouvre", 4, "ouvrir une noix de coco"),
    ("Depecer.Coupe", 10, "dépecer un animal"), ("Depecer.Peau", 6, "retirer la peau"), ("Depecer.Os", 6, "briser les os"),
    ("Soin.Trousse.Ouvre", 3, "ouvrir la trousse de soin"), ("Soin.Plantes.Ecrase", 4, "écraser des plantes médicinales"),
    ("Sommeil.Lit.Couche", 3, "se coucher"), ("Sommeil.Transition", 2, "passage du temps (fondu sonore)"), ("Sommeil.Reveil.Oiseaux", 2, "réveil à l'aube"),
    ("Sommeil.Interrompu", 3, "réveil en sursaut (attaque)"),
]:
    s(k, n, d)

cat("INVENTAIRE, OBJETS ET FABRICATION", prefix="OBJ")
OBJ = [("Bois", "objets en bois"), ("Pierre", "pierres"), ("Metal", "objets métalliques"), ("Tissu", "tissus, vêtements"), ("Plastique", "plastique"),
       ("Verre", "verre, bouteilles"), ("Corde", "cordes"), ("Viande", "viande crue"), ("Plante", "plantes, feuilles"), ("Os", "os, crânes"),
       ("Munitions", "balles"), ("Electronique", "piles, circuits"), ("Papier", "papiers, notes"), ("Peau", "peaux d'animaux"), ("Liquide", "bouteilles pleines")]
for k, d in OBJ:
    s("Objet.Ramasse.%s" % k, 6, "ramasser : %s" % d)
    s("Objet.Pose.%s" % k, 4, "poser / déplacer dans le sac : %s" % d)
    s("Objet.Lache.%s" % k, 4, "jeter au sol : %s" % d)
for k, n, d in [
    ("Sac.Ouvre", 4, "ouvrir le sac"), ("Sac.Ferme", 4, "fermer le sac"), ("Sac.Fouille", 8, "fouiller dans le sac"), ("Sac.Plein", 3, "sac plein, refus"),
    ("Craft.Assemble.Bois", 8, "assembler du bois"), ("Craft.Assemble.Corde", 8, "nouer de la corde"), ("Craft.Assemble.Metal", 6, "assembler du métal"),
    ("Craft.Assemble.Tissu", 6, "coudre, déchirer du tissu"), ("Craft.Fabrique", 6, "objet fabriqué (validation)"), ("Craft.Echec", 3, "recette impossible"),
    ("Craft.Tissu.Dechire", 6, "déchirer du tissu"), ("Craft.Scotch", 4, "ruban adhésif"), ("Craft.Aiguise", 6, "aiguiser une lame"),
    ("Craft.Repare", 6, "réparer un outil"), ("Objet.Lampe.On", 3, "lampe allumée"), ("Objet.Lampe.Off", 3, "lampe éteinte"),
    ("Objet.GPS.Bip", 4, "bip du GPS"), ("Objet.GPS.Ouvre", 2, "sortir le GPS"), ("Objet.Carte.Deplie", 4, "déplier une carte papier"),
    ("Objet.Livre.Ouvre", 3, "ouvrir le livre de plans"), ("Objet.Livre.Page", 10, "tourner une page"), ("Objet.Livre.Ferme", 3, "fermer le livre"),
    ("Objet.Talkie.Bip", 4, "talkie-walkie, bip"), ("Objet.Talkie.Statique", 4, "talkie, grésillement"), ("Objet.Montre.Bip", 2, "montre"),
    ("Objet.Jumelles", 3, "jumelles"), ("Objet.Corde.Lance", 4, "lancer une corde"), ("Objet.Grappin", 4, "grappin qui accroche"),
    ("Objet.Tyrolienne.Pose", 3, "poser la tyrolienne"), ("Objet.Tyrolienne.Glisse", 3, "glisser sur la tyrolienne (boucle)"), ("Objet.Tyrolienne.Arrive", 3, "arrivée"),
    ("Objet.Traineau.Tire", 3, "tirer le traîneau (boucle, varie selon le sol)"), ("Objet.Traineau.Charge", 6, "charger le traîneau"),
    ("Objet.Gilet.Mettre", 3, "enfiler le gilet"), ("Objet.Vetement.Mettre", 6, "changer de vêtement"),
    ("Objet.Valise.Ouvre", 4, "ouvrir une valise"), ("Objet.Caisse.Ouvre", 4, "ouvrir une caisse"), ("Objet.Glaciere.Ouvre", 3, "ouvrir une glacière"),
    ("Objet.Coffre.Ouvre", 4, "ouvrir un coffre en bois"), ("Objet.Coffre.Ferme", 4, "fermer un coffre"), ("Objet.Fouille.Cadavre", 6, "fouiller un corps"),
    ("Objet.Carte.Cle", 3, "carte d'accès lue"), ("Objet.Cadenas", 3, "cadenas ouvert"),
]:
    s(k, n, d)

# ---------------------------------------------------------------- CONSTRUCTION
cat("CONSTRUCTION", prefix="CON")
PIECES = [("Mur", "mur en rondins"), ("Sol", "plancher"), ("Toit", "toit"), ("Escalier", "escalier"), ("Porte", "porte"), ("Fenetre", "fenêtre"),
          ("Poteau", "poteau"), ("Poutre", "poutre"), ("Palissade", "palissade défensive"), ("Pique", "piques défensives"), ("Abri", "abri de feuilles"),
          ("Tente", "tente"), ("Lit", "lit"), ("Coffre", "coffre"), ("Sechoir", "séchoir"), ("Recuperateur", "récupérateur d'eau"),
          ("Etagere", "étagère"), ("Piege", "piège"), ("FeuCamp", "foyer en pierres"), ("MurPierre", "mur en pierre"), ("Plateforme", "plateforme dans un arbre")]
for k, d in PIECES:
    s("Constr.%s.Pose" % k, 6, "pose d'un morceau : %s" % d)
    s("Constr.%s.Fini" % k, 3, "construction finie : %s" % d)
    s("Constr.%s.Casse" % k, 4, "destruction : %s" % d)
    s("Constr.%s.Coup" % k, 6, "coup encaissé : %s" % d)
for k, n, d in [
    ("Constr.Plan.Pose", 4, "poser un plan fantôme"), ("Constr.Plan.Tourne", 4, "faire pivoter le plan"), ("Constr.Plan.Aimante", 6, "le plan s'aimante (clic discret)"),
    ("Constr.Plan.Refus", 3, "pose impossible"), ("Constr.Annule", 3, "annuler"), ("Constr.Marteau", 12, "coups de marteau / ajustement"),
    ("Constr.Corde.Nouee", 8, "corde nouée sur les rondins"), ("Constr.Bois.Grince", 10, "structure qui grince (vent, poids)"),
    ("Constr.Effondrement.Petit", 4, "petite structure qui s'effondre"), ("Constr.Effondrement.Grand", 4, "grande structure qui s'effondre"),
    ("Constr.Demonte", 6, "démonter une pièce"), ("Constr.Repare", 6, "réparer une pièce"), ("Constr.Porte.Ouvre", 6, "ouvrir une porte construite"),
    ("Constr.Porte.Ferme", 6, "fermer une porte construite"), ("Constr.Porte.Verrou", 3, "verrouiller"),
    ("Piege.Arme", 4, "armer un piège"), ("Piege.Declenche", 6, "piège qui se déclenche"), ("Piege.Collet.Serre", 4, "collet qui se serre"),
    ("Piege.Fosse", 3, "chute dans une fosse à pieux"), ("Piege.Tronc.Balancier", 3, "tronc-balancier"), ("Piege.Poisson", 3, "piège à poissons"),
    ("Piege.Alarme.Grelots", 6, "alarme en os / boîtes de conserve"), ("Recuperateur.Remplit", 3, "pluie qui remplit le récupérateur"),
]:
    s(k, n, d)

# ---------------------------------------------------------------- FAUNE
cat("FAUNE", "Une clé par espèce et par action. Les tailles différentes (jeune / adulte) se font en changeant la hauteur, pas besoin de fichiers en plus.", prefix="FAU")
ESP = [("Capybara", "capybara"), ("Pecari", "pécari"), ("Cerf", "cerf / daguet"), ("Tapir", "tapir"), ("Caiman", "caïman"), ("Jaguar", "jaguar"),
       ("Singe", "singe capucin"), ("Hurleur", "singe hurleur"), ("Serpent", "serpent"), ("Lezard", "lézard / iguane"), ("Tortue", "tortue"),
       ("Lapin", "agouti / petit rongeur"), ("Ecureuil", "écureuil"), ("Sanglier", "sanglier"), ("Crabe", "crabe"), ("Requin", "requin (sous l'eau)")]
ACTA = [("Idle", 10, "bruits au calme"), ("Mange", 6, "en train de manger"), ("Alerte", 6, "alerte, a senti le joueur"), ("Fuite", 4, "fuit"),
        ("Attaque", 6, "attaque"), ("Douleur", 6, "blessé"), ("Mort", 4, "meurt"), ("Pas.Marche", 8, "pas à la marche"), ("Pas.Course", 8, "pas à la course"),
        ("Corps.Chute", 3, "corps qui tombe"), ("Eau", 4, "dans l'eau")]
for (k, d), (a, n, ad) in itertools.product(ESP, ACTA):
    s("Animal.%s.%s" % (k, a), n, "%s : %s" % (d, ad))
for k, n, d in [
    ("Animal.Oiseau.Envol", 10, "oiseau qui s'envole"), ("Animal.Oiseau.Pose", 6, "oiseau qui se pose"), ("Animal.Oiseau.Mort", 4, "oiseau abattu"),
    ("Animal.Oiseau.Mouette", 8, "mouette"), ("Animal.Oiseau.Ara", 10, "ara"), ("Animal.Oiseau.Toucan", 8, "toucan"), ("Animal.Oiseau.Pigeon", 6, "pigeon"),
    ("Animal.Poisson.Nage", 6, "poisson qui file"), ("Animal.Poisson.Saute", 6, "poisson hors de l'eau"), ("Animal.Poisson.Debat", 6, "poisson attrapé"),
    ("Animal.ChauveSouris.Vol", 6, "chauve-souris"), ("Animal.Insecte.Bourdon", 6, "gros insecte qui vole"), ("Animal.Araignee", 4, "araignée qui court"),
    ("Animal.Rat", 6, "rat (grottes, épaves)"), ("Animal.Grenouille.Saut", 6, "grenouille qui saute"),
]:
    s(k, n, d)

# ---------------------------------------------------------------- MUTANTS
cat("MUTANTS (Greffés et créatures)", "Voix humaines déformées. Chaque type a sa propre voix : il faut des enregistrements de comédiens, retravaillés.", prefix="MUT")
MUT = [("Greffe", "Greffé ordinaire"), ("GreffeFemme", "Greffée"), ("Souriant", "Souriant"), ("Entrelacs", "Entrelacs (corps soudés)"),
       ("Souche", "Souche (enraciné)"), ("Noye", "Noyé"), ("Veilleur", "Veilleur"), ("Pendu", "Pendu"), ("Chef", "chef de groupe"),
       ("Enfant", "petit mutant"), ("Geant", "mutant géant"), ("Rampant", "rampant sans jambes")]
ACTM = [("Idle", 12, "au calme, marmonne"), ("Chuchote", 8, "chuchotements"), ("Rire", 6, "rire"), ("Renifle", 6, "renifle, cherche une odeur"),
        ("Alerte", 8, "a repéré le joueur"), ("Appel", 6, "appelle le groupe"), ("Cri.Charge", 8, "charge en criant"), ("Attaque", 10, "attaque, effort"),
        ("Douleur", 10, "blessé"), ("Douleur.Feu", 4, "brûlé"), ("Peur", 6, "a peur, recule"), ("Mort", 6, "meurt"), ("AgonieSol", 6, "au sol, gémit"),
        ("Pas.Marche", 8, "pas lents"), ("Pas.Course", 10, "pas qui courent"), ("Mange", 6, "mange (cadavre)"), ("Corps.Chute", 4, "tombe au sol"),
        ("Mouvement", 8, "bruit de corps : os, chair, peau qui frotte")]
for (k, d), (a, n, ad) in itertools.product(MUT, ACTM):
    s("Mutant.%s.%s" % (k, a), n, "%s : %s" % (d, ad))
for k, n, d in [
    ("Mutant.Escalade.Arbre", 8, "mutant qui grimpe dans un arbre"), ("Mutant.Saut.Arbre", 6, "saute d'un arbre à l'autre"),
    ("Mutant.Atterrit", 6, "atterrit lourdement"), ("Mutant.Frappe.Mur", 10, "frappe une barricade"), ("Mutant.Arrache.Bois", 6, "arrache une planche"),
    ("Mutant.Lance.Pierre", 4, "lance une pierre"), ("Mutant.Lance.Feu", 4, "lance un objet enflammé"), ("Mutant.Traine.Corps", 4, "traîne un corps"),
    ("Mutant.Capture.Joueur", 3, "emporte le joueur (lot 4)"), ("Mutant.Rituel.Chant", 4, "chant rituel"), ("Mutant.Rituel.Tambour", 4, "tambour sur peau"),
    ("Mutant.Effigie.Pose", 3, "plante une effigie"), ("Mutant.Souriant.Gloussement", 8, "gloussement du Souriant"),
    ("Mutant.Entrelacs.Craquement", 8, "craquement des corps soudés"), ("Mutant.Entrelacs.Glisse.Mur", 6, "Entrelacs qui glisse le long d'un mur"),
    ("Mutant.Souche.Racines", 8, "racines qui sortent du sol"), ("Mutant.Souche.Bois", 6, "bois vivant qui craque"),
    ("Mutant.Noye.Emerge", 6, "Noyé qui sort de l'eau"), ("Mutant.Noye.Gargouille", 8, "gargouillis"), ("Mutant.Noye.Plonge", 4, "replonge"),
    ("Mutant.Veilleur.Fige", 4, "Veilleur figé par la lumière"), ("Mutant.Veilleur.Reprend", 4, "Veilleur qui se remet en marche"),
    ("Mutant.Pendu.Corde", 6, "Pendu qui se décroche"), ("Mutant.Pendu.Rampe", 6, "Pendu qui rampe au sol"),
    ("Mutant.Granulaire", 4, "nappe de voix granulaire (horreur)"), ("Mutant.Groupe.Lointain", 6, "groupe qui se déplace au loin"),
]:
    s(k, n, d)

# ---------------------------------------------------------------- COMPAGNONS
cat("COMPAGNONS IA", "Voix des compagnons : 2 personnages minimum. Répliques courtes, sans paroles longues.", prefix="COM")
for comp in ("Compagnon1", "Compagnon2"):
    for a, n, d in [("Salut", 6, "salue le joueur"), ("Oui", 8, "acquiesce à un ordre"), ("Non", 6, "refuse"), ("Suit", 6, "« je te suis »"),
                    ("Attend", 6, "« j'attends ici »"), ("Alerte", 8, "« attention ! »"), ("Combat", 8, "cris de combat"), ("Douleur", 10, "blessé"),
                    ("Mort", 4, "meurt"), ("Soin", 4, "remercie pour un soin"), ("Faim", 4, "a faim"), ("Trouve", 6, "a trouvé quelque chose"),
                    ("Coupe.Bois", 4, "« je vais chercher du bois »"), ("Rire", 4, "rit"), ("Peur", 6, "a peur"), ("Ennui", 4, "s'ennuie"),
                    ("Effort", 10, "souffles d'effort"), ("Respiration", 6, "respire, soupire")]:
        s("%s.%s" % (comp, a), n, "%s : %s" % (comp, d))

# ---------------------------------------------------------------- INTERFACE
cat("INTERFACE (menus, HUD, carte, compétences)", prefix="UI")
for k, n, d in [
    ("UI.Clic", 4, "clic"), ("UI.Survol", 4, "survol"), ("UI.Retour", 3, "retour"), ("UI.Ouvre", 3, "ouvrir un menu"), ("UI.Ferme", 3, "fermer un menu"),
    ("UI.Onglet", 4, "changer d'onglet"), ("UI.Refus", 3, "action impossible"), ("UI.Valide", 3, "validation"), ("UI.Glisse", 4, "glisser un objet"),
    ("UI.Depose", 4, "déposer un objet"), ("UI.Pause.Ouvre", 2, "menu pause"), ("UI.Pause.Ferme", 2, "reprendre"), ("UI.Sauvegarde", 2, "partie sauvegardée"),
    ("UI.Chargement", 2, "chargement"), ("UI.Carte.Ouvre", 2, "ouvrir la carte"), ("UI.Carte.Marqueur", 4, "poser un marqueur"),
    ("UI.Competence.Gagne", 3, "compétence montée"), ("UI.XP", 4, "gain d'expérience"), ("UI.Quete.Nouvelle", 2, "nouvel objectif"),
    ("UI.Quete.Finie", 2, "objectif atteint"), ("UI.Alerte.Faim", 2, "alerte faim"), ("UI.Alerte.Soif", 2, "alerte soif"),
    ("UI.Alerte.Fatigue", 2, "alerte fatigue"), ("UI.Alerte.Vie", 2, "vie basse"), ("UI.Note.Trouvee", 3, "note / indice trouvé"),
    ("UI.Recette.Apprise", 2, "nouvelle recette"), ("UI.Multijoueur.Rejoint", 2, "un joueur rejoint"), ("UI.Multijoueur.Quitte", 2, "un joueur part"),
    ("UI.Chat", 2, "message reçu"), ("UI.Titre.Demarre", 2, "« nouvelle partie »"), ("UI.Mort.Ecran", 2, "écran de mort"),
]:
    s(k, n, d)

# ---------------------------------------------------------------- MUSIQUE
cat("MUSIQUE", "Musique en couches (stems) qui montent et descendent selon la situation. Chaque morceau = 3 à 5 pistes séparées.", prefix="MUS")
for k, n, d in [
    ("Mus.Menu", 3, "menu principal"), ("Mus.Intro.Crash", 1, "cinématique du crash"), ("Mus.Exploration.Jour", 15, "exploration de jour (pistes + couches)"),
    ("Mus.Exploration.Nuit", 12, "exploration de nuit"), ("Mus.Plage", 6, "plage, calme"), ("Mus.Grotte", 10, "grottes"),
    ("Mus.Tension", 12, "tension, mutants proches"), ("Mus.Combat.Leger", 12, "combat contre un petit groupe"), ("Mus.Combat.Lourd", 12, "gros combat"),
    ("Mus.Combat.Boss", 8, "créature géante"), ("Mus.Combat.Fin", 6, "fin de combat, retombée"), ("Mus.Decouverte", 8, "découverte d'un lieu"),
    ("Mus.Construit", 6, "construction finie (court)"), ("Mus.Mort", 4, "mort du joueur"), ("Mus.Reveil", 3, "réveil après capture"),
    ("Mus.Compagnon.Mort", 2, "mort d'un compagnon"), ("Mus.Fin", 3, "fin du jeu"), ("Mus.Stinger.Sursaut", 12, "coups de musique (jump scare)"),
    ("Mus.Stinger.Indice", 6, "petite phrase : indice trouvé"), ("Mus.Ambient.Pad", 10, "nappes sans mélodie pour les transitions"),
]:
    s(k, n, d)

cat("CINÉMATIQUES ET HISTOIRE", prefix="CIN")
for k, n, d in [
    ("Cine.Crash.Cabine", 1, "intérieur de l'avion avant le crash"), ("Cine.Crash.Turbulence", 3, "turbulences"), ("Cine.Crash.Impact", 2, "impact"),
    ("Cine.Crash.Cris", 4, "passagers qui crient"), ("Cine.Crash.Apres", 2, "après le crash, acouphène"), ("Cine.Helico.Approche", 2, "hélicoptère"),
    ("Cine.Helico.Boucle", 1, "hélicoptère en vol"), ("Cine.Porte.Secrete", 2, "porte secrète"), ("Cine.Machine.Demarre", 2, "machine qui démarre"),
    ("Cine.Voix.Enregistrement", 10, "enregistrements audio trouvés (journaux)"),
]:
    s(k, n, d)

# ---------------------------------------------------------------- ÉCRITURE
ids = {}
for titre, _, items in cats:
    for i, (k, n, d) in enumerate(items):
        ids["%s-%03d" % (PREFIXES[titre], i + 1)] = k
cle_id = {v: k for k, v in ids.items()}
if len(sys.argv) > 2:
    import json
    json.dump(ids, open(sys.argv[2], "w", encoding="utf-8"), ensure_ascii=False, indent=0)
tot_cles = sum(len(c[2]) for c in cats)
tot = sum(n for c in cats for _, n, _ in c[2])
L = []
L.append("LISTE DES SONS DE SELVA — besoins complets")
L.append("8 décembre 2026")
L.append("")
L.append("Total : %d sons (clés), %d fichiers en comptant les variantes." % (tot_cles, tot))
L.append("")
L.append("Comment lire : chaque ligne = un identifiant (ex. PAS-003), le nom du son dans le jeu, le nombre de fichiers à prévoir (variantes), puis ce qu'on doit entendre.")
L.append("Pour ajouter un son : nomme le fichier avec l'identifiant (ex. « PAS-003 - pas herbe - 01.wav ») et dépose-le dans le dossier ImportSons du projet, puis lance ImporterSons.bat.")
L.append("Les noms suivent ceux du jeu (Tools/Sons/manifest.json) : on peut remplacer un son sans toucher au code.")
L.append("Les variantes servent à ne jamais entendre deux fois le même son d'affilée. Le jeu change aussi un peu le volume et la hauteur à chaque fois.")
L.append("")
L.append("PRIORITÉ 1 (ce que tu as trouvé horrible en jeu, à faire en premier) :")
L.append("  - Traversée de la végétation : n'existe pas du tout aujourd'hui (catégorie Veg.*).")
L.append("  - Animaux : aujourd'hui de la synthèse provisoire (Animal.*).")
L.append("  - Coups, hache, impacts : aujourd'hui une seule clé générique pour toutes les armes (Melee.*, Impact.*, Arbre.Hache.*).")
L.append("  - Pas et herbe : aujourd'hui 7 surfaces découpées dans des enregistrements longs ; il faut de vrais pas enregistrés, un par pied (Pas.*).")
L.append("PRIORITÉ 2 : mutants (voix), joueur (voix), armes à feu, construction.")
L.append("PRIORITÉ 3 : le reste (décor, cinématiques, musique définitive).")
L.append("")
L.append("RÉSUMÉ PAR CATÉGORIE")
for titre, _, items in cats:
    L.append("  %-62s %4d sons  %5d fichiers" % (titre, len(items), sum(n for _, n, _ in items)))
L.append("")
for titre, note, items in cats:
    L.append("=" * 100)
    L.append("%s  (%d sons, %d fichiers)" % (titre, len(items), sum(n for _, n, _ in items)))
    if note:
        L.append(note)
    L.append("=" * 100)
    for k, n, d in items:
        L.append("  %-8s %-40s ×%-3d %s" % (cle_id[k], k, n, d))
    L.append("")
open(OUT, "w", encoding="utf-8-sig", newline="\r\n").write("\n".join(L) + "\n")
print(tot_cles, tot)
for titre, _, items in cats:
    print("%5d %s" % (sum(n for _, n, _ in items), titre))
