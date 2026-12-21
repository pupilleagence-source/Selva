# Première nuit, mutants en partie normale, base attaquée (branche feat/premiere-nuit)

Écrit le 21/12 sans le PC : **rien n'a été compilé ni joué**. À compiler, puis à lancer `Selva mutanttest 9`
et à jouer une première nuit sur L_Ile avant toute fusion.

## Ce que fait le code

### 1. Mutants en partie normale
- Sur les cartes listées dans `Selva.AI.DirectorCartes` (par défaut `L_Ile`), le directeur des mutants
  tourne sans option de lancement. Ailleurs (G1, bac à sable, cartes d'essai), rien ne change.
- Sur l'île, aucun mutant avant le palier 1, budget de 6 à 8.
- Paliers de sortie (décision de Hugo, 21/12) : ils comptent les **vraies heures jouées** (15, 25, 35, 45 h
  réelles, sauvegardes comprises), plus les heures de l'horloge du jeu (qui faisaient sortir les mutants dès
  l'aube du jour 2, ~35 min réelles). `Selva.Surface.Horloge 1` revient à l'horloge ; `Selva.Surface.Hours <h>`
  impose des heures pour les essais.
- Couper : `-SelvaNoDirector` au lancement ou `Selva.AI.Director 0` (coupe aussi la première nuit).
  Forcer partout : `Selva.AI.Director 1` ou `-SelvaDirector` (comme avant).

### 2. Première nuit (scénario public, acte 1 : « des silhouettes observent le camp sans attaquer »)
- Les silhouettes sont des **Enracinés** (humains liés à la forêt, silencieux, qui observent longtemps),
  pas des mutants : pendant les ~15 premières heures, aucun mutant ne vit en surface (remarque de Hugo du
  21/12, scénario public : « Les Enracinés observent : des silhouettes au bord de la lumière, de petits
  objets déposés près des couchages, un objet déplacé au réveil »).
- Fiche en code `enracine` : corps provisoire = le mannequin en vêtements de terre et de mousse, capuche
  (forme simple), ni racines ni lampe, aucune voix (`bSilent`), gestes à vitesse humaine. Il faudra un vrai
  modèle d'Enraciné (clans, après la V1).
- Nuit du jour 1, quand l'obscurité dépasse 60 % (vers 20 h 30 de jeu) : 20 à 60 s plus tard, un groupe
  de 2 Enracinés (3 à partir de 2 joueurs) apparaît hors de vue à 35-50 m du camp et vient s'arrêter à
  ~28 m pour l'observer. À partir de 3 joueurs, un 2e groupe d'un autre côté.
- Le camp : le feu de camp le plus proche des joueurs (à 40 m au plus), sinon le milieu du groupe.
- Ils ne frappent jamais (ni les joueurs, ni les murs). Un joueur à moins de 14 m ou un coup : ils
  reculent à 45 m, puis reviennent 40 à 80 s plus tard, 35 à 55° plus loin sur le cercle.
- Toutes les 35 à 80 s : une branche craque près de l'un d'eux (ils ne disent rien). Si un joueur est à
  moins de 60 m de la grotte G1, une fois sur deux ce sont des coups ou des voix qui montent de la bouche
  de la grotte (scénario : « ce qui monte des grottes »).
- Pas d'imitation de voix cette nuit-là (les mutants imitent plus tard ; retiré le 21/12).
- Pendant toute la nuit, le directeur ne lance aucune attaque. À l'aube (jour 2), ils partent et
  disparaissent une fois hors de vue et à plus de 30 m de tous (4 min au plus).
- En partant, ils laissent des signes : une corde et trois cailloux en ligne à la tête des 2 couchages
  terminés les plus proches du camp (à 40 m au plus ; sans couchage, à 2,5 m du feu), et un objet posé au
  sol à moins de 15 m du camp est déplacé de 3 à 6 m.
- Partie reprise après la première nuit, ou nuit passée à dormir : rien ne se passe.

### 3. Base attaquée
- Les mutants qui frappent déjà les barricades de grotte (Blindé, Souche, et les Greffés une fois que la
  forêt a appris « base ») frappent aussi les constructions terminées des joueurs (mur, portail, porte...)
  qui leur barrent la route vers leur proie, à 2,2 m au plus devant eux, si la proie est à moins de 30 m.
- Dégâts par le système existant (PV des constructions, destruction à 0, contenu qui tombe).
- Couper : `Selva.AI.BaseAttack 0`.

### Note
- `USelvaSquad::Centroid` : le « membre compté deux fois » n'existait que dans l'instantané GitHub du 18/12.
  Le main local était déjà juste ; une fois la PR reprise sur main, rien ne change là.

## Sons
- Branche qui craque : `Amb.Craquement` (existant).
- Coups sur le bois (depuis la bouche de G1) : clé de registre `Nuit.CoupsBois`. Elle n'existe pas encore :
  en attendant, le jeu joue `Amb.Craquement`. Pour la remplir : choisir un son de banque gratuite (jamais généré), l'ajouter à
  `Tools/Sons/manifest.json` sous cette clé, relancer `ImportSons/ImporterSons.bat`.
- Voix depuis la bouche de G1 : `Mutant.Chuchote` (existant).

## Commandes
- `Selva.PremiereNuit 0|1` : active ou non (1 par défaut).
- `Selva.PremiereNuit.Go` : lance la première nuit tout de suite, quelle que soit l'heure et la carte.
- `Selva.PremiereNuit.Stop` : les silhouettes partent (comme à l'aube).
- `Selva.PremiereNuit.Etat` : étape, camp observé, silhouettes, sons joués (journal).
- `Selva.AI.DirectorCartes L_Ile` : liste des cartes de partie normale (lue au premier passage du directeur).
- `Selva.AI.BaseAttack 0|1`.

## Fait sur le PC le 21/12 au soir (sans affichage)
Reprise sur main local sans conflit (worktree `C:\Unreal Projects\Selva-premiere-nuit`), compilation 0 erreur,
`mutanttest 9` 21/0 deux fois, lots 4 à 8 sans échec, première nuit lancée seule sur L_Ile. Reste : jouer avec affichage.

## À faire au retour du PC
1. Compiler (éditeur fermé). Corriger les erreurs éventuelles : le code a été écrit sans compilateur.
2. `Selva mutanttest 9` sur L_Sandbox ou L_Ile (~80 s) : 21 vérifications (Enracinés silencieux,
   distance, aucun coup, tension au calme, sons, recul, départ à l'aube, objets laissés, objet déplacé,
   mur frappé).
3. Relancer `mutanttest 4` à `8` (et le scénario de groupe du lot 3) : le directeur et les groupes ont changé.
4. Jouer sur L_Ile : `Selva time 20:20`, allumer un feu, poser un couchage, attendre. Puis `Selva time 4:50`
   pour voir l'aube, et regarder près du couchage au réveil.
5. Les lanceurs de tests qui tournent longtemps sur L_Ile peuvent ajouter `-SelvaNoDirector`.

## Fichiers
`SelvaFirstNight.h/.cpp` (nouveau), `SelvaEnemyArchetype.h/.cpp` (fiche `enracine`, `bSilent`),
`SelvaAudio.cpp` (pas de voix pour les fiches silencieuses), `SelvaSquad.h/.cpp` (mode silhouettes),
`SelvaEnemyDirector.h/.cpp` (cartes de partie normale, pause de la première nuit),
`SelvaEnemyBestiary.cpp` + `SelvaEnemyAIController.h/.cpp` (constructions frappées, silhouettes qui
fixent le camp), `SelvaAICommands.cpp`, `SelvaGameMode.cpp`, `SelvaMutantTests9.cpp` (test).
