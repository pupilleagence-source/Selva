# Sons de Selva — état au 8 décembre 2026 (branche feat/sons)

Branche `feat/sons` (worktree `Documents\Unreal Projects\Selva-sons`), partie de main 3b4c113. **Pas fusionnée dans main** : c'est à Hugo de le demander.

## Passe du 8 décembre au soir : banques gratuites, plus aucune synthèse

Hugo a trouvé en jeu les animaux, les feuillages, les coups, la hache et les pas très mauvais. Cette passe remplace **tous** les sons de synthèse par de vrais enregistrements sous licence gratuite vérifiable. Rien n'est généré ni synthétisé.

### Sources prises

- **Sonniss #GameAudioGDC** (licence Sonniss GDC Bundle : usage dans un jeu autorisé, sans attribution, mais interdiction de redistribuer les sons seuls). Je n'ai pas téléchargé les archives entières : `Tools/Sons/sonniss.py` lit à distance l'index des zip, puis seulement les fichiers choisis. 73 packs indexés, 227 fichiers extraits, **385 Mo lus** au total. Rien d'autre n'est stocké, et il n'y a aucune archive à supprimer.
- **Kenney, CC0** : « Impact Sounds » et « Music Jingles » (kenney.nl), en plus des packs déjà pris.
- **Freesound, CC0** : environ 110 sons de plus (151 au total). La licence a été vérifiée sur la page de chaque son.
- **Rain Forest Pack** (licence Fab Standard) : ambiances et rivières gardées telles quelles.

Les sons Sonniss et Rain Forest Pack ne sont **pas** sur la page d'écoute publiée : on n'a pas le droit de les diffuser seuls. La page ne montre que les sons CC0.

### Ce qui a changé par catégorie

- **Pas** : herbe, terre, roche, boue, eau, sable, bois. Ce sont de vrais pas (PMSFX, RYK, Kenney et Freesound), avec **un son par foulée**. La foulée dépend de la vitesse : de 75 cm en marchant à 140 cm en courant, 50 cm accroupi.
- **Traversée de végétation** (nouveau) : `Veg.Feuillage`, `Veg.Herbe` et `Veg.Branches`. Le son joue quand on entre dans une plante, puis se répète plus ou moins vite et fort selon la vitesse.
  - Le jeu reconnaît les plantes par le nom de leur maillage : fern, bush, palm, leaf, grass, reed, branch, bamboo, etc. Les troncs, roches et souches sont exclus.
  - Il les reconnaît aussi par le tag `SelvaVeg`, ou `SelvaVeg.Herbe`, `SelvaVeg.Branches` pour forcer le type.
  - Les forêts instanciées sont gérées, instance par instance.
- **Corps à corps et impacts** : vrais souffles et vrais coups (chair, bois, pierre, métal) de Sonniss et Kenney Impact.
- **Hache, arbre qui craque, chute** : vrais coups de hache, et chute avec feuillage enregistré.
- **Animaux** : les cris de jaguar, singe, capybara, ara, toucan et oiseaux de nuit sont de vrais enregistrements de ces animaux. Trois espèces n'ont pas d'enregistrement libre de bonne qualité, j'ai pris des sons proches :
  - pécari : cochon ;
  - tapir : phoque, cochon et ours ;
  - cerf blessé : chèvre et ours ;
  - caïman : feulements et grondements.
- **Mutants** : vraies voix et créatures de Sonniss (zombie, troll, orc, monstre), avec des murmures, rires et gargouillis de Freesound.
- **Musique** : morceaux Freesound CC0 pour la tension, le combat, le danger et la mort ; jingles Kenney pour la découverte et la construction.
- **Grotte, gouttes, armes, construction, joueur, interface** : enregistrements eux aussi.

Résultat : **136 clés, 465 fichiers, 0 son de synthèse**. Chaque fichier a sa ligne dans `ASSETS.md`, avec 0 ligne « à préciser ». Le détail par fichier est aussi dans le champ `fileSources` de `Tools/Sons/manifest.json`.

### Ajouter des sons soi-même : le dossier ImportSons

On dépose ses fichiers (wav, mp3, ogg, flac) dans `Selva-sons\ImportSons\`, puis on double-clique `ImporterSons.bat`. La commande équivalente est `python -I Tools\Sons\importer_sons.py`. Avec `--essai`, l'outil montre ce qu'il ferait sans rien toucher ; `--dossier <chemin>` sert à tester sur un autre dossier.

**Référence des noms : `liste-sons-selva.txt`** (copie dans `Tools/Sons/`). C'est la liste de Hugo : 2010 sons, codes AMB-001, PAS-017, FOL-002…

- **Table de correspondance** : `Tools/Sons/correspondance_liste_selva.json`, faite par `gen_correspondance.py` à partir de règles écrites par catégorie. Elle dit, pour chaque code, quel son du jeu il alimente.
  - 784 codes sont rattachés à un son du jeu. Par exemple, AMB-014 « Ambiance clairière (jour) » va dans `Amb.JungleJour`, et AMB-082 « Ambiance grotte humide » dans `Amb.Grotte`.
  - Les 1226 autres n'ont pas encore de place dans le jeu.
  - Il faut relancer le script quand le jeu gagne des sons.
- **Code + nom** (« AMB-014 - Ambiance clairière (jour) - 01.wav ») : l'outil vérifie que le nom va avec le code.
  - S'ils ne vont pas ensemble, il se fie au nom et le signale.
  - S'il ne sait pas lequel croire, le fichier part dans `_a_verifier`.
- **Nom seul**, s'il est assez proche d'une ligne de la liste : le fichier est reconnu par son nom.
- **Nom exact d'un fichier du jeu** (`S_Pas_Herbe_03.wav`) : il remplace ce fichier. **Nom d'un son du jeu** (`Pas.Herbe - x.wav`) : il devient une variante.
- **Aucune clé inventée.** Un son sans place dans le jeu, un nom pas compris ou un fichier illisible part dans `ImportSons\_a_verifier\`, avec la raison dans `A_LIRE.txt`.
- **Rapport** `ImportSons\rapport_import.txt` en français simple, une ligne par fichier : ce qu'il devient (« 2e variante de l'ambiance de la jungle en journée »), où on l'entend, et la remarque quand le jeu n'a pas de son propre à ce lieu. Le journal technique (chemins, clés, journal Unreal) est dans `_faits\<date>\`.
- **Ordre des étapes** : le registre et les licences sont enregistrés avant que les fichiers soient rangés. En cas d'erreur imprévue, l'outil le dit en clair, laisse les fichiers en place et écrit le détail dans `erreur_import_<date>.txt`. Il refuse aussi de tourner si ffmpeg manque ou si Unreal est ouvert sur le projet.
- **Licence** : un `.txt` du même nom à côté du son, sinon « à préciser par Hugo ».
- **Premier import de Hugo (8 déc., 22 h 46)** : avec l'ancienne numérotation, il avait été mal classé (clé fantôme `Amb.Falaise.Jour`, grotte dans la cascade). Je l'ai annulé et j'ai remis ses deux wav dans `ImportSons`, à relancer.

### Commandes

```
python -I Tools/Sons/sonniss.py liste <urls.txt> <index.json>
python -I Tools/Sons/sonniss.py extrait <choix.json> SourceAudio/Telechargements/Sonniss
python -I Tools/Sons/fetch_freesound.py
python -I Tools/Sons/remplace_sons.py
python -I Tools/Sons/importer_sons.py [--essai]
python -I Tools/Sons/gen_correspondance.py
```

### Tests (sans écran, 8 décembre au soir)

- **Compilation de SelvaEditor** : OK.
- **soundtest** : vert. Il vérifie en plus la détection de végétation : une plante de test posée devant le joueur est reconnue, et rien n'est détecté loin de toute plante.
- **12 autres suites, toutes à 0 échec** : buildtest, construction2test 81/0, crafttest 32/0, combattest 88/0, equiptest 75/0, animaltest 19/0, faunetest 54/0, companiontest 27/0, skilltest 27/0, maptest, savetest, companion savetest 8/0.
- **Test réseau à deux processus** : chaque son « pour tous » et chaque coup est entendu une fois de l'autre côté, sans double lecture.
- **Outil ImportSons, essai réel** avec 4 fichiers Kenney CC0 :
  - 1 son remplacé, 2 ajoutés, 1 nom inconnu ignoré ;
  - registre, licences et import Unreal OK (code 0) ;
  - fichiers rangés dans `_faits`.
  - J'ai ensuite annulé cet essai pour garder les sons choisis.

### Commits de cette passe

- 5edb8ec : traversée de végétation et pas à la foulée.
- 959bdc3 : 136 clés en enregistrements gratuits, licences par fichier.
- 142a869 : import automatique par le dossier ImportSons.
- Le commit suivant contient ce rapport, avec la sortie console d'Unreal masquée pendant l'import.

## Passe du 8 décembre : intégration sur le modèle du Rain Forest Pack

Hugo trouvait les sons « dégueulasses » et mal intégrés. Il a demandé de prendre comme référence les cartes de démo du Rain Forest Pack (Kaizen Digital Interactive, acheté sur Fab).

**Ce que contient le pack.** Il n'y a que deux sons, deux boucles d'eau en stéréo à 44,1 kHz : `A_Stream_Forest` (ruisseau, 15,7 s) et `A_JungleSmallRapids` (petits rapides, 29 s). La carte `Showcase` les pose avec des `AmbientSound` le long de l'eau, avec une atténuation surchargée (forme et étendue), via deux SoundCue en boucle. La démo compilée (`Downloads\RainForestPackDemoUE4`) contient en plus des pas (ForestA/B, herbe, boue, eau) et une boucle d'eau : ils ne font pas partie du pack acheté, je ne les ai pas extraits. Aucun oiseau, insecte, pluie ni vent dans le pack.

**Ce qui vient du pack.** Les deux boucles d'eau sont extraites des .uasset, sans éditeur, par `Tools/Sons/extrait_rainforest.py`. Le ruisseau devient une variante de `Amb.Riviere`, à côté du « Creek Ambience » CC0 : deux points de rivière voisins ne jouent donc pas la même boucle. Les rapides forment la nouvelle clé `Amb.Rapides`, posée au bassin de la cascade et à sa sortie sur L_Ile. Licence : Fab Standard. On peut les utiliser dans le jeu, mais pas les diffuser seuls, donc ils ne sont pas sur la page d'écoute.

**Ce qui a changé dans l'intégration** (méthode de la démo : un fond continu, des émetteurs 3D placés sur l'eau, des événements ponctuels autour) :
- **Lits d'ambiance en stéréo et longs** : jungle de jour et de nuit 2 min 27, pluie forte 1 min 47, pluie légère et pluie sous abri 57 s, vent 51 s, ressac 1 min 57. Avant, c'étaient des boucles mono de 30 à 60 s : la répétition s'entendait et le son restait « au centre de la tête ». Fondu enchaîné de 3 s au point de bouclage, départ décalé au hasard.
- **Pluie sous abri** : ce n'est plus l'enregistrement du camp de mineurs, qui avait une radio. C'est maintenant de la pluie sur une petite tente, avec la bâche au-dessus de la tête. La pluie forte reprend l'enregistrement du camp, mais seulement de 4 à 114 s : j'ai mesuré les pics tonals de la radio vers 140 s et entre 236 et 252 s, ce passage n'en a pas.
- **Ressac** (`Amb.Mer`, nouveau) : sur l'île, un fond de vagues lointaines à travers la forêt, plus présent près du niveau de la mer.
- **Événements 3D autour du joueur**, tirés d'enregistrements réels : 10 cris d'oiseaux pris dans la jungle de Tambopata (passe-haut 1,5 kHz) au lieu des 6 pépiements de synthèse ; aras (6 variantes) ; toucans ; branches qui craquent dans le sous-bois (`Amb.Craquement`) ; grenouilles de nuit (`Amb.Grenouille`, 8 variantes) ; singes hurleurs très loin à l'aube et au crépuscule (`Amb.SingeLointain`, 50 à 90 m). Ils partent d'une direction au hasard, en hauteur pour les oiseaux et au sol pour les branches et les grenouilles. Ils sont plus rares sous la pluie et pendant un combat.
- **Mixage** : pendant un combat, les lits d'ambiance baissent jusqu'à -40 % (ducking) pour laisser passer la musique et les coups. La grotte a maintenant une réverbération (`RE_Grotte`, déclin de 2,8 s), active tant qu'on est sous terre.
- **Moins de répétition** : jamais une des deux dernières variantes jouées. Chaque son ponctuel a un petit écart de volume au hasard (-15 % au plus), en plus de la hauteur. Plages de hauteur élargies : pas et impacts de 0,9 à 1,1, oiseaux de 0,85 à 1,15. Plus de variantes de pas (8 pour la roche, la boue et l'eau, 10 pour le sable).
- **Sons signalés par Hugo** :
  - Pas.Sable : le coup sourd du talon est retiré (passe-haut à 260 Hz), les aigus et l'attaque sont adoucis, le niveau est plus bas que sur les autres sols. Il y a 10 variantes.
  - Sniper.Tir : ce n'est plus l'enregistrement « chargement et tir », qui pouvait garder le bruit de culasse. C'est un claquement de fusil descendu d'une quarte, avec un renfort grave et la queue d'un tir lointain qui roule dans la jungle (2 variantes).
  - Arbre.Chute : les craquements et le fracas sont coupés juste après l'impact, car la fin de l'enregistrement avait un bruit tonal. J'ai ajouté un choc sourd au sol (un impact de sable descendu d'une octave et filtré) et des feuilles qui retombent (2 variantes).
- Deux sons de la construction v2 venue de main (rangement, réparation) passent eux aussi par le registre : ils sont joués pour tous.

**Limites.** Je ne peux pas écouter les sons. Les choix sont faits sur des mesures (niveau, tonalité, attaques) : il faut les écouter en jeu. La rivière reste une suite de points sonores, pas une forme qui suit son tracé. L'occlusion reste celle du 6 décembre (un trace par son, sur les atténuations Moyen et Loin). 87 clés restent en synthèse provisoire. Ce qui les améliorerait le plus : un pack d'enregistrements pour les animaux, le corps à corps et la construction, par exemple Sonniss GDC (gratuit) ou un téléchargement CC0 de plus, avec ton accord.

## En bref

- **128 clés de son, 296 fichiers.** Après ton « oui » du 6 décembre, **40 clés sont de vrais enregistrements CC0** (Freesound et Kenney) : ambiances, pas, hache, feu, oiseaux, singes hurleurs, interface, sac, boire, manger, plusieurs tirs. Les **88 autres restent des synthèses provisoires**, faites par moi. Il n'y a aucun extrait de jeu commercial.
- Un **registre data-driven** (`/Game/Audio/DT_SelvaSons`) associe chaque clé (`Pas.Herbe`, `Arbre.Hache`, `Mutant.Chuchote`...) à ses variantes, avec volume et plage de hauteur. Remplacer un son revient à changer une ligne, sans toucher au code.
- Les sons sont **branchés dans le jeu** : ambiances jour/nuit/pluie/grotte, cascade et rivière de l'île, pas selon le sol, arbres, construction, feu et cuisson, manger/boire, interface, combat au corps à corps, arc, armes à feu, harpon, lance-flammes, faune (8 espèces), mutants, musique d'intensité et stingers.
- En **coop**, les sons d'action passent par le serveur et chaque joueur les entend, sans double lecture chez celui qui agit. Les ambiances, les pas, les voix des créatures et la musique sont calculés sur chaque machine (rien ne passe par le réseau).

## Comment c'est fait

| Élément | Où |
|---|---|
| Synthèse des sons (Python, numpy/scipy, graine fixe) | `Tools/Sons/gen_sons.py` → `SourceAudio/Sons/` (non versionné, se regénère) et `Tools/Sons/manifest.json` |
| Import sans éditeur (commandlet pythonscript) | `Tools/Sons/import_sons.py` → `Content/Audio/` |
| Classes de son | `SC_Master` → `SC_SFX`, `SC_Ambiance`, `SC_Musique`, `SC_Voix`, `SC_UI` |
| Mix de volumes | `SM_SelvaVolumes` (un réglage par classe, gardé dans GameUserSettings.ini, section `[SelvaAudio]`) |
| Atténuations | `ATT_Pas` (22 m), `ATT_Petit` (15 m), `ATT_Moyen` (35 m), `ATT_Loin` (90 m), `ATT_TresLoin` (300 m, singes hurleurs), `ATT_Tir` (60 m), `ATT_TirLoin` (450 m, queue des coups de feu), `ATT_Riviere` (45 m), `ATT_Cascade` (160 m). Le lointain est filtré (passe-bas). Occlusion légère (un trace par son) sur Moyen et Loin seulement. |
| Limites de voix | `SCON_Pas` 8, `SCON_Impact` 10, `SCON_Animal` 6, `SCON_Mutant` 6, `SCON_Tir` 8, `SCON_Voix` 4 : on coupe le plus lointain, puis le plus ancien. Pas de réverbération à convolution (profil PC léger). |
| Surfaces des pas | `PM_Terre`, `PM_Herbe`, `PM_Boue`, `PM_Eau`, `PM_Roche`, `PM_Bois`, `PM_Sable` (SurfaceType1 à 7, DefaultEngine.ini) |
| Code | `Source/Selva/SelvaAudio.h/.cpp` : `USelvaAudioSubsystem`, `SelvaSound::PlayAt / Play2D / Attach / PlayAtAll`, `ASelvaSoundEmitter`, `ISelvaVoiceProvider`, réglages `USelvaAudioSettings` |
| Son pour tous | `ASelvaGameState::Multicast_SelvaSound` (non fiable) ; le joueur qui a déjà joué le son en local est passé |

## Ce qui est branché

- **Ambiances 2D en boucle**, avec fondus : jungle de jour, jungle de nuit (selon `GetNightAlpha` de l'horloge répliquée), vent (plus fort en hauteur et sous la pluie), pluie légère ou forte, pluie sur le toit sous une construction, grotte (carte `L_Grotte_*` ou zone `ASelvaCaveZone`). Ponctuels : oiseaux, aras, toucans le jour, oiseau de nuit, gouttes en grotte.
- **Émetteurs 3D** : `ASelvaSoundEmitter`, à poser dans un niveau, ou listés dans `DefaultGame.ini` (`MapEmitters`). Sur `L_Ile`, la cascade et quatre points de la rivière (bassin, pont-tronc, aval, embouchure) sont posés d'office, aux repères de `Tools/Ile/ile_meta.json`.
- **Pas** : un trace sous les pieds de chaque personnage proche (joueurs, compagnons, mutants), sur chaque machine, cadence selon la vitesse (marche, course, accroupi), saut et atterrissage. Surface : d'abord la matière physique, sinon devinée d'après le nom du modèle (roche, sable, bois...), sinon terre ou herbe par plaques de 4 m, et boue sous la pluie. Sable au bord de mer de L_Ile, roche en grotte, bois sur les constructions, eau à la nage. L'Entrelacs fait des pas rapides en rafale.
- **Arbres** : coup de hache, craquement et chute, tronc qui frappe le sol. **Bûches** : ramassée, posée, lancée.
- **Construction** : plan posé, ressource déposée, pièce construite, structure terminée (avec un petit stinger pour les joueurs à moins de 20 m), annulation ou démontage, porte.
- **Feu et cuisson** : allumage, boucle de crépitement, grésillement tant qu'il y a quelque chose sur le feu. **Manger, boire**. **Fabrication** (réussite, refus). **Interface** : sac, carte, compétences, menu de partie, refus d'une action.
- **Combat** : souffle du coup (léger ou chargé, entendu aussi par les autres), impact selon la cible (chair, bois, pierre), parade, garde brisée, esquive. **Arc** : bander, lâcher, flèche qui se plante. **Armes à feu** : détonation selon l'arme (pistolet, fusil d'assaut, fusil de précision), queue lointaine, impact, clic à vide, armement à la prise en main. **Harpon**. **Lance-flammes** : allumage, boucle, extinction.
- **Faune** (8 espèces) : cris d'alerte, d'attaque, de mort sur changement d'état répliqué ; cri de douleur envoyé par le serveur ; appels de repos de temps en temps. Les singes hurleurs portent à 150 m et crient surtout à l'aube et au crépuscule. Un caïman ou un serpent à l'affût reste muet.
- **Mutants** : voix humaines déformées, sans rugissement. Au repos : souffles, gargouillis, craquements d'os. En chasse : rires étouffés et chuchotements. Changements d'état : halètement étranglé (alerte), expiration rageuse (frappe), os (sonné), gémissement (blessé), râle (mort). Le traitement (modulation en anneau, passages inversés, granulaire, hauteur) est fait à la synthèse ; une variation de hauteur s'ajoute à chaque lecture.
- **Voix clonées (plus tard)** : interface `ISelvaVoiceProvider` (`GetVoiceLine(contexte, survivant)`), à enregistrer avec `USelvaAudioSubsystem::RegisterVoiceProvider`. Les chuchotements des mutants l'interrogent d'abord. Rien ne l'implémente encore.
- **Musique** : intensité calculée en continu (mutant en chasse à moins de 20 m, mutant à moins de 50 m, animal agressif proche, coups reçus). Nappe de tension, boucle de combat, stinger de danger. Stingers de découverte d'un lieu, de mort et de construction terminée.

## Commandes

- `Selva son` : état (volumes, pluie, intensité, couches).
- `Selva son volume <Master|SFX|Ambiance|Musique|Voix|UI> <0-100>` : règle et garde le volume.
- `Selva son pluie <0-1>` : pluie (il n'y a pas encore de système de météo).
- `Selva son intensite <0-1 | -1>` : force l'intensité musicale (-1 : automatique).
- `Selva son joue <clé>` : joue une clé devant soi.
- `Selva soundtest` : test automatique.

## Refaire les sons ou les importer

```
python -I Tools/Sons/gen_sons.py
python -I Tools/Sons/extrait_rainforest.py "<worktree avec le pack>/Content/RainforestPack/Audio"
python -I Tools/Sons/remplace_sons.py
UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script="<chemin complet>/Tools/Sons/import_sons.py" -unattended -nosplash -nullrhi
```

## Sources et licences

Chaque clé a sa ligne dans `ASSETS.md` : source, auteur, licence et lien. Le détail des enregistrements est aussi dans `Tools/Sons/licences_enregistrements.md`.

- **Freesound, CC0 1.0** : 28 enregistrements. J'ai pris les aperçus HQ en mp3 (128 kb/s) ; pour chacun, la licence CC0 a été vérifiée sur sa page avant le téléchargement. `Tools/Sons/fetch_freesound.py` refait les recherches.
- **Kenney, CC0 1.0** : packs « 50 RPG sound effects » et « Interface Sounds », pris sur leurs pages OpenGameArt. Le site kenney.nl refuse les téléchargements automatiques.
- **Synthèse originale** (`Tools/Sons/gen_sons.py`) : tout le reste. Licence : propriété du projet, équivalent CC0.
- `Tools/Sons/remplace_sons.py` traite les enregistrements : découpe des pas et des cris, boucles sans clic pour les ambiances, niveaux harmonisés. Les fichiers téléchargés restent dans `SourceAudio/Telechargements` (non versionné, environ 70 Mo).

Clés passées en enregistrement : Amb.JungleJour, JungleNuit, PluieLegere, PluieForte, PluieAbri, Riviere, Cascade, Vent, Feu ; Cuisson ; Pas.Herbe, Terre, Roche, Boue, Eau, Sable, Bois ; Arbre.Hache, Chute, Craque ; Animal.Ara, Toucan, Monkey.Idle, OiseauNuit ; M4.Tir, Sniper.Tir, Arme.Queue, Arme.Vide, Arme.Recharge ; Boire, Manger, Feu.Allume ; Objet.Ramasse, Sac.Ouvre, Sac.Ferme ; UI.Clic, Survol, Ouvre, Refus, Carte.

## Encore provisoire ou manquant

- **Restaient en synthèse avant la passe du soir (88 clés, toutes remplacées depuis)** :
  - les cris des 8 espèces, sauf l'appel des singes hurleurs ;
  - les mutants : c'est voulu, ce sont des voix originales déformées ;
  - la musique ;
  - le corps à corps et les impacts, l'arc, le harpon, le lance-flammes, le pistolet ;
  - la construction, les bûches ;
  - la grotte, les gouttes, les oiseaux du jour ponctuels ;
  - le saut et l'atterrissage, la douleur et la mort du joueur.
- **À écouter en priorité.** J'ai choisi ces sons sur leur titre et leur note, je n'ai pas pu les écouter :
  - Amb.PluieAbri : l'enregistrement d'origine contient par moments une radio lointaine ; j'en ai pris un morceau du milieu ;
  - Sniper.Tir : l'enregistrement contient aussi le chargement ; seul le coup le plus fort est gardé ;
  - Pas.Sable : impacts lourds dans le sable ;
  - Arbre.Chute.
- Pas de rechargement réel : le son d'armement joue quand on prend l'arme en main.
- Pas de système de météo : la pluie se règle avec `Selva son pluie` ou `SetRainIntensity`.
- Pas de ligne de volume dans le menu Échap, pour ne pas casser les tests du menu. Les volumes passent par `Selva son volume`.
- Pas d'émetteurs posés sur L_Jungle (repères inconnus) ; ceux de L_Ile sont posés.
- Voix clonées : seule l'interface existe.

## Résultats des tests (sans écran, worktree Selva-sons, 8 décembre après la fusion de main)

- **Compilation de SelvaEditor** : OK.
- **soundtest** : 28/28 sur L_Sandbox et 26/26 sur L_Ile. Nouveaux contrôles : l'ambiance baisse pendant un combat, et le ressac joue sur l'île.
- **Autres suites, toutes à 0 échec** : buildtest, construction2test 81/0, crafttest 32/0, combattest 88/0, equiptest 75/0, animaltest 19/0, faunetest 54/0, companiontest 27/0, skilltest 27/0, maptest 31/0, savetest, companion savetest 8/0.
- **Test réseau à deux processus** (hôte et invité) : un son « pour tous » de l'hôte est reçu une fois par l'invité. Chaque coup dans le vide est entendu une fois de l'autre côté, sans double lecture chez son auteur (2 souffles comptés de chaque côté).
- Avertissement attendu : le worktree n'a pas `Content/Fab`, d'où des erreurs « Failed to find » au chargement. Cela n'a pas de lien avec le son.

## Commits (branche feat/sons, pas fusionnée)

- b04b7c7 : sous-système audio et branchements.
- acee85d : 128 sons de synthèse et import sans éditeur.
- 80e3035 : enregistrements CC0, commandes de test réseau, ce rapport.
- b031819 : fusion de main (construction v2).
- 41ec4b4 : intégration sur le modèle du Rain Forest Pack (couches, ressac, événements 3D, ducking, réverbération de grotte, variantes).
- 4e5e4e5 : rivières du Rain Forest Pack, lits stéréo, sons corrigés (pluie sous abri, sniper, sable, chute d'arbre).

## Packs payants

Aucun n'est nécessaire. Pour aller plus loin sans rien payer, le prochain pas serait **Sonniss GDC** (gratuit, gros volume : armes, corps à corps, animaux).