# Compagnons IA — résumé

Branche `feat/compagnons` (partie de `feat/combat`). Code C++ seulement, aucun asset ajouté.
Visuels provisoires : les compagnons ont le même pion que les joueurs (mannequin), sans animation propre.

## Principe

- L'équipe compte 4 survivants fixes : **Elio** (commando), **Allan** (journaliste-caméraman),
  **Leny** (légionnaire), **Ronnie** (scientifique). Chaque joueur en incarne un (`CharacterIndex` du
  PlayerState, répliqué, venu de main ; `GetSurvivorId()` en donne le nom, affiché par le HUD).
- Les places sans joueur sont tenues par des **compagnons IA** : un `ASelvaCompanionAIController`
  qui possède un `ASelvaCharacter` ordinaire (mêmes composants, mêmes règles : bûches à bras,
  inventaire, survie, combat, à terre). Hôte uniquement ; les clients voient un pion répliqué normal.
- **Arrivée d'un joueur** : il prend le pion d'un compagnon (position, vie, sac et bûches gardés), de
  préférence son personnage d'avant. **Départ** : ses bûches tombent (règle existante), puis un
  compagnon reprend le pion là où il est, avec le même personnage.
- Remplissage automatique au lancement (2 s après). Coupé dans les lancements scriptés
  (`-ExecCmds`, donc les tests et captures existants ne changent pas) et par `-SelvaNoCompanions` ;
  forcé par `-SelvaCompanions`.

## Fiches (USelvaSurvivorProfile, en code)

| | Engage à | Fuit sous | Reprend à | Soin | Particularité |
|---|---|---|---|---|---|
| Elio | 17 m | 20 % | 50 % | 15 PV / 40 s | prend la lance s'il en a une |
| Allan | 9 m | 35 % | 65 % | 12 PV / 40 s | ramasse plus vite (0,35 s) |
| Leny | 22 m | 12 % | 35 % | 12 PV / 40 s | prend la massue s'il en a une |
| Ronnie | 10 m | 30 % | 50 % | 30 PV / 20 s | soigne dès 60 % de vie |

Remplaçables plus tard par des Data Assets du même identifiant.

## Comportement (décision toutes les 0,2 s, par priorité)

1. **Fuir** quand la vie passe sous le seuil et qu'une menace est à moins de 15 m (vers le meneur).
2. **Relever** un allié à terre (45 m, 15 m en Attendre), même geste que H.
3. **Combattre** : mutants vivants et animaux qui attaquent, à portée de lui ou du meneur, en vue ;
   priorité au mutant qui traîne un allié. Corps à corps uniquement (hache, lance, massue), par
   `USelvaCombatComponent::ServerAIMelee` : mêmes vérifications serveur que pour un joueur
   (portée, axe, mur, cadence, endurance). Recule pour souffler. **Pas de tir ami** : il retient son
   coup si un allié est dans l'axe.
4. **Soigner** un allié blessé (lui compris), bandage doublé s'il en a un.
5. **L'ordre** : Suivre (formation en éventail derrière le meneur, sprint s'il est loin, rattrapage
   par téléportation au-delà de 60 m ou s'il est bloqué), Attendre ici, Aller là, Ramasser (bûches,
   bâtons, pierres autour du point, posés en tas au point ; sert un plan proche s'il y en a un),
   Aider à construire (porte ce qu'attend le plan, coupe un arbre si le plan veut des bûches et qu'il
   n'en traîne plus, revient en Suivre quand le plan est fini), Défendre (engage plus loin, reste
   collé au meneur), Libre (aide aux plans près du meneur, suit sinon).

Navigation : NavMesh s'il existe, sinon guidage direct avec contournement et saut. Les compagnons se
répartissent les objets (réservations) pour ne pas courir au même. Ils mangent et boivent seuls
(provisoire). Les mutants les voient comme des survivants (proies, comme les joueurs).

## Menu d'ordres (touche O)

O ouvre le menu pour le compagnon visé (sinon le plus proche) ; **N** ou la molette : compagnon
suivant, puis « Tous » (Tab ouvre désormais le sac, comme I). 1 à 7 (ou & é " ' ( - è en AZERTY, ou le pavé numérique) : Suivre, Attendre
ici, Aller là (point visé), Ramasser (autour du point visé), Aider à construire (plan visé ou le plus
proche), Défendre / attaquer, Libre. O ou Échap ferme. On peut marcher menu ouvert. Le menu
se ferme si un panneau s'ouvre (sac, carte, craft, livre) et O ne fait rien tant qu'un panneau est
ouvert. L'aide F1 liste « O : ordres aux compagnons (N : compagnon suivant) ».

L'ordre part au serveur (`Server_GiveOrder`), qui valide tout : joueur vivant et debout, vrai
compagnon à moins de 60 m, point à moins de 50 m, plan valide, ordre connu, cadence (5 d'affilée,
puis 2 par seconde). Le résultat s'affiche au joueur. Les noms des compagnons, leur ordre et ce
qu'ils font s'affichent au-dessus d'eux (40 m).

## Sauvegarde

Chaque compagnon est sauvé dans la partie (`USelvaSaveGame::Companions`) avec la même fiche qu'un
joueur : position, vie, faim, soif, endurance, sac (avec la pourriture), bûches à bras, gilet et
essence, **usure des armes** et objet en main, plus son survivant et son ordre (point compris). L'usure
et l'objet en main sont aussi sauvés pour les joueurs désormais.

- **Chargement** : chaque compagnon réapparaît là où il était, avec ses affaires et son ordre (Attendre,
  Aller là et Ramasser gardent leur point ; Aider à construire devient Libre, le plan n'étant pas
  retrouvé). Si plus aucune place n'est libre, ses affaires vont à l'hôte.
- **Un humain tient déjà ce survivant au chargement** : pas de compagnon, l'humain reçoit ses affaires
  (sac, bûches, usure) ; l'équipement de départ qu'il a déjà n'est pas doublé, ce qui ne rentre pas
  tombe à ses pieds.
- **Un joueur revient dans une partie chargée** et prend la place d'un compagnon : sa fiche s'applique
  (position, survie, sac) et il reçoit en plus ce que portait le compagnon : rien n'est perdu.
- **Passage de grotte** : les compagnons suivent le groupe et réapparaissent près de l'hôte avec leurs
  affaires (les ordres à point redeviennent Suivre).

## Commandes de test (console : `Selva ...`)

- `companion spawn [Elio|Allan|Leny|Ronnie]`, `companion fill`, `companion remove <nom|all>`
- `companion order <nom|all> <follow|wait|moveto|gather|build|defend|free> [x y z]`
- `companion state` (état complet dans le journal), `companion hurt|down|kill <nom|all>`
- `companion takeover <nom>` (échange de pion avec un compagnon), `companion autofill 0|1`
- `companion savetest` : Allan et Leny chargés d'affaires, blessés, lance usée en main, ordres Attendre
  et Aller là ; sauvegarde `SelvaCompanions`, vrai rechargement de la carte, vérification de chacun,
  puis les cas « l'hôte tient ce survivant » et « un joueur revient prendre un compagnon ».
- `companiontest` : test automatisé (places, validation des ordres, suivre, rattrapage, attendre,
  construire un plan de bout en bout, ramasser au tas, défendre sans tir ami, relever l'hôte,
  échange et passage de main).

## Tests (sans écran, L_Sandbox, 5 déc. 2026)

- `companiontest` : **27 OK, 0 échec** (suivre 15 m en 2 s, rattrapage à 80 m, attendre : 66 cm au
  plus, plan terminé par les compagnons, 8 objets rapportés au tas en 11 s, mutant engagé et blessé
  sans tir ami, hôte relevé en 5 s, échange et passage de main avec bûches gardées).
- Non-régression : combattest 88/0, animaltest 19/0, crafttest 32/0, equiptest 75/0 (lancé seul ;
  enchaîné après combattest dans le même processus, 2 vérifications d'arme à feu échouent à cause du
  mannequin laissé par combattest, sans lien avec les compagnons).

- `companion savetest` : **8 OK, 0 échec** (Allan et Leny retrouvés : position, vie, sac, bûches,
  lance usée de 3 en main, usure de la massue, ordres et points ; l'hôte qui tient le survivant reçoit
  6 pierres, la lance et 2 bûches sans compagnon en plus ; un joueur qui revient sur un compagnon
  retrouve sa fiche et garde ce que portait le compagnon).
- Après fusion dans main et avec la sauvegarde : companiontest 27/0, combattest 88/0, animaltest 19/0,
  equiptest 75/0, crafttest 32/0, buildtest 0 échec, maptest 31/0, savetest 0 échec, savetest travel OK.

## Fichiers

Nouveaux : `SelvaCompanionTypes`, `SelvaCompanionAIController`, `SelvaCompanionSubsystem`,
`SelvaCompanionCommandComponent`, `SelvaCompanionSave.cpp` (sauvegarde). Sauvegarde : `SelvaSaveGame`
(FSelvaSavedCompanion, usure et objet en main), `SelvaSaveSubsystem` (GiveBelongings, compagnons). Retouchés : `SelvaPlayerState` (SurvivorId, ordre et activité
répliqués), `SelvaGameMode` (places, arrivée et départ), `SelvaPlayerController` (touche O, départ),
`SelvaHUD` (noms, menu, aide), `SelvaCharacter` (pas de visée ni de bras pour l'IA, commandes),
`SelvaCombatComponent` (ServerAIMelee, tir ami des compagnons), `SelvaAITypes` (IsSurvivorPawn),
`SelvaArrow`, `SelvaEnemyAIController`, `SelvaWatchSubsystem`, `SelvaCaveActors` (un compagnon ne
déclenche pas un passage de grotte).

## Reste à faire

- Animations et voix propres, vrais modèles des 4 survivants (mannequin pour l'instant).
- Arc et armes à feu pour les compagnons (corps à corps seulement).
- Nourriture réelle (ils se nourrissent seuls pour l'instant), réglages de formation en jeu.
- État « à terre » non sauvé : un compagnon à terre à la sauvegarde revient debout avec sa vie.
- Test à deux processus (arrivée et départ d'un vrai invité) à refaire.
