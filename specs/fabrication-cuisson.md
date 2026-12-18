# Fabrication et cuisson : consignes d'intégration

Branche `feat/crafting` (worktree `Documents\Unreal Projects\Selva-crafting`), remise sur `main` 9fc4cf9 (jour-nuit et Greffés intégrés). Le combat est sur la même branche : voir `combat.md`.
Code seulement : aucune carte ni aucun asset modifié.

## Ce que fait le joueur

### Cuisson au feu de camp
- Un feu de camp terminé est **éteint**, avec 5 minutes de bois. **E** l'allume au briquet (équipement de départ).
- Il brûle tant qu'il reste du bois, puis s'éteint tout seul. Bois : **E en portant une bûche** (+4 min) ou **E avec un bâton sélectionné** (Tab, +45 s), 15 min au plus.
- **E avec de la viande crue sélectionnée** (Tab) la pose sur le feu, 4 morceaux au plus. Elle ne cuit que si le feu brûle : cuite en 40 s, **brûlée** 30 s plus tard. La couleur passe du rouge au brun puis au noir, la fumée devient noire quand ça brûle.
- **E reprend d'abord ce qui est cuit ou brûlé**. Feu éteint : E reprend la viande restée crue.
- Le HUD sous le réticule dit l'état du feu (allumé, minutes de bois), l'avancement de chaque morceau (« cuit à 60 % », « CUIT (brûle dans 12 s) », « BRÛLÉ ») et ce que fera E.
- Viande cuite : stable (ne pourrit pas). Viande brûlée : mangeable, 10 de faim au lieu de 35.
- Démonter le feu (C maintenu) fait tomber au sol ce qui était dessus.

Ordre de priorité de E sur un feu : reprendre le cuit, poser la viande sélectionnée, allumer, ajouter la bûche portée, ajouter le bâton sélectionné, reprendre le cru (feu éteint).

### Fabrication (touche V)
Menu en page de carnet, comme le livre de construction : recettes à gauche par catégorie, pastille verte si faisable, orange si trop lourd. À droite : description, ingrédients **possédé / requis** (vert ou rouge), objet obtenu et son poids, bouton **Fabriquer (E)**, raison du refus (« Il manque : corde ×1 », « Trop lourd »). Souris ou molette pour choisir, clic sur le bouton ou E pour fabriquer, clic droit ou V pour fermer. Le serveur revérifie tout.

| Recette | Ingrédients | Donne |
|---|---|---|
| Lance | 2 bâtons, 1 pierre, 1 liane | Lance |
| Massue en os | 1 bâton, 3 os, 1 liane | Massue en os |
| Arc artisanal | 2 bâtons, 1 corde | Arc |
| Flèches | 2 bâtons, 1 pierre | 5 flèches |
| Flèches en os | 2 bâtons, 1 os | 5 flèches en os |
| Hache en pierre | 1 bâton, 2 pierres, 1 corde | Hache en pierre |
| Torche | 1 bâton, 1 tissu | Torche |
| Gourde | 1 noix de coco, 1 liane | Gourde vide |
| Bandage | 2 tissus | Bandage (soigne 20) |
| Corde | 3 lianes | Corde |

Objets activables (Q) : **torche** (lumière 3 min vue par tous, consomme la torche, briquet requis), **gourde vide** (se remplit les pieds dans l'eau), **gourde pleine** (boire 35, rend la gourde vide). La noix de coco se boit et se mange aussi.

### Matériaux dans le monde
`ASelvaForage` pose au lancement, puis complète toutes les 10 min : 30 tas de lianes et 10 noix de coco au pied des arbres, 14 os, 10 tissus et 20 pierres autour des points de départ (rayon 45 m), jamais dans l'eau ni sur une pente > 35°. Créé automatiquement par le GameMode s'il n'est pas dans la carte.

## Fichiers

Nouveaux :
- `SelvaCraftRecipe.h/.cpp` : recette (Data Asset `SelvaCraftRecipe`) + 10 recettes en code ; un asset de même RecipeId remplace la version en code.
- `SelvaCraftingComponent.h/.cpp` : composant du personnage. Menu, `Server_Craft`, `Server_UseFire`, torche, gourde, commandes de test.
- `SelvaCampfireComponent.h/.cpp` : composant de chaque `ASelvaBuildSite`, actif seulement pour un feu terminé. État répliqué minimal (allumé, bois, morceaux) ; la cuisson se calcule partout à l'heure serveur, rien n'est envoyé pendant qu'elle avance.
- `SelvaForage.h/.cpp` : cueillette.

Modifiés (petites retouches) :
- `SelvaItemDefinition` : catégorie Outil ; champs `BurntVersion`, `CookSeconds`, `BurnSeconds`, `UseLeaves`, `bActivatable` ; 15 objets ajoutés (liane, os, tissu, noix de coco, corde, lance, arc, flèche en os, massue, hache en pierre, torche, gourde vide et pleine, bandage, viande brûlée).
- `SelvaInventoryComponent.cpp` : rend `UseLeaves` après usage (gourde).
- `SelvaBuildSite` : sous-objet `Campfire` ; l'ancienne lumière toujours allumée du feu est remplacée par celle du composant (allumée seulement quand le feu brûle) ; le démontage vide le feu.
- `SelvaCharacter` : composant `Crafting`, touche V (et bouton spécial gauche de la manette), E sur un feu, molette, clic et clic droit routés vers le menu, déplacement et souris bloqués menu ouvert.
- `SelvaHUD` : menu de fabrication, état du feu sous le réticule, messages verts quand c'est réussi, temps de torche, aide des touches.
- `SelvaGameMode.cpp` : une ligne, `ASelvaForage::EnsureInWorld`.

## Fusion dans main (fil de l'éditeur, éditeur fermé)

1. `git merge feat/crafting` depuis main. La branche part de 9fc4cf9 (jour-nuit et Greffés déjà dedans) : pas de conflit attendu.
2. Compiler `SelvaEditor`, ouvrir l'éditeur.
3. Rien d'obligatoire dans les cartes : la cueillette se crée seule. **Ne pas** chercher l'ancienne `FireLight` d'`ASelvaBuildSite`, elle n'existe plus.

## Améliorations possibles côté éditeur (facultatif)

- **Apparence des objets** : tous les nouveaux objets ont une forme simple colorée. Pour leur donner un vrai maillage : créer un Data Asset `SelvaItemDefinition` avec le même ItemId (`Vine`, `Bone`, `Cloth`, `Coconut`, `Rope`, `Spear`, `Bow`, `BoneArrow`, `BoneClub`, `StoneAxe`, `Torch`, `Canteen`, `CanteenFull`, `Bandage`, `BurntMeat`) et remplir `WorldMesh`, en recopiant les autres champs (poids, valeurs, `CookedVersion`/`BurntVersion` pour `RawMeat`). Attention : un maillage réel garde ses matériaux, la viande sur le feu ne changera alors plus de couleur (seules les formes du moteur sont teintées).
- **Flammes** : trois cônes translucides (matériau `M_SelvaGhost`). Un vrai feu Niagara peut remplacer `USelvaCampfireComponent::Flames` dans `RefreshVisual` ; garder la lumière.
- **Régler la cueillette** : poser un acteur `SelvaForage` dans L_Jungle et modifier `Rules` (objet, nombre visé, au pied des arbres ou épars, quantité par tas), `SpreadRadius`, `RefillInterval`.
- **Eau hors du terrain** (lac, flaque) : la gourde se remplit au bord de la rivière d'`ASelvaTerrain`, ou près de tout acteur tagué `Eau` (ou `Water`).
- **Sons** : `CraftSound` / `DeniedSound` du composant de fabrication sont des sons d'interface du moteur ; un grésillement de cuisson et un crépitement de feu manquent.

## Tests

Commandes console `Selva <commande>` (ou `DebugCommand` du personnage en PIE) :
- `crafttest` : test complet côté serveur (catalogue, fabrication, refus sans ingrédient, refus trop lourd, cuisson cru, cuit, brûlé, bois, bûche, démontage, torche). Attendu : `[Test] crafttest terminé : 31 OK, 0 échec(s)` dans le journal.
- `craftkit` (matériaux), `craft <RecipeId>`, `spawnfire` (feu terminé devant soi), `fire [Objet]`, `cookadvance <s>`, `firefuel <s>`, `firestate`.
- Côté joueur local : `usefire [Objet]` (la vraie demande réseau, comme E avec cet objet sélectionné), `clientfire` (état du feu tel qu'il est répliqué chez soi).

Test à deux processus sans écran (ne touche pas l'éditeur ouvert) :
```
UnrealEditor.exe <worktree>\Selva.uproject /Game/Maps/L_Sandbox?listen -game -nullrhi -nosound -unattended -FPS=30 -ExecCmds="Selva after 70 quit"
UnrealEditor.exe <worktree>\Selva.uproject 127.0.0.1 -game -nullrhi -nosound -unattended -SelvaClientCmds="spawnfire;after 1 craftkit;after 3 usefire RawMeat;after 4 usefire;after 6 clientfire;after 9 firefuel 3;after 15 clientfire;after 30 quit"
```
`-SelvaClientCmds` lance les commandes chez l'invité une fois son pion possédé (les `-ExecCmds` partent avant la connexion et se perdent).

Fait le 2026-12-05 : `crafttest` 31 OK sur 31 ; à deux processus, l'invité pose sa viande, allume, voit la cuisson avancer (2,0 s puis 5,9 s), se figer à l'extinction (8,0 s), reprend la viande crue, rajoute un bâton et rallume.

**Pas encore vérifié à l'écran** : le menu V et les textes du HUD n'ont pas été vus en image (pas de rendu possible pendant que l'éditeur tourne). À regarder en PIE : `Selva craftkit`, V, puis `Selva spawnfire` et E sur le feu.

## Limites connues, pour la suite

- Armes en main, arc, torche tenue et briquet : voir `combat.md`.
- Les Greffés et futurs animaux devraient lâcher **os** et **viande crue** (fil `feat/mutants-lot1`).
- Le feu ne réchauffe pas et n'éloigne pas les Greffés la nuit ; branchement possible sur `GetNightAggressionMultiplier` (fil jour-nuit).
- La viande crue reprise du feu repart avec un délai de pourriture neuf.
