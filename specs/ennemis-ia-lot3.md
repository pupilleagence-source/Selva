# Ennemis, lot 3 : groupes, directeur, tension, coop

Tout tourne sur l'hôte. Code : `SelvaSquad`, `SelvaEnemyDirector`, ajouts dans `SelvaEnemyAIController`,
`SelvaEnemyCharacter::SpawnGroup`, `SelvaStateTreeTasks`, `SelvaAICommands`, `SelvaGameMode`.

## Groupes (USelvaSquad)

- Tout groupe de 2 mutants ou plus apparu ensemble (SpawnGroup) devient un groupe. Les mutants
  « impressionnants » (Veilleur, Souriant) restent seuls.
- Rôles : Meneur (devant la proie, pousse le cri), Rabatteur (derrière), Flanqueurs (côtés),
  Guetteur (en retrait). Redistribués quand un membre meurt.
- Ce que voit un membre, tout le groupe le sait.
- Tactiques : Rôde (chacun pour soi, sans frapper), Observe (25 m, ils regardent), Encercle (cercle
  de 9 m, Guetteur à 18 m), Attaque (chasse et coups), Repli (tous ensemble à 45 m, puis 20 s de
  repos sur place).
- Coups : au plus 2 frappeurs à la fois, +1 tous les 2 joueurs au-delà de 2. Les autres attendent
  à 3 m. Aucun coup hors de l'assaut.

## Directeur (USelvaEnemyDirector)

- Cycle de tension : Calme (45 s au moins) -> Montée (25 s) -> Pic (40 s, plus long en coop, ou
  jusqu'à ce que les joueurs soient trop éprouvés) -> Détente (30 s) -> Calme.
- Encerclement à partir de la montée, attaque au pic seulement, repli à la détente.
- Budget : 6 mutants actifs à 1 ou 2 joueurs, +1 par joueur en plus, 8 au plus. Un seul
  impressionnant vivant à la fois.
- Apparitions automatiques (désactivées par défaut) : un groupe de 3 + 1 par joueur, à 40-60 m,
  hors de la vue de tous les joueurs.

## Commandes et options de test

- `Selva.AI.Director [0|1] [fast]`, `Selva.AI.Tension calm|buildup|peak|relax [hold]`,
  `Selva.AI.Squads [roam|observe|encircle|attack|retreat]`.
- Lancement : `-SelvaDirector`, `-SelvaDirectorFast`, `-SelvaTestPhase=peak`.
- StateTree : tâche « Selva Ordre du groupe », conditions « Selva Ordre de groupe en cours » et
  « Selva Rôle de groupe ».

## Corrections apportées en même temps

- Un mutant ne frappe plus un joueur mort : la proie morte est oubliée tout de suite et un coup
  en cours d'élan s'arrête.
- Lampe frontale des Greffés : sur chaque machine, sa diffusion dans le brouillard s'éteint près de
  la caméra (nulle sous 1,5 m, pleine au-delà de 9 m) et son intensité descend à 40 % tout près.
  Plus d'auréole à bout portant la nuit.

## Test de fin de lot

À 4 joueurs (hôte + 3 invités, sans rendu), 6 Greffés : 6/6 en place autour de la proie, attaque,
puis repli ensemble, sur trois cycles. Aucun coup hors de l'assaut, aucun coup après une mort
(sauf le coup mortel lui-même).

## À régler en jeu

- Le repli à 45 m finit souvent « trop long » sur L_Sandbox (point peu accessible) : à vérifier
  sur L_Jungle.
- Durées du cycle et rayons à ajuster une fois vus à l'écran.
