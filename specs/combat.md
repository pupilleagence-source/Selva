# Combat et objets en main : consignes d'intégration

Même branche que la fabrication : `feat/crafting` (worktree `Documents\Unreal Projects\Selva-crafting`), remise sur `main` 9fc4cf9 (jour-nuit et Greffés déjà intégrés).
Code seulement : aucune carte ni aucun asset modifié.

## Ce que fait le joueur

- **Q sur une arme ou un outil** de l'inventaire (lance, massue en os, hache en pierre, couteau, arc) : il passe en main. **Q de nouveau** le range. Sans rien d'équipé, on tient la **hache de pompier** comme avant. Lâcher ou perdre l'objet (mort) le range tout seul.
- **Clic gauche** : même coup animé que la hache. À l'impact, une créature à l'allonge de l'arme prend le coup (dégâts ponctuels avec l'os touché) ; sinon le coup va à l'arbre visé.
- **Arc** : clic gauche **maintenu** pour bander (barre sous le réticule, verte à fond), **relâché** pour tirer. Flèches ordinaires tirées d'abord, flèches en os ensuite. Trajectoire en cloche ; vitesse et dégâts selon la tension. Dans le décor, la flèche tombe au sol et se ramasse (3 fois sur 4) ; dans une cible, elle reste plantée.
- **Torche allumée** : tenue dans la main gauche (manche visible), l'arme reste à droite.
- **Briquet** (équipement de départ) : **Q** le tient allumé dans la main gauche, petite flamme qui éclaire faiblement autour de soi la nuit, vue par les autres joueurs. Q de nouveau l'éteint. Une torche allumée le remplace.
- HUD : « En main : … » (et flèches restantes) au-dessus de l'inventaire, marque de touche autour du réticule (rouge si la cible tombe), messages (« En main : Lance », « Plus de flèches », « Trop épuisé pour frapper »).
- Pas de tir ami (réglable : `bFriendlyFire` du composant `Combat`).

| Arme | Dégâts | Allonge | Durée d'un coup | Endurance | Sur le bois |
|---|---|---|---|---|---|
| Hache de pompier (rien d'équipé) | 20 | 2,3 m | 0,6 s | 8 | 100 % |
| Couteau | 12 | 1,8 m | 0,4 s | 4 | 25 % |
| Lance (estoc) | 26 | 3,1 m | 0,75 s | 9 | 15 % |
| Massue en os | 38 | 2,1 m | 1 s | 14 | 40 % |
| Hache en pierre | 16 | 2,2 m | 0,7 s | 9 | 75 % |
| Arc | flèche 30, flèche en os 42 (à fond) | | 0,9 s pour bander | 4 | 0 |

Repère : un Greffé a 60 PV. Le coup à la tête est multiplié par la fiche du Greffé (os touché transmis par `ApplyPointDamage`).

## Fichiers

Nouveaux :
- `SelvaCombatComponent.h/.cpp` : composant `Combat` du personnage. Objet en main répliqué (`EquippedItemId`), coups (le client cherche la cible, le serveur revérifie portée, cadence, endurance, cible), arc (le serveur chronomètre lui-même la tension), formes tenues en main, manche de la torche, briquet, commandes de test.
- `SelvaArrow.h/.cpp` : flèche répliquée (vitesse de départ répliquée, chaque client simule le vol), impact décidé par le serveur.
- `SelvaTrainingDummy.h/.cpp` : mannequin d'entraînement (150 PV, tête x2, vacille, tombe et se relève).

Modifiés :
- `SelvaItemDefinition` : enum `ESelvaWeaponKind` et catégorie « Combat » (`WeaponKind`, `MeleeDamage`, `MeleeRange`, `AttackInterval`, `StaminaCost`, `ChopFactor`, `ProjectileDamage`) ; valeurs ci-dessus pour les objets en code ; briquet activable.
- `SelvaCharacter` : composant `Combat` ; clic gauche relâché lié (arc) ; à l'impact du coup, `Combat->LocalMeleeImpact()` passe avant l'ancien `Server_HitEnemy` (gardé en repli) et avant l'arbre ; durée du coup et cadence selon l'arme ; gestes de la lance, main droite de l'arc bandé, main gauche de la torche et du briquet ; dégâts sur l'arbre multipliés par `ChopFactor` ; commandes de test.
- `SelvaHUD` : barre de tension, marque de touche, objet en main, messages du combat, « Q : utiliser / équiper ».

Les coups et les impacts de flèche font du bruit pour les Greffés (`SelvaAI::ReportNoise`).

## Fusion dans main (fil de l'éditeur, éditeur fermé)

1. `git merge feat/crafting` depuis main : la branche part de 9fc4cf9, pas de conflit attendu si main n'a pas bougé.
2. Compiler `SelvaEditor`, ouvrir l'éditeur. Rien à poser dans les cartes.

## Améliorations possibles côté éditeur (facultatif)

- **Vrais maillages en main** : les armes tenues sont des formes simples calées sur la prise de la hache de pompier (`BuildHeldShapes`, repère : manche le long de +Z, main vers Z = 48 cm). Pour un vrai maillage, remplacer la forme dans `BuildHeldShapes` ou ajouter un champ « maillage en main » à la fiche d'objet.
- **Gestes** : réglables en jeu sur le composant `Combat` du personnage, catégorie « Selva|Combat|Gestes » (`ThrustWindUpLocation`, `ThrustStrikeLocation` pour la lance, `BowDrawLocation`, `TorchHandLocation`, `LighterHandLocation`). Le coup de hache garde les poses du personnage.
- **Briquet** : `LighterIntensity` (6 candelas) et `LighterRadius` (7 m), à régler de nuit sur L_Jungle avec l'exposition de nuit à -4 EV.
- **Sons** : `HitSound` et `ShootSound` sont des sons d'interface du moteur, à remplacer par un impact et un claquement de corde.

## Tests

Commandes console `Selva <commande>` :
- `combattest` : test complet côté serveur (catalogue, équiper et ranger avec Q, lâcher range l'arme, dégâts de chaque arme sur un mannequin, cadence, endurance, portée, cibles, tête x2, briquet, arc sans flèche, arc non bandé, départ du tir, flèche qui vole puis touche). Attendu : `[Test] combattest terminé : 35 OK, 0 échec(s)`.
- `equip <Id>` (donne l'objet s'il manque), `unequip`, `dummy [cm]` (mannequin devant soi), `arrows [N]`, `lighter` (comme Q sur le briquet).
- Côté joueur local : `attack` / `release` (clic gauche pressé / relâché), `melee` (impact tout de suite), `shoot [s]` (bander s secondes puis tirer), `combatstate` (objet en main, formes, briquet, mannequins, flèches, tels que répliqués chez soi).

Test à deux processus (ne touche pas l'éditeur ouvert), lancé depuis PowerShell :
```
UnrealEditor.exe <worktree>\Selva.uproject /Game/Maps/L_Sandbox?listen -game -nullrhi -nosound -unattended -FPS=30 -port=7791 -ExecCmds="Selva after 75 quit"
UnrealEditor.exe <worktree>\Selva.uproject 127.0.0.1:7791 -game -nullrhi -nosound -unattended -SelvaClientCmds="dummy 200;after 2 equip Spear;after 5 attack;after 7 combatstate;after 8 equip Bow;after 9 arrows 5;after 10 shoot 1.2;after 14 combatstate;after 15 lighter;after 17 combatstate;after 22 unequip;after 23 attack;after 25 combatstate;after 30 quit"
```

Fait le 2026-12-05 : `combattest` 35/35 et `crafttest` 31/31 ; compilation `SelvaEditor` et `Selva` avec `-DisableAdaptiveUnity`. À deux processus, l'invité équipe la lance (6 formes en main chez lui), son vrai coup animé touche le mannequin à la tête (52), il tire une flèche bandée à fond qui touche (60 à la tête), son briquet s'allume et s'éteint chez lui (lumière visible), puis la hache de pompier abat le mannequin.

**Pas encore vérifié à l'écran** : placement des armes dans la main, gestes de la lance et de l'arc, manche de la torche, flamme du briquet. À regarder en PIE : `Selva equip Spear`, `Selva equip Bow`, `Selva arrows 10`, `Selva dummy`, puis Q sur le briquet de nuit (`Selva time night`).

## Limites connues, pour la suite

- Pas de lancer de lance, pas de blocage ni de coup chargé.
- Les animaux n'existent pas encore ; les Greffés ne lâchent ni os ni viande crue.
- Les autres joueurs voient l'arme dans la main du corps, mais le corps n'a pas d'animation de coup ni de visée.
- La flèche plantée dans une cible disparaît au bout de 20 s (pas récupérable sur un corps).
