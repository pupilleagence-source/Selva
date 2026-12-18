# Combat approfondi : consignes d'intégration

Branche `feat/combat` (worktree `Documents\Unreal Projects\Selva-combat`), partie de `main` c99403e.
Code seulement : aucune carte ni aucun asset modifié. Suite de `specs/combat.md`.

## Ce que fait le joueur

- **Clic gauche bref** : coup léger. Trois coups légers enchaînés vite (avant 1,8 × la durée d'un coup) font un **combo** : ×1, ×1,15, ×1,4, puis on recommence.
- **Clic gauche maintenu** (0,55 s, barre sous le réticule, rouge quand c'est prêt) puis relâché : **coup chargé**. Plus de dégâts, plus d'endurance, coup plus lent, la cible est **repoussée** et perd beaucoup d'équilibre.
- **Clic droit maintenu** avec une arme de corps à corps : **parade** (trait bleu sous le réticule). Un coup de face perd une part de ses dégâts (selon l'arme), payée en endurance ; l'endurance ne remonte pas pendant la garde. Sans assez d'endurance : **garde brisée**, le coup passe en entier, on vacille et on ne peut plus parer pendant 1,5 s. Le feu passe la garde ; les coups dans le dos aussi. Avec une arme à feu à lunette, le clic droit reste la lunette.
- **Alt gauche** : **esquive**, petit bond dans la direction de marche (en arrière sans touche), invulnérable 0,35 s, 20 d'endurance, une esquive toutes les 0,7 s.
- **Équilibre** (joueurs, mutants, animaux) : chaque coup reçu en retire. Il en reste : on **bronche** (petite secousse de la vue chez le joueur). À zéro : on **vacille** 0,9 s (ni coup, ni parade, ni esquive ; l'animal ne fuit ni ne mord ; le mutant s'arrête). Il remonte après 2 s sans coup.
- **Usure** : chaque coup, tir, parade ou coup de hache sur un arbre use l'arme (« État : N % » à côté de l'objet en main). Cassée, elle se range et ne sert plus ; s'il y en a une autre du même type dans le sac, la cassée part et on prend la suivante. **Q sur l'arme cassée** la répare (recette provisoire ci-dessous). Hache de pompier et couteau ne s'usent pas.
- **Flèches** : dans le décor, elles restent **plantées** (10 min) ; **E** dessus les reprend. Dans une créature, elles restent plantées et **tombent à côté du corps** à sa mort, à ramasser. Elles cassent parfois à l'impact (1 fois sur 4, arc à poulies 1 sur 20).
- **Chasse** : **E maintenu 1,5 s** sur une carcasse pour la dépecer (le serveur chronomètre) ; relâcher annule. Viande crue, os et peau dans le sac ; la viande crue pourrit après un cycle jour-nuit, la cuite non.
- **Tir ami** : actif par défaut, dégâts entre joueurs ×0,35 (`bFriendlyFire`, `FriendlyFireScale` du composant `Combat`).

| Arme | Coup chargé (dégâts / endurance / durée) | Recul | Parade | Usure | Réparation |
|---|---|---|---|---|---|
| Hache de pompier | ×1,8 / ×2,2 / ×1,4 | 500 | 60 % | inusable | |
| Couteau | ×1,5 / ×2 / ×1,3 | 150 | 35 % | inusable | |
| Lance | ×2 / ×2,2 / ×1,4 | 350 | 50 % | 60 coups | 1 bâton |
| Massue en os | ×2,2 / ×2 / ×1,5 | 800 | 70 % | 80 coups | 1 os |
| Hache en pierre | ×1,8 / ×2,2 / ×1,4 | 500 | 60 % | 70 coups | 1 pierre |
| Épée de templier | ×1,9 / ×2,2 / ×1,4 | 500 | 80 % | 250 coups | 2 pierres |
| Arc / arc à poulies | | | | 120 / 300 tirs | 1 liane / 1 corde |
| FAMAS / précision | | | | 600 / 200 tirs | 1 tissu |
| Fusil-harpon | | | | 200 tirs | 1 corde |

Équilibre : joueur 30, Greffé 40, animal 25. Coup chargé : l'équilibre perd 1,8 × les dégâts.

## Réseau (coop 1 à 4, serveur d'écoute)

Tout est décidé par le serveur :
- coup : le client envoie la cible trouvée par son balayage ; le serveur revérifie portée, cadence, endurance, **angle avec la visée (65° au plus) et vue dégagée** (trace), et chronomètre lui-même la **charge** (`Server_BeginCharge`) : une charge trop courte redevient un coup léger. Le combo est compté par le serveur ;
- parade (`Server_SetBlocking`, `bBlocking` répliqué à tous), esquive (`Server_Dodge`, bond `LaunchCharacter` du serveur, invulnérabilité côté serveur), dépeçage (`Server_BeginSkin` puis `Server_Skin` refusé si E n'a pas été tenu assez longtemps), reprise de flèche (`Server_RecoverArrow`) ;
- usure : tableau `WeaponWear` répliqué au porteur ;
- réactions : `USelvaPoiseComponent` réplique un compteur, la sorte de réaction et sa direction à tous (`OnHitReaction` pour brancher animations et sons), `bStaggered` aussi.

## Fichiers

Nouveaux :
- `SelvaPoiseComponent.h/.cpp` : équilibre, réactions (bronche, vacille, paré, garde brisée), recul, secousse de vue provisoire.
- `SelvaMeleeDamageType.h` : `USelvaHeavyDamageType` (coup chargé).

Modifiés :
- `SelvaCombatComponent` : charge et coup chargé, combo, balayage revérifié, parade et garde brisée, esquive, usure et réparation, tir ami réduit, arrêt sur image, dépeçage maintenu, reprise des flèches, commandes et tests.
- `SelvaArrow` : flèche plantée dans le décor (reprise par E), tombe du corps à la mort de la créature, `IsTargetDown`.
- `SelvaCharacter` : composant `Poise`, clic gauche chargé (`StartMeleeSwing`), clic droit relâché, E relâché, Alt (esquive), visée des flèches plantées, dégâts reçus (esquive, tir ami, parade, puis gilet), arrêt sur image du geste, usure de l'outil sur les arbres.
- `SelvaEnemyCharacter`, `SelvaEnemyAIController` : équilibre (40), vacillement prolongé (`ExtendStagger`, pas le Souriant).
- `SelvaAnimal` : équilibre (25), ne fuit ni ne mord en vacillant.
- `SelvaSurvivalComponent` : `DelayStaminaRegen` (parade tenue).
- `SelvaEquipmentComponent` : armes à feu et fusil-harpon s'usent, refusent de tirer cassés.
- `SelvaItemDefinition` : `HeavyDamageMult`, `HeavyStaminaMult`, `HeavySpeedMult`, `HeavyKnockback`, `BlockReduction`, `MaxDurability`, `RepairItem`, `RepairCount` ; valeurs du tableau.
- `SelvaHUD` : barre de charge et de dépeçage, trait de garde, « État : N % », « Flèche plantée (E) ».

## Provisoire (formes et gestes simples)

- Pas d'animation de garde, d'esquive, de coup chargé ni de réaction : le geste du coup est le même (plus lent pour le coup chargé) ; branchements prêts (`OnHitReaction`, `IsBlocking`, `IsHeavySwing`).
- Secousse de vue : petite rotation de la visée (à remplacer par un `UCameraShakeBase`).
- Arrêt sur image : le geste du coup marque 0,06 s (0,12 s chargé), rien d'autre.
- Esquive sans prédiction côté client : l'invité voit le bond après l'aller-retour réseau.
- Réparation : Q sur l'arme cassée, un matériau ; pas encore d'établi ni de recette au menu V.
- L'usure n'est pas sauvegardée ; jeter puis ramasser une arme cassée la remet à neuf.

## Tests

`Selva combattest` (sur L_Sandbox) : les 35 vérifications d'origine plus coup léger / chargé, endurance du coup chargé, charge trop courte refusée par le serveur, combo, balayage serveur (axe, dos, obstacle), parade de face / dans le dos / feu, réactions du joueur (bronche, vacille, ni coup ni parade), garde brisée, tir ami réduit / désactivé, usure et réparation, flèche plantée reprise / cassée, animal qui bronche puis vacille, flèche tombée du corps, dépeçage maintenu et ce qu'il donne, mutant qui vacille, esquive (i-frames, délai), endurance (délai puis remontée).
Commandes de test : `heavy`, `block`, `unblock`, `dodge [f|b|l|r]` (joueur local), `wear <Id> [N]`, `repair <Id>` (serveur), `combatstate` (garde, usure, endurance, équilibre, animaux).
