# Nage du joueur

Branche `feat/nage` (worktree `Selva-nage`). Rien n'est fusionné dans `main`.

## Ce que fait le joueur

| Situation | Ce qui se passe |
|---|---|
| Il entre dans l'eau | À pied, il marche tant que l'eau ne monte pas à la poitrine (vers 1,40 m). Au-delà, il nage. En tombant ou en plongeant, il nage dès que sa poitrine passe sous la surface. Une gerbe d'eau sonne, plus forte s'il arrive vite. |
| Il flotte | La poitrine reste à fleur d'eau et la tête dehors (yeux environ 18 cm au-dessus). La vue suit doucement la houle. Une légère poussée le ramène à la surface s'il ne fait rien (45 cm/s). |
| Il nage | ZQSD comme à pied, mais plus lentement : 2,6 m/s contre 5 m/s à pied. L'eau a de l'inertie : il accélère doucement et glisse quand il lâche les touches. |
| Il sprinte | Maj marche aussi à la nage (×1,6). Ça coûte de l'endurance, comme à pied. |
| Il plonge | Ctrl ou C pour descendre, Espace pour remonter. Il peut aussi regarder vers le bas en avançant : à la surface, il faut viser à plus de 32° vers le bas pour plonger, sinon il nage à plat. Sous l'eau, il va là où il regarde. |
| Il sort de l'eau | Par une pente (plage, berge douce), il reprend pied dès qu'il y a moins de 1,25 m d'eau. Contre un bord vertical dont le dessus est à moins de 1,10 m au-dessus de l'eau, il se hisse dessus en nageant vers lui. Plus haut, c'est un mur. |
| Sous l'eau | Les couleurs virent au vert-bleu, la vue se brouille au loin, les sons sont étouffés (filtre passe-bas). Un fond sonore sous-marin joue, et des bulles de temps en temps. |
| Il manque d'air | Il a 30 s d'apnée, comptées seulement la tête sous l'eau. Une petite jauge apparaît au centre, et le chiffre seulement quand l'air manque. À zéro, la noyade est progressive : 3 PV la première seconde, puis 1 de plus chaque seconde, au plus 10 PV/s. À la surface, l'air revient vite (25 s d'air par seconde). Après une longue apnée, il halète en sortant la tête. |
| Il sort de l'eau mouillé | Des gouttes restent sur l'écran 3,5 s. |
| Ce qu'il tient | Il range l'arme en entrant, sauf le fusil-harpon qui sert sous l'eau. Il lâche les bûches et les roches portées : elles tombent à l'eau. L'inventaire reste au sac. |
| Les lumières | Le briquet et la torche s'éteignent quand la tête passe sous l'eau, avec le message « L'eau a éteint la flamme ». La frontale et la lampe marchent sous l'eau. |

## Les autres joueurs

Les autres voient le corps du nageur dans l'eau :
- en surface, la tête et le haut des épaules restent hors de l'eau ; le corps est incliné d'environ 36° en brasse et presque droit sur place, le sac à moitié sorti ;
- sous l'eau, il est à plat quand il avance : la tête plonge en descendant et le corps se redresse en remontant ;
- en surface, les bras font la brasse et les jambes des ciseaux ; sous l'eau, la brasse est plus ample, les jambes battent en alternance et le tronc ondule un peu ;
- dans les virages, le corps s'incline au lieu de tordre les membres ; bras et jambes ne se croisent jamais ;
- sur place, il fait des godilles et pédale ;
- les passages entre debout, surface, plongée et sur place se font en fondu.

Ce que tient le nageur est caché pendant qu'il nage, sauf le fusil-harpon. Les sons de nage se font entendre en 3D jusqu'à 26 m.

## Provisoire

- **Bras en vue subjective (brasse).** Un maillage à part (mêmes bras, même place sous la caméra) joue six boucles d'animation `/Game/Animations/Nage/AS_BrasNage_*` (surplace en surface et sous l'eau, brasse en surface, brasse sous l'eau, et leurs versions sprint plus amples), toutes calées sur la même phase de brassée et mêlées selon la vitesse, la plongée et le sprint par `USelvaSwimAnimInstance`. Les bras de la vue subjective (pose calculée) sont cachés pendant ce temps ; ils ne servent qu'aux fondus d'entrée et de sortie de l'eau et au fusil-harpon, en visant les mêmes points. Les boucles sont fabriquées à partir de points clés (mains, coudes, paumes, en repère caméra : `SelvaSwimArms.cpp`) par cinématique inverse à deux os sans étirement, puis enregistrées en AnimSequence (`Tools/Nage/bake_bras_nage.py`) : seules les rotations des os changent, jamais leur longueur ni leur échelle ; tête et jambes sont masquées (`HideBoneByName`). Brasse de surface : mains jointes sous le menton, bras qui s'allongent devant vers le centre, courte glisse (moins de 0,2 s), écart en arc, coudes pliés et mains ramenées sous la poitrine, boucle sans arrêt ; les mains restent 4 à 14 cm sous l'eau, en bas et au centre de l'image. En surface les bras gardent l'horizon (ni tangage ni roulis de la caméra) et suivent la surface, pas la houle de la caméra (`ArmsEyeAbove`) : ils ne crèvent jamais l'eau. Sous l'eau : geste plus ample, mains presque toujours dans le cadre. `Selva nage bras proc` revient à la pose calculée. Sous l'eau, une petite lumière qui n'éclaire que les bras (canal d'éclairage 2) les garde lisibles.
- **Corps vu des autres.** Animations du pack gratuit « Free Animation Library » (voxel vision, Content/FreeAnimationLibrary, hors git) jouées par `USelvaSwimAnimInstance`, sans Animation Blueprint : nage sur place (`anim_SwimIdle`) mêlée à la brasse en surface (`anim_Swim_Surface_Fwd`, virages `_Left` / `_Right` selon la vitesse de rotation) selon la vitesse. Sous l'eau, même brasse, corps incliné selon la pente de la nage. Entrée dans l'eau : fondu de 0,6 s depuis la pose de marche du moment ; sortie : fondu de 0,45 s vers le corps normal. Sortie par un bord : `anim_LedgeClimb_ClimbUp`, posée mains sur l'arête, qui rejoint la capsule en fin de geste (sur les pions des autres joueurs, la hisse est reconnue à la sortie de l'eau vers le haut). Squelette du pack = mannequin UE5, mêmes os que le personnage : pas de reciblage. Pack absent ou `Selva nage anim 0` : l'ancienne pose procédurale (bassin basculé, membres par cinématique inverse).
- **Sons.** Ce sont 27 morceaux tirés de 21 enregistrements CC0 de Freesound (liste et liens dans `ASSETS.md`). Je les ai choisis sur leur titre et leur courbe d'énergie, pas à l'écoute : il faut les écouter en jeu et remplacer ceux qui ne vont pas. Pour en changer un, il suffit de mettre un autre `S_Nage_<Sorte>_<NN>` dans `Content/Audio/Nage`.
- **Bassin d'essai.** Il est fait de formes simples et d'une surface translucide provisoire. Je n'ai touché à aucun matériau d'eau.

## Points d'accroche

| Quoi | Où |
|---|---|
| **Bouteilles d'oxygène.** `OxygenTank` donne 3 min d'air, `BigOxygenTank` 6 min 40. C'était déjà en place. | `USelvaBreathComponent` |
| **Tuba.** S'il a l'objet `Tuba` dans le sac, il respire tant que sa tête est à moins de 25 cm sous l'eau. L'objet n'existe pas encore : il suffit de le créer avec cet identifiant. | `USelvaBreathComponent::SnorkelItemId`, `SnorkelDepth` |
| **Sons.** Le jeu cherche `S_Nage_Entree`, `Sortie`, `Brasse`, `BrasseSous`, `Plonge`, `Bulles`, `Halete` et `SousEau`, chacun en variantes `_00` à `_09`. Un son absent ne fait rien. | `/Game/Audio/Nage` |
| **Pose et vue.** Hauteur de la tête au-dessus de l'eau (`SurfaceHeadAbove`), inclinaison en brasse et sur place (`SurfaceSwimPitch`, `SurfaceTreadPitch`), hauteur des yeux en vue subjective (`SurfaceEyeAbove`), lumière d'appoint des bras sous l'eau (`UnderwaterArmLight`, en part du soleil ou de la lune du moment). | `USelvaSwimComponent` |
| **Réglages.** Vitesse, poussée, hauteur de hisse, apnée et dégâts de noyade se règlent dans l'éditeur. | `Selva\|Nage` et `Selva\|Eau` |

## Réseau (de 1 à 4 joueurs)

- Tout le mouvement est calculé dans la simulation du mouvement du personnage : entrée dans l'eau, flottaison, plongée, hisse et reprise de pied.
- Le client prédit, et le serveur refait le même calcul et le corrige au besoin. Rien de neuf n'est répliqué : le moteur réplique déjà le mode, la position et la vitesse.
- La taille de l'eau posée en cours de partie est maintenant répliquée (`ASelvaWaterZone::HalfSize`). La nage reste ainsi prédite chez les invités.
- L'air, la noyade, les objets rangés, les charges lâchées et les flammes éteintes se décident sur le serveur.
- L'image sous l'eau, les bras, la pose du corps, les sons et l'écran mouillé sont calculés sur chaque machine, à partir du mouvement répliqué.

## Code

- `SelvaSwimMovement.h/.cpp` : `USelvaCharacterMovement`, qui remplace le mouvement du personnage et refait la nage.
- `SelvaSwimComponent.h/.cpp` : `USelvaSwimComponent`. Il gère les entrées Espace et Ctrl, la vue, les bras, la pose du corps, les effets, les sons et les règles du serveur.
- `SelvaWater.h/.cpp` :
  - l'apnée ne compte que la tête sous l'eau, avec le tuba et la noyade progressive ;
  - `FindSurface` ;
  - la taille de l'eau est répliquée ;
  - `bShowSurface`.
- `SelvaSwimPool.h/.cpp` : le bassin d'essai.
- `SelvaSwimTests.h/.cpp` : la suite `nagetest` et les commandes.
- Fichiers touchés :
  - `SelvaCharacter` : constructeur, entrées, vue, bras, vitesses et commandes ;
  - `SelvaHUD` : jauge d'air et gouttes ;
  - `SelvaCombatComponent::ServerDouseLighter` ;
  - `SelvaCraftingComponent::ServerExtinguishTorch`.
- Outils dans `Tools/Nage` :
  - `fetch_nage.py` télécharge les sons CC0 après avoir relu leur licence ;
  - `decoupe_nage.py` les découpe ;
  - `import_nage.py` les importe ;
  - `build_testnage.py` construit la carte `L_TestNage`.

## Tester

- **Sans écran.** `Selva nagetest` lance 47 vérifications dans un bassin posé en hauteur, puis retiré.
- **En jeu.**
  - `Selva nage bassin` pose un bassin à 22 m devant soi.
  - `Selva nage tp centre|berge|plage|mur|fond|bord` place le joueur.
  - `Selva nage etat` écrit dans le journal l'état de nage de chaque joueur.
  - `Selva nage local` écrit ce que ce joueur voit de lui-même et des autres.
  - `Selva nage air 3` met l'air à 3 s.
- **Carte.** `L_TestNage` est un sol plat avec le bassin devant le départ.
- **À deux.** L'hôte et l'invité sur `127.0.0.1` : l'invité nage, plonge et se hisse ; l'hôte voit sa pose de nage.

## Ce qui reste séparé

- **L'eau des grottes** (`ASelvaCaveWater`) garde sa propre apnée de 8 s, réglée pour les passages noyés de G1. La nouvelle apnée ne compte pas deux fois dans cette eau.
- **`ASelvaWaterVolume`** se trouve sur les branches des zones (`feat/zone-depart`, `feat/zones-suivantes`). Il a sa propre apnée de 8 s et son propre post-process sous l'eau. Il faudra choisir à la fusion :
  - soit en garder une seule ;
  - soit en faire un simple volume d'eau, de sorte que la nage d'ici s'y applique (il suffit qu'il soit un `APhysicsVolume` avec `bWaterVolume`).
