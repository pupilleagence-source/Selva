# Faune sauvage — Selva

Branche `feat/faune`. Les animaux sauvages restent des animaux ordinaires (aucune mutation). Tout tourne sur l'hôte : les clients ne font que voir les animaux répliqués.

## Espèces

Les fiches sont dans `SelvaAnimal.cpp` (`SelvaAnimals::GetSpecies`), une par espèce, toutes avec les mêmes champs : vie, vitesses, taille, tempérament, taille de groupe, heures d'activité, milieu, vue et ouïe, peur du feu, dégâts, portée et délai d'attaque, butin.

| Espèce | Vie | Course | Groupe | Heures | Milieu | Tempérament | Dégâts | Butin (viande / os / peau) |
|---|---|---|---|---|---|---|---|---|
| Capybara | 60 | 5,2 m/s | 3-6 | jour et nuit | berge | craintif | — | 3 / 2 / 1 |
| Pécari | 50 | 6,0 m/s | 4-8 | jour et nuit | sous-bois | défensif (charge en groupe) | 8 | 2 / 2 / 1 |
| Daguet rouge | 40 | 7,5 m/s | 1-2 | jour et nuit | clairière | craintif | — | 2 / 3 / 1 |
| Tapir | 150 | 4,8 m/s | seul | jour et nuit | berge | craintif, charge s'il est acculé | 15 | 6 / 4 / 2 |
| Caïman | 120 | 7,0 m/s (détente) | seul | jour et nuit | eau | embuscade | 25 | 4 / 2 / 1 |
| Jaguar | 140 | 8,2 m/s | seul | nuit | sous-bois | rôdeur | 30 | 4 / 3 / 1 |
| Singe hurleur | 25 | 5,2 m/s | 4-8 | jour | canopée (14 m) | craintif, cri d'alarme | — | 1 / 1 / 0 |
| Fer-de-lance | 15 | 1,6 m/s | seul | jour et nuit | sous-bois | embuscade, venin | 10 + 3/s pendant 8 s | 1 / 0 / 1 |
| Oiseaux (vol) | 1 par oiseau | vol | 6-12 | jour | clairière | s'envolent | — | 1 viande crue par oiseau |
| Poissons (banc) | 1 par poisson | nage | 6-14 | jour et nuit | eau de plus de 60 cm | se dispersent | — | 1 poisson cru par poisson |

Plafonds sur la carte : tapir 4, caïman 6, jaguar 2, serpent 6.

## Comportements

États calculés sur le serveur : errer, alerte, fuite, attaque, embuscade, rôder, retour au gîte, repos, mort.

- **Perception** : vue (plus courte la nuit sauf pour le jaguar, plus courte si le joueur est accroupi, plus longue s'il porte une torche la nuit). Ouïe : sprint, coups, arbres abattus, tirs, cris, par `SelvaAI::ReportNoise`, sauf les pas. Peur du feu : aucune espèce n'attaque près d'un feu de camp ; au-dessus d'une certaine peur, l'animal fuit.
- **Groupes** : un chef et des suiveurs (même numéro de harde). L'alerte et la colère gagnent toute la harde, même un suiveur écarté.
- **Capybara, daguet** : alerte au loin, fuite de près ou au premier coup.
- **Pécaris** : une harde calme tant qu'on reste à distance ; si l'un d'eux est blessé, ou si l'on entre dans la harde, toute la harde charge.
- **Tapir** : fuit quand on le blesse ; acculé (blessé, l'agresseur à 3 m, bloqué ou poursuivi), il charge.
- **Caïman** : attend immobile, et seulement au bord de l'eau ; détente de 4,5 m, morsure, il tire la proie vers l'eau puis y retourne. Loin de l'eau, il ne bondit pas.
- **Jaguar** : seulement la nuit (le jour, il évite les joueurs). Il suit le joueur en gardant ses distances, se fige si on le regarde, et attaque de dos un joueur seul ou blessé. Il fuit le feu, les torches, les groupes de 3 survivants et plus, et les blessures graves. Une blessure légère le fait se retourner contre l'agresseur. Après 2 morsures, il recule et recommence à rôder.
- **Singes** : dans la canopée. Leur cri d'alarme (30 m) met en alerte les autres animaux et envole les oiseaux.
- **Serpent** : immobile ; mord quand un survivant passe à moins de 1,8 m (10 dégâts, puis 3 par seconde pendant 8 s de venin), pas près d'un feu.
- **Oiseaux et poissons** : un seul acteur par groupe (instances d'une même forme). Les positions sont calculées de chaque côté à partir du temps du serveur, donc sans réplication de mouvement. Les oiseaux s'envolent à 60-100 m quand on approche (12 m, 20 m en courant, 6 m accroupi), sur un bruit ou sur un cri d'alarme. Les poissons se dispersent. Chaque membre peut être touché (flèche, lance, harpon, balle) et laisse sa viande.
- **Mort** : la carcasse peut être dépecée avec le dépeçage existant (maintenir E, couteau ou hache) et se charge sur le traîneau.

## Apparitions et budget

Les apparitions sont gérées par le sous-système `USelvaWildlifeSubsystem`, sur l'hôte seulement.

- Toutes les 1,5 s, si nécessaire : un groupe autour du joueur le moins entouré, à **60-150 m**, hors de vue de tout joueur, sur un sol adapté à l'espèce (eau, berge, clairière, sous-bois, pente de 35° au plus), selon l'heure. Les zones « Marais » et « inondée » de la carte GPS rendent caïmans, capybaras et tapirs 2,5 fois plus probables.
- Budget : **40 animaux** sur la carte (**20** en profil PC léger), **16 autour de chaque joueur** (9 en léger) × densité. Une harde compte pour ses membres. Les joueurs proches partagent les mêmes animaux : pas de double apparition. Vols et bancs : 6 (3 en léger).
- Disparition : au-delà de **200 m** de tout joueur et hors de leur vue, jamais pendant une attaque ou une traque.
- Niveau de détail : à moins de 40 m, l'animal réfléchit 4 fois par seconde et se met à jour à chaque image. À 100 m et plus : réflexion toutes les 1,5 s, mise à jour 3 fois par seconde, pattes figées au-delà de 90 m, rien d'affiché au-delà de 160 m.
- Pas de faune dans les grottes (cartes dont le nom contient « Grotte »).
- Réseau : position et état de l'animal seulement. Portée réseau de 200 m, 10 mises à jour par seconde au plus. Une carcasse posée s'endort pour le réseau et se réveille si on la dépèce ou la charge.
- Réglages par carte : acteur `ASelvaWildlife` (`bEnabled`, `Rules` avec Target 0 = espèce absente, `DensityScale`, `MaxAnimals`).
- Variables console : `selva.Faune.Profil` (0 normal, 1 PC léger), `selva.Faune.Max`, `selva.Faune.Densite`, `selva.Faune.Active`.

## Commandes de mise au point

- `Selva faune` ou `Selva faune stats` : compte par espèce, budget, détail, zone et eau sous les pieds.
- `Selva faune spawn <espèce|birds|fish> [n]` : pose à l'endroit visé. Noms acceptés en anglais ou en français : capybara, peccary/pecari, deer, tapir, caiman, jaguar, monkey/singe, snake/serpent.
- `Selva faune max N`, `Selva faune densite X`, `Selva faune profil normal|leger`, `Selva faune on|off`, `Selva faune clear`, `Selva faune pass`.
- `Selva faune nuit|jour|auto` : heure vue par les animaux.
- `Selva faune eau [rayon]` : mare de test aux pieds (0 la retire).
- `Selva faunedebug [0|1]` (local) : état de chaque animal affiché au-dessus de lui.
- `Selva faunetest` : test sans écran. 55 vérifications sur L_Sandbox et L_Jungle. Sur L_Ile, il y a en plus l'eau, les zones Marais noir et Forêt inondée, et de vraies apparitions à 60-150 m (60 vérifications). Sur une grotte, il vérifie seulement qu'aucun animal n'apparaît.
- Test réseau à deux processus (hôte et invité sur 127.0.0.1) :
  - côté hôte : `Selva faune netsetup | netreport | netkill | netbudget` ;
  - côté invité : `Selva faunenet check | skin | loot`.

## Provisoire

- **Toutes les formes sont provisoires** : assemblages de cubes, sphères et cylindres du moteur, couleurs unies.
- Les modèles du capybara, du pécari et du caïman dans `modeles-3d` ne sont **pas importés** : ils attendent la validation de Hugo.
- Pas d'animations, pas de sons, pas de cris audibles. Le cri d'alarme n'est qu'un événement de jeu.

## Reste à faire

- Vrais modèles, squelettes, animations (marche, course, attaque, mort) et sons, après validation par Hugo.
- Singes : les déplacements de branche en branche suivent une hauteur fixe au-dessus du sol, sans vraies branches.
- Caïman : pas encore de nage. Il traîne la proie en la projetant vers l'eau.
- Venin : dégâts sur la durée sans icône d'état ni antidote.
- Réglages : sur L_Ile, au départ (plage), près de la moitié de l'anneau 60-150 m est dans la mer. Les apparitions s'y font bien (capybaras et caïmans au bord de l'eau, pécaris, daguets en clairière, poissons). Les densités et les distances sont gardées. À revoir en jouant.
- Singes : leur milieu « canopée » accepte tout sol hors de l'eau, plage comprise. À limiter à la forêt quand les arbres de l'île auront une collision fiable.
