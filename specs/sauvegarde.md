# Sauvegarde et chargement de partie

Code : `SelvaSaveGame.h/.cpp` (données), `SelvaSaveSubsystem.h/.cpp` (sous-système de monde, serveur seulement).

## Règles

- Seul l'hôte sauvegarde et charge. Il garde le monde et les fiches de tous les joueurs ; un invité n'a rien sur son disque.
- Quand :
  - **dormir à l'abri** : se reposer sur un couchage (E) sauvegarde la partie dans son emplacement ;
  - **sauvegarde auto** toutes les 10 min (`AutosaveInterval`) et quand l'hôte quitte le jeu, dans `<partie>_auto` (elle n'écrase jamais la sauvegarde du couchage) ;
  - à la demande : `Selva save [nom]`.
- Plusieurs emplacements : un fichier `Saved/SaveGames/Selva_<nom>.sav` chacun. Une nouvelle partie prend le premier nom libre (`Partie1`, `Partie2`...) à sa première sauvegarde. Charger `Partie3_auto` continue la partie `Partie3`.
- Charger recharge la carte de la sauvegarde (les invités suivent l'hôte), puis restaure tout à l'image suivante.

## Ce qui est gardé

| Monde | Joueur (une fiche chacun) |
|---|---|
| jour et heure, durée du cycle, pause | position et orientation |
| constructions : recette, place, pièces posées, bûches du râtelier, porte ouverte | vie, faim, soif, endurance |
| arbres de la carte abattus (retirés au chargement) et entamés (vie) | inventaire au poids (pourriture en durée restante) |
| bûches au sol | bûches portées |
| objets au sol (pourriture comprise) | dernier couchage (réapparition), point de passage de grotte |
| sacs laissés à la mort, avec leur contenu | |
| feux de camp : allumé ou non, bois restant, morceaux et leur cuisson | |
| grottes : verrous (ouverts, coups reçus), seuils (levés), barricades (construites) | |

- Un joueur mort au moment de la sauvegarde : ses affaires sont dans son sac ; au chargement il repart de son couchage, en forme.
- Un arbre en pleine chute compte comme abattu, ses 3 bûches sont posées à son pied.
- Heures serveur (pourriture, cuisson) : enregistrées en durée restante, recalculées au chargement.
- Un feu qui brûlait repart au chargement avec le bois qui lui restait ; la cuisson acquise est gardée.
- Les acteurs de grotte posés dans la carte sont retrouvés par leur nom : une sauvegarde faite sur une carte ne touche que les acteurs de cette carte.
- Les objets de cueillette gardent leur marque (« SelvaForage ») et ne sont pas recréés en double.
- Pas gardés pour l'instant : ennemis et animaux (ils réapparaissent).

## Passages de grotte (changement de carte)

Un passage (`ASelvaCavePortal`) fait voyager toute la partie vers une autre carte avec l'option d'URL `SelvaPortal`. Juste avant, `USelvaSaveSubsystem::PrepareTravel` :
- garde la carte quittée en mémoire, telle qu'on l'a laissée (constructions, arbres, objets, grottes, couchages qui s'y trouvent) ;
- emporte chaque joueur (inventaire, survie, bûches portées, invités absents compris), l'horloge et l'emplacement de la partie.

À l'arrivée, les joueurs gardent tout et restent devant le portail. Ils retrouvent le couchage et le point de passage de cette carte-là s'ils en avaient un. L'horloge continue. Une carte déjà visitée est remise telle qu'on l'a laissée.

Une sauvegarde contient la carte où l'on est, plus les autres cartes visitées (`OtherMaps`). Charger une sauvegarde faite dans la grotte rend donc aussi la jungle telle qu'on l'a laissée. Une nouvelle partie oublie les cartes visitées.

## Joueurs

- L'hôte retrouve toujours la fiche « hôte ».
- Un invité est reconnu par son identifiant en ligne (Steam/EOS plus tard), sinon par son nom. Il retrouve ses affaires quand il se reconnecte, même longtemps après le chargement ; tant qu'il n'est pas revenu, sa fiche est réécrite telle quelle aux sauvegardes suivantes.
- Un invité qui part en cours de partie lâche ses affaires au sol (règle existante) : sa fiche garde sa position, sa survie et son couchage, ses affaires sont sauvegardées au sol.
- Limite connue : en LAN avec le sous-système Null, l'identifiant et le nom changent quand l'invité relance son jeu ; il repart alors sans fiche. Avec Steam/EOS l'identifiant est stable.

## Commandes (hôte, `Selva ...`, absentes du jeu final)

- `save [nom]`, `load [nom] [verify]` (sans nom : la plus récente), `saves` (liste), `delsave nom`
- `autosave now` / `autosave 300` (intervalle en s, 0 = jamais)
- `saveverify [nom]` : compare le monde et les joueurs présents au fichier
- `savetest` : test automatique en place (prépare constructions, arbres, objets, sac, inventaire, horloge ; capture ; aller-retour mémoire et fichier ; dérange tout ; restaure ; compare)
- `savetest travel` : idem puis vrai rechargement de la carte et vérification
- `savetest portal` (sur `L_Jungle`) : affaires, survie, bûches, un mur et l'heure, puis aller par le passage G1 et retour ; chaque arrivée est vérifiée, puis la jungle retrouvée (`passage aller-retour terminé : N échec(s)`)
- `savetest cave` (sur `L_Grotte_G1`) : bascule chaque verrou, seuil et barricade, capture, remet tout, restaure, compare ; `savetest cavetravel` recharge en plus la carte depuis le fichier `SelvaCave`
- `savemenu [open | close | pick N]` : pilote le menu de partie comme au clavier et écrit ses lignes au journal (`[Menu]`)
- `savetest coop` : prépare chaque invité connecté, sauvegarde `SelvaCoop`, recharge et vérifie chaque joueur à sa reconnexion
- Au lancement : `-SelvaLoad=<nom>` ou `-SelvaLoad=latest` (avec `-SelvaVerify` pour vérifier).

Résultats au journal : lignes `[SaveTest]` (OK / ECHEC) et `[Sauvegarde]`.

## Menu de partie (Échap ou M)

Dessiné par `ASelvaHUD` (page de carnet, comme le menu de fabrication), piloté par `ASelvaPlayerController` :
- Reprendre ; Sauvegarder (dans la partie en cours, ou un nouvel emplacement PartieN) ; Nouvelle partie ; Charger <emplacement> pour chaque sauvegarde, la plus récente d'abord, avec jour, heure, joueurs, date, temps joué et carte.
- Nouvelle partie et Charger demandent une seconde validation (la partie en cours non sauvegardée est perdue).
- Haut / Bas, molette ou survol pour choisir ; Entrée, Espace, E ou clic pour valider ; Échap ou M pour fermer. Le personnage ne bouge pas tant que le menu est ouvert.
- Il ne s'ouvre pas par-dessus le livre de construction ou le menu de fabrication.
- Un invité ne voit que « Reprendre » et « Seul l'hôte peut sauvegarder ou charger la partie. »
- Attention : dans l'éditeur (PIE), Échap arrête la partie ; y utiliser M.

API (Blueprint aussi) : `USelvaSaveSubsystem::Get(this)` puis `GetSaveSlots`, `SaveGame`, `LoadGame`, `StartNewGame`, `DeleteSave`, `GetCurrentSlot`.

## Ajouter un état à sauvegarder

- Composant d'une construction, ou acteur posé dans une carte : hériter de `ISelvaSaveable` et écrire `SerializeForSave(FArchive& Ar)` (même ordre en lecture et en écriture, heures serveur converties en durées). Pour un composant, il est appelé après la restauration de la construction (exemple : `USelvaCampfireComponent`). Pour un acteur de carte, il est retrouvé par son nom et sa classe (exemples : `ASelvaGate`, `ASelvaCaveThreshold`, `ASelvaBarricadeSocket`) ; rien d'autre à brancher, `savetest` compare ses octets.
- Autre chose (nouvel acteur, nouvelle donnée de joueur) : ajouter un champ à `USelvaSaveGame` ou `FSelvaSavedPlayer` (une ancienne sauvegarde gardera la valeur par défaut), le remplir dans `Capture` / `CapturePlayer`, l'appliquer dans `ApplyWorld` / `ApplyPlayer`, et l'ajouter à `CompareWorld` / `ComparePlayer` pour que `savetest` le couvre. Monter `USelvaSaveGame::CurrentVersion` si une conversion devient nécessaire.

## Branchements dans le code existant

- `ASelvaGameMode` : `InitGame` (option `SelvaLoad`), `BeginPlay` (restauration, sauvegarde auto), `FinishRestartPlayer` (fiche d'un joueur qui arrive), `EndPlay` (sauvegarde en quittant).
- `ASelvaPlayerController::PawnLeavingGame` : fiche d'un invité qui part ; `InputKey` et le menu de partie ; `ASelvaHUD::DrawSaveMenu`.
- `ASelvaCavePortal::Travel` : `PrepareTravel` avant le voyage, `CancelTravel` s'il est refusé.
- `ISelvaSaveable` : `USelvaCampfireComponent`, `ASelvaGate`, `ASelvaCaveThreshold`, `ASelvaBarricadeSocket`.
- `ASelvaTree::FinishFall` : arbre abattu noté ; `SetHealthFromSave`.
- `ASelvaCharacter` : repos sur un couchage -> sauvegarde ; `Client_ShowNotice` (« Partie sauvegardée ») ; commandes de test.
- Ajouts de restauration : `ASelvaBuildSite::RestoreFromSave`, `USelvaInventoryComponent::RestoreFromSave`, `USelvaSurvivalComponent::RestoreFromSave`, `ASelvaGameState::RestoreClock`.
- `Selva.Build.cs` : module `CoreOnline` (identifiant des joueurs).
