# Animaux et chasse : consignes d'intégration

Même branche que la fabrication et le combat : `feat/crafting` (worktree `Documents\Unreal Projects\Selva-crafting`), sur `main` 9fc4cf9.
Code seulement : aucune carte ni aucun asset modifié. Voir aussi `combat.md` (armes, arc) et `fabrication-cuisson.md` (cuisson de la viande).

## Ce que fait le joueur

- Des animaux sauvages ordinaires d'Amazonie (pas des mutants) vivent dans la jungle, en petits groupes, à 40 à 90 m des points de départ.
- On les chasse avec les armes de `combat.md` : lance, massue, hache, couteau, arc. Un coup à la tête fait 1,5 fois plus mal.
- Un animal abattu tombe sur le flanc et reste 10 minutes. **E** dessus le dépèce : viande crue, os et peau vont dans le sac, et le surplus trop lourd tombe au sol. Il faut le couteau (équipement de départ), la hache ou la hache en pierre. Le HUD affiche « Capybara mort (E pour dépecer) ».
- La viande crue se cuit au feu (voir `fabrication-cuisson.md`). Les os servent aux recettes (massue, flèches en os). La peau est un nouvel objet (« Peau », 0,6 kg), pour de futures recettes.

| Espèce | PV | Course | Comportement | Butin (viande, os, peau) | Groupe |
|---|---|---|---|---|---|
| Capybara | 60 | 5,2 m/s | fuit quand on approche à moins de 9 m | 3, 2, 1 | 2 à 4 |
| Pécari à lèvres blanches | 50 | 6 m/s | fuit à 7 m, **charge et mord (8)** à moins de 4 m ou s'il est blessé, et toute la harde suit | 2, 2, 1 | 3 à 5 |
| Daguet rouge (petit cerf) | 40 | 7,5 m/s | très farouche, fuit à 15 m | 2, 3, 1 | 1 ou 2 |

Un joueur qui court s'entend 1,6 fois plus loin. Un animal en fuite s'arrête une fois loin du danger et s'installe là.

## Fichiers

Nouveaux :
- `SelvaAnimal.h/.cpp` : `ASelvaAnimal` (ACharacter répliqué, possédé par un AAIController ordinaire). Fiches des espèces en code (`SelvaAnimals::GetSpecies`). Le serveur décide de tout (états errer, fuir, attaquer, mort ; un tour de réflexion toutes les 0,25 s). Corps en formes du moteur (corps, tête, pattes qui se balancent, bois du daguet, groin du pécari). Commandes de test.
- `SelvaWildlife.h/.cpp` : `ASelvaWildlife`, qui pose et renouvelle la faune (6 capybaras, 5 pécaris, 3 daguets ; complète toutes les 5 minutes, jamais à moins de 30 m d'un joueur, ni dans l'eau ni sur une pente raide). Créé tout seul par le GameMode, comme la cueillette. Placé dans une carte, il permet de régler les nombres ou de couper la faune (`bEnabled`).

Modifiés :
- `SelvaItemDefinition` : objet `Hide` (« Peau »).
- `SelvaCombatComponent` : une mise à mort d'animal compte pour la marque rouge du réticule ; `RequestSkin` et `Server_Skin` (dépeçage).
- `SelvaCharacter` : la visée repère une carcasse (`GetAimedCarcass`), **E** la dépèce, et les commandes de test.
- `SelvaHUD` : texte sur la carcasse.
- `SelvaGameMode` : `ASelvaWildlife::EnsureInWorld` dans BeginPlay.

## Fusion dans main (fil de l'éditeur, éditeur fermé)

1. `git merge feat/crafting` : un seul commit pour fabrication, combat et chasse.
2. Compiler `SelvaEditor`. Rien à poser dans les cartes : la faune apparaît toute seule sur L_Jungle et L_Sandbox.

## Améliorations possibles côté éditeur (facultatif)

- **Vrais modèles** : les animaux sont faits de formes simples (`BuildVisual`). Un pack d'animaux animés (Fab) pourra remplacer le corps : donner un maillage squelettique et une animation de marche à la place des formes, sans toucher au comportement.
- **Sons** : pas encore de cris ni de bruits de fuite.
- **Nombres** : placer un `SelvaWildlife` dans la carte pour régler les objectifs par espèce, les distances et le délai.

## Tests

Commandes console `Selva <commande>` :
- `animaltest` : test complet côté serveur (espèces, fuite selon la distance, cible des armes, blessé puis abattu, dépeçage et son butin, une seule fois, refus sans outil, dépeçage à la hache, charge de toute la harde de pécaris, morsure, pécari approché de trop près). Attendu : `[Test] animaltest terminé : 19 OK, 0 échec(s)`.
- `animal <Capybara|Peccary|Deer> [cm] [calm] [PV]` : pose un animal devant soi (`calm` : ne bouge pas tant qu'il n'est pas blessé).
- `animals` : liste des animaux (état, PV, distance).
- Côté joueur local : `use` (touche E, vraie demande réseau), `aimanimal [espèce]` (tourne la vue vers l'animal le plus proche), `animalstate` (animaux vus chez soi, butin dans le sac, carcasse visée).

Test à deux processus, lancé depuis PowerShell (même façon que dans `combat.md`), par exemple avec l'invité :
`-SelvaClientCmds="animal Capybara 250 calm;after 2 aimanimal Capybara;after 2 equip Spear;after 4 attack;after 6 animalstate;after 8 animal Deer 1000 calm;after 10 aimanimal Deer;after 10 equip Bow;after 10 arrows 5;after 11 shoot 1.2;after 15 animalstate;after 17 animal Peccary 170 calm 10;after 19 aimanimal Peccary;after 19 equip BoneClub;after 21 attack;after 24 aimanimal Peccary;after 25 use;after 27 animalstate;after 30 quit"`

Fait le 2026-12-05 : `animaltest` 19/19, `combattest` 35/35, `crafttest` 31/31 ; compilation `SelvaEditor` avec `-DisableAdaptiveUnity` ; 14 animaux posés sur L_Sandbox au lancement. À deux processus, l'invité blesse un capybara à la lance (39, il fuit, vu chez l'invité), abat un daguet d'une flèche à 10 m (45, à la tête) et un pécari à la massue (57), puis le dépèce avec E : viande crue ×2, os ×2, peau ×1 arrivent dans son sac et la carcasse disparaît.

**Pas encore vérifié à l'écran** : allure des animaux, balancement des pattes, chute sur le flanc. À regarder en PIE : `Selva animal Capybara 600 calm`, `Selva animal Peccary 900`, `Selva animal Deer 1500`.

## Limites connues, pour la suite

- Les animaux contournent mal les obstacles (pas de navigation : ils changent de direction quand ils sont coincés) et peuvent entrer dans la rivière en errant.
- Pas de cris, pas de traces, pas de pièges ; les Greffés n'attaquent pas les animaux.
- La flèche plantée dans un animal disparaît avec lui.
