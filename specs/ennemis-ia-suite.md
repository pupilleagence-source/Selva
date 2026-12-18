# Ennemis, suite des lots 4 à 8

Branche `feat/mutants-suite`. Chaque lot a son test sans écran, sur `L_Sandbox`, partie à un joueur :

```
UnrealEditor.exe Selva.uproject /Game/Maps/L_Sandbox?listen -game -nullrhi -nosound -unattended
  -ExecCmds="Selva after 8 mutanttest 4, Selva after 50 quit"
```

Le journal donne `[Test] mutanttest <lot> OK|ECHEC : ...` puis `[Test] mutanttest <lot> terminé : N OK, M échec(s)`.
Code des tests : `SelvaMutantTests.cpp` (lot 4 et outils), `SelvaMutantTests5.cpp`, etc.

## Lot 4 : à terre, mort et réapparition (complément)

Déjà dans main (voir `ennemis-ia-lot4.md`) : à terre une minute, relevé H 4 s, traînage par un
mutant, mort, sac, réapparition au dernier abri ou au départ, réveil pendu en grotte (H 3 s).

Ajouté :

- **Repère GPS du sac** : la place réelle du sac est répliquée sur l'état du joueur
  (`ASelvaPlayerState::DeathBagLocation`, `bHasDeathBag`). En grotte, le repère est à côté du point
  de passage (et non plus là où le corps est tombé). Le repère s'efface quand le sac est vidé.
- **Souriant** : le contact saisit et met à terre (il ne tue jamais d'un coup) ; il ne poursuit plus
  un joueur déjà à terre et passe au marqué suivant.
- **Réapparition sûre** : un couchage ou un point de passage encombré laissait le joueur sans corps
  (échec de l'apparition). On essaie plus haut, puis autour, puis le point de départ.

Test `mutanttest 4` (32 s) : vie à 0 = à terre ; un Greffé le traîne ; Greffé tué = il lâche ; relevé
avec 30 PV ; mort : kit de départ gardé, le reste dans le sac, repère GPS ; réapparition au dernier
abri ; sac repris, repère effacé ; mort en grotte : sac au point de passage, réveil pendu, liane coupée.

## Lot 5 : mémoire de la forêt (complément)

Déjà dans main : `USelvaForestMemory` (six compteurs, témoins, fumée, sauvegarde à part, au plus +1
réponse par rechargement, oubli lent) et le feu 1 (le groupe attend dans le noir que le feu meure).

Ajouté :

- **Feu 2** : un seul mutant par feu va au bord de la lueur et jette des mottes de terre 4 s, puis le
  feu s'éteint (`USelvaLightSubsystem::ExtinguishFire`, qui étouffe aussi un vrai feu de camp).
- **Feu 3** : les autres jettent des pierres (6 PV toutes les 2,5 à 4 s) depuis le noir sur ceux qui
  restent dans la lueur.
- **Tir vu** : un coup reçu de plus de 8 m par un joueur compte la tactique « tir » (avec témoin).
- **Sauvegarde** : les niveaux de réponse sont aussi copiés dans la sauvegarde de partie
  (`ForestMemoryLevels`) ; au chargement, la règle « au plus +1 » s'applique.
- Corrigé : un feu de camp éteint restait un refuge pour toujours ; un mutant dont la cible est à
  terre criait à chaque image (un cri au plus toutes les 8 s).

Test `mutanttest 5` (75 s) : 3 feux vus, réponse 1, le groupe attend hors de la lueur sans frapper ;
feu mort, ils attaquent ; feu 2, un mutant l'étouffe ; fumée et sans témoin : rien appris ;
rechargement : la réponse 3 retombe à 1.

## Lot 6 : voix

`SelvaVoice.h/.cpp`.

- **`USelvaVoiceActivityComponent`** (sur chaque joueur) : niveau du micro (capture audio du micro par
  défaut ; aucune capture en mode sans surveillance), envoyé à l'hôte 5 fois par seconde. Chez l'hôte,
  au-dessus de 0,12, c'est un bruit `Selva.Noise.Voice` de 6 à 30 m selon le volume, et la mémoire de
  la forêt compte la tactique « voix ». Niveau injectable : `Selva.Voice.DebugLevel 0..1` (-1 = micro).
- **Voix volées** : si le joueur est d'accord, chaque phrase (1 à 4 s) est compressée (8 kHz, loi µ,
  8 Ko/s) et envoyée à l'hôte par morceaux. Les autres joueurs ne la reçoivent qu'au moment d'une
  imitation, jouée un peu déformée et spatialisée.
- **`USelvaStolenVoiceSubsystem`** (hôte) : 6 extraits au plus par joueur ; une imitation toutes les
  20 à 30 min, jamais en combat (pic du directeur ou mutant en chasse) ; vers le joueur le plus isolé,
  avec la voix du joueur le plus proche de lui, depuis un mutant caché à 10-40 m (un Souffleur d'abord)
  ou un point dans le noir derrière lui. Délai de test : `Selva.Voice.Cooldown <s>`.
- **Accord** : demandé au premier lancement (accord par défaut, réglage `SelvaVoiceSettings`),
  `Selva.Voice.Consent 0|1` (refuser efface ses extraits chez l'hôte), `Selva.Voice.Erase`,
  `Selva.Voice.MicNoise 0|1` (le micro fait du bruit en jeu ou non). Écran d'accord : voir la suite plus bas.
- **Couronné** (`couronne`) : aveugle, 2,6 m, imposant ; s'arrête 0,5 s pour écouter à chaque bruit,
  puis charge en courant vers le bruit ; une charge dans un mur l'étourdit 3 s ; il peut être tué.

Test `mutanttest 6` (25 s) : joueur muet, le Couronné ne le trouve pas ; voix au micro, il charge ;
la voix est comptée ; il meurt ; extrait reçu par l'hôte, rejoué après le délai raccourci ; refus et
« effacer ma voix » retirent les extraits.

## Lot 7 : bestiaire

`SelvaEnemyBestiary.cpp` (comportements, appelés en tête du Tick du contrôleur), `SelvaBestiaryActors.h/.cpp`
(mur de racines, forme pendue inerte, cocon). Formes provisoires seulement (cylindres, sphères, cônes),
aucun modèle importé. Toutes les créatures se tuent ; aucune n'oblige à se cacher.

- **Souriant** : ne se blesse que frappé par un joueur qui le regarde, de face (sinon 0 dégât).
- **Entrelacs** (`bClimbs`) : bondit (0,45 s) vers un plafond ou un mur à 6 m au plus, marche dessus
  (sonde devant, collage, passage d'arête), remonte un mur si sa cible est derrière, se laisse tomber
  sur elle depuis le plafond (130 cm). Touché, il lâche prise et tombe, sonné 1,5 s.
- **Souche** : mur de racines (80 PV, le feu ×3, 45 s) jailli 3,5 m derrière sa cible, toutes les 30 s
  (cible entre 5 et 18 m) ; frappe les barricades à 40.
- **Pendus** (`pendu`) : suspendus à un plafond (12 m au plus) parmi jusqu'à 4 formes inertes ; se
  balancent dans un faisceau ; saisissent un joueur seul (personne à 8 m) passé dessous (2,2 m) :
  immobilisé, 6 PV/s. Un coup d'un autre joueur le fait lâcher (sonné 1,5 s) ; seul, la victime peut
  se dégager elle-même. Le feu fait tomber les formes inertes.
- **Autres, en forme simple** :
  - Souffleur : n'entend que les voix ; touché au cou, se tait et fuit 6 s (plus d'imitation).
  - Blindé : ×0,15 de face, ×2,5 de dos ; barricades à 100.
  - Gorgé : éteint un feu proche après 2,5 s ; en mourant, sa sève éteint les feux à 9 m.
  - Fouisseur : enterré, invisible ; jaillit sous un joueur qui court à 7 m, le projette (10 PV).
  - Cinquième : se fige quand on le regarde.
  - Porteuse : pond un cocon toutes les 20 s en chasse (4 au plus), qui éclot en Greffé après 15 s
    (30 PV, le feu ×3).
  - Échassier : grand (4 m), palier de surface 4.

Test `mutanttest 7 [souriant|entrelacs|paroi|souche|pendu|autres]` (~70 s) : dalle de plafond et
mur de blocs posés par le test ; chaque créature vérifiée puis tuée.
Limites : le Cinquième ne vise pas encore le dernier de la file ; l'Échassier ne perd pas ses
jambes ; la Porteuse ne marche pas à reculons.

## Lot 8 : surface

`SelvaCaveActors.h/.cpp`, `SelvaEnemyDirector.cpp`, `TickBarricade` dans `SelvaEnemyBestiary.cpp`.

- **Paliers** : heures de jeu (horloge de partie, depuis l'heure de départ) 15 / 25 / 35 / 45 h →
  palier 1 à 4. `ASelvaCaveThreshold::CanReachSurface(type)` : palier ≥ max(1, palier du type).
  Forçage de test : `Selva.Surface.Hours <h>` (-1 = horloge).
- **Ligne du jour** (`ASelvaCaveThreshold`) : mur invisible qui ne bloque que les mutants pas encore
  admis ; les joueurs passent toujours. Levée manuelle = tout le monde passe (compatible avec les grottes
  existantes).
- **Directeur** : sur l'île (carte sans « Grotte » ni « Sandbox »), aucune apparition avant le palier 1.
- **Barricades** : 400 points d'usure ; un mutant qui bute dessus vers sa cible la frappe (dégâts du
  type, 10 pour un Greffé ordinaire dès que la forêt a appris « base ») ; à 0 elle tombe et le chantier
  de rondins voisin est détruit. L'usure est sauvegardée avec la barricade (voir la suite plus bas).

Test `mutanttest 8` (~75 s) : 10 h, le Greffé reste derrière la ligne ; 16 h, il passe ; le
Couronné reste au palier 1 et passe à 26 h ; un Blindé casse une barricade ; puis, « base » appris,
un Greffé l'use.

## Suite : Noyés, Veilleur et lumières, Pendus au sol, accord des voix, usure sauvée

- **Eau et air** (`SelvaWater.h/.cpp`) : `ASelvaWaterZone`, volume d'eau en boîte (on nage dès que
  la capsule le touche ; surface en plan provisoire) ; `FindWater` trouve l'eau d'un point (ces zones et
  tout volume d'eau). `USelvaBreathComponent` sur chaque joueur : 30 s d'air, 3 min avec la bouteille,
  6 min 40 avec la grande ; remonte vite à l'air libre ; à 0, noyade (8 PV/s). Barre d'air au HUD.
- **Noyés** (`noye`, `SelvaEnemyDrowned.cpp`) : flottent face dans l'eau comme des sacs ; un joueur à
  6 m les réveille (un coup aussi) ; nagent à 6,5 m/s ; saisissent un plongeur (6 s au plus, puis 8 s
  avant de ressaisir), le tirent vers le fond et arrachent son tuyau (air ×5) ; un coup du plongeur ou
  d'un allié leur fait lâcher prise. Proie sur la berge à moins de 10 m : ils sortent et la chassent à
  pied, sauf si elle est près d'un feu (ils l'attendent au bord). Se tuent au harpon ou à l'arme.
- **Veilleur et lumières** : il se fige avec les lumières
  qui existent déjà. Une lampe ou une frontale braquée sur lui le fige tant que le faisceau le touche ;
  une torche brandie qui le touche (flamme à moins de 2,2 m) le fige tant qu'elle brûle
  (`TorchReaction = FreezesInBeam`, `IsTorchTouching`). La lueur d'un feu de camp ne le fige pas
  (il l'évite seulement). Lumière éteinte ou retirée : il repart après 0,3 s.
- **Pendus au sol** : une fois tombés (liane coupée ou brûlée, prise brisée, ou saut raté sur un joueur
  qui court), ils se relèvent et se battent : course rapide (5,6 m/s), coups rapprochés, bonds de côté
  désordonnés. L'embuscade au plafond ne change pas.
- **Accord des voix** : au premier lancement, le menu de partie pose la question (accepter / refuser,
  Échap = refuser) ; rien n'est gardé avant la réponse ; le choix est gardé dans les réglages du joueur.
  Menu Échap : « Voix volées : oui/non » et « Effacer ma voix » (avec confirmation), hôte et invités.
- **Barricades** : l'usure est écrite avec la barricade (sauvegarde et passage de grotte) ; une
  ancienne sauvegarde sans usure recharge une barricade neuve.

Tests : `mutanttest 7 noye`, `mutanttest 7 veilleur` (lampe, torche, feu), `mutanttest 7 pendu`, `mutanttest 6` (écran d'accord et
menu), `mutanttest 8` (usure sauvée).
